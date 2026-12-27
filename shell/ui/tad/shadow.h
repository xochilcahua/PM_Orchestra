// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <tad/theme.h>

#include <pmo/gui/ui.h>

namespace pmo::ui {

gui::Rect shadow_rect(const gui::Rect& body, FlatShadow drop, float scale);
void draw_shadow(ImDrawList* dl, const gui::Rect& body, FlatShadow drop, const Theme& theme);
void draw_shadow(ImDrawList* dl, const gui::Rect& body, FlatShadow drop, const Theme& theme, float scale);

}
