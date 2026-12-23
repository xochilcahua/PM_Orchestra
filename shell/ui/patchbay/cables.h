// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/canvas.h>
#include <patchbay/patch_editor.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using pmo::PatchCable;

struct CableEndpoint {
  uint32_t module = 0;
  PortKind kind = PortKind::Inlet;
  std::string port;
};

struct CableDragAnchor {
  PortKind kind = PortKind::Outlet;
  uint32_t module = 0;
  std::string port;
};

struct CablePortKey {
  uint32_t module = 0;
  PortKind kind = PortKind::Inlet;
  std::string port;
  friend bool operator<(const CablePortKey& a, const CablePortKey& b) {
    if (a.module != b.module) return a.module < b.module;
    if (a.kind != b.kind) return a.kind < b.kind;
    return a.port < b.port;
  }
  friend bool operator==(const CablePortKey& a, const CablePortKey& b) {
    return a.module == b.module && a.kind == b.kind && a.port == b.port;
  }
};

struct CableConnection {
  bool ok = false;
  bool reversed = false;
  std::string reason;
  uint32_t from_module = 0;
  std::string from_outlet;
  uint32_t to_module = 0;
  std::string to_inlet;
  std::string to_param;
};

CableConnection resolve_cable_connection(const PatchEditor& editor, const CableEndpoint& anchor,
                                         const CableEndpoint& target);

struct CableRoute {
  size_t index = 0;
  bool feedback = false;
  std::string source;
  std::vector<CanvasPoint> points;
};

struct CableJunction {
  CanvasPoint point{};
  std::string source;
};

struct CableCrossing {
  CanvasPoint point{};
};

struct CableRouteResult {
  std::vector<CableRoute> routes;
  std::vector<CableJunction> junctions;
  std::vector<CableCrossing> crossings;
};

struct CableHighlight {
  std::set<size_t> cables;
  std::set<CablePortKey> ports;
};

std::vector<bool> cable_feedback_flags(const Patch& patch);
CableRouteResult route_cables(const Patch& patch, const std::vector<CanvasBox>& boxes);
std::vector<CanvasPoint> route_fast_cable(size_t index, CanvasPoint from, CanvasPoint to, bool feedback);
std::vector<CanvasPoint> route_preview_points(CanvasPoint outlet, CanvasPoint target);
int hit_test_cables(const CableRouteResult& routes, CanvasPoint world, float radius = 7.0f);
double polyline_distance(const std::vector<CanvasPoint>& points, CanvasPoint p);
CableHighlight selected_cable_highlight(const Patch& patch, int index);
CableHighlight trace_cable_highlight(const Patch& patch, const std::set<uint32_t>& selected_modules);
const CanvasPort* find_canvas_port(const CanvasBox& box, PortKind kind, std::string_view id);
CanvasPoint port_world_center(const std::vector<CanvasBox>& boxes, const CableEndpoint& endpoint,
                              bool* found = nullptr);

}
