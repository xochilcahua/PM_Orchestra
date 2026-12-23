// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/cable_layer.h>

#include <pmo/gui/ui.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace pmo::ui {

namespace {

bool near_point(CanvasPoint a, CanvasPoint b) {
  return std::abs(a.x - b.x) <= 0.001f && std::abs(a.y - b.y) <= 0.001f;
}

bool same_boxes(const std::vector<CanvasBox>& a, const std::vector<CanvasBox>& b) {
  if (a.size() != b.size()) return false;
  auto same_ports = [](const std::vector<CanvasPort>& x, const std::vector<CanvasPort>& y) {
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); ++i)
      if (x[i].id != y[i].id || !near_point(x[i].center, y[i].center)) return false;
    return true;
  };
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].module != b[i].module || a[i].world.x0 != b[i].world.x0 || a[i].world.y0 != b[i].world.y0 ||
        a[i].world.x1 != b[i].world.x1 || a[i].world.y1 != b[i].world.y1)
      return false;
    if (!same_ports(a[i].inlets, b[i].inlets) || !same_ports(a[i].outlets, b[i].outlets) ||
        !same_ports(a[i].parameters, b[i].parameters))
      return false;
  }
  return true;
}

void fill_screen_segment(ImDrawList* dl, ImVec2 a, ImVec2 b, Color c, float thickness, bool square_caps) {
  const float half = thickness * 0.5f;
  const float ext = square_caps ? half : 0.0f;
  if (std::abs(a.y - b.y) <= std::abs(a.x - b.x)) {
    const float x0 = std::min(a.x, b.x) - ext;
    const float x1 = std::max(a.x, b.x) + ext;
    dl->AddRectFilled(ImVec2(x0, a.y - half), ImVec2(x1, a.y + half), to_u32(c));
  } else {
    const float y0 = std::min(a.y, b.y) - ext;
    const float y1 = std::max(a.y, b.y) + ext;
    dl->AddRectFilled(ImVec2(a.x - half, y0), ImVec2(a.x + half, y1), to_u32(c));
  }
}

void draw_dashed_screen(ImDrawList* dl, ImVec2 a, ImVec2 b, Color c, float thickness, float dash, float gap,
                        bool square_caps) {
  const float dx = b.x - a.x;
  const float dy = b.y - a.y;
  const float len = std::sqrt(dx * dx + dy * dy);
  if (len <= 0.0f || dash <= 0.0f) return;
  const float ux = dx / len;
  const float uy = dy / len;
  float pos = 0.0f;
  while (pos < len) {
    const float end = std::min(len, pos + dash);
    const ImVec2 p0{a.x + ux * pos, a.y + uy * pos};
    const ImVec2 p1{a.x + ux * end, a.y + uy * end};
    fill_screen_segment(dl, p0, p1, c, thickness, square_caps);
    pos += dash + gap;
  }
}

ImVec2 to_screen(const Rect& viewport, const CanvasView& view, float ui_scale, CanvasPoint p) {
  const CanvasPoint s = canvas_to_screen(view, viewport, ui_scale, p);
  return ImVec2(s.x, s.y);
}

uint32_t source_module_id(std::string_view source) {
  uint32_t id = 0;
  for (char c : source) {
    if (c < '0' || c > '9') break;
    id = id * 10u + uint32_t(c - '0');
  }
  return id;
}

}

bool CableRouter::same_topology(const Signature& a, const Signature& b) const {
  return a.from_module == b.from_module && a.from_outlet == b.from_outlet && a.to_module == b.to_module &&
         a.to_inlet == b.to_inlet && a.to_param == b.to_param;
}

bool CableRouter::same_route_inputs(const Signature& a, const Signature& b) const {
  return same_topology(a, b) && a.feedback == b.feedback && a.valid == b.valid && near_point(a.p1, b.p1) &&
         near_point(a.p2, b.p2);
}

