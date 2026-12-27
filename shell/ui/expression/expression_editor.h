// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <file_request.h>
#include <patchbay/patch_editor.h>
#include <tad/editor_keys.h>
#include <tad/editor_window.h>

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pmo::ui {

class PatchHistory;

class ExpressionEditor {
 public:
  explicit ExpressionEditor(PatchEditor& editor) : ed_(editor) {}

  void open(uint32_t module, int = 0);
  void set_history(PatchHistory* history);
  void close();
  bool is_open() const { return open_; }
  bool has_drafts() const;
  uint32_t module() const { return module_; }
  const std::string& message() const { return message_; }
  void set_ask_file(AskFile ask) { ask_file_ = std::move(ask); }
  void set_look(EditorLook look) { look_ = look; }
  void set_area(const Rect& area) { place_.area = area; }
  void set_blocked(bool blocked) { place_.blocked = blocked; }
  void set_keys_blocked(bool blocked) { keys_blocked_ = blocked; }
  void forget_drafts() { drafts_.clear(); }
  void draw(const char* id = "Expression");

 private:
  struct Draft {
    std::string text;
    std::string base;
  };

  static int input_callback(ImGuiInputTextCallbackData* data);

  bool sync();
  void load_expr();
  void validate();
  void keep_draft();
  void prune_drafts();
  void show_stored();
  bool unapplied() const { return buf_.data() != stored_expr_; }
  Json current_data() const;
  std::string stored_expr_for(uint32_t id) const;
  std::string stored_expr_from_data() const;
  bool apply();
  bool reset_expr();
  void insert_token(std::string_view token);
  float draw_body(const Rect& view);
  void draw_input_row(EditorDraw& ui);
  void draw_chip_group(EditorDraw& ui, const char* label, const char* group_name,
                       const std::vector<std::pair<const char*, const char*>>& chips);

  PatchEditor& ed_;
  bool open_ = false;
  uint32_t module_ = 0;
  uint64_t seen_revision_ = 0;
  std::string stored_expr_ = "a";
  std::array<char, 320> buf_{};
  int cursor_pos_ = 0;
  int want_cursor_ = -1;
  bool want_focus_ = false;
  bool valid_ = true;
  int error_col_ = -1;
  std::string message_;
  bool keys_blocked_ = false;
  std::map<uint32_t, Draft> drafts_;
  uint64_t drafts_patch_ = 0;
  uint64_t seen_restores_ = 0;
  PatchHistory* history_ = nullptr;
  AskFile ask_file_;
  EditorPlace place_;
  EditorLook look_;
  EditorScroll body_scroll_;
};

}
