// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>
#include <pmo/modetable.h>

#include <array>
#include <string>

namespace pmo::ui {

class PatchHistory;

class ModeTableEditor {
 public:
  explicit ModeTableEditor(PatchEditor& editor) : ed_(editor) {}

  void open(uint32_t module, int table = 0);
  void set_history(PatchHistory* history) { history_ = history; }
  void close();
  bool is_open() const { return open_; }
  uint32_t module() const { return module_; }
  const std::string& message() const { return message_; }
  void draw(const char* id = "Mode Table");

 private:
  bool load_table();
  bool commit_source(const Json& candidate);
  bool edit_mode_field(size_t mode, const std::string& key, const std::string& text);
  bool add_mode(bool fixed);
  bool delete_mode(size_t index);
  bool set_shape(const std::string& shape);
  bool set_formula(const std::string& name);
  bool edit_formula_field(const std::string& key, const std::string& text);
  bool convert_to_list();
  bool import_file();
  bool export_file();
  Json current_data() const;
  Json stored_data(const Json& current, const Json& table_source) const;
  void draw_formula_tab();
  void draw_list_tab();
  void draw_tables_tab();
  void draw_file_tab();

  PatchEditor& ed_;
  bool open_ = false;
  uint32_t module_ = 0;
  int which_ = 0;
  int tab_ = 0;
  Json table_source_ = Json::object();
  Json formula_state_ = Json::object();
  modetable::Table table_;
  std::array<char, 512> file_path_{};
  std::string message_;
  PatchHistory* history_ = nullptr;
};

}
