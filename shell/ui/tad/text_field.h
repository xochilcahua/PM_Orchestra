// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <imgui.h>

#include <string>

namespace pmo::ui {

bool draw_text_field(const char* name, const gui::Rect& rect, char* text, size_t size, const char* hint,
                     const Theme& theme, const FontSet& fonts);
bool draw_text_field(const char* name, const gui::Rect& rect, std::string& text, const char* hint, const Theme& theme,
                     const FontSet& fonts);
bool draw_text_area(const char* name, const gui::Rect& rect, std::string& text, const Theme& theme,
                    const FontSet& fonts);
bool text_field_entered();

}
