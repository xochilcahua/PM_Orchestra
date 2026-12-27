// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <curve_edit/point_drag.h>
#include <file_request.h>
#include <patchbay/patch_editor.h>
#include <tad/editor_keys.h>
#include <tad/editor_window.h>

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace pmo::ui {

class PatchHistory;

class CurveEditEditor {
 public:
  explicit CurveEditEditor(PatchEditor& editor) : ed_(editor) {}

  void open(uint32_t module);
  void set_history(PatchHistory* history) { history_ = history; }
  void close();
  bool is_open() const { return open_; }
  uint32_t module() const { return module_; }
  const std::string& message() const { return message_; }
  void set_ask_file(AskFile ask) { ask_file_ = std::move(ask); }
  void set_look(EditorLook look) { look_ = look; }
  void set_area(const Rect& area) { place_.area = area; }
  void set_blocked(bool blocked) { place_.blocked = blocked; }
  void set_keys_blocked(bool blocked) { keys_blocked_ = blocked; }
  void draw(const char* id = "Curve");
  int curve_builds() const { return curve_builds_; }

 private:
  struct Point {
    double x = 0.0;
    double y = 0.0;
    Json keys{};
  };

  bool sync();
  void reload_from_patch();
  Json current_data() const;
  Json build_json(const std::vector<Point>& pts) const;
  bool commit_points(const std::vector<Point>& pts, bool new_step = true);
  bool set_param_choice(const char* param, int value);
  int param_choice(const char* param) const;
  bool insert_at(double x, double y);
  bool insert_midpoint();
  bool delete_point(int index);
  bool reset_curve();
  bool nudge_selected(double dx, double dy, bool new_step = true);
  void nudge_held(ImGuiKey key, double dx, double dy);
  void build_strokes(const Rect& plot, int model, int outside);
  bool edit_field(bool is_y, const std::string& text);
  void handle_point_keys(int index, ImGuiID owner);
  float draw_body(const Rect& view);
  void draw_graph(EditorDraw& ui, const Rect& frame);
  void draw_controls(EditorDraw& ui);

  PatchEditor& ed_;
  bool open_ = false;
  uint32_t module_ = 0;
  uint64_t seen_revision_ = 0;
  Json source_ = Json::object();
  std::vector<Point> points_;
  int selected_ = 0;
  int hovered_ = -1;
  bool focus_selected_ = false;
  point_drag::PointDragState drag_;
  std::vector<std::vector<ImVec2>> strokes_;
  Rect stroke_plot_{};
  int stroke_model_ = -1;
  int stroke_outside_ = -1;
  int curve_builds_ = 0;
  std::array<char, 48> field_x_{};
  std::array<char, 48> field_y_{};
  std::string message_;
  bool keys_blocked_ = false;
  HeldKeyEdit held_key_;
  PatchHistory* history_ = nullptr;
  AskFile ask_file_;
  EditorPlace place_;
  EditorLook look_;
  EditorScroll body_scroll_;
};

}
