// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <controlbay/lfo.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <pmo/registry.h>
#include <tad/font.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t10test::check_px;
using t10test::check_rect_near;
using t10test::count_color;
using t10test::Harness;
using t10test::inside;
using t10test::overlaps;

namespace {

float line_h(float size) { return size * 1.35f; }

class LfoRig {
 public:
  LfoRig(int width, int height, Rect box_rect, uint32_t module_ = 2, float knob_size = 46.0f, float dpi = 1.0f,
         ThemeMode mode = ThemeMode::Light, std::string_view accent = "#C93B2B")
      : h(width, height, dpi, mode, accent), ed(pmo::Registry::global()), box(box_rect), module(module_),
        knob(knob_size) {
    const auto r = ed.load(t10test::slurp(t10test::fixture_path("controls.json")));
    REQUIRE_MESSAGE(r.ok, r.error);
    REQUIRE(ed.patch().modules.size() == 3);
    ed.on_edit = [this](const Edit& e) {
      if (e.kind == Edit::Parameter) edits.push_back(e);
    };
    h.set_scene([this] {
      draw_lfo("lfo", box, ed, module, state, h.theme(), h.fonts(), h.viewport(), knob);
    });
    h.settle();
  }

  LfoValues values() const { return read_lfo_values(ed, module); }
  void apply(double shape, double rate, double sync, double division) {
    ed.set_param(module, "shape", shape);
    ed.set_param(module, "rate", rate);
    ed.set_param(module, "sync", sync);
    ed.set_param(module, "division", division);
    h.settle();
  }
  double param(const char* name) const {
    const auto* m = ed.find_module(module);
    REQUIRE(m != nullptr);
    return m->params.at(name);
  }
  void clear() { edits.clear(); }
  bool edited(const char* name) const {
    return std::any_of(edits.begin(), edits.end(), [&](const Edit& e) {
      return e.module == module && e.param == name;
    });
  }
  Rect header_want() const {
    return Rect{box.x0 + 1.0f, box.y0 + 1.0f, box.x1 - 1.0f, box.y0 + 1.0f + 30.0f};
  }

