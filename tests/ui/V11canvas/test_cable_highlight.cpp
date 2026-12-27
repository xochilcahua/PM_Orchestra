// SPDX-License-Identifier: GPL-3.0-or-later
#include "fresh.h"

using namespace t18test;

namespace {

std::string port_row(uint32_t id, const char* kind, const char* port) {
  return box(id) + "/port_row/" + kind + "/" + port;
}

bool close_to(pmo::gui::Rgba a, Color b) {
  return std::abs(int(a.r) - int(b.r)) + std::abs(int(a.g) - int(b.g)) + std::abs(int(a.b) - int(b.b)) < 90;
}

int accent_pixels(WindowRig& rig, const Rect& r) {
  const Color accent = rig.h().theme().colors().color.accent;
  int n = 0;
  for (int y = int(r.y0); y < int(r.y1); ++y)
    for (int x = int(r.x0); x < int(r.x1); ++x) n += close_to(rig.px(x, y), accent) ? 1 : 0;
  return n;
}

Rect label_part(WindowRig& rig, const std::string& row, bool outlet) {
  Rect r = rig.rect(row);
  const float pin = 14.0f * rig.bay().view().zoom;
  (outlet ? r.x1 : r.x0) += outlet ? -pin : pin;
  return r;
}

void hold_cable(WindowRig& rig, CanvasPoint from, CanvasPoint to) {
  rig.move(from.x, from.y);
  rig.ui().mouse_button(0, true);
  rig.step();
  for (int i = 1; i <= 6; ++i) {
    rig.ui().mouse_move(from.x + (to.x - from.x) * float(i) / 6.0f, from.y + (to.y - from.y) * float(i) / 6.0f);
    rig.step();
  }
  rig.step();
}

}

TEST_CASE("V11 while a Cable is dragged over a Module its compatible ports light up, dot and label, and the rest fade") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    FreshRig rig(1280, 800, 1.0f, mode, "#C93B2B");
    load_synth(rig);
    const uint32_t osc = id_of(rig, "analog_osc");
    const uint32_t vca = id_of(rig, "vca");
    rig.bay().set_view({0.0f, 0.0f, 1.0f});
    rig.settle();
    const CanvasPoint out = rig.bay().port_center_screen(osc, PortKind::Outlet, "out");
    const Rect header = rig.rect(box(vca) + "/header");
    const std::string in = port_row(vca, "inlet", "in");
    const std::string gain = port_row(vca, "param", "gain");
    const std::string vca_out = port_row(vca, "outlet", "out");
    rig.click(20.0f, 790.0f);
    CHECK(accent_pixels(rig, label_part(rig, in, false)) == 0);
    hold_cable(rig, out, {header.cx(), header.cy()});
    picture(rig, mode == ThemeMode::Dark ? "A-cable-highlight-dark" : "A-cable-highlight-light");
    CHECK(accent_pixels(rig, label_part(rig, in, false)) > 5);
    CHECK(accent_pixels(rig, label_part(rig, gain, false)) > 5);
    CHECK(accent_pixels(rig, rig.rect(box(vca) + "/port/inlet/in")) > 20);
    CHECK(accent_pixels(rig, rig.rect(vca_out)) == 0);
    const Color ink = rig.h().theme().colors().color.ink;
    const Rect faded = label_part(rig, vca_out, true);
    for (int y = int(faded.y0); y < int(faded.y1); ++y)
      for (int x = int(faded.x0); x < int(faded.x1); ++x) CHECK_FALSE(rgba_eq(rig.px(x, y), ink));
    CHECK_FALSE(rig.has("patchbay/cable_target"));
    rig.ui().mouse_button(0, false);
    rig.settle();
  }
}

TEST_CASE("V11 the port that would connect shows a label that can be read at every zoom") {
  for (const float zoom : {0.32f, 0.5f, 1.0f, 1.6f}) {
    CAPTURE(zoom);
    FreshRig rig(1280, 800);
    load_synth(rig);
    const uint32_t osc = id_of(rig, "analog_osc");
    const uint32_t vca = id_of(rig, "vca");
    rig.bay().set_view({zoom > 1.0f ? -500.0f : 0.0f, 0.0f, zoom});
    rig.settle();
    hold_cable(rig, rig.bay().port_center_screen(osc, PortKind::Outlet, "out"),
               rig.bay().port_center_screen(vca, PortKind::Parameter, "gain"));
    REQUIRE(rig.has("patchbay/cable_target"));
    const Rect tag = rig.rect("patchbay/cable_target");
    CHECK(tag.h() >= 12.0f);
    CHECK(tag.w() >= 24.0f);
    CHECK(accent_pixels(rig, tag) > 50);
    const size_t cables = rig.ed().patch().cables.size();
    rig.ui().mouse_button(0, false);
    rig.settle();
    REQUIRE(rig.ed().patch().cables.size() == cables);
    CHECK(rig.ed().patch().cables.back().from.module == osc);
    CHECK(rig.ed().patch().cables.back().to.param == "gain");
    CHECK_FALSE(rig.has("patchbay/cable_target"));
  }
}