void CableRouter::invalidate() {
  initialized_ = false;
  ++update_count_;
}

void CableRouter::update(const Patch& patch, const std::vector<CanvasBox>& boxes) {
  ++update_count_;
  last_routed_ = 0;
  const size_t n = patch.cables.size();
  const bool fast = boxes.size() >= 24;
  std::unordered_map<uint32_t, const CanvasBox*> box_map;
  box_map.reserve(boxes.size());
  for (const CanvasBox& b : boxes) box_map[b.module] = &b;
  std::vector<Signature> cur(n);
  for (size_t i = 0; i < n; ++i) {
    const PatchCable& c = patch.cables[i];
    Signature& s = cur[i];
    s.from_module = c.from.module;
    s.from_outlet = c.from.outlet;
    s.to_module = c.to.module;
    s.to_inlet = c.to.inlet;
    s.to_param = c.to.param;
    const auto from_it = box_map.find(c.from.module);
    const auto to_it = box_map.find(c.to.module);
    if (from_it == box_map.end() || to_it == box_map.end()) continue;
    const CanvasPort* from = find_canvas_port(*from_it->second, PortKind::Outlet, c.from.outlet);
    const CanvasPort* to = c.to.param.empty() ? find_canvas_port(*to_it->second, PortKind::Inlet, c.to.inlet)
                                             : find_canvas_port(*to_it->second, PortKind::Parameter, c.to.param);
    if (from == nullptr || to == nullptr) continue;
    s.valid = true;
    s.p1 = from->center;
    s.p2 = to->center;
  }
  bool topology_same = initialized_ && signatures_.size() == n;
  if (topology_same) {
    for (size_t i = 0; i < n; ++i)
      if (!same_topology(cur[i], signatures_[i])) {
        topology_same = false;
        break;
      }
  }
  if (!initialized_ || !topology_same || fast_ != fast) {
    const std::vector<bool> flags = cable_feedback_flags(patch);
    for (size_t i = 0; i < n; ++i) cur[i].feedback = i < flags.size() && flags[i];
    result_ = route_cables(patch, boxes);
    signatures_ = cur;
    box_snapshot_ = boxes;
    initialized_ = true;
    fast_ = fast;
    for (const Signature& s : signatures_)
      if (s.valid) ++last_routed_;
    return;
  }
  for (size_t i = 0; i < n; ++i) cur[i].feedback = signatures_[i].feedback;
  if (fast) {
    for (size_t i = 0; i < n; ++i) {
      if (same_route_inputs(cur[i], signatures_[i])) continue;
      CableRoute& route = result_.routes[i];
      route.index = i;
      route.feedback = cur[i].feedback;
      const PatchCable& cable = patch.cables[i];
      route.source = std::to_string(cable.from.module) + ":" + cable.from.outlet;
      route.points = cur[i].valid ? route_fast_cable(i, cur[i].p1, cur[i].p2, cur[i].feedback)
                                  : std::vector<CanvasPoint>{};
      signatures_[i] = cur[i];
      ++last_routed_;
    }
    result_.junctions.clear();
    result_.crossings.clear();
    return;
  }
  const bool boxes_changed = !same_boxes(box_snapshot_, boxes);
  bool inputs_changed = false;
  for (size_t i = 0; i < n; ++i)
    if (!same_route_inputs(cur[i], signatures_[i])) {
      inputs_changed = true;
      break;
    }
  if (!boxes_changed && !inputs_changed) return;
  const std::vector<bool> flags = cable_feedback_flags(patch);
  for (size_t i = 0; i < n; ++i) cur[i].feedback = i < flags.size() && flags[i];
  result_ = route_cables(patch, boxes);
  signatures_ = cur;
  box_snapshot_ = boxes;
  for (const Signature& s : signatures_)
    if (s.valid) ++last_routed_;
}

