// SPDX-License-Identifier: GPL-3.0-or-later
#include <file_write.h>

#include <cerrno>
#include <fstream>
#include <string>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace pmo::ui {

namespace {

std::string reason_text(int err) {
  if (err == 0) return {};
  return std::error_code(err, std::generic_category()).message();
}

std::string write_error(const std::filesystem::path& path, int err) {
  std::string message = "Cannot write " + path.string();
  const std::string reason = reason_text(err);
  if (!reason.empty()) message += ": " + reason;
  return message;
}

std::filesystem::path resolve_symlink_target(const std::filesystem::path& original) {
  std::filesystem::path current = original;
  for (int hops = 0; hops < 40; ++hops) {
    std::error_code ec;
    if (!std::filesystem::is_symlink(current, ec) || ec) return current;
    const std::filesystem::path link = std::filesystem::read_symlink(current, ec);
    if (ec) return original;
    current = (link.is_absolute() ? link : current.parent_path() / link).lexically_normal();
  }
  return original;
}

std::filesystem::path temporary_path(const std::filesystem::path& parent, const std::string& name, int attempt) {
  return parent / (name + ".pmo-tmp-" + std::to_string(
#if defined(_WIN32)
                                               static_cast<unsigned long>(GetCurrentProcessId())
#else
                                               static_cast<long>(::getpid())
#endif
                                               ) +
                   "-" + std::to_string(attempt));
}

}

ReadStatus read_file_capped(const std::filesystem::path& path, size_t most, std::string& text, std::string& error) {
  std::error_code ec;
  const std::filesystem::file_status status = std::filesystem::status(path, ec);
  if (std::filesystem::exists(status) && !std::filesystem::is_regular_file(status)) {
    error = "Not a file: " + path.string();
    return ReadStatus::Failed;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    error = "Cannot open " + path.string();
    return ReadStatus::Failed;
  }
  text.clear();
  std::string part(64 * 1024, '\0');
  while (text.size() <= most && in.read(part.data(), std::streamsize(part.size())).gcount() > 0)
    text.append(part, 0, size_t(in.gcount()));
  if (text.size() > most) return ReadStatus::TooLarge;
  if (!in.bad()) return ReadStatus::Read;
  error = "Cannot read " + path.string();
  return ReadStatus::Failed;
}

