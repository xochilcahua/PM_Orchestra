// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wchar.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace pmo_test {

class ChildProcess {
 public:
  enum class ReadStatus { Data, WouldBlock, Closed, Error };

  ChildProcess() = default;
  ChildProcess(const ChildProcess&) = delete;
  ChildProcess& operator=(const ChildProcess&) = delete;
  ~ChildProcess() { cleanup(); }

  bool start(const std::vector<std::string>& args, const std::string& cwd,
             const std::string& stderr_path, const std::vector<std::string>& env,
             std::string& error) {
#if defined(_WIN32)
    return start_windows(args, cwd, stderr_path, env, error);
#else
    return start_posix(args, cwd, stderr_path, env, error);
#endif
  }

  bool write_all(const char* data, size_t size, std::string& error) {
    size_t offset = 0;
    while (offset < size) {
#if defined(_WIN32)
      DWORD written = 0;
      const DWORD chunk = DWORD(std::min<size_t>(size - offset, 1u << 30));
      if (!WriteFile(stdin_, data + offset, chunk, &written, nullptr) || written == 0) {
        error = "WriteFile failed: error " + std::to_string(GetLastError());
        return false;
      }
      offset += written;
#else
      const ssize_t written = ::write(stdin_fd_, data + offset, size - offset);
      if (written > 0) {
        offset += size_t(written);
        continue;
      }
      if (written < 0 && errno == EINTR) continue;
      error = std::strerror(errno);
      return false;
#endif
    }
    return true;
  }

  ReadStatus read_some(char* buffer, size_t capacity, size_t& count, std::string& error) {
    count = 0;
#if defined(_WIN32)
    DWORD available = 0;
    if (!PeekNamedPipe(stdout_, nullptr, 0, nullptr, &available, nullptr)) {
      const DWORD code = GetLastError();
      if (code == ERROR_BROKEN_PIPE || code == ERROR_PIPE_NOT_CONNECTED) return ReadStatus::Closed;
      error = "PeekNamedPipe failed: error " + std::to_string(code);
      return ReadStatus::Error;
    }
    if (available == 0) return ReadStatus::WouldBlock;
    DWORD got = 0;
    const DWORD want = DWORD(std::min<size_t>(capacity, available));
    if (!ReadFile(stdout_, buffer, want, &got, nullptr)) {
      const DWORD code = GetLastError();
      if (code == ERROR_BROKEN_PIPE || code == ERROR_PIPE_NOT_CONNECTED) return ReadStatus::Closed;
      error = "ReadFile failed: error " + std::to_string(code);
      return ReadStatus::Error;
    }
    if (got == 0) return ReadStatus::Closed;
    count = got;
    return ReadStatus::Data;
#else
    const ssize_t got = ::read(stdout_fd_, buffer, capacity);
    if (got > 0) {
      count = size_t(got);
      return ReadStatus::Data;
    }
    if (got == 0) return ReadStatus::Closed;
    if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) return ReadStatus::WouldBlock;
    error = std::strerror(errno);
    return ReadStatus::Error;
#endif
  }

  bool wait_readable(int timeout_ms, std::string& error) {
#if defined(_WIN32)
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
      DWORD available = 0;
      if (!PeekNamedPipe(stdout_, nullptr, 0, nullptr, &available, nullptr)) {
        const DWORD code = GetLastError();
        if (code == ERROR_BROKEN_PIPE || code == ERROR_PIPE_NOT_CONNECTED) return true;
        error = "PeekNamedPipe failed: error " + std::to_string(code);
        return true;
      }
      if (available > 0) return true;
      const auto now = std::chrono::steady_clock::now();
      if (now >= deadline) return false;
      const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
      std::this_thread::sleep_for(std::chrono::milliseconds(std::min<long long>(left, 2)));
    }
#else
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
      const int remaining = int(std::chrono::duration_cast<std::chrono::milliseconds>(
                                    deadline - std::chrono::steady_clock::now()).count());
      pollfd pfd{stdout_fd_, POLLIN, 0};
      const int ready = ::poll(&pfd, 1, std::max(remaining, 0));
      if (ready < 0) {
        if (errno == EINTR) continue;
        error = std::strerror(errno);
        return true;
      }
      if (ready == 0) return false;
      return true;
    }
