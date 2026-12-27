// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>

namespace pmo::ui {

enum class ShortcutKeys { ControlOnly, ControlOrCommand };

struct HeldKeys {
  bool control = false;
  bool command = false;
};

inline HeldKeys held_keys(const ImGuiIO& io) {
  if (io.ConfigMacOSXBehaviors) return {io.KeySuper, io.KeyCtrl};
  return {io.KeyCtrl, io.KeySuper};
}

inline bool shortcut_held(HeldKeys held, ShortcutKeys keys) {
  if (keys == ShortcutKeys::ControlOnly) return held.control && !held.command;
  return held.control || held.command;
}

}