bool file_locked(const std::filesystem::path& path) {
#if defined(__APPLE__)
  struct stat info {};
  if (::stat(path.c_str(), &info) == 0 && (info.st_flags & (UF_IMMUTABLE | SF_IMMUTABLE)) != 0) return true;
#endif
  std::error_code ec;
  const std::filesystem::file_status status = std::filesystem::status(path, ec);
  if (ec || !std::filesystem::is_regular_file(status)) return false;
  return (status.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none;
}

bool lock_file(const std::filesystem::path& path, bool locked, std::string& error) {
  error.clear();
#if defined(__APPLE__)
  struct stat info {};
  if (!locked && ::stat(path.c_str(), &info) == 0 && (info.st_flags & UF_IMMUTABLE) != 0)
    ::chflags(path.c_str(), info.st_flags & ~unsigned(UF_IMMUTABLE));
#endif
  std::error_code ec;
  std::filesystem::permissions(path, std::filesystem::perms::owner_write,
                               locked ? std::filesystem::perm_options::remove : std::filesystem::perm_options::add, ec);
  if (!ec && file_locked(path) == locked) return true;
  error = std::string(locked ? "Cannot lock " : "Cannot unlock ") + path.string();
  if (ec) error += ": " + ec.message();
  return false;
}

bool write_file_atomic(const std::filesystem::path& path, std::string_view text, std::string& error) {
  error.clear();
  if (path.empty()) {
    error = "Cannot write " + path.string() + ": empty path";
    return false;
  }
  const std::filesystem::path destination = resolve_symlink_target(path);
  const std::filesystem::path parent = destination.has_parent_path() ? destination.parent_path()
                                                                     : std::filesystem::path(".");
  const std::string name = destination.filename().string();
  if (name.empty() || name == "." || name == "..") {
    error = write_error(path, EINVAL);
    return false;
  }
  bool have_mode = false;
  unsigned int target_mode = 0;
#if !defined(_WIN32)
  struct stat st {};
  if (::stat(destination.c_str(), &st) == 0) {
    have_mode = true;
    target_mode = unsigned(st.st_mode & 07777);
    if (::access(destination.c_str(), W_OK) != 0 ||
        (st.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) == 0) {
      error = write_error(path, EACCES);
      return false;
    }
  }
  int fd = -1;
  std::filesystem::path temporary;
  int open_error = 0;
  for (int attempt = 0; attempt < 1000; ++attempt) {
    temporary = temporary_path(parent, name, attempt);
    const mode_t create_mode = have_mode ? 0600 : 0666;
    fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, create_mode);
    if (fd >= 0) break;
    open_error = errno;
    if (open_error != EEXIST) {
      error = write_error(path, open_error);
      return false;
    }
  }
  if (fd < 0) {
    error = write_error(path, open_error != 0 ? open_error : EEXIST);
    return false;
  }
  int failure = 0;
  const char* data = text.data();
  size_t left = text.size();
  while (left > 0) {
    const ssize_t written = ::write(fd, data, left);
    if (written < 0) {
      if (errno == EINTR) continue;
      failure = errno;
      break;
    }
    if (written == 0) {
      failure = EIO;
      break;
    }
    data += size_t(written);
    left -= size_t(written);
  }
  if (failure == 0 && have_mode && ::fchmod(fd, mode_t(target_mode)) != 0) failure = errno;
  if (failure == 0 && ::fsync(fd) != 0) failure = errno;
  if (::close(fd) != 0 && failure == 0) failure = errno;
  if (failure != 0) {
    ::unlink(temporary.c_str());
    error = write_error(path, failure);
    return false;
  }
  if (::rename(temporary.c_str(), destination.c_str()) != 0) {
    const int err = errno;
    ::unlink(temporary.c_str());
    error = write_error(path, err);
    return false;
  }
  return true;
#else
  const DWORD attributes = GetFileAttributesW(destination.wstring().c_str());
  if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0) {
    error = write_error(path, EACCES);
    return false;
  }
  std::filesystem::path temporary;
  HANDLE handle = INVALID_HANDLE_VALUE;
  int open_error = 0;
  for (int attempt = 0; attempt < 1000; ++attempt) {
    temporary = temporary_path(parent, name, attempt);
    handle = CreateFileW(temporary.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) break;
    open_error = int(GetLastError());
    if (open_error != ERROR_FILE_EXISTS && open_error != ERROR_ALREADY_EXISTS) {
      error = write_error(path, open_error);
      return false;
    }
  }
  if (handle == INVALID_HANDLE_VALUE) {
    error = write_error(path, open_error != 0 ? open_error : ERROR_FILE_EXISTS);
    return false;
  }
  int failure = 0;
  const char* data = text.data();
  size_t left = text.size();
  while (left > 0) {
    const DWORD chunk = DWORD(left > 0x40000000u ? 0x40000000u : left);
    DWORD written = 0;
    if (!WriteFile(handle, data, chunk, &written, nullptr)) {
      failure = int(GetLastError());
      break;
    }
    if (written == 0) {
      failure = int(ERROR_WRITE_FAULT);
      break;
    }
    data += written;
    left -= written;
  }
  if (failure == 0 && !FlushFileBuffers(handle)) failure = int(GetLastError());
  if (!CloseHandle(handle) && failure == 0) failure = int(GetLastError());
  if (failure != 0) {
    DeleteFileW(temporary.wstring().c_str());
    error = write_error(path, failure);
    return false;
  }
  if (!MoveFileExW(temporary.wstring().c_str(), destination.wstring().c_str(), MOVEFILE_REPLACE_EXISTING)) {
    const int err = int(GetLastError());
    DeleteFileW(temporary.wstring().c_str());
    error = write_error(path, err);
    return false;
  }
  return true;
#endif
}