#endif
  }

  void close_stdin() {
#if defined(_WIN32)
    if (stdin_ != nullptr) {
      CloseHandle(stdin_);
      stdin_ = nullptr;
    }
#else
    if (stdin_fd_ >= 0) {
      ::close(stdin_fd_);
      stdin_fd_ = -1;
    }
#endif
  }

  void close_stdout() {
#if defined(_WIN32)
    if (stdout_ != nullptr) {
      CloseHandle(stdout_);
      stdout_ = nullptr;
    }
#else
    if (stdout_fd_ >= 0) {
      ::close(stdout_fd_);
      stdout_fd_ = -1;
    }
#endif
  }

  bool wait_exit(int timeout_ms, std::string& error) {
    if (reaped_) return true;
#if defined(_WIN32)
    if (process_ == nullptr) {
      reaped_ = true;
      return true;
    }
    const DWORD wait = timeout_ms < 0 ? INFINITE : DWORD(timeout_ms);
    const DWORD result = WaitForSingleObject(process_, wait);
    if (result == WAIT_OBJECT_0) {
      DWORD code = 1;
      GetExitCodeProcess(process_, &code);
      last_status_ = int(code);
      CloseHandle(process_);
      process_ = nullptr;
      reaped_ = true;
      return true;
    }
    if (result == WAIT_TIMEOUT) return false;
    error = "WaitForSingleObject failed: error " + std::to_string(GetLastError());
    return false;
#else
    const auto deadline = timeout_ms < 0 ? std::chrono::steady_clock::time_point::max()
                                         : std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
      int status = 0;
      const pid_t done = ::waitpid(pid_, &status, WNOHANG);
      if (done == pid_) {
        last_status_ = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        reaped_ = true;
        return true;
      }
      if (done < 0) {
        if (errno == EINTR) continue;
        error = std::string("waitpid failed: ") + std::strerror(errno);
        return false;
      }
      if (timeout_ms >= 0 && std::chrono::steady_clock::now() >= deadline) return false;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
#endif
  }

  void terminate(bool graceful) {
#if defined(_WIN32)
    (void)graceful;
    if (!reaped_ && process_ != nullptr) {
      TerminateProcess(process_, 1);
      WaitForSingleObject(process_, INFINITE);
      DWORD code = 1;
      GetExitCodeProcess(process_, &code);
      last_status_ = int(code);
      CloseHandle(process_);
      process_ = nullptr;
      reaped_ = true;
    }
#else
    if (!reaped_ && pid_ > 0) {
      ::kill(pid_, graceful ? SIGTERM : SIGKILL);
    }
#endif
  }

  void terminate_force() {
#if defined(_WIN32)
    terminate(false);
#else
    if (!reaped_ && pid_ > 0) {
      ::kill(pid_, SIGKILL);
      std::string ignored;
      wait_exit(-1, ignored);
    }
#endif
  }

  uint64_t process_id() const { return pid_value_; }
  int exit_status() const { return last_status_; }
  bool reaped() const { return reaped_; }

  void cleanup() {
    close_stdin();
    if (!reaped_ && pid_value_ != 0) {
      std::string ignored;
      if (!wait_exit(500, ignored)) terminate_force();
    }
    close_stdout();
#if defined(_WIN32)
    if (process_ != nullptr) {
      CloseHandle(process_);
      process_ = nullptr;
    }
#endif
  }

 private:
