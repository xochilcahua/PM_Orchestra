// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/canvas.h>
#include <patchbay/patch_editor.h>
#include <patchbay/patchbay.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::ModuleDensity;
using t4atest::CanvasRig;
using t4atest::Harness;
using t4atest::check_px;
using t4atest::inside;
using t4atest::load_fixture;
using t4atest::overlaps;

namespace {

Rect screen_box(const CanvasBox& b, const CanvasView& view, const Rect& viewport, float scale) {
  return canvas_rect_to_screen(b.world, view, viewport, scale);
}

}

TEST_CASE("T4a geometry: real Patch fixtures lay out real Module boxes and ports") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(load_fixture(ed, "small.json"));
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  REQUIRE(boxes.size() == 3);

  CHECK(boxes[0].module == 1);
  CHECK(boxes[0].type == "vca");
  CHECK(boxes[0].title == "VCA");
  CHECK(boxes[0].density == ModuleDensity::Expanded);
  CHECK(boxes[0].world.x0 == doctest::Approx(60.0f));
  CHECK(boxes[0].world.y0 == doctest::Approx(80.0f));
  CHECK(boxes[0].world.w() == doctest::Approx(176.0f));
  CHECK(boxes[0].world.h() == doctest::Approx(141.5f));

  CHECK(boxes[1].module == 2);
  CHECK(boxes[1].type == "drive");
  CHECK(boxes[1].title == "DRIVE");
  CHECK(boxes[1].world.x0 == doctest::Approx(280.0f));
  CHECK(boxes[1].world.w() == doctest::Approx(260.0f));
  CHECK(boxes[1].world.h() == doctest::Approx(220.5f));
  CHECK(boxes[1].parameters.size() == 4);
  CHECK(boxes[1].parameters[0].id == "drive");
  CHECK(boxes[1].parameters[1].id == "bias");
  CHECK(boxes[1].parameters[2].id == "crush");
  CHECK(boxes[1].parameters[3].id == "level");

  CHECK(boxes[2].module == 3);
  CHECK(boxes[2].type == "audio_out");
  CHECK(boxes[2].title == "AUDIO OUT");
  CHECK(boxes[2].world.w() == doctest::Approx(176.0f));
  CHECK(boxes[2].world.h() == doctest::Approx(157.5f));
  CHECK(boxes[2].inlets.size() == 2);
  CHECK(boxes[2].outlets.empty());
  CHECK(boxes[2].parameters.size() == 1);
  CHECK(boxes[2].parameters[0].id == "gain");

  REQUIRE(boxes[0].inlets.size() == 1);
  REQUIRE(boxes[0].outlets.size() == 1);
  REQUIRE(boxes[0].parameters.size() == 1);
  CHECK(boxes[0].inlets[0].id == "in");
  CHECK(boxes[0].inlets[0].kind == PortKind::Inlet);
  CHECK(boxes[0].inlets[0].center.x == doctest::Approx(60.0f));
  CHECK(boxes[0].inlets[0].center.y == doctest::Approx(120.0f));
  CHECK(boxes[0].outlets[0].id == "out");
  CHECK(boxes[0].outlets[0].kind == PortKind::Outlet);
  CHECK(boxes[0].outlets[0].center.x == doctest::Approx(236.0f));
  CHECK(boxes[0].outlets[0].center.y == doctest::Approx(120.0f));
  CHECK(boxes[0].parameters[0].id == "gain");
  CHECK(boxes[0].parameters[0].kind == PortKind::Parameter);
  CHECK(boxes[0].parameters[0].center.x == doctest::Approx(60.0f));
  CHECK(boxes[0].parameters[0].center.y == doctest::Approx(136.0f));
  CHECK(boxes[0].parameters[0].pin.x0 == doctest::Approx(55.5f));
  CHECK(boxes[0].parameters[0].pin.x1 == doctest::Approx(64.5f));

  REQUIRE(load_fixture(ed, "stress100.json"));
  const std::vector<CanvasBox> stress = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  REQUIRE(stress.size() == 100);
  for (const CanvasBox& b : stress) {
    CHECK(b.density == ModuleDensity::Minimal);
    CHECK(b.world.w() == doctest::Approx(156.0f));
    CHECK(b.world.h() <= 121.01f);
  }
  CHECK(stress[0].type == "vca");
  CHECK(stress[0].world.h() == doctest::Approx(70.0f));
  CHECK(stress[1].type == "filter");
  CHECK(stress[1].world.h() == doctest::Approx(102.0f));
}

