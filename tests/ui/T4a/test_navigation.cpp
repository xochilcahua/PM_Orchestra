// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/canvas.h>
#include <patchbay/patchbay.h>
#include <pmo/registry.h>
#include <tad/theme.h>

#include <algorithm>
#include <cmath>
#include <set>

#include "harness.h"

using namespace pmo::ui;
using t4atest::CanvasRig;
using t4atest::check_px;

namespace {

int accent_pixels(const t4atest::Harness& h, const Rect& area, Color accent) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(h.width(), int(std::ceil(area.x1)));
  const int y1 = std::min(h.height(), int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (t4atest::rgba_eq(h.px(x, y), accent)) ++n;
  return n;
}

}

TEST_CASE("T4a pan: Space+drag and middle-drag pan the view without moving Modules") {
  CanvasRig rig("small.json", 800, 500);
  REQUIRE(rig.bay().view().pan_x == doctest::Approx(0.0f));
  REQUIRE(rig.bay().view().pan_y == doctest::Approx(0.0f));
  REQUIRE(rig.bay().view().zoom == doctest::Approx(1.0f));

  rig.h().press(ImGuiKey_Space);
  rig.h().drag(700.0f, 400.0f, 620.0f, 460.0f, 0, 10);
  rig.h().release(ImGuiKey_Space);
  rig.h().settle();
  CanvasView v = rig.bay().view();
  CHECK(v.pan_x == doctest::Approx(-80.0f));
  CHECK(v.pan_y == doctest::Approx(60.0f));
  CHECK(v.zoom == doctest::Approx(1.0f));
  CHECK(rig.ed().find_module(1)->pos[0] == doctest::Approx(60.0));
  CHECK(rig.ed().find_module(1)->pos[1] == doctest::Approx(80.0));
  const Rect moved = rig.h().rect("patchbay/box/1");
  CHECK(moved.x0 == doctest::Approx(-20.0f));
  CHECK(moved.y0 == doctest::Approx(140.0f));

  rig.reset_view();
  rig.h().drag(700.0f, 350.0f, 660.0f, 320.0f, 2, 8);
  rig.h().settle();
  v = rig.bay().view();
  CHECK(v.pan_x == doctest::Approx(-40.0f));
  CHECK(v.pan_y == doctest::Approx(-30.0f));
  CHECK(v.zoom == doctest::Approx(1.0f));
  CHECK(rig.ed().find_module(2)->pos[0] == doctest::Approx(280.0));
  CHECK(rig.ed().find_module(2)->pos[1] == doctest::Approx(80.0));

  rig.reset_view();
  rig.h().press(ImGuiMod_Shift);
  rig.h().drag(700.0f, 400.0f, 680.0f, 390.0f, 0, 4);
  rig.h().release(ImGuiMod_Shift);
  rig.h().settle();
  v = rig.bay().view();
  CHECK(v.pan_x == doctest::Approx(0.0f));
  CHECK(v.pan_y == doctest::Approx(0.0f));
}

