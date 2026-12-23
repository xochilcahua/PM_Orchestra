// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/canvas.h>

#include <patchbay/module_box.h>

#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace pmo::ui {

namespace {

std::string upper(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

CanvasPort make_port(PortKind kind, const char* id, const char* label, CanvasPoint center) {
  CanvasPort p;
  p.kind = kind;
  p.id = id != nullptr ? id : "";
  p.label = label != nullptr ? label : "";
  p.center = center;
  const float half = 0.5f * kCanvasPortSize;
  p.pin = {center.x - half, center.y - half, center.x + half, center.y + half};
  return p;
}

bool point_in(const Rect& r, float x, float y) { return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1; }

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
}

size_t parameter_port_count(const ModuleInfo& info) {
  size_t n = 0;
  for (const ParamInfo& p : info.params)
    if (p.unit != Unit::Choice) ++n;
  return n;
}

size_t port_row_count(const ModuleInfo& info) {
  const size_t left = info.inlets.size() + parameter_port_count(info);
  return std::max<size_t>({left, info.outlets.size(), size_t(1)});
}

}

ZoomLevel zoom_level(float zoom) {
  if (zoom < kCanvasLodFar) return ZoomLevel::Far;
  if (zoom < kCanvasLodMid) return ZoomLevel::Mid;
  return ZoomLevel::Near;
}

CanvasView clamp_canvas_view(CanvasView view) {
  view.zoom = std::clamp(view.zoom, kCanvasZoomMin, kCanvasZoomMax);
  return view;
}

std::vector<CanvasBox> layout_canvas_boxes(const Patch& patch, const Registry& registry) {
  std::vector<CanvasBox> boxes;
  boxes.reserve(patch.modules.size());
  for (const PatchModule& m : patch.modules) {
    const RegistryEntry* entry = registry.find(m.type);
    if (entry == nullptr || entry->info == nullptr) continue;
    const ModuleInfo& info = *entry->info;
    CanvasBox box;
    box.module = m.id;
    box.type = m.type;
    box.title = upper(m.label ? *m.label : std::string(info.label != nullptr ? info.label : info.type));
    box.density = m.density.value_or(ModuleDensity::Expanded);
    const CanvasSize size = module_box_size(m, info, box.density);
    const float x0 = float(m.pos[0]);
    const float y0 = float(m.pos[1]);
    box.world = {x0, y0, x0 + size.width, y0 + size.height};
    box.header_height = kCanvasModuleHeaderHeight;
    const float first_row = y0 + 1.0f + kCanvasModuleHeaderHeight + 8.0f + 5.0f;
    size_t row = 0;
    for (const PortInfo& inlet : info.inlets) {
      box.inlets.push_back(make_port(PortKind::Inlet, inlet.id, inlet.label,
                                     {x0, first_row + float(row) * kCanvasPortRowPitch}));
      ++row;
    }
    for (const ParamInfo& p : info.params) {
      if (p.unit == Unit::Choice) continue;
      box.parameters.push_back(make_port(PortKind::Parameter, p.id, p.label,
                                         {x0, first_row + float(row) * kCanvasPortRowPitch}));
      ++row;
    }
    row = 0;
    for (const PortInfo& outlet : info.outlets) {
      box.outlets.push_back(make_port(PortKind::Outlet, outlet.id, outlet.label,
                                      {box.world.x1, first_row + float(row) * kCanvasPortRowPitch}));
      ++row;
    }
    boxes.push_back(std::move(box));
  }
  return boxes;
}

CanvasPoint canvas_to_screen(const CanvasView& view, const Rect& viewport, float ui_scale, CanvasPoint world) {
  return {viewport.x0 + view.pan_x + world.x * view.zoom * ui_scale,
          viewport.y0 + view.pan_y + world.y * view.zoom * ui_scale};
}

CanvasPoint canvas_to_world(const CanvasView& view, const Rect& viewport, float ui_scale, CanvasPoint screen) {
  const float k = view.zoom * ui_scale;
  const float inv = k > 0.0f ? 1.0f / k : 0.0f;
  return {(screen.x - viewport.x0 - view.pan_x) * inv, (screen.y - viewport.y0 - view.pan_y) * inv};
}

