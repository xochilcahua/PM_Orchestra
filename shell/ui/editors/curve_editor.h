// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>
#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <tad/editor_window.h>

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

class CurveEditor {
 public:
  explicit CurveEditor(PatchEditor& editor) : ed_(editor) {}

  static bool edits(std::string_view type) { return type == "eq" || type == "compressor"; }

  void open(uint32_t module);
  void close();
  bool is_open() const { return open_; }
  uint32_t module() const { return module_; }
  void set_history(PatchHistory* history) { history_ = history; }
  void set_look(const EditorLook& look) { look_ = look; }
  void set_area(const Rect& area) { place_.area = area; }
  void set_blocked(bool blocked) { place_.blocked = blocked; }
  void draw(const char* id);

 private:
  struct Point {
    std::string label;
    std::string wheel_param;
  };

  const PatchModule* target() const;
  bool is_eq() const;
  double value(std::string_view param) const;
  void record(std::string_view param);
  void change(const std::string& param, double wanted);
  void turn_wheel(const std::string& param);
  void field(const Rect& r, const std::string& param);
  void labelled_field(EditorDraw& ui, const std::string& label, const std::string& param);
  void draw_curve(const Rect& frame, const ModuleGraphic& graphic, const std::vector<Point>& points);
  float draw_body(const Rect& view);
  float draw_eq(EditorDraw& ui, const GraphicSource& source);
  float draw_compressor(EditorDraw& ui, const GraphicSource& source);
  void draw_band_fields(EditorDraw& ui, const std::string& band);
  void draw_whole_fields(EditorDraw& ui);

  PatchEditor& ed_;
  PatchHistory* history_ = nullptr;
  EditorLook look_;
  EditorPlace place_;
  EditorScroll scroll_;
  bool open_ = false;
  uint32_t module_ = 0;
  int band_ = 1;
  GraphicDrag drag_;
  std::string wheel_param_;
  double wheel_time_ = 0.0;
  uint64_t wheel_revision_ = 0;
  std::map<std::string, std::array<char, 48>> typed_;
};

}
