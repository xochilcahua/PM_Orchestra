// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <string>
#include <vector>

namespace tadtest {

struct SpecimenState {
  pmo::ui::Theme theme;
  pmo::ui::FontSet fonts;
  bool fonts_loaded = false;
};

const std::vector<std::string>& swatch_names();
void draw_specimen(SpecimenState& state, int width, int height);

}
