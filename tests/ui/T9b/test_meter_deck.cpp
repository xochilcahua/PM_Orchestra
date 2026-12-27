// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <controlbay/deck.h>
#include <nlohmann/json.hpp>
#include <pmo/controllers.h>
#include <pmo/dsp/safety_limiter.h>
#include <pmo/param_map.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using namespace t9btest;

namespace {

int expected_segments(float peak) {
  if (!(peak > 0.0f)) return 0;
  const double db = 20.0 * std::log10(std::max(double(peak), 1e-9));
  const double frac = std::clamp((db + 60.0) / 66.0, 0.0, 1.0);
  return int(std::lround(frac * 14.0));
}

void check_segment(const DeckRig& rig, const char* row, int idx, Color want) {
  const std::string name = std::string("controlbay/deck/meters/") + row + "/seg/" + std::to_string(idx);
  REQUIRE(rig.has(name));
  const Rect r = rig.rect(name);
  check_px(rig, int(r.x0) + 3, int(r.y0) + 5, want);
}

int count_non_panel(const DeckRig& rig, const Rect& area, Color panel) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(rig.width(), int(std::ceil(area.x1)));
  const int y1 = std::min(rig.height(), int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (!rgba_eq(rig.px(x, y), panel)) ++n;
  return n;
}

void build_with_out(DeckRig& rig) {
  rig.reset_patch();
  build_five(rig.ed());
  add_audio_out(rig.ed());
  rig.reload();
}

}

TEST_CASE("T9b meters show real MeterFeed peaks independently per channel and stay quiet when idle") {
  DeckRig rig(1344, 756);
  build_with_out(rig);
  const ColorTokens& c = rig.theme().colors().color;
  for (int i = 0; i < 14; ++i) {
    check_segment(rig, "out_l", i, c.border_subtle);
    check_segment(rig, "out_r", i, c.border_subtle);
  }
  const uint64_t idle = rig.ui().draw_hash();
  for (int i = 0; i < 30; ++i) {
    rig.step();
    CHECK(rig.ui().draw_hash() == idle);
  }

  rig.feed().publish(0.5f, 0.25f, 0.2f, 0.1f);
  rig.settle();
  const int lit_l = expected_segments(0.5f);
  const int lit_r = expected_segments(0.25f);
  CHECK(lit_l == 11);
  CHECK(lit_r == 10);
  for (int i = 0; i < 14; ++i) {
    const Color want_l = i < lit_l ? c.ink : c.border_subtle;
    const Color want_r = i < lit_r ? c.ink : c.border_subtle;
    check_segment(rig, "out_l", i, want_l);
    check_segment(rig, "out_r", i, want_r);
  }

  rig.feed().publish(1.0f, 0.0f, 0.7f, 0.0f);
  rig.settle();
  const int lit_one = expected_segments(1.0f);
  CHECK(lit_one == 13);
  for (int i = 0; i < 14; ++i) {
    if (i < lit_one && i >= 12)
      check_segment(rig, "out_l", i, c.status_warning);
    else if (i < lit_one)
      check_segment(rig, "out_l", i, c.ink);
    else
      check_segment(rig, "out_l", i, c.border_subtle);
    check_segment(rig, "out_r", i, c.border_subtle);
  }

  rig.feed().clear();
  rig.settle();
  for (int i = 0; i < 14; ++i) {
    check_segment(rig, "out_l", i, c.border_subtle);
    check_segment(rig, "out_r", i, c.border_subtle);
  }
  const uint64_t back = rig.ui().draw_hash();
  CHECK(back == idle);
  for (int i = 0; i < 30; ++i) {
    rig.step();
    CHECK(rig.ui().draw_hash() == back);
  }
}

