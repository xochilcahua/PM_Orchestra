// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <tad/color_picker.h>
#include <tad/glyph.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t2btest::Harness;
using t2btest::Rect;
using t2btest::check_px;
using t2btest::check_px_near;
using t2btest::count_color;

namespace {

bool hsv_close(float ah, float as, float av, float bh, float bs, float bv) {
  return std::abs(ah - bh) < 0.5f && std::abs(as - bs) < 0.002f && std::abs(av - bv) < 0.002f;
}

}

TEST_CASE("HSV and hex conversion matches the prototype rounding") {
  CHECK(hsv_to_hex(0.0f, 1.0f, 1.0f) == "#FF0000");
  CHECK(hsv_to_hex(60.0f, 1.0f, 1.0f) == "#FFFF00");
  CHECK(hsv_to_hex(120.0f, 1.0f, 1.0f) == "#00FF00");
  CHECK(hsv_to_hex(180.0f, 1.0f, 1.0f) == "#00FFFF");
  CHECK(hsv_to_hex(240.0f, 1.0f, 1.0f) == "#0000FF");
  CHECK(hsv_to_hex(300.0f, 1.0f, 1.0f) == "#FF00FF");
  CHECK(hsv_to_hex(360.0f, 1.0f, 1.0f) == "#FF0000");
  CHECK(hsv_to_hex(30.0f, 1.0f, 1.0f) == "#FF8000");
  CHECK(hsv_to_hex(0.0f, 0.0f, 1.0f) == "#FFFFFF");
  CHECK(hsv_to_hex(0.0f, 0.0f, 0.0f) == "#000000");
  CHECK(hsv_to_hex(0.0f, 0.5f, 0.5f) == "#804040");

  float h = 0, s = 0, v = 0;
  hex_to_hsv("#FF0000", h, s, v);
  CHECK(h == doctest::Approx(0.0f));
  CHECK(s == doctest::Approx(1.0f));
  CHECK(v == doctest::Approx(1.0f));
  hex_to_hsv("#00FF00", h, s, v);
  CHECK(h == doctest::Approx(120.0f));
  hex_to_hsv("#0000FF", h, s, v);
  CHECK(h == doctest::Approx(240.0f));
  hex_to_hsv("#3B6EA5", h, s, v);
  CHECK(h == doctest::Approx(211.132f).epsilon(0.002));
  CHECK(s == doctest::Approx(0.642424f).epsilon(0.002));
  CHECK(v == doctest::Approx(0.647059f).epsilon(0.002));
  CHECK(hsv_to_hex(h, s, v) == "#3B6EA5");
  float dh = 0, ds = 0, dv = 0;
  hex_to_hsv("nope", h, s, v);
  hex_to_hsv("#C93B2B", dh, ds, dv);
  CHECK(hsv_close(h, s, v, dh, ds, dv));

  ColorPickerState st;
  open_color_picker(st, "#3b6ea5");
  CHECK(st.hex == "#3B6EA5");
  CHECK(st.hex_input == "#3B6EA5");
  CHECK(hsv_close(st.h, st.s, st.v, 211.132f, 0.642424f, 0.647059f));
  open_color_picker(st, "zzz");
  CHECK(st.hex == "#C93B2B");
  CHECK_FALSE(st.drag_sv);
  CHECK_FALSE(st.drag_hue);
}

