// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <tad/theme.h>

namespace pmo::ui {

struct PresetSpacing {
  float bay_top = 14.0f;
  float bay_side = 20.0f;
  float toolbar = 12.0f;
  float card_x = 12.0f;
  float card_y = 10.0f;
  float group = 8.0f;
  float filter_edge = 12.0f;
  float filter_rows = 8.0f;
  float info_title = 8.0f;
  float info_table = 4.0f;
  float info_buttons = 12.0f;
  float button_pair = 8.0f;
  float create_rows = 10.0f;
  float tab_end = 6.0f;
};

inline PresetSpacing preset_spacing(const Theme& theme) {
  const float factor = theme.scale();
  PresetSpacing gaps;
  for (float* gap : {&gaps.bay_top, &gaps.bay_side, &gaps.toolbar, &gaps.card_x, &gaps.card_y, &gaps.group,
                     &gaps.filter_edge, &gaps.filter_rows, &gaps.info_title, &gaps.info_table, &gaps.info_buttons,
                     &gaps.button_pair, &gaps.create_rows, &gaps.tab_end})
    *gap *= factor;
  return gaps;
}

}