#if defined(_WIN32)
  static std::wstring widen(const std::string& text) {
    std::wstring wide;
    if (text.empty()) return wide;
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    if (n <= 0) return wide;
    wide.resize(size_t(n));
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), n);
    return wide;
  }

  static std::wstring quote(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out;
    out.push_back(L'"');
    for (size_t i = 0; i < arg.size();) {
      size_t backslashes = 0;
      while (i < arg.size() && arg[i] == L'\\') {
        ++i;
        ++backslashes;
      }
      if (i == arg.size()) {
        out.append(backslashes * 2, L'\\');
        break;
      }
      if (arg[i] == L'"') {
        out.append(backslashes * 2 + 1, L'\\');
        out.push_back(L'"');
        ++i;
      } else {
        out.append(backslashes, L'\\');
        out.push_back(arg[i]);
        ++i;
      }
    }
    out.push_back(L'"');
    return out;
  }

  static std::vector<wchar_t> environment_block(const std::vector<std::string>& overrides) {
    std::vector<std::wstring> blocked = {L"PMO_MCP_ROOT"};
    std::vector<std::wstring> added;
    for (const std::string& entry : overrides) {
      const std::wstring wide = widen(entry);
      const size_t eq = wide.find(L'=');
      if (eq == std::wstring::npos) continue;
      blocked.push_back(wide.substr(0, eq));
      added.push_back(wide);
    }
    std::vector<std::wstring> entries;
    if (LPWCH source_block = GetEnvironmentStringsW()) {
      for (const wchar_t* p = source_block; *p != L'\0'; p += wcslen(p) + 1) {
        std::wstring line(p);
        if (!line.empty() && line[0] != L'=') {
          const size_t eq = line.find(L'=');
          if (eq != std::wstring::npos) {
            const std::wstring key = line.substr(0, eq);
            bool skip = false;
            for (const std::wstring& name : blocked)
              if (_wcsicmp(key.c_str(), name.c_str()) == 0) {
                skip = true;
                break;
              }
            if (skip) continue;
          }
        }
        entries.push_back(std::move(line));
      }
      FreeEnvironmentStringsW(source_block);
    }
    for (const std::wstring& line : added) entries.push_back(line);
    std::sort(entries.begin(), entries.end(),
              [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    std::vector<wchar_t> block;
    for (const std::wstring& line : entries) {
      block.insert(block.end(), line.begin(), line.end());
      block.push_back(L'\0');
    }
    block.push_back(L'\0');
    if (entries.empty()) block.push_back(L'\0');
    return block;
  }

  bool start_windows(const std::vector<std::string>& args, const std::string& cwd,
                     const std::string& stderr_path, const std::vector<std::string>& env,
                     std::string& error) {
    if (args.empty()) {
      error = "empty command";
      return false;
    }
    std::wstring command_line;
    for (const std::string& arg : args) {
      if (!command_line.empty()) command_line.push_back(L' ');
      command_line += quote(widen(arg));
    }
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    HANDLE input_read = nullptr;
    HANDLE output_write = nullptr;
    if (!CreatePipe(&input_read, &stdin_, &security, 0)) {
      error = "cannot create stdin pipe: error " + std::to_string(GetLastError());
      return false;
    }
    if (!SetHandleInformation(stdin_, HANDLE_FLAG_INHERIT, 0)) {
      error = "cannot configure stdin pipe: error " + std::to_string(GetLastError());
      CloseHandle(input_read);
      close_stdin();
      return false;
    }
    if (!CreatePipe(&stdout_, &output_write, &security, 0)) {
      error = "cannot create stdout pipe: error " + std::to_string(GetLastError());
      CloseHandle(input_read);
      close_stdin();
      return false;
    }
    if (!SetHandleInformation(stdout_, HANDLE_FLAG_INHERIT, 0)) {
      error = "cannot configure stdout pipe: error " + std::to_string(GetLastError());
      CloseHandle(input_read);
      CloseHandle(output_write);
      close_stdin();
      close_stdout();
      return false;
    }
    HANDLE error_file = CreateFileW(widen(stderr_path).c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                                    &security, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (error_file == INVALID_HANDLE_VALUE) {
      error = "cannot create stderr file: error " + std::to_string(GetLastError());
      CloseHandle(input_read);
      CloseHandle(output_write);
      close_stdin();
      close_stdout();
      return false;
    }
    HANDLE inherited[3] = {input_read, output_write, error_file};
    SIZE_T attributes_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributes_size);
    std::vector<unsigned char> attributes_storage(attributes_size);
    auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes_storage.data());
    if (attributes_size == 0 || !InitializeProcThreadAttributeList(attributes, 1, 0, &attributes_size)) {
      error = "cannot initialize process attributes: error " + std::to_string(GetLastError());
      CloseHandle(input_read);
      CloseHandle(output_write);
      CloseHandle(error_file);
      close_stdin();
      close_stdout();
      return false;
    }
    if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
                                   sizeof(inherited), nullptr, nullptr)) {
      error = "cannot set inherited handles: error " + std::to_string(GetLastError());
      DeleteProcThreadAttributeList(attributes);
      CloseHandle(input_read);
      CloseHandle(output_write);
      CloseHandle(error_file);
      close_stdin();
      close_stdout();
      return false;
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = input_read;
    startup.StartupInfo.hStdOutput = output_write;
    startup.StartupInfo.hStdError = error_file;
    startup.lpAttributeList = attributes;
    std::vector<wchar_t> block = environment_block(env);
    const std::wstring cwd_wide = widen(cwd);
    std::wstring mutable_command = command_line;
    PROCESS_INFORMATION process{};
    const DWORD flags =
        CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT;
    const BOOL created = CreateProcessW(nullptr, mutable_command.data(), nullptr, nullptr, TRUE, flags,
                                        block.data(), cwd_wide.empty() ? nullptr : cwd_wide.c_str(),
                                        &startup.StartupInfo, &process);
    const DWORD create_error = created ? 0 : GetLastError();
    DeleteProcThreadAttributeList(attributes);
    CloseHandle(input_read);
    CloseHandle(output_write);
    CloseHandle(error_file);
    if (!created) {
      error = "CreateProcess failed: error " + std::to_string(create_error);
      close_stdin();
      close_stdout();
      return false;
    }
    CloseHandle(process.hThread);
    process_ = process.hProcess;
    pid_value_ = uint64_t(process.dwProcessId);
    reaped_ = false;
    return true;
  }

  HANDLE process_ = nullptr;
  HANDLE stdin_ = nullptr;
  HANDLE stdout_ = nullptr;
