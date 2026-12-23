// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/format.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <string>
#include <vector>

namespace t2atest {

struct GalleryWidget {
  std::string kind;
  std::string id;
  pmo::ui::ValueSpec spec;
  pmo::ui::ValueWidgetOptions options;
  pmo::ui::ValueWidgetState state;
  double value = 0.0;
};

struct GalleryState {
  pmo::ui::Theme theme;
  pmo::ui::FontSet fonts;
  bool fonts_loaded = false;
  std::vector<GalleryWidget> widgets;

  GalleryState();
  void rebuild_gallery();
  void rebuild_stress_200();
};

struct GalleryLayout {
  float scale = 1.0f;
  float margin = 16.0f;
  float content_w = 0.0f;
  float content_y = 0.0f;
  float heading_h = 0.0f;
  float knob_top = 0.0f;
  float knob_pitch = 0.0f;
  float knob_wrap_h = 0.0f;
  float lower_heading_y = 0.0f;
  float lower_y = 0.0f;
  float left_w = 0.0f;
  float right_x = 0.0f;
  float right_w = 0.0f;
  float fader_h = 0.0f;
  float fader_pitch = 0.0f;
  float tick_w = 0.0f;
  float tick_col_gap = 0.0f;
  float tick_row_gap = 0.0f;
  float footer_y = 0.0f;
};

GalleryLayout gallery_layout(int width, int height, float scale);
void draw_gallery(GalleryState& state, int width, int height);
void draw_stress_200(GalleryState& state, int width, int height);

}
