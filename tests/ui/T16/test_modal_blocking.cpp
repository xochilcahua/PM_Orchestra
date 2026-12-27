// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "../T17/harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t17test::WindowRig;

namespace {

std::string slurp_path(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void press_at(WindowRig& rig, float x, float y) {
  rig.ui().mouse_move(x, y);
  rig.ui().step();
  rig.ui().mouse_button(0, true);
  rig.ui().step();
  rig.ui().step();
}

void release(WindowRig& rig) {
  rig.ui().mouse_button(0, false);
  rig.ui().step();
  rig.settle();
}

}

TEST_CASE("T16 an open editor blocks the Patch Bay underneath, and the Control Bay closes it and is free") {
  WindowRig rig(900, 600, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  const std::string fixture = slurp_path(std::string(PMO_SOURCE_DIR) + "/tests/window/fixtures/modal_table.json");
  REQUIRE_FALSE(fixture.empty());
  REQUIRE(rig.load_text(fixture));
  REQUIRE(rig.ed().expose(2, "pitch") >= 0);
  rig.app().set_inspector_open(false);
  rig.settle();
  REQUIRE(rig.has("patchbay/box/2/header/editor"));
  rig.h().click("patchbay/box/2/header/editor");
  rig.settle();
  REQUIRE(rig.has("modetable/close"));

  REQUIRE(rig.has("patchbay/box/2/param/pitch/svg"));
  const Rect knob = rig.rect("patchbay/box/2/param/pitch/svg");
  const double pitch_before = rig.ed().find_module(2)->params.at("pitch");
  press_at(rig, knob.cx(), knob.cy());
  rig.ui().mouse_move(knob.cx(), knob.cy() - 20.0f);
  rig.ui().step();
  release(rig);
  CHECK(rig.ed().find_module(2)->params.at("pitch") == doctest::Approx(pitch_before));

  rig.h().tap(ImGuiKey_1);
  rig.settle();
  REQUIRE(rig.app().bay() == Bay::Control);
  CHECK_FALSE(rig.has("modetable/close"));
  REQUIRE(rig.has("controlbay/deck/pitch_bend/bar"));
  const Rect bar = rig.rect("controlbay/deck/pitch_bend/bar");
  press_at(rig, bar.x0 + bar.w() * 0.2f, bar.cy());
  rig.ui().mouse_move(bar.x0 + bar.w() * 0.85f, bar.cy());
  rig.ui().step();
  rig.ui().step();
  CHECK(rig.control().state().deck.dragging_pitch);
  float pitch_value = 0.0f;
  CHECK(rig.controllers().take(pmo::Controller::PitchBend, pitch_value));
  CHECK(pitch_value > 0.0f);
  release(rig);
  CHECK_FALSE(rig.control().state().deck.dragging_pitch);

  const bool has_control = rig.has("controlbay/control/0/svg");
  REQUIRE(has_control);
  const char* target = "controlbay/control/0/svg";
  const Rect ctrl = rig.rect(target);
  const std::map<std::string, double> before = rig.ed().find_module(2)->params;
  press_at(rig, ctrl.cx(), ctrl.cy());
  rig.ui().mouse_move(ctrl.cx(), ctrl.cy() - 20.0f);
  rig.ui().step();
  release(rig);
  CHECK(rig.ed().find_module(2)->params.at("pitch") > before.at("pitch"));
}
