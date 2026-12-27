// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/canvas.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <cstdint>
#include <set>
#include <string_view>
#include <vector>

namespace pmo::ui {

CanvasSize module_reserved_size(const PatchModule& module, const Registry& registry);

void place_columns(Patch& patch, const std::vector<std::vector<uint32_t>>& columns, const Registry& registry);

void move_clear_of_others(Patch& patch, const std::set<uint32_t>& group, const Registry& registry, float step);

void place_group_free(Patch& patch, const std::set<uint32_t>& group, const Registry& registry, const Rect& preferred,
                      float step);

CanvasPoint nearest_free_place(const Patch& patch, const Registry& registry, std::string_view type,
                               CanvasPoint wanted, float step);

float step_up(float value, float step);

CanvasPoint nearest_free_offset(const std::vector<Rect>& block, const std::vector<Rect>& others, CanvasPoint wanted,
                                CanvasPoint anchor, float step);

}
