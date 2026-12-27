// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <file_state.h>
#include <patchbay/patch_editor.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

class PatchHistory {
 public:
  explicit PatchHistory(PatchEditor& editor, std::size_t limit = 60);

  void record(std::string_view label);
  void begin(std::string_view label);
  void keep() { before_begin_.reset(); }
  void take_back();
  bool group(std::string_view label, const std::function<void()>& body);
  bool load(std::string_view label, const std::function<bool()>& body);
  bool undo();
  bool redo();

  bool can_undo() const;
  bool can_redo() const;
  std::size_t undo_depth() const { return past_.size(); }
  std::size_t redo_depth() const { return future_.size(); }
  std::size_t limit() const { return limit_; }
  uint64_t restores() const { return restores_; }
  std::string_view last_label() const { return last_label_; }
  void clear();
  void set_file(std::function<FileState()> current, std::function<void(const FileState&)> restore) {
    current_file_ = std::move(current);
    restore_file_ = std::move(restore);
  }

 private:
  struct Entry {
    std::string label;
    Patch state;
    std::string text;
    std::optional<FileState> file;
    uint64_t host_serial = 0;
    bool before_load = false;
    bool other_document = false;
  };

  Entry snapshot(std::string_view label, bool before_load) const;
  void take_host_values(Entry& entry) const;
  void take_host_values(std::vector<Entry>& entries) const;
  void set_aside(std::vector<Entry>& entries) const;
  void bring_back(std::vector<Entry>& entries) const;
  bool loaded_again(const Entry& before) const;
  bool leads_elsewhere(const Entry& entry, const std::string& text) const;
  bool any_leads_elsewhere(std::vector<Entry>& entries, const std::string& text) const;
  bool step(std::vector<Entry>& from, std::vector<Entry>& to);
  void push_entry(Entry entry);
  void trim();

  PatchEditor& editor_;
  std::size_t limit_;
  mutable std::vector<Entry> past_;
  mutable std::vector<Entry> future_;
  int group_depth_ = 0;
  struct Stacks {
    std::vector<Entry> past, future;
  };
  std::optional<Stacks> before_begin_;
  std::string last_label_;
  uint64_t restores_ = 0;
  std::function<FileState()> current_file_;
  std::function<void(const FileState&)> restore_file_;
};

}
