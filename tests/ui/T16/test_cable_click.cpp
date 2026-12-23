// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include "../T17/harness.h"

using namespace pmo::ui;
using t17test::WindowRig;

TEST_CASE("T16 clicking a cabled inlet pin keeps Cable Amount and makes no undo step; dragging carries the Amount") {
  WindowRig rig(900, 600, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().set_inspector_open(false);
  rig.settle();
  rig.fit();
  REQUIRE(rig.ed().patch().cables.size() == 2);
  REQUIRE(rig.ed().set_cable_amount(1, 0.25));
  rig.settle();
  rig.history().clear();
  const std::string before = rig.saved();
  REQUIRE(rig.has("patchbay/box/3/port/inlet/left"));
  const Rect pin = rig.rect("patchbay/box/3/port/inlet/left");
  rig.h().click(pin.cx(), pin.cy());
  rig.settle();
  REQUIRE(rig.ed().patch().cables.size() == 2);
  CHECK(rig.ed().patch().cables[1].from.module == 2);
  CHECK(rig.ed().patch().cables[1].from.outlet == "out");
  CHECK(rig.ed().patch().cables[1].to.module == 3);
  CHECK(rig.ed().patch().cables[1].to.inlet == "left");
  CHECK(rig.ed().patch().cables[1].amount == doctest::Approx(0.25));
  CHECK(rig.history().undo_depth() == 0);
  CHECK(rig.history().redo_depth() == 0);
  CHECK(rig.saved() == before);

  REQUIRE(rig.has("patchbay/box/4/port/inlet/in"));
  const Rect target = rig.rect("patchbay/box/4/port/inlet/in");
  rig.h().drag(pin.cx(), pin.cy(), target.cx(), target.cy(), 8);
  rig.settle();
  REQUIRE(rig.ed().patch().cables.size() == 2);
  const pmo::PatchCable& moved = rig.ed().patch().cables[1];
  CHECK(moved.from.module == 2);
  CHECK(moved.from.outlet == "out");
  CHECK(moved.to.module == 4);
  CHECK(moved.to.inlet == "in");
  CHECK(moved.amount == doctest::Approx(0.25));
  CHECK(rig.history().undo_depth() == 1);
}
