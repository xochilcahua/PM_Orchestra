// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/cables.h>

#include <patchbay/cable_routing.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pmo::ui {

namespace {

std::string source_key(const PatchCable& c) {
  return std::to_string(c.from.module) + ":" + c.from.outlet;
}

CanvasPoint rounded(CanvasPoint p) {
  return {float(std::floor(p.x + 0.5f)), float(std::floor(p.y + 0.5f))};
}

std::vector<CanvasPoint> simplify_points(const std::vector<CanvasPoint>& raw, bool exact_ends) {
  if (raw.empty()) return {};
  std::vector<CanvasPoint> dedup;
  for (size_t i = 0; i < raw.size(); ++i) {
    CanvasPoint p = raw[i];
    if (!(exact_ends && (i == 0 || i + 1 == raw.size()))) p = rounded(p);
    if (dedup.empty()) {
      dedup.push_back(p);
      continue;
    }
    const CanvasPoint& prev = dedup.back();
    if (std::abs(p.x - prev.x) < 0.5f && std::abs(p.y - prev.y) < 0.5f) {
      if (exact_ends && i + 1 == raw.size()) dedup.back() = p;
      continue;
    }
    dedup.push_back(p);
  }
  if (dedup.size() <= 2) return dedup;
  std::vector<CanvasPoint> out;
  out.push_back(dedup[0]);
  for (size_t i = 1; i + 1 < dedup.size(); ++i) {
    const CanvasPoint& a = out.back();
    const CanvasPoint& b = dedup[i];
    const CanvasPoint& c = dedup[i + 1];
    const bool same_x = std::abs(a.x - b.x) < 0.01f && std::abs(b.x - c.x) < 0.01f;
    const bool same_y = std::abs(a.y - b.y) < 0.01f && std::abs(b.y - c.y) < 0.01f;
    if (same_x || same_y) continue;
    out.push_back(b);
  }
  out.push_back(dedup.back());
  return out;
}

}

const CanvasPort* find_canvas_port(const CanvasBox& box, PortKind kind, std::string_view id) {
  const std::vector<CanvasPort>* list = kind == PortKind::Inlet    ? &box.inlets
                                        : kind == PortKind::Outlet ? &box.outlets
                                                                   : &box.parameters;
  for (const CanvasPort& p : *list)
    if (p.id == id) return &p;
  return nullptr;
}

CanvasPoint port_world_center(const std::vector<CanvasBox>& boxes, const CableEndpoint& endpoint, bool* found) {
  if (found != nullptr) *found = false;
  for (const CanvasBox& b : boxes) {
    if (b.module != endpoint.module) continue;
    const CanvasPort* p = find_canvas_port(b, endpoint.kind, endpoint.port);
    if (p == nullptr) return {};
    if (found != nullptr) *found = true;
    return p->center;
  }
  return {};
}

CableConnection resolve_cable_connection(const PatchEditor& editor, const CableEndpoint& anchor,
                                         const CableEndpoint& target) {
  CableConnection out;
  const bool anchor_out = anchor.kind == PortKind::Outlet;
  const bool target_out = target.kind == PortKind::Outlet;
  if (!anchor_out && !target_out) {
    out.reason = "A Cable runs from an Outlet to an Inlet or a Parameter.";
    return out;
  }
  CableEndpoint from = anchor;
  CableEndpoint to = target;
  if (!anchor_out && target_out) {
    from = target;
    to = anchor;
    out.reversed = true;
  }
  const std::string to_inlet = to.kind == PortKind::Inlet ? to.port : "";
  const std::string to_param = to.kind == PortKind::Parameter ? to.port : "";
  const CableCheck check = editor.check_cable(from.module, from.port, to.module, to_inlet, to_param);
  out.ok = check.ok;
  out.reason = check.reason;
  if (out.ok) {
    out.from_module = from.module;
    out.from_outlet = from.port;
    out.to_module = to.module;
    out.to_inlet = to_inlet;
    out.to_param = to_param;
  }
  return out;
}

std::vector<bool> cable_feedback_flags(const Patch& patch) {
  std::map<uint32_t, std::vector<uint32_t>> next;
  std::vector<bool> flags(patch.cables.size(), false);
  auto reaches = [&](uint32_t from, uint32_t to) {
    if (from == to) return true;
    std::vector<uint32_t> stack{from};
    std::set<uint32_t> seen;
    while (!stack.empty()) {
      const uint32_t cur = stack.back();
      stack.pop_back();
      if (cur == to) return true;
      if (!seen.insert(cur).second) continue;
      const auto it = next.find(cur);
      if (it == next.end()) continue;
      for (uint32_t n : it->second) stack.push_back(n);
    }
    return false;
  };
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    const PatchCable& c = patch.cables[i];
    flags[i] = reaches(c.to.module, c.from.module);
    if (!flags[i]) next[c.from.module].push_back(c.to.module);
  }
  return flags;
}

