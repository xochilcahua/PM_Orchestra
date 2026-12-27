// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/theme.h>

struct ImDrawList;

namespace pmo::ui {

bool focus_ring_visible();
bool keyboard_focused();
void draw_focus_ring(ImDrawList* dl, const gui::Rect& r, const Theme& theme);

}
