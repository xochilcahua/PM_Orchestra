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
  bool preset_enabled = false;
  char* file_path = nullptr;
  int file_path_size = 0;
};

struct TopbarResult {
  bool bay_changed = false;
  bool preset_blocked = false;
  Rect preset_rect{};
  bool open_clicked = false;
  bool save_clicked = false;
  bool file_path_changed = false;
  Rect unsaved_rect{};
  bool unsaved_visible = false;
};

float topbar_height(const Theme& theme);
float topbar_height(const Theme& theme, const FontSet& fonts, float width);
TopbarResult draw_topbar(const char* id, const Rect& rect, TopbarState& state, bool inspector_open,
                         const Theme& theme, const FontSet& fonts);

}
