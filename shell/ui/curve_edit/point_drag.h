// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

namespace pmo::ui::point_drag {

using pmo::gui::Rect;

struct Domain {
  double x_min = 0.0;
  double x_max = 1.0;
  double y_min = 0.0;
  double y_max = 1.0;

  double x_span() const { return std::max(1e-9, x_max - x_min); }
  double y_span() const { return std::max(1e-9, y_max - y_min); }
};

struct PointDragState {
  int index = -1;
  int kind = 0;
  bool active = false;
  bool moved = false;
  bool recorded = false;
  ImVec2 start_mouse{};
  double start_x = 0.0;
  double start_y = 0.0;
  double accum_dx = 0.0;
  double accum_dy = 0.0;
  Domain domain{};

  void reset() { *this = {}; }
};

inline ImVec2 to_screen(const Rect& plot, const Domain& d, double x, double y) {
  const double nx = (x - d.x_min) / d.x_span();
  const double ny = (y - d.y_min) / d.y_span();
  return {plot.x0 + float(nx) * plot.w(), plot.y1 - float(ny) * plot.h()};
}

inline void from_screen(const Rect& plot, const Domain& d, ImVec2 p, double& x, double& y) {
  const double w = std::max(1.0, double(plot.w()));
  const double h = std::max(1.0, double(plot.h()));
  const double nx = (double(p.x) - double(plot.x0)) / w;
  const double ny = (double(plot.y1) - double(p.y)) / h;
  x = d.x_min + nx * d.x_span();
  y = d.y_min + ny * d.y_span();
}

inline double round_decimals(double v, int decimals) {
  const double factor = std::pow(10.0, double(decimals));
  const double r = std::round(v * factor) / factor;
  return r == 0.0 ? 0.0 : r;
}

inline double ceil_decimals(double v, int decimals) {
  const double factor = std::pow(10.0, double(decimals));
  const double r = std::ceil(v * factor - 1e-12) / factor;
  return r == 0.0 ? 0.0 : r;
}

inline double floor_decimals(double v, int decimals) {
  const double factor = std::pow(10.0, double(decimals));
  const double r = std::floor(v * factor + 1e-12) / factor;
  return r == 0.0 ? 0.0 : r;
}

inline double clamp_rounded(double v, double lo, double hi, int decimals) {
  const double lo_q = ceil_decimals(lo, decimals);
  const double hi_q = floor_decimals(hi, decimals);
  const double r = round_decimals(v, decimals);
  if (hi_q < lo_q) return lo;
  return std::clamp(r, lo_q, hi_q);
}

inline void begin_drag(PointDragState& state, int index, int kind, double x, double y, const Domain& domain,
                       ImVec2 mouse) {
  state.reset();
  state.index = index;
  state.kind = kind;
  state.active = true;
  state.start_mouse = mouse;
  state.start_x = x;
  state.start_y = y;
  state.domain = domain;
}

inline bool step_drag(PointDragState& state, const Rect& plot, ImVec2 mouse, ImVec2 mouse_delta, bool shift,
                      float scale, double& out_x, double& out_y, bool lock_x = false) {
  if (!state.active || plot.w() < 1.0f || plot.h() < 1.0f) return false;
  const double speed = shift ? 0.1 : 1.0;
  state.accum_dx += double(mouse_delta.x) * speed;
  state.accum_dy += double(mouse_delta.y) * speed;
  const float travel = std::hypot(mouse.x - state.start_mouse.x, mouse.y - state.start_mouse.y);
  if (!state.moved && travel <= 2.0f * scale) return false;
  state.moved = true;
  out_x = lock_x ? state.start_x : state.start_x + (state.accum_dx / double(plot.w())) * state.domain.x_span();
  out_y = state.start_y - (state.accum_dy / double(plot.h())) * state.domain.y_span();
  return true;
}

inline double nudge_step(bool shift, double coarse = 0.01, double fine = 0.001) {
  return shift ? fine : coarse;
}

inline std::string format_compact(double v, int decimals = 5) {
  if (!std::isfinite(v)) return "0";
  const double cleaned = round_decimals(v, decimals);
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*f", decimals, cleaned);
  std::string out(buf);
  const size_t dot = out.find('.');
  if (dot != std::string::npos) {
    while (!out.empty() && out.back() == '0') out.pop_back();
    if (!out.empty() && out.back() == '.') out.pop_back();
  }
  if (out == "-0" || out.empty()) return "0";
  return out;
}

inline bool parse_finite(const std::string& text, double& out) {
  out = std::numeric_limits<double>::quiet_NaN();
  if (text.empty()) return false;
  char* end = nullptr;
  const double v = std::strtod(text.c_str(), &end);
  if (end == text.c_str()) return false;
  while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') ++end;
  if (*end != '\0' || !std::isfinite(v)) return false;
  out = v == 0.0 ? 0.0 : v;
  return true;
}

inline bool drag_changed_axis(PointDragState& state, double target_x, double target_y) {
  return state.moved && (target_x != state.start_x || target_y != state.start_y);
}

inline float hit_distance(ImVec2 a, ImVec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

}