TEST_CASE("T4a geometry: hit testing finds boxes, pins and background in screen space") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(load_fixture(ed, "small.json"));
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  const Rect viewport{0.0f, 0.0f, 800.0f, 500.0f};
  const CanvasView view{0.0f, 0.0f, 1.0f};

  const CanvasHit inlet = hit_test_canvas(boxes, view, viewport, 1.0f, {60.0f, 120.0f});
  CHECK(inlet.kind == HitKind::Port);
  CHECK(inlet.module == 1);
  CHECK(inlet.port_kind == PortKind::Inlet);
  CHECK(inlet.port == "in");

  const CanvasHit outlet = hit_test_canvas(boxes, view, viewport, 1.0f, {236.0f, 120.0f});
  CHECK(outlet.kind == HitKind::Port);
  CHECK(outlet.port_kind == PortKind::Outlet);
  CHECK(outlet.port == "out");

  const CanvasHit param = hit_test_canvas(boxes, view, viewport, 1.0f, {60.0f, 136.0f});
  CHECK(param.kind == HitKind::Port);
  CHECK(param.port_kind == PortKind::Parameter);
  CHECK(param.port == "gain");

  const CanvasHit box_hit = hit_test_canvas(boxes, view, viewport, 1.0f, {150.0f, 150.0f});
  CHECK(box_hit.kind == HitKind::Box);
  CHECK(box_hit.module == 1);

  const CanvasHit bg = hit_test_canvas(boxes, view, viewport, 1.0f, {700.0f, 450.0f});
  CHECK(bg.kind == HitKind::Background);

  const CanvasHit out = hit_test_canvas(boxes, view, viewport, 1.0f, {900.0f, 450.0f});
  CHECK(out.kind == HitKind::None);

  CanvasView transformed{37.0f, -12.0f, 0.8f};
  const CanvasPoint p = canvas_to_screen(transformed, viewport, 1.5f, {123.0f, 45.0f});
  const CanvasPoint q = canvas_to_world(transformed, viewport, 1.5f, p);
  CHECK(q.x == doctest::Approx(123.0f));
  CHECK(q.y == doctest::Approx(45.0f));
  const Rect sr = canvas_rect_to_screen(boxes[0].world, transformed, viewport, 1.5f);
  const Rect wr = canvas_rect_to_world(sr, transformed, viewport, 1.5f);
  CHECK(wr.x0 == doctest::Approx(boxes[0].world.x0));
  CHECK(wr.y1 == doctest::Approx(boxes[0].world.y1));
  const CanvasHit scaled = hit_test_canvas(boxes, transformed, viewport, 1.5f,
                                           canvas_to_screen(transformed, viewport, 1.5f, {60.0f, 120.0f}));
  CHECK(scaled.kind == HitKind::Port);
  CHECK(scaled.port == "in");
}

