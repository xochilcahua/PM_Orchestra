// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <string>

namespace pmo::ui::chrome {

using gui::Rect;

enum class ToastKind { Info, Error, Warning };

struct TopbarState {
  std::string patch_name = "NO PRESET";
  bool unsaved = false;
  std::string toast;
  ToastKind toast_kind = ToastKind::Info;
  int bay = 1;
  std::string first_note;
};

struct TopbarResult {
  bool bay_changed = false;
  Rect keys_rect{};
  bool keys_visible = false;
  Rect unsaved_rect{};
  bool unsaved_visible = false;
};

float topbar_height(const Theme& theme);
float topbar_height(const Theme& theme, const FontSet& fonts, float width, bool keys_on = false);
TopbarResult draw_topbar(const char* id, const Rect& rect, TopbarState& state, bool inspector_open,
                         const Theme& theme, const FontSet& fonts);

}
