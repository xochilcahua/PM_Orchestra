// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <pmo/patch.h>

using namespace t18test;

namespace {

void wheel_h(WindowRig& rig, float x, float y, float h, float v) {
  rig.ui().mouse_move(x, y);
  ImGui::GetIO().AddMouseWheelEvent(h, v);
  rig.settle();
}

}

TEST_CASE("T18 one wheel line moves the canvas 20 pixels in the direction of the fingers") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const CanvasView a = rig.bay().view();
  wheel_h(rig, 500.0f, 700.0f, 0.0f, 5.0f);
  const CanvasView b = rig.bay().view();
  CHECK(b.pan_y - a.pan_y == doctest::Approx(100.0f));
  CHECK(b.pan_x == doctest::Approx(a.pan_x));
  wheel_h(rig, 500.0f, 700.0f, 5.0f, 0.0f);
  const CanvasView c = rig.bay().view();
  CHECK(c.pan_x - b.pan_x == doctest::Approx(100.0f));
  CHECK(c.zoom == doctest::Approx(a.zoom));
}

TEST_CASE("T18 Cmd and swipe zoom by the pixels of the swipe, whichever way ImGui names the key") {
  for (const ImGuiKey mod : {ImGuiMod_Super, ImGuiMod_Ctrl})
    for (const bool mac : {false, true}) {
      WindowRig rig(1280, 800);
      load_synth(rig);
      ImGui::GetIO().ConfigMacOSXBehaviors = mac;
      rig.bay().set_view({0.0f, 0.0f, 1.0f});
      rig.press(mod);
      rig.wheel(500.0f, 700.0f, 1.0f);
      rig.release(mod);
      CHECK(rig.bay().view().zoom == doctest::Approx(std::exp(20.0f * 0.0035f)));
    }
}

TEST_CASE("T18 a pinch zooms at the pointer and stays in the limits") {
  for (const int scale : {100, 150}) {
    WindowRig rig(1280, 800);
    load_synth(rig);
    set_scale(rig, scale);
    rig.bay().set_view({30.0f, 40.0f, 0.8f});
    const CanvasPoint at{420.0f, 360.0f};
    const CanvasPoint world = rig.bay().client_to_world(at);
    rig.v14().pinch(at.x, at.y, 1.25f);
    CHECK(rig.bay().view().zoom == doctest::Approx(1.0f));
    CHECK(rig.bay().world_to_client(world).x == doctest::Approx(at.x).epsilon(0.001));
    CHECK(rig.bay().world_to_client(world).y == doctest::Approx(at.y).epsilon(0.001));
    for (int i = 0; i < 40; ++i) rig.v14().pinch(at.x, at.y, 1.2f);
    CHECK(rig.bay().view().zoom == doctest::Approx(kCanvasZoomMax));
    for (int i = 0; i < 60; ++i) rig.v14().pinch(at.x, at.y, 0.8f);
    CHECK(rig.bay().view().zoom == doctest::Approx(kCanvasZoomMin));
  }
}

TEST_CASE("T18 a pinch does nothing over the Inspector, in the Control Bay, under a dialog or with a bad factor") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const float zoom = rig.bay().view().zoom;
  rig.v14().pinch(1200.0f, 400.0f, 1.3f);
  rig.v14().pinch(400.0f, 10.0f, 1.3f);
  rig.v14().pinch(400.0f, 400.0f, 0.0f);
  rig.v14().pinch(400.0f, 400.0f, std::nanf(""));
  rig.move(400.0f, 400.0f);
  rig.tap(ImGuiKey_Tab);
  rig.v14().pinch(400.0f, 400.0f, 1.3f);
  rig.tap(ImGuiKey_Escape);
  rig.tap(ImGuiKey_1);
  rig.v14().pinch(400.0f, 400.0f, 1.3f);
  CHECK(rig.bay().view().zoom == doctest::Approx(zoom));
}

