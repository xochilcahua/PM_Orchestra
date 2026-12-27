// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <pmo/module.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using pmo::gui::Rect;

inline constexpr float kCanvasGridMinor = 24.0f;
inline constexpr float kCanvasGridMajor = 96.0f;
inline constexpr float kCanvasZoomMin = 0.32f;
inline constexpr float kCanvasZoomMax = 1.85f;
inline constexpr float kCanvasZoomFitMax = 1.25f;
inline constexpr float kCanvasFitPadding = 48.0f;
inline constexpr float kCanvasLodMid = 0.65f;
inline constexpr float kCanvasLodFar = 0.36f;
inline constexpr float kCanvasModuleHeaderHeight = 26.0f;
inline constexpr float kCanvasPortSize = 9.0f;
inline constexpr float kCanvasPortRowPitch = 16.0f;
inline constexpr float kCanvasPortRadius = 8.0f;

enum class ZoomLevel { Near, Mid, Far };
enum class PortKind { Inlet, Outlet, Parameter };

struct CanvasPoint {
  float x = 0.0f;
  float y = 0.0f;
};

inline constexpr CanvasPoint kPointerInset{80.0f, 24.0f};

struct CanvasSize {
  float width = 0.0f;
  float height = 0.0f;
};

struct CanvasPort {
  PortKind kind = PortKind::Inlet;
  std::string id;
  std::string label;
  Rect pin{};
  CanvasPoint center{};
};

struct CanvasBox {
  uint32_t module = 0;
  std::string type;
  std::string title;
  ModuleDensity density = ModuleDensity::Expanded;
  Rect world{};
  float header_height = kCanvasModuleHeaderHeight;
  std::vector<CanvasPort> inlets;
  std::vector<CanvasPort> outlets;
  std::vector<CanvasPort> parameters;
};

struct CanvasView {
  float pan_x = 0.0f;
  float pan_y = 0.0f;
  float zoom = 1.0f;
};

enum class HitKind { None, Background, Box, Port };

struct CanvasHit {
  HitKind kind = HitKind::None;
  uint32_t module = 0;
  PortKind port_kind = PortKind::Inlet;
  std::string port;
  CanvasPoint world{};
};

ZoomLevel zoom_level(float zoom);
CanvasView clamp_canvas_view(CanvasView view);
std::vector<CanvasBox> layout_canvas_boxes(const Patch& patch, const Registry& registry);
CanvasPoint canvas_to_screen(const CanvasView& view, const Rect& viewport, float ui_scale, CanvasPoint world);
CanvasPoint canvas_to_world(const CanvasView& view, const Rect& viewport, float ui_scale, CanvasPoint screen);
Rect canvas_rect_to_screen(const Rect& world, const CanvasView& view, const Rect& viewport, float ui_scale);
Rect canvas_rect_to_world(const Rect& screen, const CanvasView& view, const Rect& viewport, float ui_scale);
CanvasView fit_canvas_view(const std::vector<CanvasBox>& boxes, const Rect& viewport, float ui_scale);
CanvasHit hit_test_canvas(const std::vector<CanvasBox>& boxes, const CanvasView& view, const Rect& viewport,
                          float ui_scale, CanvasPoint screen, float port_radius = kCanvasPortRadius);
const char* canvas_empty_description();
const char* canvas_zoom_tooltip();

void draw_canvas_grid(const Theme& theme, const Rect& viewport, const CanvasView& view, float ui_scale);
void draw_selection_brackets(const Theme& theme, const Rect& box_screen, float scale_zoom);
void draw_canvas_marquee(const Theme& theme, const Rect& rect);

}
