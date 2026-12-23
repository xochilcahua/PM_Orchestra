// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>

#include <array>
#include <string>

namespace pmo::ui {

class PatchHistory;

class WavetablePicker {
 public:
  explicit WavetablePicker(PatchEditor& editor) : ed_(editor) {}

  void open(uint32_t module);
  void set_history(PatchHistory* history) { history_ = history; }
  void close();
  bool is_open() const { return open_; }
  uint32_t module() const { return module_; }
  const std::string& message() const { return message_; }
  void draw(const char* id = "Wavetable");

 private:
  void pick(const std::string& name);
  bool import_file();
  PatchEditor& ed_;
  bool open_ = false;
  uint32_t module_ = 0;
  std::string category_ = "all";
  std::array<char, 512> import_path_{};
  std::string message_;
  PatchHistory* history_ = nullptr;
};

}