CableRouteResult route_cables(const Patch& patch, const std::vector<CanvasBox>& boxes) {
  const std::vector<bool> flags = cable_feedback_flags(patch);
  CableRouteResult result;
  result.routes.resize(patch.cables.size());
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    result.routes[i].index = i;
    result.routes[i].feedback = flags[i];
    result.routes[i].source = source_key(patch.cables[i]);
  }
  route_all_cables(patch, boxes, result);
  return result;
}

std::vector<CanvasPoint> route_preview_points(CanvasPoint outlet, CanvasPoint target) {
  const float mid_x = float(std::floor((outlet.x + target.x) * 0.5f + 0.5f));
  return simplify_points({outlet, {mid_x, outlet.y}, {mid_x, target.y}, target}, true);
}

double polyline_distance(const std::vector<CanvasPoint>& points, CanvasPoint p) {
  if (points.empty()) return std::numeric_limits<double>::infinity();
  if (points.size() == 1) {
    const double dx = double(p.x - points[0].x);
    const double dy = double(p.y - points[0].y);
    return std::sqrt(dx * dx + dy * dy);
  }
  double best = std::numeric_limits<double>::infinity();
  for (size_t i = 1; i < points.size(); ++i) {
    const double ax = points[i - 1].x, ay = points[i - 1].y;
    const double bx = points[i].x, by = points[i].y;
    const double vx = bx - ax, vy = by - ay;
    const double len2 = vx * vx + vy * vy;
    double t = 0.0;
    if (len2 > 1e-12) t = std::clamp(((double(p.x) - ax) * vx + (double(p.y) - ay) * vy) / len2, 0.0, 1.0);
    const double px = ax + t * vx;
    const double py = ay + t * vy;
    const double dx = double(p.x) - px;
    const double dy = double(p.y) - py;
    best = std::min(best, std::sqrt(dx * dx + dy * dy));
  }
  return best;
}

int hit_test_cables(const CableRouteResult& routes, CanvasPoint world, float radius) {
  int best = -1;
  double best_d = double(radius);
  for (const CableRoute& route : routes.routes) {
    if (route.points.size() < 2) continue;
    const double d = polyline_distance(route.points, world);
    if (d < best_d - 1e-6 || (std::abs(d - best_d) <= 1e-6 && d <= double(radius))) {
      best_d = d;
      best = int(route.index);
    }
  }
  return best;
}

CableHighlight selected_cable_highlight(const Patch& patch, int index) {
  CableHighlight out;
  if (index < 0 || size_t(index) >= patch.cables.size()) return out;
  const PatchCable& c = patch.cables[size_t(index)];
  out.cables.insert(size_t(index));
  out.ports.insert({c.from.module, PortKind::Outlet, c.from.outlet});
  if (c.to.param.empty())
    out.ports.insert({c.to.module, PortKind::Inlet, c.to.inlet});
  else
    out.ports.insert({c.to.module, PortKind::Parameter, c.to.param});
  return out;
}

CableHighlight trace_cable_highlight(const Patch& patch, const std::set<uint32_t>& selected_modules) {
  CableHighlight out;
  if (selected_modules.empty()) return out;
  auto bypassed = [&](uint32_t module) {
    for (const PatchModule& m : patch.modules)
      if (m.id == module) return m.bypass.value_or(false);
    return false;
  };
  auto mark = [&](const PatchCable& c) {
    out.ports.insert({c.from.module, PortKind::Outlet, c.from.outlet});
    if (c.to.param.empty())
      out.ports.insert({c.to.module, PortKind::Inlet, c.to.inlet});
    else
      out.ports.insert({c.to.module, PortKind::Parameter, c.to.param});
  };
  auto signal_cable = [](const PatchCable& c) { return c.to.param.empty(); };
  std::vector<uint32_t> down_q;
  std::set<uint32_t> visited_down;
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    const PatchCable& c = patch.cables[i];
    const bool from_sel = selected_modules.contains(c.from.module);
    const bool to_sel = selected_modules.contains(c.to.module);
    if (!from_sel && !to_sel) continue;
    out.cables.insert(i);
    mark(c);
    if (from_sel && signal_cable(c) && bypassed(c.to.module) && visited_down.insert(c.to.module).second)
      down_q.push_back(c.to.module);
  }
  for (size_t q = 0; q < down_q.size(); ++q) {
    const uint32_t cur = down_q[q];
    for (size_t i = 0; i < patch.cables.size(); ++i) {
      const PatchCable& c = patch.cables[i];
      if (c.from.module != cur || !signal_cable(c)) continue;
      out.cables.insert(i);
      mark(c);
      if (bypassed(c.to.module) && visited_down.insert(c.to.module).second) down_q.push_back(c.to.module);
    }
  }
  return out;
}

}
