// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>

#include <cmath>
#include <cstdlib>
#include <string>

namespace pmog {

inline bool eq(pmo::gui::Rgba a, pmo::gui::Rgba b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

inline int delta(pmo::gui::Rgba a, pmo::gui::Rgba b) {
  int d = std::abs(int(a.r) - int(b.r));
  d = std::max(d, std::abs(int(a.g) - int(b.g)));
  d = std::max(d, std::abs(int(a.b) - int(b.b)));
  return d;
}

inline pmo::gui::Rect expand(pmo::gui::Rect r, float m) { return {r.x0 - m, r.y0 - m, r.x1 + m, r.y1 + m}; }

inline bool getenv_set(const char* n) { const char* v = std::getenv(n); return v && *v && std::string(v) != "0"; }

}
