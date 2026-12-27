// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/canvas.h>
#include <patchbay/patch_editor.h>

#include <pmo/module.h>

#include <string>
#include <string_view>

namespace pmo::ui {

std::string port_help(const ModuleInfo& info, PortKind kind, std::string_view port);

std::string modulation_help(const PatchEditor& editor, uint32_t module, std::string_view param);

Rect modulation_target(const Rect& mark);

}
