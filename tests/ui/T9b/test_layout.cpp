// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <controlbay/deck.h>
#include <controlbay/layouts.h>
#include <pmo/patch.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using namespace t9btest;

namespace {

struct Case {
  const char* name;
  void (*build)(PatchEditor&);
  int count;
};

const Case kCases[] = {
    {"empty", build_empty, 0},
    {"one", build_one, 1},
    {"three", build_three, 3},
    {"four", build_four, 4},
    {"five", build_five, 5},
    {"twelve", build_twelve, 12},
    {"twenty", build_twenty, 20},
    {"sixtyfour", build_sixtyfour, 64},
};

ControlBayLayoutKind kind_of(const char* name) {
  const std::string_view n(name);
  if (n == "empty") return ControlBayLayoutKind::Empty;
  if (n == "one") return ControlBayLayoutKind::Minimal;
  if (n == "four") return ControlBayLayoutKind::Macro;
  if (n == "sixtyfour") return ControlBayLayoutKind::Dense;
  return ControlBayLayoutKind::Grid;
}

void check_deck_reservation(DeckRig& rig, const ControlBayLayout& l, bool inspector_open, ControlBayLayoutKind kind) {
  const float s = rig.theme().scale();
  const float pad_y = 19.0f * s;
  const float pad_x = 24.0f * s;
  const float gap = 20.0f * s;
  const float right = (inspector_open ? 320.0f : 52.0f) * s;
  const Rect full{pad_x, l.stage.y0 + pad_y, float(rig.width()) - right, float(rig.height()) - pad_y};
  CHECK(l.kind == kind);
  CHECK(l.inspector_open == inspector_open);
  CHECK(l.deck_boxed == (kind != ControlBayLayoutKind::Empty && kind != ControlBayLayoutKind::Minimal));
  CHECK(l.deck_height > 0.0f);
  CHECK(l.deck_height == doctest::Approx(performance_deck_height(l.deck_boxed, full.w(), rig.theme())));
  CHECK(l.deck.x0 == doctest::Approx(full.x0));
  CHECK(l.deck.x1 == doctest::Approx(full.x1));
  CHECK(l.deck.y1 == doctest::Approx(full.y1));
  CHECK(l.deck.y0 == doctest::Approx(full.y1 - l.deck_height));
  CHECK(l.deck.h() == doctest::Approx(l.deck_height));
  CHECK(l.content.x0 == doctest::Approx(full.x0));
  CHECK(l.content.x1 == doctest::Approx(full.x1));
  CHECK(l.content.y0 == doctest::Approx(full.y0));
  CHECK(l.content.y1 == doctest::Approx(l.deck.y0 - gap));
  CHECK(l.content.h() > 1.0f);
  CHECK_FALSE(overlaps(l.content, l.deck));
  CHECK(inside(l.deck, l.stage));
  CHECK(inside(l.content, l.stage));
  CHECK(l.grid.x0 == doctest::Approx(l.content.x0));
  CHECK(l.grid.x1 == doctest::Approx(l.content.x1));
  CHECK(l.grid.y0 == doctest::Approx(l.content.y0));
  for (const ControlBayItemLayout& item : l.items) {
    if (!l.scrollable) {
      CHECK_FALSE(overlaps(item.cell, l.deck));
      CHECK_FALSE(overlaps(item.slot_rect, l.deck));
    }
    CHECK(item.cell.y0 >= l.content.y0 - 0.01f);
  }
  for (const ControlBayBoxLayout& box : l.boxes) {
    if (!l.scrollable) CHECK_FALSE(overlaps(box.rect, l.deck));
    CHECK(box.rect.y0 >= l.content.y0 - 0.01f);
  }
  for (const ControlBayMinimalColumn& col : l.minimal_columns) CHECK_FALSE(overlaps(col.rect, l.deck));
  if (l.kind == ControlBayLayoutKind::Empty) CHECK_FALSE(overlaps(l.empty_block, l.deck));
  if (l.kind == ControlBayLayoutKind::Minimal) CHECK_FALSE(overlaps(l.glyph.cell, l.deck));
  if (rig.has("controlbay/deck")) {
    check_near(rig.rect("controlbay/deck"), l.deck, 0.05f);
    for (const std::string& name : rig.names()) {
      if (name.rfind("controlbay/deck", 0) != 0) continue;
      const Rect r = rig.rect(name);
      CHECK(r.x0 >= l.deck.x0 - 0.5f);
      CHECK(r.x1 <= l.deck.x1 + 0.5f);
      CHECK(r.y0 >= l.deck.y0 - 0.5f);
      CHECK(r.y1 <= l.deck.y1 + 0.5f);
      if (l.inspector_open && rig.has("inspector")) CHECK_FALSE(overlaps(r, rig.rect("inspector")));
      if (inspector_open && rig.width() == 800) CHECK(r.x1 <= 500.5f);
    }
  }
}

}

