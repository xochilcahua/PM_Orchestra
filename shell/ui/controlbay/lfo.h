// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <functional>
#include <string_view>

#include <cstdint>

namespace pmo::ui {

using gui::Rect;

struct LfoValues {
  double shape = 0.0;
  double rate = 1.0;
  double sync = 0.0;
  double division = 10.0;
};

struct LfoGeometry {
  Rect box;
  Rect header;
  Rect body;
  Rect row;
  Rect division_label;
  Rect division;
  Rect shape;
  Rect switcher;
};

LfoGeometry compute_lfo_geometry(const Rect& box, float scale, float knob_size, bool tempo,
                                 float division_label_h);
LfoValues read_lfo_values(const PatchEditor& editor, uint32_t module_id);

struct LfoControlState {
  ValueWidgetState rate;
  DropdownState shape;
  DropdownState division;
  std::function<void(std::string_view)> on_before_change;
};

bool draw_lfo(const char* id, const Rect& rect, PatchEditor& editor, uint32_t module_id, LfoControlState& state,
              const Theme& theme, const FontSet& fonts, const Rect& viewport, float knob_size = 46.0f);

}