#else
  bool start_posix(const std::vector<std::string>& args, const std::string& cwd,
                   const std::string& stderr_path, const std::vector<std::string>& env,
                   std::string& error) {
    if (args.empty()) {
      error = "empty command";
      return false;
    }
    int in_pipe[2] = {-1, -1};
    int out_pipe[2] = {-1, -1};
    if (::pipe(in_pipe) != 0) {
      error = "cannot create stdin pipe";
      return false;
    }
    if (::pipe(out_pipe) != 0) {
      error = "cannot create stdout pipe";
      ::close(in_pipe[0]);
      ::close(in_pipe[1]);
      return false;
    }
    const pid_t child = ::fork();
    if (child < 0) {
      error = "cannot fork";
      ::close(in_pipe[0]);
      ::close(in_pipe[1]);
      ::close(out_pipe[0]);
      ::close(out_pipe[1]);
      return false;
    }
    if (child == 0) {
      ::dup2(in_pipe[0], STDIN_FILENO);
      ::dup2(out_pipe[1], STDOUT_FILENO);
      const int err_fd = ::open(stderr_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
      if (err_fd >= 0) ::dup2(err_fd, STDERR_FILENO);
      ::close(in_pipe[0]);
      ::close(in_pipe[1]);
      ::close(out_pipe[0]);
      ::close(out_pipe[1]);
      if (err_fd >= 0) ::close(err_fd);
      long max_fd = ::sysconf(_SC_OPEN_MAX);
      if (max_fd < 0 || max_fd > 65536) max_fd = 65536;
      for (int fd = 3; fd < int(max_fd); ++fd) ::close(fd);
      ::unsetenv("PMO_MCP_ROOT");
      for (const std::string& entry : env) {
        const size_t eq = entry.find('=');
        if (eq == std::string::npos) continue;
        ::setenv(entry.substr(0, eq).c_str(), entry.substr(eq + 1).c_str(), 1);
      }
      const std::string where = cwd.empty() ? std::string(".") : cwd;
      if (::chdir(where.c_str()) != 0) {
        std::perror("chdir");
        ::_exit(127);
      }
      std::vector<char*> argv;
      argv.reserve(args.size() + 1);
      for (const std::string& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
      argv.push_back(nullptr);
      ::execv(argv[0], argv.data());
      std::perror("execv");
      ::_exit(127);
    }
    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    stdin_fd_ = in_pipe[1];
    stdout_fd_ = out_pipe[0];
    const int flags = ::fcntl(stdout_fd_, F_GETFL, 0);
    if (flags >= 0) ::fcntl(stdout_fd_, F_SETFL, flags | O_NONBLOCK);
    pid_ = child;
    pid_value_ = uint64_t(child);
    reaped_ = false;
    return true;
  }

  pid_t pid_ = -1;
  int stdin_fd_ = -1;
  int stdout_fd_ = -1;
#endif
  uint64_t pid_value_ = 0;
  int last_status_ = 0;
  bool reaped_ = false;
};

}
