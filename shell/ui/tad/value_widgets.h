// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <tad/font.h>
#include <tad/format.h>
#include <tad/theme.h>

#include <pmo/gui/ui.h>

#include <imgui.h>

#include <functional>
#include <string>

namespace pmo::ui {

struct ValueUi {
  const Theme& theme;
  const FontSet& fonts;
};

inline constexpr double kDragPixels = 200.0;
inline constexpr double kFineDrag = 0.2;

struct ValueWidgetState {
  bool editing = false;
  bool focus_edit = false;
  bool invalid = false;
  float invalid_seconds = 0.0f;
  char edit_text[64] = {};
  bool edit_was_active = false;
  bool dragging = false;
  bool drag_moved = false;
  bool drag_before = false;
  float drag_start_x = 0.0f;
  float drag_start_y = 0.0f;
  double drag_norm = 0.0;
  float drag_last_x = 0.0f;
  float drag_last_y = 0.0f;
  double drag_last_value = 0.0;
  bool drag_sent = false;
  double last_click_time = -1.0e9;
  float last_click_x = 0.0f;
  float last_click_y = 0.0f;
  bool last_click_valid = false;
  bool pending_reset = false;
  bool refocus = false;
};

struct ValueWidgetOptions {
  std::string label;
  int label_rows = 1;
  float size = 0.0f;
  float height = 0.0f;
  float width = 200.0f;
  int ticks = 11;
  float step = 0.0f;
  bool disabled = false;
  bool modulated = false;
  bool selected = false;
  bool accent_thumb = false;
  std::string name;
  std::function<void()> on_before_change;
  std::function<void(double)> on_change;
  std::function<void(double)> on_commit;
  std::function<void()> on_select;
};

struct ValueWidgetResult {
  bool changed = false;
  bool committed = false;
  bool reset = false;
  bool before_change = false;
  bool editing = false;
  bool invalid = false;
  bool focused = false;
  bool hovered = false;
  bool dragging = false;
  double value = 0.0;
  gui::Rect modulation_mark{};
};

ValueWidgetResult draw_knob(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                            const ValueWidgetOptions& options, ValueWidgetState& state);
ValueWidgetResult draw_vslider(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                               const ValueWidgetOptions& options, ValueWidgetState& state);
ValueWidgetResult draw_tick_slider(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                                   const ValueWidgetOptions& options, ValueWidgetState& state);
void draw_value_inline_edit(const ValueUi& ui, const char* id, const std::string& base, const ValueSpec& spec,
                            double& value, const ValueWidgetOptions& options, ValueWidgetState& state, float x,
                            float y, float w);

}