TEST_CASE("T18 Alt and drag copies the Module and one undo takes the copy away") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  turn_snap_off(rig);
  rig.bay().set_view({0.0f, 0.0f, 0.4f});
  rig.settle();
  const uint32_t osc = id_of(rig, "analog_osc");
  const std::string start = rig.saved();
  const auto original = rig.ed().find_module(osc)->pos;
  const Rect header = rig.rect(box(osc) + "/header/title");
  rig.press(ImGuiMod_Alt);
  rig.drag(header.cx(), header.cy(), header.cx() + 90.0f, header.cy() + 400.0f);
  rig.release(ImGuiMod_Alt);
  rig.settle();
  REQUIRE(rig.ed().patch().modules.size() == 7);
  CHECK(rig.ed().find_module(osc)->pos == original);
  const pmo::PatchModule& copy = rig.ed().patch().modules.back();
  CHECK(copy.type == "analog_osc");
  CHECK(copy.pos[0] == doctest::Approx(original[0] + std::round(90.0 / rig.bay().view().zoom)).epsilon(0.02));
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{copy.id});
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == start);
}

TEST_CASE("T18 Alt and click copies nothing, and Escape takes a dragged copy back") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const uint32_t osc = id_of(rig, "analog_osc");
  const std::string start = rig.saved();
  const Rect header = rig.rect(box(osc) + "/header/title");
  rig.press(ImGuiMod_Alt);
  rig.click(header.cx(), header.cy());
  CHECK(rig.saved() == start);
  rig.ui().mouse_move(header.cx(), header.cy());
  rig.step();
  rig.ui().mouse_button(0, true);
  rig.step();
  rig.ui().mouse_move(header.cx() + 80.0f, header.cy() + 80.0f);
  rig.step();
  rig.step();
  CHECK(rig.ed().patch().modules.size() == 7);
  rig.tap(ImGuiKey_Escape);
  rig.ui().mouse_button(0, false);
  rig.release(ImGuiMod_Alt);
  rig.settle();
  CHECK(rig.saved() == start);
}

TEST_CASE("T18 Space and drag moves the canvas and nothing under the pointer") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const uint32_t vca = id_of(rig, "vca");
  rig.ed().set_density(vca, pmo::ModuleDensity::Expanded);
  rig.settle();
  const std::string knob = knob_of(rig, vca);
  REQUIRE_FALSE(knob.empty());
  const Rect r = rig.rect(knob);
  const std::string start = rig.saved();
  const CanvasView before = rig.bay().view();
  rig.press(ImGuiKey_Space);
  rig.drag(r.cx(), r.cy(), r.cx() + 60.0f, r.cy() - 70.0f);
  rig.release(ImGuiKey_Space);
  CHECK(rig.bay().view().pan_x - before.pan_x == doctest::Approx(60.0f));
  CHECK(rig.bay().view().pan_y - before.pan_y == doctest::Approx(-70.0f));
  CHECK(rig.saved() == start);
}

TEST_CASE("T18 Space after a mouse click does not press the clicked control again") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.click("inspector/handle");
  REQUIRE_FALSE(rig.app().inspector_open());
  rig.move(400.0f, 400.0f);
  rig.tap(ImGuiKey_Space);
  CHECK_FALSE(rig.app().inspector_open());
}

TEST_CASE("T18 Module boxes show working knobs from 48 % zoom up") {
  for (const float zoom : {0.48f, 0.6f, 0.74f, 1.0f, 1.8f}) {
    CAPTURE(zoom);
    WindowRig rig(1280, 800);
    load_synth(rig);
    const uint32_t vca = id_of(rig, "vca");
    rig.bay().set_view({0.0f, 0.0f, zoom});
    rig.bay().reveal_module(vca);
    rig.settle();
    rig.ed().set_density(vca, pmo::ModuleDensity::Expanded);
    rig.settle();
    const std::string knob = knob_of(rig, vca);
    REQUIRE_FALSE(knob.empty());
    const Rect r = rig.rect(knob);
    CHECK(inside(r, rig.rect(box(vca))));
    CHECK(r.w() == doctest::Approx(38.0f * zoom).epsilon(0.1));
    const std::string start = rig.saved();
    rig.drag(r.cx(), r.cy(), r.cx(), r.cy() + 20.0f);
    CHECK(rig.saved() != start);
  }
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.bay().set_view({0.0f, 0.0f, 0.47f});
  rig.settle();
  for (const std::string& name : rig.h().names()) CHECK_FALSE(name.ends_with("/svg"));
}