  Harness h;
  PatchEditor ed;
  LfoControlState state;
  Rect box;
  uint32_t module;
  float knob;
  std::vector<Edit> edits;
};

TEST_CASE("T10 LFO reads real module values, lays out Free and Tempo boxes from prototype rectangles") {
  const Rect box{20.0f, 20.0f, 340.0f, 280.0f};
  {
    LfoRig rig(360, 300, box, 2);
    const LfoValues v = rig.values();
    CHECK(v.shape == doctest::Approx(0.0));
    CHECK(v.rate == doctest::Approx(2.5));
    CHECK(v.sync == doctest::Approx(0.0));
    CHECK(v.division == doctest::Approx(10.0));
    rig.apply(0.0, 1.0, 0.0, 10.0);
    rig.clear();

    const Rect header{21.0f, 21.0f, 339.0f, 51.0f};
    const Rect body{21.0f, 51.0f, 339.0f, 279.0f};
    const float content_x0 = 21.0f + 14.0f;
    const float content_x1 = 339.0f - 14.0f;
    const float content_y0 = 51.0f + 12.0f;
    const float content_y1 = 279.0f - 12.0f;
    const float shape_h = 24.0f;
    const float switcher_h = 24.0f;
    const float row_h = (content_y1 - content_y0) - shape_h - switcher_h - 20.0f;
    const Rect row{content_x0, content_y0, content_x1, content_y0 + row_h};
    const Rect shape{content_x0, row.y1 + 10.0f, content_x1, row.y1 + 10.0f + shape_h};
    const Rect switcher{content_x0, shape.y1 + 10.0f, content_x1, shape.y1 + 10.0f + switcher_h};
    check_rect_near(rig.h.rect("lfo"), box);
    check_rect_near(rig.h.rect("lfo/header"), header);
    check_rect_near(rig.h.rect("lfo/body"), body);
    check_rect_near(rig.h.rect("lfo/row"), row);
    check_rect_near(rig.h.rect("lfo/shape"), shape);
    check_rect_near(rig.h.rect("lfo/switcher"), switcher);
    CHECK(rig.h.rect("lfo/switcher/seg/0").w() == doctest::Approx((content_x1 - content_x0) * 0.5f));
    CHECK(rig.h.rect("lfo/switcher/seg/1").x1 == doctest::Approx(content_x1));
    CHECK_FALSE(rig.h.has("lfo/division"));
    CHECK_FALSE(rig.h.has("lfo/division_label"));

    const float lh = line_h(10.0f);
    const float wrap_w = std::max({rig.knob, rig.h.fonts().mono_bold->CalcTextSizeA(10.0f, FLT_MAX, 0.0f, "RATE").x,
                                   std::max(44.0f, rig.h.fonts().mono->CalcTextSizeA(10.0f, FLT_MAX, 0.0f, "1.00 HZ").x)});
    const float wrap_h = rig.knob + 3.0f + lh + 3.0f + lh;
    const float cx = row.cx(), cy = row.cy();
    const Rect knob{cx - wrap_w * 0.5f, cy - wrap_h * 0.5f, cx + wrap_w * 0.5f, cy + wrap_h * 0.5f};
    check_rect_near(rig.h.rect("lfo/rate"), knob);
    const Rect svg{cx - rig.knob * 0.5f, knob.y0, cx + rig.knob * 0.5f, knob.y0 + rig.knob};
    check_rect_near(rig.h.rect("lfo/rate/svg"), svg);
    CHECK(rig.h.has("lfo/rate/label"));
    CHECK(rig.h.has("lfo/rate/readout"));
    CHECK(inside(rig.h.rect("lfo/rate/label"), knob));
    CHECK(inside(rig.h.rect("lfo/rate/readout"), knob));
    for (const char* n : {"lfo", "lfo/header", "lfo/body", "lfo/row", "lfo/shape", "lfo/switcher", "lfo/rate"}) {
      CHECK(inside(rig.h.rect(n), rig.h.viewport()));
    }
    for (const char* n : {"lfo/row", "lfo/shape", "lfo/switcher", "lfo/rate"}) {
      CHECK(inside(rig.h.rect(n), rig.h.rect("lfo/body")));
    }
    CHECK_FALSE(overlaps(rig.h.rect("lfo/rate"), rig.h.rect("lfo/shape")));
    CHECK_FALSE(overlaps(rig.h.rect("lfo/shape"), rig.h.rect("lfo/switcher")));
  }
  {
    LfoRig rig(360, 300, box, 3);
    const LfoValues v = rig.values();
    CHECK(v.shape == doctest::Approx(3.0));
    CHECK(v.rate == doctest::Approx(1.0));
    CHECK(v.sync == doctest::Approx(1.0));
    CHECK(v.division == doctest::Approx(13.0));
    rig.apply(3.0, 1.0, 1.0, 13.0);
    rig.clear();

    CHECK_FALSE(rig.h.has("lfo/rate"));
    REQUIRE(rig.h.has("lfo/division"));
    REQUIRE(rig.h.has("lfo/division_label"));
    const Rect row{35.0f, 63.0f, 325.0f, 199.0f};
    const float label_h = line_h(11.0f);
    const float block_h = label_h + 4.0f + 24.0f;
    const float block_y = row.y0 + (row.h() - block_h) * 0.5f;
    const Rect label{row.x0, block_y, row.x1, block_y + label_h};
    const Rect division{row.x0, label.y1 + 4.0f, row.x1, label.y1 + 4.0f + 24.0f};
    check_rect_near(rig.h.rect("lfo/division_label"), label);
    check_rect_near(rig.h.rect("lfo/division"), division);
    CHECK(inside(division, rig.h.rect("lfo/row")));
    CHECK(rig.h.rect("lfo/shape").y0 == doctest::Approx(209.0f));
    CHECK(rig.h.rect("lfo/switcher").y0 == doctest::Approx(243.0f));
  }
}

TEST_CASE("T10 LFO token colours in light and dark match the theme") {
  const Rect box{20.0f, 20.0f, 340.0f, 280.0f};
  for (ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    const char* accent = mode == ThemeMode::Light ? "#C93B2B" : "#3B6EA5";
    LfoRig rig(360, 300, box, 2, 46.0f, 1.0f, mode, accent);
    rig.apply(0.0, 1.0, 0.0, 10.0);
    const auto& c = rig.h.theme().colors().color;
    check_px(rig.h, 25, 25, c.module_header_bg);
    check_px(rig.h, 25, 100, c.panel);
    check_px(rig.h, 20, 100, c.border);
    const Rect shape = rig.h.rect("lfo/shape");
    check_px(rig.h, int(shape.x0) + 2, int(shape.y0) + 2, c.panel);
    const Rect s0 = rig.h.rect("lfo/switcher/seg/0");
    const Rect s1 = rig.h.rect("lfo/switcher/seg/1");
    check_px(rig.h, int(s0.cx()), int(s0.y0) + 3, c.button_primary_bg);
    check_px(rig.h, int(s1.cx()), int(s1.y0) + 3, c.button_secondary_bg);
    CHECK(count_color(rig.h, rig.h.rect("lfo/header"), c.module_header_text) > 0);
  }
}

TEST_CASE("T10 LFO rate knob binding, Shift fine, reset, typed value and edits") {
  const Rect box{20.0f, 20.0f, 340.0f, 280.0f};
  LfoRig rig(360, 300, box, 2);
  rig.apply(0.0, 1.0, 0.0, 10.0);
  rig.clear();
  const Rect svg = rig.h.rect("lfo/rate/svg");
  const float cx = svg.cx(), cy = svg.cy();

  rig.h.drag(cx, cy, cx, cy - 50.0f);
  CHECK(rig.param("rate") == doctest::Approx(10.0));
  CHECK(rig.edited("rate"));
  rig.apply(0.0, 1.0, 0.0, 10.0);
  rig.clear();
  rig.h.shift_down();
  rig.h.drag(cx, cy, cx, cy - 50.0f);
  rig.h.shift_up();
  CHECK(rig.param("rate") == doctest::Approx(1.58489));
  CHECK(rig.edited("rate"));

  rig.apply(0.0, 1.0, 0.0, 10.0);
  rig.h.click(cx, cy);
  rig.h.click(cx, cy);
  CHECK(rig.param("rate") == doctest::Approx(1.0));

  rig.h.drag(cx, cy, cx, cy - 50.0f);
  REQUIRE(rig.param("rate") == doctest::Approx(10.0));
  rig.h.move(cx, cy);
  rig.h.key_tap(ImGuiKey_Backspace);
  CHECK(rig.param("rate") == doctest::Approx(1.0));

  rig.h.click("lfo/rate/readout");
  REQUIRE(rig.h.has("lfo/rate/edit"));
  rig.h.type("20 hz");
  rig.h.key_tap(ImGuiKey_Enter);
  CHECK(rig.param("rate") == doctest::Approx(20.0));
  CHECK_FALSE(rig.h.has("lfo/rate/edit"));
  CHECK(rig.edited("rate"));

  rig.h.click("lfo/rate/readout");
  REQUIRE(rig.h.has("lfo/rate/edit"));
  rig.h.type("1000");
  rig.h.key_tap(ImGuiKey_Enter);
  CHECK(rig.param("rate") == doctest::Approx(20.0));
  rig.h.key_tap(ImGuiKey_Escape);
  CHECK(rig.param("rate") == doctest::Approx(20.0));
}

TEST_CASE("T10 LFO Shape, Division and Free/Tempo bind to real Choice indices") {
  const Rect box{20.0f, 20.0f, 340.0f, 280.0f};
  LfoRig rig(360, 300, box, 2);
  rig.apply(0.0, 1.0, 0.0, 10.0);
  rig.clear();

  rig.h.click("lfo/shape");
  REQUIRE(rig.state.shape.open);
  REQUIRE(rig.h.has("lfo/shape/popup"));
  for (int i = 0; i < 6; ++i) CHECK(rig.h.has("lfo/shape/option/" + std::to_string(i)));
  CHECK_FALSE(rig.h.has("lfo/shape/option/6"));
  const Rect opt5 = rig.h.rect("lfo/shape/option/5");
  CHECK(inside(opt5, rig.h.viewport()));
  int icon_pixels = 0;
  const Color panel = rig.h.theme().colors().color.panel;
  for (int y = int(opt5.y0) + 4; y < int(opt5.y1) - 4; ++y)
    for (int x = int(opt5.x0) + 4; x < int(opt5.x0) + 22; ++x)
      if (!t10test::rgba_eq(rig.h.px(x, y), panel)) ++icon_pixels;
  CHECK(icon_pixels > 0);
  rig.h.click("lfo/shape/option/4");
  CHECK(rig.param("shape") == doctest::Approx(4.0));
  CHECK(rig.edited("shape"));
  CHECK_FALSE(rig.state.shape.open);

  rig.h.click("lfo/switcher/seg/1");
  CHECK(rig.param("sync") == doctest::Approx(1.0));
  CHECK(rig.edited("sync"));
  CHECK_FALSE(rig.h.has("lfo/rate"));
  REQUIRE(rig.h.has("lfo/division"));
  rig.h.click("lfo/division");
  REQUIRE(rig.state.division.open);
  REQUIRE(rig.h.has("lfo/division/popup"));
  REQUIRE(rig.h.has("lfo/division/option/10"));
  rig.h.key_tap(ImGuiKey_DownArrow);
  rig.h.key_tap(ImGuiKey_DownArrow);
  rig.h.key_tap(ImGuiKey_DownArrow);
  REQUIRE(rig.h.has("lfo/division/option/13"));
  rig.h.click("lfo/division/option/13");
  CHECK(rig.param("division") == doctest::Approx(13.0));
  CHECK(rig.edited("division"));
  CHECK_FALSE(rig.state.division.open);
  CHECK(inside(rig.h.rect("lfo/division"), rig.h.rect("lfo/row")));

  rig.h.click("lfo/switcher/seg/0");
  CHECK(rig.param("sync") == doctest::Approx(0.0));
  CHECK(rig.h.has("lfo/rate"));
  CHECK_FALSE(rig.h.has("lfo/division"));
  CHECK_FALSE(rig.h.has("lfo/division_label"));

  rig.apply(0.0, 1.0, 1.0, 10.0);
  rig.h.click("lfo/division");
  REQUIRE(rig.state.division.open);
  REQUIRE(rig.h.has("lfo/division/option/10"));
  rig.h.click("lfo/division/option/10");
  CHECK(rig.param("division") == doctest::Approx(10.0));
}

TEST_CASE("T10 LFO idle redraw is zero and non-LFO modules draw nothing") {
  const Rect box{20.0f, 20.0f, 340.0f, 280.0f};
  LfoRig rig(360, 300, box, 2);
  rig.apply(0.0, 1.0, 0.0, 10.0);
  rig.h.move(2.0f, 2.0f);
  uint64_t last = rig.h.ui().draw_hash();
  int changed = 0;
  for (int i = 0; i < 30; ++i) {
    rig.h.step();
    const uint64_t now = rig.h.ui().draw_hash();
    if (now != last) ++changed;
    last = now;
  }
  CHECK(changed == 0);

  Harness h(360, 300);
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(ed.load(t10test::slurp(t10test::fixture_path("controls.json"))).ok);
  LfoControlState s1, s2, s3;
  bool ok1 = false, ok2 = false, ok3 = false;
  h.set_scene([&] {
    ok1 = draw_lfo("good", box, ed, 2, s1, h.theme(), h.fonts(), h.viewport());
    ok2 = draw_lfo("wrong", box, ed, 1, s2, h.theme(), h.fonts(), h.viewport());
    ok3 = draw_lfo("missing", box, ed, 999, s3, h.theme(), h.fonts(), h.viewport());
  });
  h.settle();
  CHECK(ok1);
  CHECK_FALSE(ok2);
  CHECK_FALSE(ok3);
  CHECK(h.has("good"));
  CHECK_FALSE(h.has("wrong"));
  CHECK_FALSE(h.has("missing"));
}

}