TEST_CASE("T4a view: zoom range, LOD thresholds and prototype fit math") {
  pmo::ensure_builtin_modules();
  CHECK(zoom_level(1.25f) == ZoomLevel::Near);
  CHECK(zoom_level(0.65f) == ZoomLevel::Near);
  CHECK(zoom_level(0.649f) == ZoomLevel::Mid);
  CHECK(zoom_level(0.48f) == ZoomLevel::Mid);
  CHECK(zoom_level(0.479f) == ZoomLevel::Far);
  CHECK(zoom_level(0.32f) == ZoomLevel::Far);

  CanvasView v = clamp_canvas_view({12.0f, -9.0f, 0.01f});
  CHECK(v.pan_x == doctest::Approx(12.0f));
  CHECK(v.pan_y == doctest::Approx(-9.0f));
  CHECK(v.zoom == doctest::Approx(0.32f));
  v = clamp_canvas_view({1.0f, 2.0f, 9.0f});
  CHECK(v.zoom == doctest::Approx(1.85f));

  PatchEditor ed(pmo::Registry::global());
  REQUIRE(load_fixture(ed, "empty.json"));
  const std::vector<CanvasBox> none = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  CanvasView empty_fit = fit_canvas_view(none, {0.0f, 0.0f, 800.0f, 500.0f}, 1.0f);
  CHECK(empty_fit.pan_x == doctest::Approx(0.0f));
  CHECK(empty_fit.pan_y == doctest::Approx(0.0f));
  CHECK(empty_fit.zoom == doctest::Approx(1.0f));

  REQUIRE(load_fixture(ed, "small.json"));
  const std::vector<CanvasBox> small = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  const Rect view800{0.0f, 0.0f, 800.0f, 500.0f};
  const CanvasView sf = fit_canvas_view(small, view800, 1.0f);
  const float expect_zoom = float(std::min((800.0 - 96.0) / 696.0, (500.0 - 96.0) / 169.0));
  CHECK(sf.zoom == doctest::Approx(expect_zoom));
  CHECK(sf.zoom <= 1.25f);
  for (const CanvasBox& b : small) {
    const Rect r = screen_box(b, sf, view800, 1.0f);
    CHECK(r.x0 >= 0.0f);
    CHECK(r.y0 >= 0.0f);
    CHECK(r.x1 <= 800.0f);
    CHECK(r.y1 <= 500.0f);
  }

  REQUIRE(load_fixture(ed, "stress100.json"));
  const std::vector<CanvasBox> stress = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  REQUIRE(stress.size() == 100);
  const CanvasView zf = fit_canvas_view(stress, view800, 1.0f);
  CHECK(zf.zoom >= 0.32f);
  CHECK(zf.zoom <= 1.25f);
  std::vector<Rect> screen_rects;
  for (const CanvasBox& b : stress) {
    const Rect r = screen_box(b, zf, view800, 1.0f);
    CHECK(r.x0 >= 0.0f);
    CHECK(r.y0 >= 0.0f);
    CHECK(r.x1 <= 800.0f);
    CHECK(r.y1 <= 500.0f);
    screen_rects.push_back(r);
  }
  for (size_t i = 0; i < screen_rects.size(); ++i)
    for (size_t j = i + 1; j < screen_rects.size(); ++j) CHECK_FALSE(overlaps(screen_rects[i], screen_rects[j]));

  CanvasBox huge;
  huge.world = {0.0f, 0.0f, 10000.0f, 10000.0f};
  const CanvasView min_fit = fit_canvas_view({huge}, view800, 1.0f);
  CHECK(min_fit.zoom == doctest::Approx(0.32f));
  CanvasBox tiny;
  tiny.world = {0.0f, 0.0f, 1.0f, 1.0f};
  const CanvasView max_fit = fit_canvas_view({tiny}, view800, 1.0f);
  CHECK(max_fit.zoom == doctest::Approx(1.25f));
}

