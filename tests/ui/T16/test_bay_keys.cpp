// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/app.h>

#include "../T17/harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t17test::WindowRig;

TEST_CASE("T16 PRESET opens by click and keys, and the bays go round in both directions") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("bypass.json"));
  REQUIRE(rig.app().bay() == Bay::Patch);
  rig.h().click("topbar/bay/seg/2");
  CHECK(rig.app().bay() == Bay::Preset);
  rig.h().tap(ImGuiKey_2);
  CHECK(rig.app().bay() == Bay::Patch);
  rig.h().tap(ImGuiKey_3);
  CHECK(rig.app().bay() == Bay::Preset);
  rig.h().tap(ImGuiKey_Period);
  CHECK(rig.app().bay() == Bay::Control);
  rig.h().tap(ImGuiKey_Period);
  CHECK(rig.app().bay() == Bay::Patch);
  rig.h().tap(ImGuiKey_Period);
  CHECK(rig.app().bay() == Bay::Preset);
  rig.h().tap(ImGuiKey_Comma);
  CHECK(rig.app().bay() == Bay::Patch);
}