TEST_CASE("T4a wheel: scroll pans, Ctrl and Cmd zoom about the pointer and clamp") {
  CanvasRig rig("small.json", 800, 500);
  rig.h().wheel(400.0f, 250.0f, 2.0f, 5.0f);
  CanvasView v = rig.bay().view();
  CHECK(v.pan_x == doctest::Approx(40.0f));
  CHECK(v.pan_y == doctest::Approx(100.0f));
  CHECK(v.zoom == doctest::Approx(1.0f));

  rig.reset_view();
  rig.h().press(ImGuiMod_Ctrl);
  rig.h().wheel(400.0f, 250.0f, 0.0f, 0.5f);
  rig.h().release(ImGuiMod_Ctrl);
  rig.h().settle();
  const float ctrl_zoom = std::exp(10.0f * 0.0035f);
  v = rig.bay().view();
  CHECK(v.zoom == doctest::Approx(ctrl_zoom));
  CHECK(v.pan_x == doctest::Approx(400.0f - 400.0f * ctrl_zoom));
  CHECK(v.pan_y == doctest::Approx(250.0f - 250.0f * ctrl_zoom));

  rig.reset_view();
  rig.h().press(ImGuiMod_Super);
  rig.h().wheel(400.0f, 250.0f, 0.0f, 0.5f);
  rig.h().release(ImGuiMod_Super);
  rig.h().settle();
  const float cmd_zoom = std::exp(10.0f * 0.0035f);
  v = rig.bay().view();
  CHECK(v.zoom == doctest::Approx(cmd_zoom));
  CHECK(v.pan_x == doctest::Approx(400.0f - 400.0f * cmd_zoom));
  CHECK(v.pan_y == doctest::Approx(250.0f - 250.0f * cmd_zoom));

  rig.bay().set_view({0.0f, 0.0f, 1.84f});
  rig.h().settle();
  rig.h().press(ImGuiMod_Ctrl);
  rig.h().wheel(400.0f, 250.0f, 0.0f, 40.0f);
  rig.h().release(ImGuiMod_Ctrl);
  rig.h().settle();
  CHECK(rig.bay().view().zoom == doctest::Approx(1.85f));

  rig.bay().set_view({0.0f, 0.0f, 0.33f});
  rig.h().settle();
  rig.h().press(ImGuiMod_Ctrl);
  rig.h().wheel(400.0f, 250.0f, 0.0f, -40.0f);
  rig.h().release(ImGuiMod_Ctrl);
  rig.h().settle();
  CHECK(rig.bay().view().zoom == doctest::Approx(0.32f));
}

TEST_CASE("T4a zoom pill and Home: 1:1 resets, tooltip shows and Home fits all boxes") {
  CanvasRig rig("small.json", 800, 500);
  rig.bay().set_view({100.0f, -40.0f, 1.4f});
  rig.h().settle();
  rig.h().click("patchbay/zoom_reset");
  rig.h().settle();
  CanvasView v = rig.bay().view();
  CHECK(v.pan_x == doctest::Approx(0.0f));
  CHECK(v.pan_y == doctest::Approx(0.0f));
  CHECK(v.zoom == doctest::Approx(1.0f));
  const Rect box = rig.h().rect("patchbay/box/1");
  CHECK(box.x0 == doctest::Approx(60.0f));
  CHECK(box.y0 == doctest::Approx(80.0f));

  const Rect pill = rig.h().rect("patchbay/zoom_pill");
  rig.h().move(pill.cx(), pill.cy());
  REQUIRE(rig.h().has("patchbay/zoom_tooltip"));
  const Rect tip = rig.h().rect("patchbay/zoom_tooltip");
  CHECK(tip.x0 >= 0.0f);
  CHECK(tip.y0 >= 0.0f);
  CHECK(tip.x1 <= 800.0f);
  CHECK(tip.y1 <= 500.0f);
  rig.h().move(400.0f, 250.0f);
  CHECK_FALSE(rig.h().has("patchbay/zoom_tooltip"));

  rig.bay().set_view({200.0f, 150.0f, 1.6f});
  rig.h().settle();
  rig.h().move(400.0f, 250.0f);
  rig.h().tap(ImGuiKey_Home);
  const CanvasView expected = fit_canvas_view(rig.bay().boxes(), Rect{0.0f, 0.0f, 800.0f, 500.0f}, 1.0f);
  v = rig.bay().view();
  CHECK(v.zoom == doctest::Approx(expected.zoom));
  CHECK(v.pan_x == doctest::Approx(expected.pan_x));
  CHECK(v.pan_y == doctest::Approx(expected.pan_y));
  for (const CanvasBox& b : rig.bay().boxes()) {
    const Rect r = rig.h().rect("patchbay/box/" + std::to_string(b.module));
    CHECK(r.x0 >= 0.0f);
    CHECK(r.y0 >= 0.0f);
    CHECK(r.x1 <= 800.0f);
    CHECK(r.y1 <= 500.0f);
  }

  CanvasRig stress("stress100.json", 800, 500);
  stress.h().move(400.0f, 250.0f);
  stress.h().tap(ImGuiKey_Home);
  CHECK(stress.bay().view().zoom >= 0.32f);
  CHECK(stress.bay().view().zoom <= 1.25f);
  for (const CanvasBox& b : stress.bay().boxes()) {
    const Rect r = stress.h().rect("patchbay/box/" + std::to_string(b.module));
    CHECK(r.x0 >= -0.01f);
    CHECK(r.y0 >= -0.01f);
    CHECK(r.x1 <= 800.01f);
    CHECK(r.y1 <= 500.01f);
    CHECK_FALSE(t4atest::overlaps(r, stress.h().rect("patchbay/zoom_pill")));
  }
}