TEST_CASE("T9b deck reserves height in every T9a layout at both sizes, Inspector open and closed") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    for (bool inspector_open : {true, false}) {
      INFO("size " << size.first << "x" << size.second << " inspector " << inspector_open);
      DeckRig rig(size.first, size.second);
      rig.app().set_inspector_open(inspector_open);
      rig.settle();
      for (const Case& c : kCases) {
        INFO("case " << c.name);
        rig.reset_patch();
        c.build(rig.ed());
        rig.reload();
        const ControlBayLayout& l = rig.layout();
        CHECK(l.items.size() == size_t(c.count));
        check_deck_reservation(rig, l, inspector_open, kind_of(c.name));
        CHECK(rig.has("controlbay/deck"));
        CHECK(rig.has("controlbay/deck/pitch_bend"));
        CHECK(rig.has("controlbay/deck/mod_wheel"));
        CHECK(rig.has("controlbay/deck/expression"));
        CHECK(rig.has("controlbay/deck/meters"));
        CHECK(rig.has("controlbay/deck/master"));
        CHECK(rig.has("controlbay/deck/limiter"));
        CHECK(rig.has("controlbay/deck/limiter_led"));
      }
    }
  }
}

TEST_CASE("T9b deck geometry follows the prototype box, slim, row and component rectangles") {
  DeckRig wide(1344, 756);
  wide.reset_patch();
  build_five(wide.ed());
  add_audio_out(wide.ed());
  wide.reload();
  const ControlBayLayout& wl = wide.layout();
  REQUIRE(wl.deck_boxed);
  const PerformanceDeckGeometry wg = compute_performance_deck_geometry(wl.deck, wl.deck_boxed, wide.theme());
  CHECK(wg.height == doctest::Approx(wl.deck_height));
  CHECK(wg.box.x0 == doctest::Approx(wl.deck.x0));
  CHECK(wg.box.y0 == doctest::Approx(wl.deck.y0));
  CHECK(wg.box.x1 == doctest::Approx(wl.deck.x1));
  CHECK(wg.box.y1 == doctest::Approx(wl.deck.y1));
  check_near(wg.header, {wl.deck.x0 + 1.0f, wl.deck.y0 + 1.0f, wl.deck.x1 - 1.0f, wl.deck.y0 + 31.0f}, 0.05f);
  check_near(wg.body, {wl.deck.x0 + 1.0f, wl.deck.y0 + 31.0f, wl.deck.x1 - 1.0f, wl.deck.y1 - 1.0f}, 0.05f);
  check_near(wg.content, {wg.body.x0 + 18.0f, wg.body.y0 + 12.0f, wg.body.x1 - 18.0f, wg.body.y1 - 12.0f}, 0.05f);
  CHECK(wg.content.h() == doctest::Approx(36.0f));
  CHECK(wg.controls.w() == doctest::Approx(3.0f * wg.pitch_bend.w() + 32.0f));
  CHECK(wg.pitch_bend.w() >= 120.0f);
  CHECK(wg.controls.x0 == doctest::Approx(wg.content.x0));
  CHECK(wg.master_group.x1 == doctest::Approx(wg.content.x1));
  CHECK(wg.controls.h() == doctest::Approx(30.5f));
  CHECK(wg.meters.w() == doctest::Approx(206.0f));
  CHECK(wg.meters.h() == doctest::Approx(32.0f));
  CHECK(wg.master_group.w() == doctest::Approx(wg.master.w() + 100.0f));
  CHECK(wg.master_group.h() == doctest::Approx(36.0f));
  CHECK(wg.master.w() >= 196.0f);
  CHECK(wg.limiter_group.w() == doctest::Approx(80.0f));
  CHECK(wg.controls.cy() == doctest::Approx(wg.meters.cy()).epsilon(0.001));
  CHECK(wg.controls.cy() == doctest::Approx(wg.master_group.cy()).epsilon(0.001));
  CHECK(wg.controls.x1 <= wg.meters.x0);
  CHECK(wg.meters.x1 <= wg.master_group.x0);
  CHECK(wg.pitch_bend.y0 == doctest::Approx(wg.mod_wheel.y0));
  CHECK(wg.pitch_bend.y0 == doctest::Approx(wg.expression.y0));
  CHECK(wg.pitch_bend.x1 < wg.mod_wheel.x0);
  CHECK(wg.mod_wheel.x1 < wg.expression.x0);
  CHECK(wg.mod_wheel.w() == doctest::Approx(wg.pitch_bend.w()));
  CHECK(wg.expression.w() == doctest::Approx(wg.pitch_bend.w()));
  CHECK(wg.pitch_head.h() == doctest::Approx(13.5f));
  CHECK(wg.pitch_bar.h() == doctest::Approx(12.0f));
  CHECK(wg.pitch_head.y1 <= wg.pitch_bar.y0);
  CHECK(wg.pitch_bar.y1 == doctest::Approx(wg.pitch_bend.y1));
  CHECK(inside(wg.pitch_value, wg.pitch_head));
  CHECK(inside(wg.mod_value, wg.mod_head));
  CHECK(inside(wg.expression_value, wg.expression_head));
  CHECK(wg.meter_l_seg[0].w() == doctest::Approx(7.0f));
  CHECK(wg.meter_l_seg[0].h() == doctest::Approx(10.0f));
  for (int i = 0; i < 14; ++i) {
    CHECK(inside(wg.meter_l_seg[size_t(i)], wg.meter_l_segs));
    CHECK(inside(wg.meter_l_seg[size_t(i)], wg.meter_l));
    CHECK(inside(wg.meter_r_seg[size_t(i)], wg.meter_r_segs));
    if (i > 0) CHECK(wg.meter_l_seg[size_t(i)].x0 == doctest::Approx(wg.meter_l_seg[size_t(i - 1)].x1 + 2.0f));
  }
  CHECK(wg.meter_l.y0 < wg.meter_r.y0);
  CHECK(inside(wg.clip, wg.meter_l));
  CHECK(wg.clip.x0 >= wg.meter_l_segs.x1);
  CHECK(inside(wg.meter_l_label, wg.meter_l));
  CHECK(wg.meter_l_seg[0].w() == doctest::Approx(wg.meter_r_seg[0].w()));
  CHECK(wg.limiter_led.w() == doctest::Approx(8.0f));
  CHECK(wg.limiter_led.h() == doctest::Approx(8.0f));
  CHECK(inside(wg.limiter_led, wg.limiter_group));
  CHECK(inside(wg.limiter_check, wg.limiter_group));
  CHECK(wg.limiter_led.x1 <= wg.limiter_check.x0);

  DeckRig narrow(820, 500);
  narrow.reset_patch();
  build_five(narrow.ed());
  add_audio_out(narrow.ed());
  narrow.reload();
  const ControlBayLayout& nl = narrow.layout();
  REQUIRE(nl.deck_boxed);
  const PerformanceDeckGeometry ng = compute_performance_deck_geometry(nl.deck, nl.deck_boxed, narrow.theme());
  CHECK(nl.deck_height == doctest::Approx(142.5f));
  CHECK(ng.controls.y0 == doctest::Approx(ng.content.y0));
  CHECK(ng.meters.y0 > ng.controls.y1);
  CHECK(ng.master_group.x1 <= ng.content.x1 + 0.05f);
  CHECK(ng.master_group.y0 == doctest::Approx(ng.meters.y0).epsilon(0.2));
  CHECK(ng.master.w() == doctest::Approx(112.0f));
  CHECK(ng.master.w() == doctest::Approx(ng.content.w() - 206.0f - 20.0f - 20.0f - 80.0f));
  CHECK(inside(ng.master_group, ng.content));
  CHECK(inside(ng.controls, ng.content));
  CHECK(inside(ng.meters, ng.content));

  DeckRig slim(1344, 756);
  slim.reset_patch();
  build_one(slim.ed());
  slim.reload();
  const ControlBayLayout& sl = slim.layout();
  REQUIRE_FALSE(sl.deck_boxed);
  const PerformanceDeckGeometry sg = compute_performance_deck_geometry(sl.deck, sl.deck_boxed, slim.theme());
  CHECK(sl.deck_height == doctest::Approx(51.0f));
  CHECK(sg.header.w() == doctest::Approx(0.0f));
  check_near(sg.content, {sl.deck.x0 + 8.0f, sl.deck.y0 + 13.0f, sl.deck.x1 - 8.0f, sl.deck.y1 - 2.0f}, 0.05f);
  CHECK(sg.content.h() == doctest::Approx(36.0f));
  CHECK(sg.controls.cy() == doctest::Approx(sg.master_group.cy()).epsilon(0.001));
  CHECK(sg.master.w() >= 196.0f);

  DeckRig slim_narrow(820, 500);
  slim_narrow.reset_patch();
  build_one(slim_narrow.ed());
  slim_narrow.reload();
  const ControlBayLayout& snl = slim_narrow.layout();
  REQUIRE_FALSE(snl.deck_boxed);
  const PerformanceDeckGeometry sng =
      compute_performance_deck_geometry(snl.deck, snl.deck_boxed, slim_narrow.theme());
  CHECK(snl.deck_height == doctest::Approx(101.5f));
  CHECK(sng.meters.y0 > sng.controls.y1);
  CHECK(sng.master_group.x1 <= sng.content.x1 + 0.05f);
  CHECK(sng.master.w() == doctest::Approx(134.0f));
  CHECK(inside(sng.master_group, sng.content));
}
