// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <functional>
#include <string>

namespace pmo::ui {

using gui::Rect;

struct PatchSettingsPanelState {
  StepperState polyphony;
  DropdownState block_size;
  ValueWidgetState glide;
  struct SeedState {
    bool editing = false;
    bool invalid = false;
    std::string buffer;
    bool request_focus = false;
  } seed;
  bool restart_warning = false;
};

struct PatchSettingsCallbacks {
  std::function<void()> on_before_change;
  std::function<void()> on_change;
  std::function<void()> on_commit;
};

struct PatchSettingsPanelResult {
  bool changed = false;
  float height = 0.0f;
};

PatchSettingsPanelResult draw_patch_settings(const char* id, const Rect& rect, const Rect& viewport,
                                             PatchSettings& settings, PatchSettingsPanelState& state,
                                             const Theme& theme, const FontSet& fonts,
                                             const PatchSettingsCallbacks& callbacks = {});

}