TEST_CASE("T4a marquee: drag selects, Shift adds, clicks select and empty click clears") {
  CanvasRig rig("small.json", 800, 500);
  rig.h().drag(40.0f, 60.0f, 250.0f, 220.0f, 0, 10);
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{1});
  const Rect b1 = rig.h().rect("patchbay/box/1");
  const Color accent = rig.h().theme().colors().color.accent;
  CHECK(accent_pixels(rig.h(), {b1.x0 - 6.0f, b1.y0 - 6.0f, b1.x0 + 3.0f, b1.y0 + 3.0f}, accent) > 0);

  rig.h().press(ImGuiMod_Shift);
  rig.h().drag(260.0f, 60.0f, 560.0f, 300.0f, 0, 10);
  rig.h().release(ImGuiMod_Shift);
  rig.h().settle();
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{1, 2});

  rig.h().drag(560.0f, 60.0f, 780.0f, 300.0f, 0, 10);
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{3});

  rig.h().click(148.0f, 140.0f);
  rig.h().settle();
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{1});

  rig.h().press(ImGuiMod_Shift);
  rig.h().click(400.0f, 140.0f);
  rig.h().settle();
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{1, 2});
  rig.h().click(148.0f, 140.0f);
  rig.h().release(ImGuiMod_Shift);
  rig.h().settle();
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{2});

  rig.h().click(10.0f, 400.0f);
  rig.h().settle();
  CHECK(rig.bay().selected_modules().empty());

  rig.h().move(40.0f, 60.0f);
  rig.h().drag(40.0f, 60.0f, 250.0f, 220.0f, 0, 4);
  CHECK_FALSE(rig.h().has("patchbay/marquee"));
}

TEST_CASE("T4a drag: dragging a selected box header moves selected Modules and rounds positions") {
  CanvasRig rig("small.json", 800, 500);
  rig.bay().set_snap_to_grid(false);
  rig.h().click(148.0f, 140.0f);
  rig.h().settle();
  REQUIRE(rig.bay().selected_modules() == std::set<uint32_t>{1});
  rig.h().drag(148.0f, 93.0f, 188.0f, 123.0f, 0, 10);
  rig.h().settle();
  CHECK(rig.ed().find_module(1)->pos[0] == doctest::Approx(100.0));
  CHECK(rig.ed().find_module(1)->pos[1] == doctest::Approx(110.0));
  CHECK(rig.ed().find_module(2)->pos[0] == doctest::Approx(280.0));
  const Rect moved = rig.h().rect("patchbay/box/1");
  CHECK(moved.x0 == doctest::Approx(100.0f));
  CHECK(moved.y0 == doctest::Approx(110.0f));

  rig.h().press(ImGuiMod_Shift);
  rig.h().click(400.0f, 140.0f);
  rig.h().release(ImGuiMod_Shift);
  rig.h().settle();
  REQUIRE(rig.bay().selected_modules() == std::set<uint32_t>{1, 2});
  rig.h().drag(188.0f, 123.0f, 198.0f, 143.0f, 0, 8);
  rig.h().settle();
  CHECK(rig.ed().find_module(1)->pos[0] == doctest::Approx(110.0));
  CHECK(rig.ed().find_module(1)->pos[1] == doctest::Approx(130.0));
  CHECK(rig.ed().find_module(2)->pos[0] == doctest::Approx(290.0));
  CHECK(rig.ed().find_module(2)->pos[1] == doctest::Approx(100.0));
}
