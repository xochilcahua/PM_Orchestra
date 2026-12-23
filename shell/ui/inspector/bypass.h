// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <tad/font.h>
#include <tad/theme.h>

#include <cstdint>
#include <functional>
#include <string_view>

namespace pmo::ui {

class PatchEditor;
class PatchHistory;

std::function<float(uint32_t, float, float, float, const Theme&, const FontSet&)> make_bypass_row(
    PatchEditor& editor, PatchHistory* history = nullptr,
    std::function<void(std::string_view)> toast = {});

}
