// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/focus.h>

#include <tad/fill.h>

#include <imgui.h>
#include <imgui_internal.h>

namespace pmo::ui {

bool focus_ring_visible() { return ImGui::GetCurrentContext()->NavCursorVisible; }

bool keyboard_focused() { return ImGui::IsItemFocused() && focus_ring_visible(); }

void draw_focus_ring(ImDrawList* dl, const gui::Rect& r, const Theme& theme) {
  fill::KeepColor keep(dl);
  fill::ring(dl, r, to_u32(theme.colors().color.accent), theme.scale(), 2.0f * theme.scale());
}

}
