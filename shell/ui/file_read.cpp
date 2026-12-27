// SPDX-License-Identifier: GPL-3.0-or-later
#include <file_read.h>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <system_error>

#if defined(__APPLE__)
#include <sys/stat.h>
#endif

namespace pmo::ui {

namespace {

namespace fs = std::filesystem;

constexpr uintmax_t kLargestFile = 64u * 1024u * 1024u;

bool only_in_cloud([[maybe_unused]] const fs::path& path) {
#if defined(__APPLE__)
  struct stat info {};
  return ::stat(path.c_str(), &info) == 0 && (info.st_flags & SF_DATALESS) != 0;
#else
  return false;
#endif
}

}

FileText read_patch_file(const fs::path& path) {
  std::error_code ec;
  const fs::file_status status = fs::status(path, ec);
  if (!fs::exists(status)) return {{}, kCannotOpenFile, true};
  if (!fs::is_regular_file(status)) return {{}, "This is not a file", true};
  if (fs::file_size(path, ec) > kLargestFile && !ec) return {{}, "The file is too large for a Patch", false};
  if (only_in_cloud(path))
    return {{}, "The file is in iCloud and not on this Mac yet. Download it in Finder first.", true};
  std::ifstream in(path, std::ios::binary);
  if (!in) return {{}, kCannotOpenFile, true};
  FileText read{{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}, {}, false};
  if (in.bad()) return {{}, "Cannot read the file", true};
  return read;
}

}