TEST_CASE("T9b clip latches with the limiter off, clears on click, and the limiter LED uses the real Patch Setting") {
  DeckRig rig(1344, 756);
  build_with_out(rig);
  const ColorTokens& c = rig.theme().colors().color;
  REQUIRE(rig.ed().patch().settings.safety_limiter);
  CHECK_FALSE(rig.view().state().deck.clipped);
  const Rect led = rig.rect("controlbay/deck/limiter_led");
  check_px(rig, int(led.cx()), int(led.cy()), c.border_subtle);

  rig.feed().publish(0.75f, 0.75f, 0.5f, 0.5f);
  rig.settle();
  check_px(rig, int(led.cx()), int(led.cy()), c.border_subtle);
  rig.feed().publish(0.85f, 0.5f, 0.6f, 0.2f);
  rig.settle();
  check_px(rig, int(led.cx()), int(led.cy()), c.status_warning);
  CHECK_FALSE(rig.view().state().deck.clipped);
  REQUIRE(rig.has("controlbay/deck/clip"));
  CHECK(count_non_panel(rig, rig.rect("controlbay/deck/clip"), c.panel) == 0);

  std::vector<Edit> edits;
  rig.ed().on_edit = [&](const Edit& e) { edits.push_back(e); };
  const uint64_t rev = rig.ed().edit_revision();
  rig.click("controlbay/deck/limiter");
  rig.settle();
  CHECK_FALSE(rig.ed().patch().settings.safety_limiter);
  CHECK(rig.ed().edit_revision() > rev);
  REQUIRE_FALSE(edits.empty());
  CHECK(edits.back().kind == Edit::Structure);
  CHECK(edits.back().kind != Edit::Loaded);
  CHECK(edits.back().module == 0);
  CHECK(edits.back().value == 0.0);
  const nlohmann::json saved = nlohmann::json::parse(rig.ed().save());
  CHECK_FALSE(saved["settings"]["safety_limiter"].get<bool>());

  rig.feed().publish(2.0f, 2.0f, 1.0f, 1.0f);
  rig.settle();
  CHECK(rig.view().state().deck.clipped);
  check_px(rig, int(led.cx()), int(led.cy()), c.border_subtle);
  check_segment(rig, "out_l", 13, c.status_error);
  check_segment(rig, "out_r", 13, c.status_error);
  const Rect clip = rig.rect("controlbay/deck/clip");
  CHECK(count_non_panel(rig, clip, c.panel) > 0);

  rig.click("controlbay/deck/clip");
  rig.settle();
  CHECK(rig.view().state().deck.clipped);

  rig.feed().clear();
  rig.settle();
  CHECK(rig.view().state().deck.clipped);
  rig.click("controlbay/deck/clip");
  rig.settle();
  CHECK_FALSE(rig.view().state().deck.clipped);
  CHECK(count_non_panel(rig, clip, c.panel) == 0);

  edits.clear();
  rig.click("controlbay/deck/limiter");
  rig.settle();
  CHECK(rig.ed().patch().settings.safety_limiter);
  REQUIRE_FALSE(edits.empty());
  CHECK(edits.back().kind == Edit::Structure);
  CHECK(edits.back().value == 1.0);
  CHECK_FALSE(rig.view().state().deck.clipped);
  rig.feed().publish(2.0f, 2.0f, 1.0f, 1.0f);
  rig.settle();
  CHECK_FALSE(rig.view().state().deck.clipped);
  check_px(rig, int(led.cx()), int(led.cy()), c.status_warning);
}

TEST_CASE("T9b PatchEditor set_safety_limiter notifies a Structure edit and never replaces the Patch silently") {
  DeckRig rig(800, 500);
  build_with_out(rig);
  std::vector<Edit> edits;
  rig.ed().on_edit = [&](const Edit& e) { edits.push_back(e); };
  const uint64_t rev = rig.ed().edit_revision();
  REQUIRE(rig.ed().set_safety_limiter(false));
  CHECK_FALSE(rig.ed().patch().settings.safety_limiter);
  CHECK(rig.ed().edit_revision() == rev + 1);
  REQUIRE(edits.size() == 1);
  CHECK(edits[0].kind == Edit::Structure);
  CHECK(edits[0].module == 0);
  CHECK(edits[0].param.empty());
  CHECK(edits[0].value == 0.0);
  REQUIRE(rig.ed().set_safety_limiter(true));
  CHECK(rig.ed().patch().settings.safety_limiter);
  REQUIRE(edits.size() == 2);
  CHECK(edits[1].kind == Edit::Structure);
  CHECK(edits[1].value == 1.0);
  for (const Edit& e : edits) CHECK(e.kind != Edit::Loaded);
}

