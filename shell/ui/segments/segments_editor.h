// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <curve_edit/point_drag.h>
#include <tad/value_widgets.h>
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

class SegmentsEditor {
 public:
  explicit SegmentsEditor(PatchEditor& editor) : ed_(editor) {}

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
  void draw(const char* id = "Segments");

 private:
  struct Point {
    double time = 0.0;
    double level = 0.0;
    double shape = 0.0;
    Json keys{};
  };

  struct Model {
    std::vector<Point> points;
    int sustain = 2;
    int loop_start = 1;
    int loop_end = 2;
  };

  bool sync();
  void reload_from_patch();
  Json current_data() const;
  Json build_json(const Model& m) const;
  bool commit(const Model& next, bool new_step = true);
  double param_value(const char* param) const;
  bool set_param_value(const char* param, double value, bool new_step = true);
  bool insert_at_time(double target_time);
  bool insert_midpoint();
  bool delete_point(int index);
  bool set_sustain(int index);
  bool set_loop_start(int index);
  bool set_loop_end(int index);
  bool nudge_point(int index, double dt, double dl, bool new_step = true);
  bool nudge_shape(int index, double ds, bool new_step = true);
  void nudge_point_held(ImGuiKey key, int index, double dt, double dl);
  void nudge_shape_held(ImGuiKey key, int index, double ds);
  bool edit_field(const char* key, const std::string& text);
  void handle_point_keys(int index, ImGuiID owner);
  void handle_shape_keys(int index, ImGuiID owner);
  point_drag::Domain plot_domain() const;
  std::vector<double> cumulative_times() const;
  float draw_body(const Rect& view);
  void draw_graph(EditorDraw& ui, const Rect& frame);
  void draw_top_controls(EditorDraw& ui);
  void draw_point_controls(EditorDraw& ui);

  PatchEditor& ed_;
  bool open_ = false;
  uint32_t module_ = 0;
  uint64_t seen_revision_ = 0;
  Json source_ = Json::object();
  Model model_;
  int selected_ = 0;
  int selected_shape_ = -1;
  bool focus_selected_ = false;
  point_drag::PointDragState drag_;
  StepperState sustain_state_;
  StepperState loop_start_state_;
  StepperState loop_end_state_;
  ValueWidgetState rate_state_;
  ValueWidgetState vel_state_;
  std::array<char, 48> field_time_{};
  std::array<char, 48> field_level_{};
  std::array<char, 48> field_shape_{};
  bool slider_hovered_ = false;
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
