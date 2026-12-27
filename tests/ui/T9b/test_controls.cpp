// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <controlbay/deck.h>
#include <pmo/controllers.h>

#include <cmath>
#include <string>

#include "harness.h"

using namespace pmo::ui;
using namespace t9btest;

namespace {

void build_performance(DeckRig& rig) {
  rig.reset_patch();
  build_five(rig.ed());
  add_audio_out(rig.ed());
  rig.reload();
}

float inner_width(const Rect& bar) { return bar.w() - 2.0f * 1.0f; }

float landed(const Rect& bar, float fraction, bool pitch) {
  const float pixel = std::floor(bar.x0 + bar.w() * fraction);
  const float value = (pixel - bar.x0) / bar.w();
  return pitch ? 2.0f * value - 1.0f : value;
}

void check_fill(const DeckRig& rig, const char* name, bool pitch, float value) {
  const std::string base = std::string("controlbay/deck/") + name;
  REQUIRE(rig.has(base + "/bar"));
  REQUIRE(rig.has(base + "/fill"));
  const Rect bar = rig.rect(base + "/bar");
  const Rect fill = rig.rect(base + "/fill");
  const float iw = inner_width(bar);
  if (pitch) {
    const float cx = bar.x0 + 1.0f + iw * 0.5f;
    if (value >= 0.0f) {
      CHECK(fill.x0 == doctest::Approx(cx).epsilon(0.002));
      CHECK(fill.w() == doctest::Approx(value * iw * 0.5f).epsilon(0.01));
    } else {
      CHECK(fill.x1 == doctest::Approx(cx).epsilon(0.002));
      CHECK(fill.w() == doctest::Approx(-value * iw * 0.5f).epsilon(0.01));
    }
  } else {
    CHECK(fill.x0 == doctest::Approx(bar.x0 + 1.0f).epsilon(0.002));
    CHECK(fill.w() == doctest::Approx(value * iw).epsilon(0.02));
  }
}

}

TEST_CASE("T9b deck follows incoming Pitch Bend, Mod Wheel and Expression without editing the Patch") {
  DeckRig rig(1344, 756);
  build_performance(rig);
  const uint64_t rev = rig.ed().edit_revision();
  const std::string saved = rig.ed().save();
  CHECK(rig.controllers().position(pmo::Controller::PitchBend) == 0.0f);
  CHECK(rig.controllers().position(pmo::Controller::ModWheel) == 0.0f);
  CHECK(rig.controllers().position(pmo::Controller::Expression) == 1.0f);
  check_fill(rig, "pitch_bend", true, 0.0f);
  check_fill(rig, "mod_wheel", false, 0.0f);
  check_fill(rig, "expression", false, 1.0f);

  rig.publish(pmo::Controller::PitchBend, 0.5f);
  rig.publish(pmo::Controller::ModWheel, 0.25f);
  rig.publish(pmo::Controller::Expression, 0.75f);
  rig.settle();
  CHECK(rig.controllers().position(pmo::Controller::PitchBend) == doctest::Approx(0.5f));
  CHECK(rig.controllers().position(pmo::Controller::ModWheel) == doctest::Approx(0.25f));
  CHECK(rig.controllers().position(pmo::Controller::Expression) == doctest::Approx(0.75f));
  check_fill(rig, "pitch_bend", true, 0.5f);
  check_fill(rig, "mod_wheel", false, 0.25f);
  check_fill(rig, "expression", false, 0.75f);
  CHECK(rig.ed().edit_revision() == rev);
  CHECK(rig.ed().save() == saved);

  rig.publish(pmo::Controller::PitchBend, -0.6f);
  rig.publish(pmo::Controller::ModWheel, 1.0f);
  rig.publish(pmo::Controller::Expression, 0.0f);
  rig.settle();
  check_fill(rig, "pitch_bend", true, -0.6f);
  check_fill(rig, "mod_wheel", false, 1.0f);
  check_fill(rig, "expression", false, 0.0f);
  CHECK(rig.ed().edit_revision() == rev);
  CHECK(rig.ed().save() == saved);
}