TEST_CASE("T4a empty state: card, text, three starters and zoom pill follow TAD layout and tokens") {
  CHECK(std::string(canvas_empty_description()).find("27 Modules") != std::string::npos);
  CHECK(std::string(canvas_empty_description()).find("29") == std::string::npos);

  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
      INFO("mode " << int(mode) << " " << size.first << "x" << size.second);
      CanvasRig rig("empty.json", size.first, size.second, 1.0f, mode);
      const ColorTokens& col = rig.h().theme().colors().color;
      const float W = float(size.first);
      const float H = float(size.second);
      REQUIRE(rig.h().has("patchbay/canvas"));
      const Rect canvas = rig.h().rect("patchbay/canvas");
      CHECK(canvas.x0 == doctest::Approx(0.0f));
      CHECK(canvas.y0 == doctest::Approx(0.0f));
      CHECK(canvas.x1 == doctest::Approx(W));
      CHECK(canvas.y1 == doctest::Approx(H));

      check_px(rig.h(), 12, 12, col.bg_canvas);
      check_px(rig.h(), 24, 12, col.grid_line);
      check_px(rig.h(), 48, 12, col.grid_line);
      check_px(rig.h(), 96, 12, col.grid_line);
      check_px(rig.h(), 93, 96, col.grid_crosshair);
      check_px(rig.h(), 96, 93, col.grid_crosshair);

      REQUIRE(rig.h().has("patchbay/empty/card"));
      const Rect card = rig.h().rect("patchbay/empty/card");
      CHECK(card.w() == doctest::Approx(460.0f));
      CHECK(card.cx() == doctest::Approx(W * 0.5f));
      CHECK(card.cy() == doctest::Approx(H * 0.5f));
      CHECK(inside(card, canvas));
      const Rect content{card.x0 + 21.0f, card.y0 + 19.0f, card.x1 - 21.0f, card.y1 - 19.0f};

      const Rect title = rig.h().rect("patchbay/empty/title");
      const Rect desc = rig.h().rect("patchbay/empty/desc");
      const Rect starters = rig.h().rect("patchbay/empty/starters");
      const Rect s0 = rig.h().rect("patchbay/starter/synth");
      const Rect s1 = rig.h().rect("patchbay/starter/effect");
      const Rect s2 = rig.h().rect("patchbay/starter/midi");
      CHECK(inside(title, content));
      CHECK(inside(desc, content));
      CHECK(inside(starters, content));
      CHECK(inside(s0, starters));
      CHECK(inside(s1, starters));
      CHECK(inside(s2, starters));
      CHECK_FALSE(overlaps(title, desc));
      CHECK_FALSE(overlaps(desc, starters));
      CHECK(title.x0 == doctest::Approx(content.x0));
      CHECK(desc.x0 == doctest::Approx(content.x0));
      CHECK(starters.x0 == doctest::Approx(content.x0));
      CHECK(s0.w() == doctest::Approx(s1.w()));
      CHECK(s1.w() == doctest::Approx(s2.w()));
      CHECK(s1.x0 - s0.x1 == doctest::Approx(8.0f));
      CHECK(s2.x0 - s1.x1 == doctest::Approx(8.0f));
      CHECK(title.y1 <= desc.y0);
      CHECK(desc.y1 <= starters.y0);
      CHECK(card.y0 < title.y0);
      CHECK(starters.y1 < card.y1);
      CHECK(card.x1 - starters.x1 == doctest::Approx(21.0f));

      check_px(rig.h(), int(card.cx()), int(card.y1 - 8), col.panel);
      check_px(rig.h(), int(s0.cx()), int(s0.y0 + 1), col.button_primary_bg);
      check_px(rig.h(), int(s1.cx()), int(s1.y0 + 1), col.button_secondary_bg);

      REQUIRE(rig.h().has("patchbay/zoom_pill"));
      const Rect pill = rig.h().rect("patchbay/zoom_pill");
      CHECK(pill.x0 == doctest::Approx(14.0f));
      CHECK(pill.y1 == doctest::Approx(H - 12.0f));
      CHECK(pill.h() > 20.0f);
      CHECK(pill.h() < 24.0f);
      const Rect ztext = rig.h().rect("patchbay/zoom_text");
      const Rect zreset = rig.h().rect("patchbay/zoom_reset");
      CHECK(inside(ztext, pill));
      CHECK(inside(zreset, pill));
      CHECK(ztext.x1 < zreset.x0);
      CHECK_FALSE(overlaps(card, pill));
      check_px(rig.h(), int(pill.x0), int(pill.cy()), col.border);
      check_px(rig.h(), int(pill.x0) + 3, int(pill.cy()), col.panel);
    }
  }
}

