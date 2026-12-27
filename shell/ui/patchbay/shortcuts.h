// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/patchbay.h>
#include <tad/shortcut_keys.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

namespace pmo::ui {

enum class PatchShortcutAction {
  None,
  AddModule,
  Undo,
  Redo,
  Copy,
  Cut,
  Paste,
  OpenEditor,
  CloseEditor,
  Delete,
  Duplicate,
  Grab,
  ArrangeSelection,
  SelectAll,
  ArrangeAll,
  FitView,
  Escape,
  ToggleBypass,
  BayControl,
  BayPatch,
  BayPreset,
  CyclePrevBay,
  CycleNextBay
};

struct PatchShortcutInput {
  bool text_input = false;
  ShortcutKeys keys = ShortcutKeys::ControlOnly;
  bool control = false;
  bool shift = false;
  bool alt = false;
  bool command = false;
  bool patch_bay_active = true;
  bool editor_open = false;
  bool modal_open = false;
  bool menu_open = false;
  bool has_selection = false;
  bool selected_cable = false;
  bool has_clipboard = false;
  bool primary_has_editor = false;
  bool can_undo = false;
  bool can_redo = false;
  size_t selected_count = 0;
  int current_bay = 1;
};

struct PatchShortcutResult {
  bool handled = false;
  bool prevent_default = false;
  PatchShortcutAction action = PatchShortcutAction::None;
};

PatchShortcutResult match_patch_shortcut(int imgui_key, const PatchShortcutInput& input);

struct PatchShortcutContext {
  PatchEditor* editor = nullptr;
  PatchHistory* history = nullptr;
  PatchCommands* commands = nullptr;
  PatchBay* bay = nullptr;
  std::function<bool()> stop_note_keys;
  ShortcutKeys keys = ShortcutKeys::ControlOnly;
  bool patch_bay_active = true;
  int current_bay = 1;
  std::function<bool()> editor_open;
  std::function<void()> close_editor;
  std::function<void(uint32_t)> open_editor;
  std::function<void(int)> switch_bay;
  std::function<void()> toggle_inspector;
  std::function<void()> on_history_shortcut;
  std::function<bool()> extra_menu_open;
  std::function<void(std::string_view)> status;
};

bool handle_patch_shortcuts(PatchShortcutContext& context);

}
