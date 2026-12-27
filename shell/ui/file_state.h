// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace pmo::ui {

uint64_t new_document();
uint64_t content_mark(std::string_view text);

struct FileState {
  bool known = false;
  std::filesystem::path path;
  std::string saved_text;
  std::string notice;
  std::string factory;
  uint64_t document = 0;
  uint64_t content = 0;

  void host_loaded(std::string_view text, bool empty_patch) {
    if (known && text == saved_text) return;
    known = true;
    path.clear();
    factory.clear();
    document = new_document();
    saved_text = empty_patch ? std::string(text) : std::string();
  }

  void compare_with_disk();
};

}
