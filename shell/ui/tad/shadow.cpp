// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/shadow.h>

#include <tad/fill.h>

namespace pmo::ui {

gui::Rect shadow_rect(const gui::Rect& body, FlatShadow drop, float scale) {
  const gui::Rect r = fill::snapped(body);
  const float dx = fill::shift(float(drop.dx) * scale);
  const float dy = fill::shift(float(drop.dy) * scale);
  return {r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy};
}

void draw_shadow(ImDrawList* dl, const gui::Rect& body, FlatShadow drop, const Theme& theme, float scale) {
  const gui::Rect r = shadow_rect(body, drop, scale);
  fill::rect(dl, r.x0, r.y0, r.x1, r.y1, theme.colors().color.shadow_offset);
}

void draw_shadow(ImDrawList* dl, const gui::Rect& body, FlatShadow drop, const Theme& theme) {
  draw_shadow(dl, body, drop, theme, theme.scale());
}

}