Rect canvas_rect_to_screen(const Rect& world, const CanvasView& view, const Rect& viewport, float ui_scale) {
  const CanvasPoint a = canvas_to_screen(view, viewport, ui_scale, {world.x0, world.y0});
  const CanvasPoint b = canvas_to_screen(view, viewport, ui_scale, {world.x1, world.y1});
  return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

Rect canvas_rect_to_world(const Rect& screen, const CanvasView& view, const Rect& viewport, float ui_scale) {
  const CanvasPoint a = canvas_to_world(view, viewport, ui_scale, {screen.x0, screen.y0});
  const CanvasPoint b = canvas_to_world(view, viewport, ui_scale, {screen.x1, screen.y1});
  return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

CanvasView fit_canvas_view(const std::vector<CanvasBox>& boxes, const Rect& viewport, float ui_scale) {
  CanvasView view{0.0f, 0.0f, 1.0f};
  if (boxes.empty() || viewport.w() <= 0.0f || viewport.h() <= 0.0f || ui_scale <= 0.0f) return view;
  float min_l = boxes.front().world.x0, max_r = boxes.front().world.x1;
  float min_t = boxes.front().world.y0, max_b = boxes.front().world.y1;
  for (const CanvasBox& b : boxes) {
    min_l = std::min(min_l, b.world.x0);
    max_r = std::max(max_r, b.world.x1);
    min_t = std::min(min_t, b.world.y0);
    max_b = std::max(max_b, b.world.y1);
  }
  const float bw = std::max(100.0f, max_r - min_l);
  const float bh = std::max(80.0f, max_b - min_t);
  const float pad = kCanvasFitPadding;
  const float cw = viewport.w() / ui_scale;
  const float ch = viewport.h() / ui_scale;
  view.zoom = std::clamp(std::min((cw - pad * 2.0f) / bw, (ch - pad * 2.0f) / bh), kCanvasZoomMin,
                         kCanvasZoomFitMax);
  const float pan_x = std::round((cw - bw * view.zoom) * 0.5f - min_l * view.zoom);
  const float pan_y = std::round((ch - bh * view.zoom) * 0.5f - min_t * view.zoom);
  view.pan_x = pan_x * ui_scale;
  view.pan_y = pan_y * ui_scale;
  return view;
}

CanvasHit hit_test_canvas(const std::vector<CanvasBox>& boxes, const CanvasView& view, const Rect& viewport,
                          float ui_scale, CanvasPoint screen, float port_radius) {
  CanvasHit hit;
  if (!point_in(viewport, screen.x, screen.y)) return hit;
  const float radius = port_radius * ui_scale;
  const float r2 = radius * radius;
  for (auto it = boxes.rbegin(); it != boxes.rend(); ++it) {
    const CanvasBox& box = *it;
    auto check_ports = [&](const std::vector<CanvasPort>& ports, PortKind kind) -> bool {
      for (const CanvasPort& port : ports) {
        const CanvasPoint p = canvas_to_screen(view, viewport, ui_scale, port.center);
        const float dx = p.x - screen.x;
        const float dy = p.y - screen.y;
        if (dx * dx + dy * dy <= r2) {
          hit.kind = HitKind::Port;
          hit.module = box.module;
          hit.port_kind = kind;
          hit.port = port.id;
          hit.world = canvas_to_world(view, viewport, ui_scale, screen);
          return true;
        }
      }
      return false;
    };
    if (check_ports(box.inlets, PortKind::Inlet)) return hit;
    if (check_ports(box.outlets, PortKind::Outlet)) return hit;
    if (check_ports(box.parameters, PortKind::Parameter)) return hit;
    const CanvasPoint world = canvas_to_world(view, viewport, ui_scale, screen);
    if (world.x >= box.world.x0 && world.x <= box.world.x1 && world.y >= box.world.y0 &&
        world.y <= box.world.y1) {
      hit.kind = HitKind::Box;
      hit.module = box.module;
      hit.world = world;
      return hit;
    }
  }
  hit.kind = HitKind::Background;
  hit.world = canvas_to_world(view, viewport, ui_scale, screen);
  return hit;
}

const char* canvas_empty_description() {
  return "Press TAB or right-click to add any of the 27 Modules, or start from one of PM Orchestra's three patch "
         "architectures:";
}

const char* canvas_zoom_tooltip() {
  return "2-finger swipe / Middle-drag / Space+drag: Pan\nPinch or Cmd+swipe: Zoom \xC2\xB7 Home: Fit all \xC2\xB7 Tab: "
         "Add module \xC2\xB7 I/U: Editor \xC2\xB7 N: Inspector";
}

void draw_canvas_grid(const Theme& theme, const Rect& viewport, const CanvasView& view, float ui_scale) {
  if (viewport.w() <= 0.0f || viewport.h() <= 0.0f) return;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& col = theme.colors().color;
  dl->PushClipRect(ImVec2(viewport.x0, viewport.y0), ImVec2(viewport.x1, viewport.y1), true);
  fill_rect(dl, viewport.x0, viewport.y0, viewport.x1, viewport.y1, col.bg_canvas);
  const float thick = std::max(1.0f, ui_scale);
  const float minor = kCanvasGridMinor * view.zoom * ui_scale;
  const float major = kCanvasGridMajor * view.zoom * ui_scale;
  const float origin_x = viewport.x0 + view.pan_x;
  const float origin_y = viewport.y0 + view.pan_y;
  if (minor >= 1.0f) {
    const int kx0 = int(std::ceil((viewport.x0 - origin_x) / minor));
    const int kx1 = int(std::floor((viewport.x1 - origin_x) / minor));
    for (int k = kx0; k <= kx1; ++k) {
      const float x = origin_x + float(k) * minor;
      fill_rect(dl, x, viewport.y0, x + thick, viewport.y1, col.grid_line);
    }
    const int ky0 = int(std::ceil((viewport.y0 - origin_y) / minor));
    const int ky1 = int(std::floor((viewport.y1 - origin_y) / minor));
    for (int k = ky0; k <= ky1; ++k) {
      const float y = origin_y + float(k) * minor;
      fill_rect(dl, viewport.x0, y, viewport.x1, y + thick, col.grid_line);
    }
  }
  if (major >= 1.0f) {
    const float arm = 4.0f * view.zoom * ui_scale;
    const int kx0 = int(std::ceil((viewport.x0 - arm - origin_x) / major));
    const int kx1 = int(std::floor((viewport.x1 + arm - origin_x) / major));
    const int ky0 = int(std::ceil((viewport.y0 - arm - origin_y) / major));
    const int ky1 = int(std::floor((viewport.y1 + arm - origin_y) / major));
    for (int kx = kx0; kx <= kx1; ++kx) {
      const float cx = origin_x + float(kx) * major;
      for (int ky = ky0; ky <= ky1; ++ky) {
        const float cy = origin_y + float(ky) * major;
        fill_rect(dl, cx - arm, cy, cx + arm, cy + thick, col.grid_crosshair);
        fill_rect(dl, cx, cy - arm, cx + thick, cy + arm, col.grid_crosshair);
      }
    }
  }
  dl->PopClipRect();
}

void draw_selection_brackets(const Theme& theme, const Rect& box, float scale_zoom) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const Color accent = theme.colors().color.accent;
  const float off = (kTokens.space.selection_bracket_offset + 1.0f) * scale_zoom;
  const float arm = float(kTokens.space.selection_bracket_arm) * scale_zoom;
  const float t = std::max(1.0f, kTokens.stroke.selection_bracket * scale_zoom);
  const float x0 = box.x0 - off;
  const float y0 = box.y0 - off;
  const float x1 = box.x1 + off;
  const float y1 = box.y1 + off;
  fill_rect(dl, x0, y0, x0 + arm, y0 + t, accent);
  fill_rect(dl, x0, y0, x0 + t, y0 + arm, accent);
  fill_rect(dl, x1 - arm, y0, x1, y0 + t, accent);
  fill_rect(dl, x1 - t, y0, x1, y0 + arm, accent);
  fill_rect(dl, x0, y1 - t, x0 + arm, y1, accent);
  fill_rect(dl, x0, y1 - arm, x0 + t, y1, accent);
  fill_rect(dl, x1 - arm, y1 - t, x1, y1, accent);
  fill_rect(dl, x1 - t, y1 - arm, x1, y1, accent);
}

void draw_canvas_marquee(const Theme& theme, const Rect& r) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& col = theme.colors().color;
  fill_rect(dl, r.x0, r.y0, r.x1, r.y1, col.shadow_offset);
  const float t = std::max(1.0f, theme.scale());
  const float dash = 4.0f * theme.scale();
  const float gap = 4.0f * theme.scale();
  for (float x = r.x0; x < r.x1; x += dash + gap) {
    const float xe = std::min(r.x1, x + dash);
    fill_rect(dl, x, r.y0, xe, r.y0 + t, col.accent);
    fill_rect(dl, x, r.y1 - t, xe, r.y1, col.accent);
  }
  for (float y = r.y0; y < r.y1; y += dash + gap) {
    const float ye = std::min(r.y1, y + dash);
    fill_rect(dl, r.x0, y, r.x0 + t, ye, col.accent);
    fill_rect(dl, r.x1 - t, y, r.x1, ye, col.accent);
  }
}

}
