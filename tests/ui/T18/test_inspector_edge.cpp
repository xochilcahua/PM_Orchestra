// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

using namespace t18test;

namespace {

std::vector<std::string> clickable_names(WindowRig& rig) {
  std::vector<std::string> out;
  for (const std::string name :
       {"inspector/handle", "topbar/bay/seg/0", "topbar/bay/seg/1", "topbar/bay/seg/2", "patchbay/zoom_reset", "inspector/tabs_switcher/seg/0", "inspector/tabs_switcher/seg/1",
        "inspector/tabs_switcher/seg/2", "patchbay/starter/synth"})
    if (rig.has(name)) out.push_back(name);
  return out;
}

void check_no_ring_after_click(ThemeMode mode, const std::string& name, chrome::Bay bay) {
  CAPTURE(name);
  WindowRig rig(1280, 800, 1.0f, mode, "#C93B2B");
  rig.app().select_bay(bay);
  rig.settle();
  REQUIRE(rig.has(name));
  const Rect before = rig.rect(name);
  rig.click(before.cx(), before.cy());
  rig.move(640.0f, 780.0f);
  if (rig.has(name)) CHECK_FALSE(ring_around(rig, rig.rect(name)));
}

}

TEST_CASE("T18 a mouse click never leaves a focus ring on the control that was clicked") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    WindowRig names(1280, 800, 1.0f, mode, "#C93B2B");
    for (const std::string& name : clickable_names(names)) check_no_ring_after_click(mode, name, chrome::Bay::Patch);
    for (const char* name : {"file/open", "file/save", "file/save_as", "preset/filter", "preset/card/factory/bell"})
      check_no_ring_after_click(mode, name, chrome::Bay::Preset);
  }
}

TEST_CASE("T18 a mouse click on a knob, a dropdown and an Inspector value leaves no focus ring") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.select_module(id_of(rig, "analog_osc"));
  int tried = 0;
  for (const std::string& name : rig.h().names()) {
    const bool inspector_value = name.starts_with("inspector/param/") && name.ends_with("/value");
    if (!inspector_value) continue;
    const Rect r = rig.rect(name);
    if (r.y1 > 780.0f) continue;
    rig.click(r.cx(), r.cy());
    rig.tap(ImGuiKey_Escape);
    rig.select_module(id_of(rig, "analog_osc"));
    CAPTURE(name);
    if (rig.has(name)) CHECK_FALSE(ring_around(rig, rig.rect(name)));
    ++tried;
  }
  CHECK(tried > 0);
}

TEST_CASE("T18 keyboard focus still shows the ring") {
  WindowRig rig(1280, 800);
  const Rect handle = rig.rect("inspector/handle");
  rig.click(handle.cx(), handle.cy());
  rig.click("inspector/handle");
  CHECK_FALSE(ring_around(rig, rig.rect("inspector/handle")));
  rig.tap(ImGuiKey_RightArrow);
  rig.tap(ImGuiKey_LeftArrow);
  int rings = 0;
  for (const std::string& name : rig.h().names())
    if (ring_around(rig, rig.rect(name))) ++rings;
  CHECK(rings > 0);
}

TEST_CASE("T18 no line runs between the handle and the Inspector") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark})
    for (const int scale : {75, 100, 150, 200})
      for (const bool open : {true, false}) {
        CAPTURE(scale);
        CAPTURE(open);
        WindowRig rig(1280, 800, 1.0f, mode, "#C93B2B");
        rig.app().set_inspector_open(open);
        set_scale(rig, scale);
        const Rect handle = rig.rect("inspector/handle");
        const Color panel = rig.h().theme().colors().color.panel;
        const Color border = rig.h().theme().colors().color.border;
        const int edge = int(std::floor(handle.x1));
        for (int x = edge - 2; x <= edge + 2; ++x) CHECK(rgba_eq(rig.px(x, int(handle.y0 + 6.0f)), panel));
        CHECK(rgba_eq(rig.px(int(handle.x1), int(handle.y0) - 12), border));
      }
}

TEST_CASE("T18 the strip above and below the handle belongs to the canvas") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const Rect handle = rig.rect("inspector/handle");
  const CanvasView before = rig.bay().view();
  rig.wheel(handle.cx(), handle.y0 - 80.0f, 1.0f);
  CHECK(rig.bay().view().pan_y != before.pan_y);
}

TEST_CASE("T18 the Inspector tab row has the same proportions at every UI scale") {
  WindowRig rig(1280, 800);
  const float at_100 = rig.rect("inspector/tabs").h();
  for (const int scale : {75, 150, 200}) {
    set_scale(rig, scale);
    CHECK(rig.rect("inspector/tabs").h() == doctest::Approx(at_100 * float(scale) / 100.0f).epsilon(0.03));
  }
}
