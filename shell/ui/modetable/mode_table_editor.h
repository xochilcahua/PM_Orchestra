// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <file_request.h>
#include <graphics/mode_table.h>
#include <patchbay/patch_editor.h>
#include <pmo/modetable.h>
#include <tad/editor_window.h>

#include <array>
#include <filesystem>
#include <string>
#include <utility>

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
  void set_ask_file(AskFile ask) { ask_file_ = std::move(ask); }
  void set_look(EditorLook look) { look_ = look; }
  void set_area(const Rect& area) { place_.area = area; }
  void set_blocked(bool blocked) { place_.blocked = blocked; }
  void draw(const char* id = "Mode Table");

 private:
  enum View { Graph, Numbers };
  struct ModeDrag {
    int mode = -1;
    int axis = 0;
    bool recorded = false;
    ImVec2 moved{};
    ModeGraphRange range;
    modetable::Mode start;
  };

  bool sync();
  void load_table();
  bool commit_source(const Json& candidate, bool new_step = true);
  bool clear_table_b();
  void changed();
  void drag_mode(const Rect& plot);
  bool edit_mode_field(size_t mode, const std::string& key, const std::string& text);
  bool add_mode(bool fixed);
  bool delete_mode(size_t index);
  bool set_shape(const std::string& shape);
  bool set_formula(const std::string& name);
  bool edit_formula_field(const std::string& key, const std::string& text);
  bool convert_to_list();
  bool import_file(const std::filesystem::path& path);
  bool export_file(const std::filesystem::path& path);
  void ask_file(FilePurpose purpose);
  std::string title() const;
  int sounding_modes() const;
  Json current_data() const;
  Json stored_data(const Json& current, const Json& table_source) const;
  bool has_formula() const;
  float draw_body(const Rect& view);
  void switch_table(int table);
  void draw_graph_view(EditorDraw& ui);
  void draw_graph(const Rect& frame);
  void draw_graph_footer(EditorDraw& ui);
  void draw_formula_fields(EditorDraw& ui);
  void draw_numbers_view(EditorDraw& ui);
  void draw_modes_table(EditorDraw& ui, bool editable);
  float draw_mode_rows(EditorDraw& ui, const Rect& view, bool editable);
  float draw_table_list(const Rect& view);
  void draw_file_row(EditorDraw& ui);

  PatchEditor& ed_;
  bool open_ = false;
  uint32_t module_ = 0;
  int which_ = 0;
  int view_ = Graph;
  bool empty_ = false;
  uint64_t seen_revision_ = 0;
  int matched_ = -1;
  int hovered_mode_ = -1;
  ModeDrag drag_;
  float footer_height_ = 0.0f;
  float files_height_ = 0.0f;
  bool show_added_ = false;
  StepperState count_state_;
  Json table_source_ = Json::object();
  modetable::Table table_;
  std::array<char, 512> file_path_{};
  std::string message_;
  PatchHistory* history_ = nullptr;
  AskFile ask_file_;
  EditorPlace place_;
  EditorLook look_;
  EditorScroll scroll_;
  EditorScroll body_scroll_;
};

}