CopyStatus copy_file_no_replace(const std::filesystem::path& source, const std::filesystem::path& destination,
                                std::string& error) {
  error.clear();
  if (source.empty() || destination.empty()) {
    error = "Cannot copy settings backup: empty path";
    return CopyStatus::Failed;
  }
#if !defined(_WIN32)
  const int in_fd = ::open(source.c_str(), O_RDONLY | O_CLOEXEC);
  if (in_fd < 0) {
    const int err = errno;
    error = "Cannot read " + source.string();
    const std::string reason = reason_text(err);
    if (!reason.empty()) error += ": " + reason;
    return CopyStatus::Failed;
  }
  struct stat st {};
  if (::fstat(in_fd, &st) != 0) {
    const int err = errno;
    ::close(in_fd);
    error = "Cannot inspect " + source.string();
    const std::string reason = reason_text(err);
    if (!reason.empty()) error += ": " + reason;
    return CopyStatus::Failed;
  }
  if (!S_ISREG(st.st_mode)) {
    ::close(in_fd);
    error = "Cannot back up " + source.string() + ": not a regular file";
    return CopyStatus::Failed;
  }
  const int out_fd = ::open(destination.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (out_fd < 0) {
    const int err = errno;
    ::close(in_fd);
    if (err == EEXIST) return CopyStatus::Exists;
    error = write_error(destination, err);
    return CopyStatus::Failed;
  }
  char buffer[8192];
  int failure = 0;
  bool read_failed = false;
  for (;;) {
    const ssize_t read_count = ::read(in_fd, buffer, sizeof(buffer));
    if (read_count < 0) {
      if (errno == EINTR) continue;
      failure = errno;
      read_failed = true;
      break;
    }
    if (read_count == 0) break;
    const char* data = buffer;
    size_t left = size_t(read_count);
    while (left > 0) {
      const ssize_t written = ::write(out_fd, data, left);
      if (written < 0) {
        if (errno == EINTR) continue;
        failure = errno;
        break;
      }
      if (written == 0) {
        failure = EIO;
        break;
      }
      data += size_t(written);
      left -= size_t(written);
    }
    if (failure != 0) break;
  }
  if (failure == 0 && ::fsync(out_fd) != 0) failure = errno;
  if (::close(out_fd) != 0 && failure == 0) failure = errno;
  ::close(in_fd);
  if (failure != 0) {
    ::unlink(destination.c_str());
    if (read_failed) {
      error = "Cannot read " + source.string();
      const std::string reason = reason_text(failure);
      if (!reason.empty()) error += ": " + reason;
    } else {
      error = write_error(destination, failure);
    }
    return CopyStatus::Failed;
  }
  return CopyStatus::Copied;
#else
  HANDLE in = CreateFileW(source.wstring().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
  if (in == INVALID_HANDLE_VALUE) {
    const int err = int(GetLastError());
    error = "Cannot read " + source.string();
    const std::string reason = reason_text(err);
    if (!reason.empty()) error += ": " + reason;
    return CopyStatus::Failed;
  }
  HANDLE out = CreateFileW(destination.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
  if (out == INVALID_HANDLE_VALUE) {
    const int err = int(GetLastError());
    CloseHandle(in);
    if (err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS) return CopyStatus::Exists;
    error = write_error(destination, err);
    return CopyStatus::Failed;
  }
  char buffer[8192];
  int failure = 0;
  bool read_failed = false;
  for (;;) {
    DWORD read_count = 0;
    if (!ReadFile(in, buffer, DWORD(sizeof(buffer)), &read_count, nullptr)) {
      failure = int(GetLastError());
      read_failed = true;
      break;
    }
    if (read_count == 0) break;
    DWORD offset = 0;
    while (offset < read_count) {
      DWORD written = 0;
      if (!WriteFile(out, buffer + offset, read_count - offset, &written, nullptr)) {
        failure = int(GetLastError());
        break;
      }
      if (written == 0) {
        failure = int(ERROR_WRITE_FAULT);
        break;
      }
      offset += written;
    }
    if (failure != 0) break;
  }
  if (failure == 0 && !FlushFileBuffers(out)) failure = int(GetLastError());
  if (!CloseHandle(out) && failure == 0) failure = int(GetLastError());
  CloseHandle(in);
  if (failure != 0) {
    DeleteFileW(destination.wstring().c_str());
    if (read_failed) {
      error = "Cannot read " + source.string();
      const std::string reason = reason_text(failure);
      if (!reason.empty()) error += ": " + reason;
    } else {
      error = write_error(destination, failure);
    }
    return CopyStatus::Failed;
  }
  return CopyStatus::Copied;
#endif
}

}
