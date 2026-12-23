// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/controllers.h>

#include "harness.h"

using namespace pmo::ui;
using pmo::Controller;
using t17test::WindowRig;

TEST_CASE("T17 window composition: dragging the deck Master is one undo step and Ctrl+Z restores the Engine patch") {
  WindowRig rig(1344, 756);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().select_bay(pmo::ui::chrome::Bay::Control);
  rig.settle();
  REQUIRE(rig.has("controlbay/deck/master/track"));
  const std::string start = rig.saved();
  const double gain0 = rig.ed().find_module(3)->params.at("gain");
  rig.history().clear();
  const Rect track = rig.rect("controlbay/deck/master/track");
  rig.drag(track.x0 + track.w() * 0.25f, track.cy(), track.x0 + track.w() * 0.75f, track.cy(), 12);
  const double gain1 = rig.ed().find_module(3)->params.at("gain");
  CHECK(gain1 != doctest::Approx(gain0));
  CHECK(rig.history().undo_depth() == 1);
  const std::string edited = rig.saved();
  CHECK(edited != start);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().find_module(3)->params.at("gain") == doctest::Approx(gain0));
  CHECK(rig.saved() == start);
  CHECK(rig.history().last_label() == "EDIT MASTER GAIN");
  CHECK(rig.app().state().toast == "UNDO: EDIT MASTER GAIN");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.ed().find_module(3)->params.at("gain") == doctest::Approx(gain1));
  CHECK(rig.saved() == edited);
  CHECK(rig.app().state().toast == "REDO: EDIT MASTER GAIN");
}

TEST_CASE("T17 window composition: deck Limiter is one undo step and Pitch Bend, Mod Wheel and Expression never enter history") {
  WindowRig rig(1344, 756);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().select_bay(pmo::ui::chrome::Bay::Control);
  rig.settle();
  REQUIRE(rig.has("controlbay/deck/limiter"));
  const std::string start = rig.saved();
  const bool limiter0 = rig.ed().patch().settings.safety_limiter;
  rig.history().clear();
  rig.click("controlbay/deck/limiter");
  rig.settle();
  CHECK(rig.ed().patch().settings.safety_limiter != limiter0);
  CHECK(rig.history().undo_depth() == 1);
  const std::string edited = rig.saved();
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().settings.safety_limiter == limiter0);
  CHECK(rig.saved() == start);
  CHECK(rig.history().last_label() == "EDIT SAFETY LIMITER");
  CHECK(rig.app().state().toast == "UNDO: EDIT SAFETY LIMITER");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.ed().patch().settings.safety_limiter != limiter0);
  CHECK(rig.saved() == edited);

  rig.history().clear();
  const uint64_t rev = rig.ed().edit_revision();
  const pmo::Patch before_patch = rig.ed().patch();
  const uint64_t before_depth = rig.history().undo_depth();
  for (const char* name : {"controlbay/deck/pitch_bend/bar", "controlbay/deck/mod_wheel/bar",
                           "controlbay/deck/expression/bar"}) {
    REQUIRE(rig.has(name));
    const Rect bar = rig.rect(name);
    rig.drag(bar.x0 + bar.w() * 0.2f, bar.cy(), bar.x0 + bar.w() * 0.8f, bar.cy(), 8);
    rig.settle();
  }
  const float pitch = rig.controllers().position(Controller::PitchBend);
  const float mod = rig.controllers().position(Controller::ModWheel);
  const float expr = rig.controllers().position(Controller::Expression);
  CHECK(rig.ed().edit_revision() == rev);
  CHECK(rig.saved() == edited);
  CHECK(rig.history().undo_depth() == before_depth);
  CHECK_FALSE(rig.history().can_undo());
  CHECK(rig.ed().patch().settings.safety_limiter == before_patch.settings.safety_limiter);
  CHECK(rig.ed().find_module(3)->params == before_patch.modules[2].params);
  CHECK(std::isfinite(pitch));
  CHECK(std::isfinite(mod));
  CHECK(std::isfinite(expr));
}
