// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>

#include <functional>

namespace pmo::ui::chrome {

using gui::Rect;

struct InspectorShellState {
  bool open = true;
  InspectorBehavior behavior = InspectorBehavior::Overlay;
  TooltipState tooltip;
};

struct InspectorContent {
  float tabs_height = 0.0f;
  std::function<void(const Rect& tabs)> draw_tabs;
  std::function<void(const Rect& scroll)> draw_content;
};

struct InspectorShellResult {
  bool toggled = false;
  bool handle_hovered = false;
};

Rect inspector_shell_rect(const Rect& workspace, bool open, InspectorBehavior behavior, float scale = 1.0f);
Rect inspector_stage_rect(const Rect& workspace, bool open, InspectorBehavior behavior, float scale = 1.0f);
Rect inspector_handle_rect(const Rect& workspace, bool open, InspectorBehavior behavior, float scale = 1.0f);
InspectorShellResult draw_inspector_shell(const char* id, const Rect& workspace, InspectorShellState& state,
                                          const Theme& theme, const FontSet& fonts,
                                          const InspectorContent& content = {});

}
