// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>

#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

enum class KeySymbol { None, Command, Control, Shift, Option };

struct ShortcutPart {
  KeySymbol symbol = KeySymbol::None;
  std::string text;
};

bool mac_shortcut_symbols();
void set_mac_shortcut_symbols(bool enabled);
std::vector<ShortcutPart> shortcut_parts(std::string_view shortcut, bool mac_symbols);
float shortcut_width(ImFont* font, float size, std::string_view shortcut);
void draw_shortcut(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 color, std::string_view shortcut);

}
