// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

using namespace t18test;

namespace {

struct Size {
  int w;
  int h;
};

void check_all_visible(WindowRig& rig) {
  const Rect area = uncovered(rig);
  for (const CanvasBox& b : rig.bay().boxes()) {
    const Rect r = rig.bay().box_rect_screen(b.module);
    CAPTURE(b.title);
    CHECK(inside(r, area));
  }
}

}

TEST_CASE("T18 the start card is centred in the area that nothing covers") {
  for (const Size size : {Size{900, 600}, Size{1280, 800}, Size{1920, 1200}})
    for (const bool open : {true, false}) {
      CAPTURE(size.w);
      CAPTURE(open);
      WindowRig rig(size.w, size.h);
      rig.app().set_inspector_open(open);
      rig.settle();
      const Rect card = rig.rect("patchbay/empty/card");
      const Rect area = uncovered(rig);
      CHECK(inside(card, area));
      CHECK(card.cx() == doctest::Approx(area.cx()).epsilon(0.01));
      for (const char* name : {"patchbay/starter/synth", "patchbay/starter/effect", "patchbay/starter/midi"})
        CHECK_FALSE(overlaps(rig.rect(name), rig.rect("inspector/handle")));
    }
}

TEST_CASE("T18 every start button answers a click at the smallest window") {
  for (const char* name : {"patchbay/starter/synth", "patchbay/starter/effect", "patchbay/starter/midi"}) {
    WindowRig rig(900, 600);
    rig.click(name);
    CHECK_FALSE(rig.ed().patch().modules.empty());
  }
}

TEST_CASE("T18 starters, Home and a toggled Inspector keep every Module in the uncovered area") {
  for (const char* name : {"patchbay/starter/synth", "patchbay/starter/effect", "patchbay/starter/midi"}) {
    WindowRig rig(1280, 800);
    rig.click(name);
    check_all_visible(rig);
    rig.app().set_inspector_open(false);
    rig.settle();
    rig.move(300.0f, 60.0f);
    rig.tap(ImGuiKey_Home);
    check_all_visible(rig);
    rig.app().set_inspector_open(true);
    rig.settle();
    rig.bay().set_view({900.0f, 700.0f, 1.0f});
    rig.tap(ImGuiKey_Home);
    check_all_visible(rig);
  }
}

TEST_CASE("T18 a new Module lands in the uncovered area wherever the pointer is") {
  for (const Size size : {Size{900, 600}, Size{1280, 800}})
    for (const float fx : {0.02f, 0.5f, 0.75f, 0.98f})
      for (const float fy : {0.15f, 0.6f, 0.98f}) {
        CAPTURE(size.w);
        CAPTURE(fx);
        CAPTURE(fy);
        WindowRig rig(size.w, size.h);
        rig.move(float(size.w) * fx, float(size.h) * fy);
        rig.tap(ImGuiKey_Tab);
        REQUIRE(rig.bay().add_module_modal_open());
        rig.type("reverb");
        rig.tap(ImGuiKey_Enter);
        REQUIRE(rig.bay().boxes().size() == 1);
        const Rect r = rig.bay().box_rect_screen(rig.bay().boxes().front().module);
        const Rect area = uncovered(rig);
        CHECK(r.x0 >= area.x0);
        CHECK(r.x1 <= area.x1);
        CHECK(r.y0 >= area.y0);
        CHECK((r.y1 <= area.y1 || r.h() > area.h() - 24.0f));
      }
}

TEST_CASE("T18 a new Module is shown even when the canvas was moved far away") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.bay().set_view({2400.0f, 1800.0f, 1.0f});
  rig.settle();
  rig.move(400.0f, 300.0f);
  rig.tap(ImGuiKey_Tab);
  rig.type("delay");
  rig.tap(ImGuiKey_Enter);
  REQUIRE(rig.bay().boxes().size() == 7);
  CHECK(inside(rig.bay().box_rect_screen(rig.bay().boxes().back().module), uncovered(rig)));
}

TEST_CASE("T18 the handle covers nothing in the Control Bay") {
  for (const Size size : {Size{900, 600}, Size{1280, 800}})
    for (const int scale : {75, 100, 150})
      for (const bool open : {true, false}) {
        CAPTURE(size.w);
        CAPTURE(scale);
        CAPTURE(open);
        WindowRig rig(size.w, size.h);
        load_synth(rig);
        for (const pmo::PatchModule& m : rig.ed().patch().modules)
          for (const pmo::ParamInfo& p : rig.ed().info_of(m.id)->params) rig.ed().expose(m.id, p.id);
        rig.app().set_inspector_open(open);
        rig.click("topbar/bay/seg/0");
        set_scale(rig, scale);
        const Rect handle = grown(rig.rect("inspector/handle"), 2.0f * float(scale) / 100.0f);
        for (const std::string& name : rig.h().names()) {
          if (!name.starts_with("controlbay/") || name == "controlbay/root") continue;
          CAPTURE(name);
          CHECK(rig.rect(name).x1 <= handle.x0 + 0.01f);
        }
      }
}