TEST_CASE("T9b Master edits only the first Audio Out gain and draws sensibly with no Audio Out") {
  DeckRig rig(1344, 756);
  rig.reset_patch();
  add_real_module(rig.ed(), "analog_filter");
  const uint32_t out_a = add_audio_out(rig.ed());
  const uint32_t out_b = add_audio_out(rig.ed());
  REQUIRE(rig.ed().set_param(out_b, "gain", -12.0));
  rig.reload();
  REQUIRE(rig.has("controlbay/deck/master"));
  REQUIRE(rig.has("controlbay/deck/master/track"));
  std::vector<Edit> edits;
  rig.ed().on_edit = [&](const Edit& e) { edits.push_back(e); };
  const Rect track = rig.rect("controlbay/deck/master/track");
  rig.click(track.x0 + track.w() * 0.75f, track.cy());
  CHECK(edits.empty());
  rig.drag(track.cx(), track.cy(), track.cx() - track.w() * 0.95f * 0.25f, track.cy());
  rig.settle();
  const double gain_a = rig.ed().find_module(out_a)->params.at("gain");
  const double gain_b = rig.ed().find_module(out_b)->params.at("gain");
  const pmo::ParamInfo& gain = pmo::Registry::global().find("audio_out")->info->params[0];
  const float a_quarter_lower = pmo::slot_from_param(gain, 0.0f) - 0.25f;
  CHECK(gain_a == doctest::Approx(pmo::param_from_slot(gain, a_quarter_lower)).epsilon(0.03));
  CHECK(gain_b == doctest::Approx(-12.0));
  CHECK(std::any_of(edits.begin(), edits.end(), [&](const Edit& e) {
    return e.kind == Edit::Parameter && e.module == out_a && e.param == "gain";
  }));
  CHECK_FALSE(std::any_of(edits.begin(), edits.end(), [&](const Edit& e) {
    return e.kind == Edit::Parameter && e.module == out_b && e.param == "gain";
  }));
  for (const Edit& e : edits) CHECK(e.kind != Edit::Loaded);

  rig.reset_patch();
  add_real_module(rig.ed(), "analog_filter");
  add_real_module(rig.ed(), "envelope");
  rig.reload();
  REQUIRE(find_audio_out(rig.ed()) == 0);
  REQUIRE(rig.has("controlbay/deck/master"));
  REQUIRE(rig.has("controlbay/deck/master/track"));
  REQUIRE(rig.has("controlbay/deck/limiter"));
  REQUIRE(rig.has("controlbay/deck/pitch_bend"));
  REQUIRE(rig.has("controlbay/deck/meters"));
  const uint64_t rev = rig.ed().edit_revision();
  const std::string saved = rig.ed().save();
  edits.clear();
  const Rect no_track = rig.rect("controlbay/deck/master/track");
  rig.drag(no_track.x0 + no_track.w() * 0.2f, no_track.cy(), no_track.x0 + no_track.w() * 0.8f, no_track.cy());
  rig.settle();
  CHECK(rig.ed().edit_revision() == rev);
  CHECK(rig.ed().save() == saved);
  CHECK(edits.empty());
  rig.click("controlbay/deck/limiter");
  rig.settle();
  CHECK_FALSE(rig.ed().patch().settings.safety_limiter);
  REQUIRE_FALSE(edits.empty());
  CHECK(edits.back().kind == Edit::Structure);
}

TEST_CASE("T9b deck uses light and dark theme tokens") {
  for (ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    const char* accent = mode == ThemeMode::Light ? "#C93B2B" : "#3B6EA5";
    DeckRig rig(1344, 756, 1.0f, mode, accent);
    build_with_out(rig);
    const ColorTokens& c = rig.theme().colors().color;
    const PerformanceDeckGeometry g = compute_performance_deck_geometry(rig.layout().deck, true, rig.theme());
    check_px(rig, int(g.header.x0 + 2.0f), int(g.header.y0 + 2.0f), c.module_header_bg);
    check_px(rig, int(g.body.x0 + 3.0f), int(g.body.y0 + 3.0f), c.panel);
    check_px(rig, int(g.master_group.x0), int(g.body.y0 + 1.0f), c.panel);
    const Rect bar = rig.rect("controlbay/deck/expression/bar");
    check_px(rig, int(bar.x0 + 2.0f), int(bar.y0 + 2.0f), c.ink);
    const Rect clip = rig.rect("controlbay/deck/meters/out_l/seg/0");
    check_px(rig, int(clip.x0) + 3, int(clip.y0) + 5, c.border_subtle);
    rig.feed().publish(0.5f, 0.25f, 0.2f, 0.1f);
    rig.settle();
    const Rect seg = rig.rect("controlbay/deck/meters/out_l/seg/0");
    check_px(rig, int(seg.x0) + 3, int(seg.y0) + 5, c.ink);
    CHECK(count_non_panel(rig, rig.rect("controlbay/deck/clip"), c.panel) == 0);
  }
}

TEST_CASE("T9b the limiter light follows the real Safety Limiter: dark below full scale, lit above it") {
  for (const float loud : {0.5f, 0.9f, 0.98f, 1.1f, 2.0f, 8.0f}) {
    pmo::dsp::SafetyLimiter limiter;
    limiter.prepare(48000.0f);
    std::vector<float> l(48000), r(48000);
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = loud * std::sin(float(i) * 0.0601f);
    limiter.process(l.data(), r.data(), int(l.size()));
    MeterLevels levels;
    for (size_t i = l.size() / 2; i < l.size(); ++i) levels.peak[0] = std::max(levels.peak[0], std::fabs(l[i]));
    CAPTURE(loud);
    CHECK(limiter_holds(levels) == (loud > 1.0f));
  }
}

TEST_CASE("T9b the limiter light is a round lamp that explains itself") {
  DeckRig rig(1344, 756);
  build_with_out(rig);
  const Rect led = rig.rect("controlbay/deck/limiter_led");
  const ColorTokens& c = rig.theme().colors().color;
  check_px(rig, int(led.x0), int(led.y0), c.panel);
  check_px(rig, int(led.x1) - 1, int(led.y1) - 1, c.panel);
  CHECK_FALSE(rig.has("controlbay/deck/limiter_tooltip"));
  rig.ui().mouse_move(led.cx(), led.cy());
  rig.settle();
  CHECK(rig.has("controlbay/deck/limiter_tooltip"));
}
