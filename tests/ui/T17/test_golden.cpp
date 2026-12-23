// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/gui/golden.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t17test::WindowRig;
using t17test::blend;
using t17test::inside;

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T17_SANITIZED 1
#endif
#endif
#ifndef PMO_T17_SANITIZED
#define PMO_T17_SANITIZED 0
#endif

namespace {

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

int count_color_in(const pmo::gui::Image& img, const Rect& area, Color want) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(img.width, int(std::ceil(area.x1)));
  const int y1 = std::min(img.height, int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (t17test::rgba_eq(img.at(x, y), want)) ++n;
  return n;
}

void build_bypass_page(WindowRig& rig, bool inspector) {
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().set_inspector_open(inspector);
  rig.settle();
  REQUIRE(rig.ed().set_bypass(2, true));
  rig.bay().clear_selection();
  rig.settle();
  rig.fit();
  rig.settle();
}

void golden_shot(const std::string& name, bool inspector, int width, int height, float dpi, ThemeMode mode,
                 const char* accent) {
  WindowRig rig(width, height, dpi, mode, accent);
  build_bypass_page(rig, inspector);
  REQUIRE(rig.has("patchbay/box/2"));
  REQUIRE(rig.has("patchbay/box/2/header/bypass_tag"));
  CHECK(inside(rig.rect("patchbay/box/2"), rig.h().viewport()));
  CHECK(inside(rig.rect("patchbay/box/4"), rig.h().viewport()));
  if (inspector) {
    rig.select_module(2);
    REQUIRE(rig.has("inspector/bypass"));
    REQUIRE(rig.has("inspector/bypass/check"));
    CHECK(inside(rig.rect("inspector/bypass"), rig.rect("inspector")));
    CHECK(inside(rig.rect("inspector/bypass/check"), rig.rect("inspector/bypass")));
    CHECK(rig.has("patchbay/box/2/header/bypass_tag"));
  } else {
    rig.move(770.0f, 480.0f);
    rig.settle();
    const ColorTokens& col = rig.h().theme().colors().color;
    const Color dim = blend(col.cable_audio, col.bg_canvas, 0.25f);
    int dim_pixels = 0;
    const float scale = float(rig.ui().image().width) / float(width);
    for (size_t cable = 0; cable < rig.ed().patch().cables.size(); ++cable) {
      const std::vector<CanvasPoint> pts = rig.bay().cable_points_screen(cable);
      for (size_t i = 1; i < pts.size(); ++i) {
        const CanvasPoint mid{0.5f * (pts[i - 1].x + pts[i].x), 0.5f * (pts[i - 1].y + pts[i].y)};
        const float mx = mid.x * scale;
        const float my = mid.y * scale;
        dim_pixels += count_color_in(rig.ui().image(),
                                     {mx - 2.0f * scale, my - 2.0f * scale, mx + 3.0f * scale, my + 3.0f * scale}, dim);
      }
    }
    CHECK(dim_pixels > 0);
  }
  ensure_evidence();
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  REQUIRE(rig.h().write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto result = pmo::gui::check_golden(rig.ui().image(), golden, diff, 2);
  CHECK_MESSAGE(result.ok, result.message);
}

}

TEST_CASE("T17 goldens: bypassed box and Cables plus the Inspector bypass checkbox in light and one dark sample") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    for (float dpi : {1.0f, 2.0f}) {
      const std::string scale = dpi > 1.5f ? "2x" : "1x";
      golden_shot("patchbay_bypass_light_" + tag + "_" + scale, false, size.first, size.second, dpi,
                  ThemeMode::Light, "#C93B2B");
    }
    golden_shot("patchbay_bypass_inspector_light_" + tag + "_1x", true, size.first, size.second, 1.0f,
                ThemeMode::Light, "#C93B2B");
  }
  golden_shot("patchbay_bypass_dark_800x500_1x", false, 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
}

TEST_CASE("T17 idle redraw: a bypassed Patch Bay has zero draw changes over 30 idle ticks") {
  WindowRig rig(1000, 650);
  build_bypass_page(rig, true);
  rig.select_module(2);
  rig.settle();
  rig.move(980.0f, 630.0f);
  rig.settle();
  const uint64_t hash = rig.ui().draw_hash();
  int changed = 0;
  for (int i = 0; i < 30; ++i) {
    rig.step();
    if (rig.ui().draw_hash() != hash) ++changed;
  }
  CHECK(changed == 0);
}
