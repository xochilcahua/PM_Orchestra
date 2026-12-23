// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>
#include <pmo/patch.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>

namespace pmo::ui {

class PatchHistory;

struct BypassToggle {
  bool changed = false;
  bool bypassed = false;
  std::size_t count = 0;
  std::string module;
  std::string message;
};

bool module_can_bypass(const PatchEditor& editor, uint32_t module);
std::string bypass_module_label(const PatchEditor& editor, uint32_t module);
BypassToggle toggle_bypass(PatchEditor& editor, PatchHistory* history, const std::set<uint32_t>& modules);
std::set<std::size_t> bypassed_cables(const Patch& patch);

}