TEST_CASE("T9b dragging the three deck controls sends through LiveControllers; Pitch Bend springs back and the others hold") {
  DeckRig rig(1344, 756);
  build_performance(rig);
  const uint64_t rev = rig.ed().edit_revision();
  const std::string saved = rig.ed().save();

  const Rect pitch = rig.rect("controlbay/deck/pitch_bend/bar");
  rig.press(pitch.x0 + pitch.w() * 0.8f, pitch.cy());
  auto p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == doctest::Approx(landed(pitch, 0.8f, true)).epsilon(0.001));
  check_fill(rig, "pitch_bend", true, p.value[0]);
  rig.move_to(pitch.x0 + pitch.w() * 0.25f, pitch.cy());
  p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == doctest::Approx(landed(pitch, 0.25f, true)).epsilon(0.001));
  rig.release_button();
  p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == 0.0f);
  CHECK(rig.controllers().position(pmo::Controller::PitchBend) == 0.0f);
  rig.settle();
  check_fill(rig, "pitch_bend", true, 0.0f);

  const Rect mod = rig.rect("controlbay/deck/mod_wheel/bar");
  rig.press(mod.x0 + mod.w() * 0.3f, mod.cy());
  p = rig.pump();
  CHECK(p.changed[1]);
  CHECK(p.value[1] == doctest::Approx(landed(mod, 0.3f, false)).epsilon(0.001));
  rig.move_to(mod.x0 + mod.w() * 0.7f, mod.cy());
  p = rig.pump();
  CHECK(p.changed[1]);
  CHECK(p.value[1] == doctest::Approx(landed(mod, 0.7f, false)).epsilon(0.001));
  rig.release_button();
  p = rig.pump();
  CHECK_FALSE(p.changed[1]);
  CHECK(rig.controllers().position(pmo::Controller::ModWheel) == doctest::Approx(landed(mod, 0.7f, false)).epsilon(0.001));
  rig.settle();
  check_fill(rig, "mod_wheel", false, 0.7f);

  const Rect expr = rig.rect("controlbay/deck/expression/bar");
  rig.press(expr.x0 + expr.w() * 0.2f, expr.cy());
  p = rig.pump();
  CHECK(p.changed[2]);
  CHECK(p.value[2] == doctest::Approx(landed(expr, 0.2f, false)).epsilon(0.001));
  rig.move_to(expr.x0 + expr.w() * 0.9f, expr.cy());
  p = rig.pump();
  CHECK(p.changed[2]);
  CHECK(p.value[2] == doctest::Approx(landed(expr, 0.9f, false)).epsilon(0.001));
  rig.release_button();
  p = rig.pump();
  CHECK_FALSE(p.changed[2]);
  CHECK(rig.controllers().position(pmo::Controller::Expression) == doctest::Approx(landed(expr, 0.9f, false)).epsilon(0.001));
  rig.settle();
  check_fill(rig, "expression", false, 0.9f);

  CHECK(rig.ed().edit_revision() == rev);
  CHECK(rig.ed().save() == saved);
}

TEST_CASE("T9b dragging outside the bar clamps and Pitch Bend still returns to 0 on release") {
  DeckRig rig(800, 500);
  build_performance(rig);
  const Rect pitch = rig.rect("controlbay/deck/pitch_bend/bar");
  rig.press(pitch.x0 + pitch.w() * 0.7f, pitch.cy());
  auto p = rig.pump();
  CHECK(p.changed[0]);
  rig.move_to(pitch.x0 - 80.0f, pitch.cy() - 40.0f);
  p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == -1.0f);
  rig.move_to(pitch.x1 + 80.0f, pitch.cy() + 40.0f);
  p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == 1.0f);
  rig.release_button();
  p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == 0.0f);
  CHECK(rig.controllers().position(pmo::Controller::PitchBend) == 0.0f);
}

