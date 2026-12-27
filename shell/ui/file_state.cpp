// SPDX-License-Identifier: GPL-3.0-or-later
#include <file_state.h>

#include <file_read.h>

#include <atomic>
#include <system_error>

namespace pmo::ui {

uint64_t new_document() {
  static std::atomic<uint64_t> last{0};
  return last.fetch_add(1, std::memory_order_relaxed) + 1;
}

uint64_t content_mark(std::string_view text) {
  uint64_t hash = 0xcbf29ce484222325ull;
  for (const char c : text) hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
  return hash;
}

void FileState::compare_with_disk() {
  if (path.empty()) return;
  const FileText file = read_patch_file(path);
  if (file.ok() && content_mark(file.text) == content) return;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || ec) path.clear();
  saved_text.clear();
}

}