TEST_CASE("color picker draws vertex gradients, swatches, hex input and edits live") {
  Harness h(800, 500);
  const std::vector<std::string> swatches{"#C93B2B", "#3B6EA5", "#1E6B63", "#B56E1E", "#6C3B8E", "#9E2235",
                                          "#2F7D4A", "#C45525", "#2454A4", "#7A5C3E", "#B33951", "#52657A"};
  ColorPickerState cs;
  open_color_picker(cs, "#FF0000");
  h.set_scene([&] {
    draw_color_picker("cp", 40, 40, cs, swatches, h.theme(), h.fonts(), {0, 0, 800, 500});
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("cp"));
  REQUIRE(h.has("cp/sv"));
  REQUIRE(h.has("cp/hue"));
  REQUIRE(h.has("cp/hex"));
  for (int i = 0; i < 12; ++i) REQUIRE(h.has("cp/swatch/" + std::to_string(i)));
  const Rect outer = h.rect("cp");
  const Rect sv = h.rect("cp/sv");
  const Rect hue = h.rect("cp/hue");
  const Rect sw = h.rect("cp/swatch/2");
  const Rect hex = h.rect("cp/hex");
  CHECK(outer.w() == doctest::Approx(224.0));
  CHECK(outer.x0 == doctest::Approx(40.0));
  CHECK(sv.h() == doctest::Approx(112.0));
  CHECK(hue.h() == doctest::Approx(14.0));
  CHECK(sw.w() == doctest::Approx(26.0));
  CHECK(sw.h() == doctest::Approx(22.0));
  CHECK(sv.x0 >= outer.x0);
  CHECK(sv.x1 <= outer.x1);
  CHECK(hue.y0 >= sv.y1);
  CHECK(hex.y1 <= outer.y1);
  check_px(h, int(outer.x0) + 2, int(outer.y0) + 2, c.panel);
  check_px_near(h, int(sv.x0) + 2, int(sv.y0) + 2, parse_color("#FFFFFF"), 12);
  check_px_near(h, int(sv.x1) - 18, int(sv.y0) + 4, parse_color("#FF0000"), 28);
  check_px_near(h, int(sv.x0) + 2, int(sv.y1) - 3, parse_color("#000000"), 14);
  check_px_near(h, int(hue.x0 + hue.w() * 0.25f), int(hue.cy()), parse_color("#80FF00"), 18);
  check_px_near(h, int(hue.x0 + hue.w() * 0.75f), int(hue.cy()), parse_color("#8000FF"), 18);

  h.click(sv.cx(), sv.cy());
  CHECK(cs.hex == "#804040");

  h.click("cp/swatch/2");
  CHECK(cs.hex == "#1E6B63");
  CHECK(count_color(h, {sw.x0 - 2, sw.y0 - 2, sw.x1 + 2, sw.y1 + 2}, c.ink) > 0);

  open_color_picker(cs, "#FF0000");
  h.settle();
  h.click(hue.cx(), hue.cy());
  CHECK(cs.hex == "#00FFFF");

  open_color_picker(cs, "#FF0000");
  h.settle();
  h.ui().drag(sv.x0 + 2, sv.y0 + 2, sv.cx(), sv.cy(), 4);
  CHECK(cs.hex == "#804040");

  open_color_picker(cs, "#C93B2B");
  h.settle();
  h.click("cp/hex");
  h.select_all();
  h.type("1e6b63");
  h.key_tap(ImGuiKey_Enter);
  CHECK(cs.hex == "#1E6B63");
  CHECK(cs.hex_input == "#1E6B63");
  float eh = 0, es = 0, ev = 0;
  hex_to_hsv("#1E6B63", eh, es, ev);
  CHECK(hsv_close(cs.h, cs.s, cs.v, eh, es, ev));

  h.click("cp/hex");
  h.select_all();
  h.type("nope");
  h.key_tap(ImGuiKey_Enter);
  CHECK(cs.hex == "#C93B2B");
  CHECK(cs.hex_input == "#C93B2B");
}

TEST_CASE("color picker uses dark tokens") {
  Harness h(800, 500, 1.0f, pmo::ui::ThemeMode::Dark, "#3B6EA5");
  ColorPickerState cs;
  open_color_picker(cs, "#3B6EA5");
  h.set_scene([&] {
    draw_color_picker("cp", 40, 40, cs, {"#C93B2B", "#3B6EA5"}, h.theme(), h.fonts(), {0, 0, 800, 500});
  });
  h.settle();
  const Rect outer = h.rect("cp");
  check_px(h, int(outer.x0) + 2, int(outer.y0) + 2, h.theme().colors().color.panel);
  check_px(h, int(outer.x0) + 2, int(outer.y0) + 2, parse_color("#20201E"));
}

TEST_CASE("SVG glyph parser maps paths, lines, circles, view boxes, warnings and errors") {
  {
    const GlyphParseResult r = parse_svg_to_glyph(
        R"(<svg viewBox="0 0 240 240"><path d="M 10 10 L 20 20"/><circle cx="30" cy="40" r="5"/></svg>)");
    REQUIRE(r.ok);
    CHECK(r.error.empty());
    CHECK(r.warning.empty());
    CHECK(r.glyph.paths.size() == 1);
    CHECK(r.glyph.paths[0] == "M 10 10 L 20 20");
    CHECK(r.glyph.view_box == std::array<float, 4>{0.0f, 0.0f, 240.0f, 240.0f});
    CHECK(r.glyph.stroke_width == doctest::Approx(1.5f));
    REQUIRE(r.glyph.accent_points.size() == 1);
    CHECK(r.glyph.accent_points[0].x == doctest::Approx(45.0f).epsilon(0.02));
    CHECK(r.glyph.accent_points[0].y == doctest::Approx(53.3f).epsilon(0.02));
    CHECK(r.glyph.accent_points[0].r == doctest::Approx(4.2f).epsilon(0.02));
  }
  {
    const GlyphParseResult r = parse_svg_to_glyph(
        R"(<svg viewBox="10 20 120 100"><path d="M 10 20 L 50 60"/><line x1="20" y1="30" x2="80" y2="90"/><circle cx="60" cy="70" r="8"/></svg>)");
    REQUIRE(r.ok);
    CHECK(r.glyph.view_box == std::array<float, 4>{10.0f, 20.0f, 120.0f, 100.0f});
    REQUIRE(r.glyph.paths.size() == 2);
    CHECK(r.glyph.paths[0] == "M 10 20 L 50 60");
    CHECK(r.glyph.paths[1] == "M 20 30 L 80 90");
    REQUIRE(r.glyph.accent_points.size() == 1);
    CHECK(r.glyph.accent_points[0].x == doctest::Approx(60.0f));
    CHECK(r.glyph.accent_points[0].y == doctest::Approx(70.0f));
    CHECK(r.glyph.accent_points[0].r == doctest::Approx(8.0f));
  }
  {
    const GlyphParseResult r =
        parse_svg_to_glyph(R"(<svg viewBox="0 0 100 100"><line x1="0" y1="0" x2="100" y2="100"/></svg>)");
    REQUIRE(r.ok);
    CHECK(r.glyph.view_box == std::array<float, 4>{0.0f, 0.0f, 240.0f, 240.0f});
    REQUIRE(r.glyph.paths.size() == 1);
    CHECK(r.glyph.paths[0] == "M 20 20 L 220 220");
    CHECK(r.glyph.accent_points.empty());
  }
  {
    const GlyphParseResult r =
        parse_svg_to_glyph(R"(<svg width="120" height="60"><path d="M 0 0 L 1 1"/></svg>)");
    REQUIRE(r.ok);
    CHECK(r.glyph.view_box == std::array<float, 4>{0.0f, 0.0f, 120.0f, 60.0f});
    CHECK(r.glyph.paths[0] == "M 0 0 L 1 1");
  }
  {
    const GlyphParseResult r = parse_svg_to_glyph(
        R"(<svg viewBox="0 0 240 240"><image href="x.png"/><filter/><feGaussianBlur/><linearGradient/><radialGradient/><text>hi</text><path d="M 0 0 L 10 10"/></svg>)");
    REQUIRE(r.ok);
    CHECK(r.warning == "Stripped: bitmaps, filters/blurs, gradients, text");
    CHECK(r.glyph.paths.size() == 1);
  }
  {
    const GlyphParseResult r =
        parse_svg_to_glyph(R"(<svg viewBox="0 0 240 240"><text>x</text><path d="M 0 0 L 1 1"/></svg>)");
    REQUIRE(r.ok);
    CHECK(r.warning == "Stripped: text");
  }
  {
    const GlyphParseResult r = parse_svg_to_glyph("not svg");
    CHECK_FALSE(r.ok);
    CHECK(r.error == "Invalid SVG");
    CHECK(r.warning.empty());
  }
  {
    const GlyphParseResult r = parse_svg_to_glyph(R"(<svg viewBox="0 0 10 10"></svg>)");
    CHECK_FALSE(r.ok);
    CHECK(r.error == "Empty SVG");
    const GlyphParseResult t = parse_svg_to_glyph(R"(<svg viewBox="0 0 10 10"><text>x</text></svg>)");
    CHECK_FALSE(t.ok);
    CHECK(t.error == "Empty SVG");
  }
}

TEST_CASE("parsed glyph renders ink paths and accent points") {
  const GlyphParseResult r = parse_svg_to_glyph(
      R"(<svg viewBox="0 0 120 120"><path d="M 20 60 L 60 20 L 100 60 L 60 100 Z"/><circle cx="60" cy="60" r="8"/></svg>)");
  REQUIRE(r.ok);
  Harness h(160, 160);
  h.set_scene([&] {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw_glyph(dl, r.glyph, 20, 20, 140, 140, to_u32(h.theme().colors().color.ink),
               to_u32(h.theme().colors().color.accent));
  });
  h.settle();
  int ink = 0, accent = 0;
  for (int y = 0; y < 160; ++y)
    for (int x = 0; x < 160; ++x) {
      const pmo::gui::Rgba p = h.px(x, y);
      if (p.r < 90 && p.g < 90 && p.b < 90) ++ink;
      if (p.r > 150 && p.g < 110 && p.b < 100) ++accent;
    }
  CHECK(ink > 30);
  CHECK(accent > 20);
}
