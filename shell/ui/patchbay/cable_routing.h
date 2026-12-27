// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/cables.h>
#include <patchbay/canvas.h>
#include <pmo/patch.h>

#include <cstddef>
#include <vector>

namespace pmo::ui {

inline constexpr float kCableStub = 12.0f;
inline constexpr float kCableSeparation = 8.0f;
inline constexpr float kCrossingClearance = 6.0f;

void route_all_cables(const Patch& patch, const std::vector<CanvasBox>& boxes, CableRouteResult& result);
void reroute_cables(const Patch& patch, const std::vector<CanvasBox>& boxes, const std::vector<size_t>& indices,
                    CableRouteResult& result);

}