TEST_CASE("T4a LOD: box styling and visibility follow zoom thresholds") {
  CanvasRig rig("small.json", 800, 500);
  CHECK(rig.bay().zoom_level() == ZoomLevel::Near);
  CHECK(rig.h().has("patchbay/box/1"));
  CHECK(rig.h().has("patchbay/box/1/param/gain"));
  const ColorTokens& light = rig.h().theme().colors().color;
  const Rect box = rig.h().rect("patchbay/box/1");
  CHECK(box.x0 == doctest::Approx(60.0f));
  CHECK(box.y0 == doctest::Approx(80.0f));
  CHECK(box.w() == doctest::Approx(176.0f));
  CHECK(box.h() == doctest::Approx(141.5f));
  check_px(rig.h(), int(box.x0 + 12), int(box.y0 + 10), light.module_header_bg);
  check_px(rig.h(), int(box.x0 + 12), int(box.y0 + 50), light.panel);
  check_px(rig.h(), int(box.x0), int(box.y0 + box.h() * 0.5f), light.border);

  rig.bay().set_view({0.0f, 0.0f, 0.64f});
  rig.h().settle();
  CHECK(rig.bay().zoom_level() == ZoomLevel::Mid);
  CHECK(rig.h().has("patchbay/box/1"));
  const Rect mid = rig.h().rect("patchbay/box/1");
  CHECK(mid.w() == doctest::Approx(176.0f * 0.64f));

  rig.bay().set_view({0.0f, 0.0f, 0.47f});
  rig.h().settle();
  CHECK(rig.bay().zoom_level() == ZoomLevel::Far);
  CHECK(rig.h().has("patchbay/box/1"));

  rig.bay().set_view({0.0f, 0.0f, 0.65f});
  rig.h().settle();
  CHECK(rig.bay().zoom_level() == ZoomLevel::Near);
  CHECK(rig.h().has("patchbay/box/1"));

  Harness dark(800, 500, 1.0f, ThemeMode::Dark);
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(load_fixture(ed, "small.json"));
  PatchBay bay(ed, dark.theme(), dark.fonts());
  dark.set_scene([&] { bay.draw("patchbay", Rect{0.0f, 0.0f, 800.0f, 500.0f}); });
  dark.settle();
  const ColorTokens& dk = dark.theme().colors().color;
  const Rect dbox = dark.rect("patchbay/box/1");
  check_px(dark, int(dbox.x0 + 12), int(dbox.y0 + 10), dk.module_header_bg);
  check_px(dark, int(dbox.x0 + 12), int(dbox.y0 + 50), dk.panel);
}

TEST_CASE("T4a empty state: each starter loads a real built Patch") {
  struct Expect {
    const char* id;
    const char* required;
    const char* forbidden;
  };
  const Expect cases[] = {
      {"synth", "analog_osc", "midi_out"},
      {"effect", "audio_in", "midi_out"},
      {"midi", "note_in", "midi_out"},
  };
  for (const Expect& c : cases) {
    INFO(c.id);
    CanvasRig rig("empty.json", 800, 500);
    REQUIRE(rig.h().has(std::string("patchbay/starter/") + c.id));
    rig.h().click(std::string("patchbay/starter/") + c.id);
    rig.h().settle();
    const pmo::Patch& patch = rig.ed().patch();
    CHECK(patch.modules.size() >= 3);
    CHECK_FALSE(patch.cables.empty());
    bool has_required = false;
    for (const pmo::PatchModule& m : patch.modules) {
      INFO(m.type);
      CHECK(pmo::Registry::global().find(m.type) != nullptr);
      CHECK(m.type != "midi_out");
      CHECK(m.type != "string");
      CHECK(m.type != "t_string");
      if (m.type == c.required) has_required = true;
    }
    CHECK(has_required);
    CHECK_FALSE(rig.h().has("patchbay/empty/card"));
    CHECK(rig.h().has("patchbay/box/1"));
    pmo::Patch round;
    const pmo::LoadResult loaded = pmo::load_patch(rig.ed().save(), pmo::Registry::global(), round);
    CHECK_MESSAGE(loaded.ok, loaded.error);
    CHECK(round.modules.size() == patch.modules.size());
    CHECK(round.cables.size() == patch.cables.size());
  }
}

TEST_CASE("T4a idle redraw: the canvas produces no draw-list changes over 30 idle ticks") {
  CanvasRig rig("small.json", 800, 500);
  uint64_t last = rig.h().ui().draw_hash();
  int changed = 0;
  for (int i = 0; i < 30; ++i) {
    rig.h().step();
    const uint64_t now = rig.h().ui().draw_hash();
    if (now != last) ++changed;
    last = now;
  }
  CHECK(changed == 0);
}