void draw_cable_layer(const CableRouteResult& routes, const Theme& theme, const FontSet& fonts, const Rect& viewport,
                      const CanvasView& view, float ui_scale, int selected_cable, const std::set<size_t>& active_cables,
                      const std::set<uint32_t>& selected_modules, bool preview_active,
                      const std::vector<CanvasPoint>& preview_points, const std::set<size_t>& bypassed_cables) {
  (void)fonts;
  if (viewport.w() <= 0.0f || viewport.h() <= 0.0f) return;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& col = theme.colors().color;
  auto dim = [](Color fg, Color bg, float alpha) {
    auto ch = [alpha](uint8_t f, uint8_t b) {
      return uint8_t(std::clamp(int(std::lround(float(f) * alpha + float(b) * (1.0f - alpha))), 0, 255));
    };
    return Color{ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
  };
  const float z = view.zoom * ui_scale;
  const float base_w = std::max(1.0f, kTokens.stroke.cable * z);
  const float selected_w = std::max(1.0f, kTokens.stroke.cable_selected * z);
  pmo::gui::name_rect("patchbay/cables", viewport);
  dl->PushClipRect(ImVec2(viewport.x0, viewport.y0), ImVec2(viewport.x1, viewport.y1), true);

  std::vector<const CableRoute*> order;
  order.reserve(routes.routes.size());
  for (const CableRoute& route : routes.routes) {
    if (route.points.size() < 2) continue;
    order.push_back(&route);
    Rect bounds = canvas_rect_to_screen({route.points.front().x, route.points.front().y, route.points.front().x,
                                         route.points.front().y},
                                        view, viewport, ui_scale);
    for (const CanvasPoint& p : route.points) {
      const CanvasPoint s = canvas_to_screen(view, viewport, ui_scale, p);
      bounds.x0 = std::min(bounds.x0, s.x);
      bounds.y0 = std::min(bounds.y0, s.y);
      bounds.x1 = std::max(bounds.x1, s.x);
      bounds.y1 = std::max(bounds.y1, s.y);
    }
    pmo::gui::name_rect(("patchbay/cable/" + std::to_string(route.index)).c_str(), bounds);
  }
  auto highlighted = [&](const CableRoute& route) {
    if (selected_cable >= 0 && route.index == size_t(selected_cable)) return true;
    return active_cables.contains(route.index);
  };
  std::stable_sort(order.begin(), order.end(), [&](const CableRoute* a, const CableRoute* b) {
    return int(highlighted(*a)) < int(highlighted(*b));
  });

  auto route_color = [&](const CableRoute& route) {
    if (highlighted(route)) return col.cable_selected;
    const Color base = route.feedback ? col.cable_feedback : col.cable_audio;
    if (bypassed_cables.contains(route.index)) return dim(base, col.bg_canvas, 0.25f);
    return base;
  };
  auto route_width = [&](const CableRoute& route) { return highlighted(route) ? selected_w : base_w; };

  auto draw_pass = [&](bool horizontal) {
    for (const CableRoute* route : order) {
      const Color c = route_color(*route);
      const float t = route_width(*route);
      const bool dashed = route->feedback;
      for (size_t i = 1; i < route->points.size(); ++i) {
        const CanvasPoint a = route->points[i - 1];
        const CanvasPoint b = route->points[i];
        const bool seg_h = std::abs(a.y - b.y) <= std::abs(a.x - b.x);
        if (seg_h != horizontal) continue;
        const ImVec2 sa = to_screen(viewport, view, ui_scale, a);
        const ImVec2 sb = to_screen(viewport, view, ui_scale, b);
        if (dashed)
          draw_dashed_screen(dl, sa, sb, c, t, 6.0f * z, 4.0f * z, true);
        else
          fill_screen_segment(dl, sa, sb, c, t, true);
      }
    }
  };

  draw_pass(true);
  for (const CableCrossing& crossing : routes.crossings) {
    const CanvasPoint s = canvas_to_screen(view, viewport, ui_scale, crossing.point);
    const float half = 3.5f * z;
    const float t = std::max(1.0f, 4.5f * z);
    fill_screen_segment(dl, ImVec2(s.x - half, s.y), ImVec2(s.x + half, s.y), col.bg_canvas, t, false);
  }
  draw_pass(false);

  const float junction_r = std::max(0.5f, 3.0f * z);
  for (const CableJunction& junction : routes.junctions) {
    const CanvasPoint s = canvas_to_screen(view, viewport, ui_scale, junction.point);
    const bool active = selected_modules.contains(source_module_id(junction.source));
    dl->AddCircleFilled(ImVec2(s.x, s.y), junction_r, to_u32(active ? col.cable_selected : col.cable_audio), 16);
  }

  if (preview_active && preview_points.size() >= 2) {
    Rect bounds = canvas_rect_to_screen({preview_points.front().x, preview_points.front().y,
                                         preview_points.front().x, preview_points.front().y},
                                        view, viewport, ui_scale);
    for (size_t i = 1; i < preview_points.size(); ++i) {
      const CanvasPoint s = canvas_to_screen(view, viewport, ui_scale, preview_points[i]);
      bounds.x0 = std::min(bounds.x0, s.x);
      bounds.y0 = std::min(bounds.y0, s.y);
      bounds.x1 = std::max(bounds.x1, s.x);
      bounds.y1 = std::max(bounds.y1, s.y);
      const ImVec2 a = to_screen(viewport, view, ui_scale, preview_points[i - 1]);
      const ImVec2 b = to_screen(viewport, view, ui_scale, preview_points[i]);
      draw_dashed_screen(dl, a, b, col.accent, selected_w, 4.0f * z, 3.0f * z, false);
    }
    pmo::gui::name_rect("patchbay/cable_preview", bounds);
  }
  dl->PopClipRect();
}

void draw_highlighted_ports(const Theme& theme, const std::vector<CanvasBox>& boxes, const Rect& viewport,
                            const CanvasView& view, float ui_scale, const std::set<CablePortKey>& ports) {
  if (ports.empty()) return;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& col = theme.colors().color;
  const float z = view.zoom * ui_scale;
  dl->PushClipRect(ImVec2(viewport.x0, viewport.y0), ImVec2(viewport.x1, viewport.y1), true);
  for (const CanvasBox& box : boxes) {
    auto paint = [&](const std::vector<CanvasPort>& list, PortKind kind) {
      for (const CanvasPort& port : list) {
        if (!ports.contains({box.module, kind, port.id})) continue;
        const CanvasPoint c = canvas_to_screen(view, viewport, ui_scale, port.center);
        const Rect pin = canvas_rect_to_screen(port.pin, view, viewport, ui_scale);
        const float thickness = std::max(1.0f, 1.5f * z);
        if (kind == PortKind::Parameter) {
          const float half = std::max(1.0f, pin.w() * 0.5f);
          const ImVec2 pts[4] = {{c.x, c.y - half}, {c.x + half, c.y}, {c.x, c.y + half}, {c.x - half, c.y}};
          dl->AddConvexPolyFilled(pts, 4, to_u32(col.accent));
          dl->AddPolyline(pts, 4, to_u32(col.accent), ImDrawFlags_Closed, thickness);
        } else {
          const float r = std::max(0.5f, pin.w() * 0.5f);
          dl->AddCircleFilled(ImVec2(c.x, c.y), r, to_u32(col.accent), 20);
          dl->AddCircle(ImVec2(c.x, c.y), std::max(0.5f, r - thickness * 0.5f), to_u32(col.accent), 20, thickness);
        }
      }
    };
    paint(box.inlets, PortKind::Inlet);
    paint(box.outlets, PortKind::Outlet);
    paint(box.parameters, PortKind::Parameter);
  }
  dl->PopClipRect();
}

}
