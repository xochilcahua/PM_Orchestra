// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

class PatchHistory {
 public:
  explicit PatchHistory(PatchEditor& editor, std::size_t limit = 60);

  void record(std::string_view label);
  bool group(std::string_view label, const std::function<void()>& body);
  bool undo();
  bool redo();

  bool can_undo() const;
  bool can_redo() const;
  std::size_t undo_depth() const { return past_.size(); }
  std::size_t redo_depth() const { return future_.size(); }
  std::size_t limit() const { return limit_; }
  std::string_view last_label() const { return last_label_; }
  void clear();

 private:
  struct Entry {
    std::string label;
    Patch state;
    std::string text;
  };

  void push_entry(std::string_view label, const Patch& state, const std::string& text);

  PatchEditor& editor_;
  std::size_t limit_;
  std::vector<Entry> past_;
  std::vector<Entry> future_;
  int group_depth_ = 0;
  std::string last_label_;
};

}