TEST_CASE("T9b focus loss mid-drag returns Pitch Bend to 0 and keeps Mod Wheel and Expression") {
  DeckRig rig(1344, 756);
  build_performance(rig);
  const Rect pitch = rig.rect("controlbay/deck/pitch_bend/bar");
  rig.press(pitch.x0 + pitch.w() * 0.9f, pitch.cy());
  auto p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == doctest::Approx(landed(pitch, 0.9f, true)).epsilon(0.001));
  rig.move_to(pitch.x0 + pitch.w() * 0.7f, pitch.cy());
  p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == doctest::Approx(landed(pitch, 0.7f, true)).epsilon(0.001));
  rig.focus_lost();
  p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == 0.0f);
  CHECK_FALSE(rig.view().state().deck.dragging_pitch);
  CHECK(rig.controllers().position(pmo::Controller::PitchBend) == 0.0f);
  rig.focus_gained();
  rig.release_button();
  rig.settle();

  const Rect mod = rig.rect("controlbay/deck/mod_wheel/bar");
  rig.press(mod.x0 + mod.w() * 0.6f, mod.cy());
  p = rig.pump();
  CHECK(p.changed[1]);
  CHECK(p.value[1] == doctest::Approx(landed(mod, 0.6f, false)).epsilon(0.001));
  rig.focus_lost();
  p = rig.pump();
  CHECK_FALSE(p.changed[1]);
  CHECK(rig.controllers().position(pmo::Controller::ModWheel) == doctest::Approx(landed(mod, 0.6f, false)).epsilon(0.001));
  CHECK_FALSE(rig.view().state().deck.dragging_mod);
  rig.focus_gained();
  rig.release_button();

  const Rect expr = rig.rect("controlbay/deck/expression/bar");
  rig.press(expr.x0 + expr.w() * 0.35f, expr.cy());
  p = rig.pump();
  CHECK(p.changed[2]);
  CHECK(p.value[2] == doctest::Approx(landed(expr, 0.35f, false)).epsilon(0.001));
  rig.focus_lost();
  p = rig.pump();
  CHECK_FALSE(p.changed[2]);
  CHECK(rig.controllers().position(pmo::Controller::Expression) == doctest::Approx(landed(expr, 0.35f, false)).epsilon(0.001));
  rig.focus_gained();
  rig.release_button();
}

TEST_CASE("T9b closing or cancelling mid-drag returns Pitch Bend to 0 and keeps the held controls") {
  DeckRig rig(1344, 756);
  build_performance(rig);
  const Rect pitch = rig.rect("controlbay/deck/pitch_bend/bar");
  rig.press(pitch.x0 + pitch.w() * 0.65f, pitch.cy());
  auto p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == doctest::Approx(landed(pitch, 0.65f, true)).epsilon(0.001));
  rig.cancel_drag();
  p = rig.pump();
  CHECK(p.changed[0]);
  CHECK(p.value[0] == 0.0f);
  CHECK_FALSE(rig.view().state().deck.dragging_pitch);
  CHECK(rig.controllers().position(pmo::Controller::PitchBend) == 0.0f);
  rig.release_button();
  rig.settle();

  const Rect mod = rig.rect("controlbay/deck/mod_wheel/bar");
  rig.press(mod.x0 + mod.w() * 0.75f, mod.cy());
  p = rig.pump();
  CHECK(p.changed[1]);
  CHECK(p.value[1] == doctest::Approx(landed(mod, 0.75f, false)).epsilon(0.001));
  rig.cancel_drag();
  p = rig.pump();
  CHECK_FALSE(p.changed[1]);
  CHECK(rig.controllers().position(pmo::Controller::ModWheel) == doctest::Approx(landed(mod, 0.75f, false)).epsilon(0.001));
  CHECK_FALSE(rig.view().state().deck.dragging_mod);
  rig.release_button();

  const Rect expr = rig.rect("controlbay/deck/expression/bar");
  rig.press(expr.x0 + expr.w() * 0.45f, expr.cy());
  p = rig.pump();
  CHECK(p.changed[2]);
  CHECK(p.value[2] == doctest::Approx(landed(expr, 0.45f, false)).epsilon(0.001));
  rig.cancel_drag();
  p = rig.pump();
  CHECK_FALSE(p.changed[2]);
  CHECK(rig.controllers().position(pmo::Controller::Expression) == doctest::Approx(landed(expr, 0.45f, false)).epsilon(0.001));
  CHECK_FALSE(rig.view().state().deck.dragging_expression);
  rig.release_button();
}
