// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/app.h>
#include <chrome/switcher.h>

#include "../T17/harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t17test::WindowRig;
using t17test::inside;

TEST_CASE("T16 PRESET stays disabled and shows a comes-later tooltip") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("bypass.json"));
  REQUIRE(rig.app().bay() == Bay::Patch);
  CHECK_FALSE(rig.app().state().preset_enabled);
  REQUIRE(rig.has("topbar/bay/seg/2"));
  const Rect preset = rig.rect("topbar/bay/seg/2");
  rig.h().move(preset.cx(), preset.cy());
  rig.h().settle();
  REQUIRE(rig.has("topbar/preset_tooltip"));
  CHECK(rig.app().state().preset_tooltip.visible);
  CHECK(rig.app().state().preset_tooltip.text == "Preset Bay comes later");
  CHECK(inside(rig.rect("topbar/preset_tooltip"), rig.h().viewport()));

  rig.h().click("topbar/bay/seg/2");
  rig.h().settle();
  CHECK(rig.app().bay() == Bay::Patch);
  CHECK(rig.has("topbar/preset_tooltip"));

  rig.h().move(400.0f, 300.0f);
  rig.h().settle();
  CHECK_FALSE(rig.app().state().preset_tooltip.visible);
  CHECK_FALSE(rig.has("topbar/preset_tooltip"));

  rig.h().tap(ImGuiKey_3);
  CHECK(rig.app().bay() == Bay::Patch);
  rig.h().tap(ImGuiKey_Period);
  CHECK(rig.app().bay() == Bay::Control);
  rig.h().tap(ImGuiKey_Period);
  CHECK(rig.app().bay() == Bay::Patch);
  rig.h().tap(ImGuiKey_Comma);
  CHECK(rig.app().bay() == Bay::Control);
}
