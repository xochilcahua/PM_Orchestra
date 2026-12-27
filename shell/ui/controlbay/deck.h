// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <output_meter/output_meter.h>
#include <patchbay/patch_editor.h>
#include <pmo/controllers.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <array>
#include <cstdint>

namespace pmo::ui {

class PatchHistory;

using gui::Rect;

struct PerformanceDeckGeometry {
  Rect box;
  Rect header;
  Rect body;
  Rect content;
  Rect controls;
  Rect pitch_bend;
  Rect pitch_head;
  Rect pitch_value;
  Rect pitch_bar;
  Rect mod_wheel;
  Rect mod_head;
  Rect mod_value;
  Rect mod_bar;
  Rect expression;
  Rect expression_head;
  Rect expression_value;
  Rect expression_bar;
  Rect meters;
  Rect meter_l;
  Rect meter_l_label;
  Rect meter_l_segs;
  std::array<Rect, 14> meter_l_seg;
  Rect meter_r;
  Rect meter_r_label;
  Rect meter_r_segs;
  std::array<Rect, 14> meter_r_seg;
  Rect clip;
  Rect master_group;
  Rect master;
  Rect limiter_group;
  Rect limiter_led;
  Rect limiter_check;
  float height = 0.0f;
  bool boxed = true;
};

struct PerformanceDeckState {
  bool clipped = false;
  bool dragging_pitch = false;
  bool dragging_mod = false;
  bool dragging_expression = false;
  float sent_pitch = 0.0f;
  float sent_mod = 0.0f;
  float sent_expression = 1.0f;
  ValueWidgetState master_slider;
  TooltipState limiter_tooltip;
};

float performance_deck_height(bool boxed, float width, const Theme& theme);
PerformanceDeckGeometry compute_performance_deck_geometry(const Rect& rect, bool boxed, const Theme& theme);
bool limiter_holds(const MeterLevels& levels);
void draw_performance_deck(const char* id, const PerformanceDeckGeometry& geometry, PatchEditor& editor,
                           LiveControllers& controllers, const MeterFeed* meter, PerformanceDeckState& state,
                           const Theme& theme, const FontSet& fonts, PatchHistory* history = nullptr,
                           bool input_blocked = false);
void cancel_performance_deck_drag(PerformanceDeckState& state, LiveControllers& controllers);

}
