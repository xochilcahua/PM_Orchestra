// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrome/inspector_shell.h>
#include <inspector/control_tab.h>
#include <inspector/expose.h>
#include <inspector/params_tab.h>
#include <patchbay/patch_editor.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <functional>
#include <string>
#include <string_view>

namespace pmo::ui {

class PatchHistory;

float inspector_line_h(float size);
float inspector_text_w(ImFont* font, float size, std::string_view text);
std::string inspector_upper(std::string_view text);
std::string inspector_ellipsize(ImFont* font, float size, std::string_view text, float max_w);
Color inspector_blend(Color fg, Color bg, float alpha);
void inspector_fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c);
void inspector_outline(ImDrawList* dl, const gui::Rect& r, Color c, float t);
void inspector_focus_ring(ImDrawList* dl, const gui::Rect& r, const Theme& theme);
float inspector_heading_height(const Theme& theme);
void inspector_draw_heading(const char* id, const gui::Rect& rect, std::string_view left, std::string_view right,
                            const Theme& theme, const FontSet& fonts);
float inspector_note_height(const Theme& theme, const FontSet& fonts, std::string_view text, float width);
void inspector_draw_note(const char* id, const gui::Rect& rect, std::string_view text, const Theme& theme,
                         const FontSet& fonts);
bool inspector_visible(const gui::Rect& rect, const gui::Rect& clip);

struct InspectorRowSpec {
  std::string base;
  std::string key;
  std::string value_text;
  float control_height = 0.0f;
  bool selectable = false;
  bool selected = false;
  bool disabled = false;
  bool modulated = false;
  bool exposed = false;
  std::function<void()> on_select;
  std::function<void(const gui::Rect&)> draw_value;
};

float inspector_row_height(const Theme& theme, float control_height);
void inspector_draw_row(const gui::Rect& row, const InspectorRowSpec& spec, const Theme& theme, const FontSet& fonts,
                        ImDrawList* dl);

class InspectorPanel {
 public:
  explicit InspectorPanel(PatchEditor& editor);

  InspectorState& state() { return state_; }
  const InspectorState& state() const { return state_; }
  InspectorHooks& hooks() { return hooks_; }
  const InspectorHooks& hooks() const { return hooks_; }
  const std::string& last_error() const { return last_error_; }
  const std::string& last_toast() const { return last_toast_; }
  void set_history(PatchHistory* history) { history_ = history; }
  void clear_messages();
  float content_height() const { return last_content_height_; }

  static float tabs_height(const Theme& theme);
  void draw_tabs(const gui::Rect& rect, const Theme& theme, const FontSet& fonts);
  void draw_content(const gui::Rect& rect, const Theme& theme, const FontSet& fonts);
  chrome::InspectorContent content(const Theme& theme, const FontSet& fonts);

  void report_error(std::string_view message);
  void report_toast(std::string_view message);
  void open_editor(uint32_t module);

 private:
  PatchEditor& ed_;
  InspectorState state_;
  InspectorHooks hooks_;
  ParamsTabState params_;
  ControlTabState control_;
  float scroll_y_ = 0.0f;
  float last_content_height_ = 0.0f;
  std::string last_error_;
  std::string last_toast_;
  PatchHistory* history_ = nullptr;
};

}
