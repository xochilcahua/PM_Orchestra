// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include "../T17/harness.h"

using namespace pmo::ui;
using t17test::WindowRig;

namespace {

void scroll_to(WindowRig& rig, const std::string& name) {
  REQUIRE(rig.has("inspector/scroll"));
  const Rect scroll = rig.rect("inspector/scroll");
  for (int i = 0; i < 80; ++i) {
    REQUIRE_MESSAGE(rig.has(name), name);
    const Rect r = rig.rect(name);
    if (r.y0 >= scroll.y0 && r.y1 <= scroll.y1) return;
    const float mid = 0.5f * (r.y0 + r.y1);
    const float scroll_mid = 0.5f * (scroll.y0 + scroll.y1);
    rig.h().wheel(scroll.cx(), scroll.cy(), mid > scroll_mid ? -1.0f : 1.0f);
  }
  FAIL("could not scroll to " << name);
}

bool inside(const Rect& r, const Rect& outer) {
  return r.x0 >= outer.x0 - 0.5f && r.y0 >= outer.y0 - 0.5f && r.x1 <= outer.x1 + 0.5f &&
         r.y1 <= outer.y1 + 0.5f;
}

void check_reachable(WindowRig& rig, const std::vector<std::string>& names) {
  const Rect scroll = rig.rect("inspector/scroll");
  for (const std::string& name : names) {
    INFO("control " << name);
    scroll_to(rig, name);
    const Rect r = rig.rect(name);
    CHECK_MESSAGE(inside(r, scroll), name);
    CHECK(r.w() > 0.0f);
    CHECK(r.h() > 0.0f);
  }
}

}

TEST_CASE("T16 Inspector at 200% in 800x500 closes, reopens and every Settings and Patch control scrolls into reach") {
  WindowRig rig(800, 500, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.h().theme().set_scale_percent(200);
  rig.h().settle();
  const Rect view{0.0f, 0.0f, 800.0f, 500.0f};
  const Rect inspector = rig.rect("inspector");
  CHECK(inspector.w() == doctest::Approx(560.0f).epsilon(0.01));
  CHECK(inside(inspector, view));
  REQUIRE(rig.has("inspector/handle"));
  const Rect handle = rig.rect("inspector/handle");
  CHECK(inside(handle, view));
  rig.h().click("inspector/handle");
  rig.h().settle();
  CHECK_FALSE(rig.app().inspector_open());
  CHECK(rig.rect("inspector").w() == doctest::Approx(24.0f).epsilon(0.01));
  CHECK_FALSE(rig.has("inspector/body"));
  rig.h().click("inspector/handle");
  rig.h().settle();
  CHECK(rig.app().inspector_open());
  CHECK(rig.rect("inspector").w() == doctest::Approx(560.0f).epsilon(0.01));

  rig.h().click("inspector/tabs_switcher/seg/2");
  rig.h().settle();
  REQUIRE(rig.has("settings/app"));
  check_reachable(rig, {"settings/app/host_mode", "settings/app/host_note", "settings/app/mode/seg/0",
                        "settings/app/mode/seg/1", "settings/app/accent", "settings/app/ui_scale",
                        "settings/app/ui_scale/value", "settings/app/ui_scale/track", "settings/app/mpe",
                        "settings/app/path", "settings/app/folder_button", "settings/app/version"});
  scroll_to(rig, "settings/app/mode/seg/1");
  rig.h().click("settings/app/mode/seg/1");
  rig.h().settle();
  CHECK(rig.h().theme().mode() == ThemeMode::Dark);

  rig.h().click("inspector/tabs_switcher/seg/1");
  rig.h().settle();
  REQUIRE(rig.has("inspector/patch_settings"));
  check_reachable(rig, {"inspector/patch_settings/polyphony", "inspector/patch_settings/mono",
                        "inspector/patch_settings/legato", "inspector/patch_settings/priority",
                        "inspector/patch_settings/glide", "inspector/patch_settings/rate",
                        "inspector/patch_settings/block", "inspector/patch_settings/seed",
                        "inspector/patch_settings/limiter"});
  scroll_to(rig, "inspector/patch_settings/limiter");
  const bool before = rig.ed().patch().settings.safety_limiter;
  rig.h().click("inspector/patch_settings/limiter");
  rig.h().settle();
  CHECK(rig.ed().patch().settings.safety_limiter != before);

  rig.h().tap(ImGuiKey_N);
  CHECK_FALSE(rig.app().inspector_open());
  rig.h().tap(ImGuiKey_N);
  CHECK(rig.app().inspector_open());
}
