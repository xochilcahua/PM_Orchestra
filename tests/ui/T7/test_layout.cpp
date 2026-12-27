// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <inspector/inspector.h>
#include <inspector/params_tab.h>
#include <tad/tokens.h>

#include <algorithm>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t7test::Rig;
using t7test::check_px;
using t7test::check_rect_near;
using t7test::inside;
using t7test::line_h;
using t7test::overlaps;

namespace {

int count_near(const Rig& rig, const Rect& area, Color want, int tol) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(rig.width(), int(std::ceil(area.x1)));
  const int y1 = std::min(rig.height(), int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const t7test::Rgba p = rig.px(x, y);
      if (std::abs(int(p.r) - int(want.r)) <= tol && std::abs(int(p.g) - int(want.g)) <= tol &&
          std::abs(int(p.b) - int(want.b)) <= tol)
        ++n;
    }
  return n;
}

bool is_content_name(const std::string& name) {
  return name.rfind("inspector/param/", 0) == 0 || name.rfind("inspector/control/", 0) == 0 ||
         name == "inspector/heading" || name == "inspector/expose_row" || name == "inspector/expose" ||
         name == "inspector/expose/box" || name == "inspector/open_editor" || name == "inspector/empty" ||
         name == "inspector/params_empty" || name == "inspector/control/heading" ||
         name == "inspector/control_empty" || name == "inspector/control/remove" || name == "inspector/cable/from" ||
         name == "inspector/cable/to" || name == "inspector/cable_amount" ||
         name.rfind("inspector/cable_amount/", 0) == 0 || name == "inspector/disconnect_cable";
}

void check_page_rects(const Rig& rig, const Rect& inner, const Rect& scroll) {
  for (const std::string& name : rig.names()) {
    const Rect r = rig.rect(name);
    INFO("name " << name << " rect " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
    CHECK(r.x0 >= -0.5f);
    CHECK(r.y0 >= -0.5f);
    CHECK(r.x1 <= float(rig.width()) + 0.5f);
    CHECK(r.y1 <= float(rig.height()) + 0.5f);
    if (is_content_name(name)) {
      CHECK(inside(r, inner));
      CHECK(inside(r, scroll));
    }
    CHECK(name.find("spacing") == std::string::npos);
    CHECK(name.find("visualizer") == std::string::npos);
    CHECK(name.find("viz") == std::string::npos);
  }
}

void check_rows_non_overlapping(const Rig& rig, const std::vector<std::string>& rows) {
  std::vector<Rect> rects;
  for (const std::string& name : rows) {
    REQUIRE(rig.has(name));
    rects.push_back(rig.rect(name));
  }
  for (size_t i = 0; i < rects.size(); ++i) {
    CHECK(rects[i].h() > 0.0f);
    if (i > 0) CHECK_FALSE(overlaps(rects[i - 1], rects[i]));
  }
}

}

TEST_CASE("T7 layout and colours: Patch, Cable and Control pages fit the T3 Inspector at both sizes") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const int w = size.first;
    const int h = size.second;
    const float s = 1.0f;
    const float border = kTokens.stroke.border * s;
    const float pad = 12.0f * s;
    const float compact_h = line_h(10.0f) + 8.0f * s + 2.0f * border;
    const float tabs_h = 24.0f * s + compact_h + 1.0f;
    const Rect shell{float(w) - 280.0f, 0.0f, float(w), float(h)};
    const Rect scroll{shell.x0 + border, tabs_h, shell.x1, float(h)};
    const Rect inner{scroll.x0 + pad, scroll.y0 + pad, scroll.x1 - pad, scroll.y1 - pad};
    for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
      INFO("size " << w << "x" << h << " mode " << int(mode));
      const char* accent = mode == ThemeMode::Light ? "#C93B2B" : "#3B6EA5";
      Rig rig(w, h, 1.0f, mode, accent);
      REQUIRE(rig.load_fixture("inspector_patch.json"));
      const ColorTokens& c = rig.theme().colors().color;
      rig.state().bay = InspectorBay::Patch;
      rig.state().selected_modules = {1};
      rig.settle();
      check_rect_near(rig.rect("inspector"), shell, 0.01f);
      check_px(rig.ui(), int(shell.x1) - 2, 300, c.panel);
      check_px(rig.ui(), int(shell.x0), 300, c.border);
      check_px(rig.ui(), int(rig.rect("inspector/tabs_switcher/seg/0").cx()), 16, c.button_primary_bg);
      check_px(rig.ui(), int(rig.rect("inspector/tabs_switcher/seg/1").cx()), 16, c.button_secondary_bg);
      const Rect heading = rig.rect("inspector/heading");
      check_px(rig.ui(), int(heading.x0) + 20, int(heading.y1) - 1, c.border);
      const Rect mod_badge = rig.rect("inspector/param/cutoff/badge/modulated");
      check_px(rig.ui(), int(mod_badge.cx()), int(mod_badge.cy()), c.accent);
      const Rect model_row = rig.rect("inspector/param/model");
      check_px(rig.ui(), int(model_row.x0) + 20, int(std::floor(model_row.y1 - 0.5f)), c.border_subtle);
      const Rect expose = rig.rect("inspector/expose");
      check_px(rig.ui(), int(expose.x0) + 6, int(expose.cy()), c.panel);
      CHECK(count_near(rig, rig.rect("inspector/param/model/key"), c.accent, 100) > 0);
      check_page_rects(rig, inner, scroll);
      check_rows_non_overlapping(rig, {"inspector/param/model", "inspector/param/cutoff",
                                       "inspector/param/resonance", "inspector/param/drive",
                                       "inspector/expose_row"});
      CHECK(rig.panel().content_height() <= inner.h());

      rig.state().selected_modules.clear();
      rig.state().selected_cable = 0;
      rig.settle();
      check_px(rig.ui(), int(rig.rect("inspector/disconnect_cable").x0) + 3,
               int(rig.rect("inspector/disconnect_cable").y0) + 3, c.accent);
      const Rect track = rig.rect("inspector/cable_amount/track");
      check_px(rig.ui(), int(track.x0) + 30, int(track.y0) + 9, c.slider_track);
      check_page_rects(rig, inner, scroll);
      check_rows_non_overlapping(rig, {"inspector/heading", "inspector/cable/from", "inspector/cable/to",
                                       "inspector/cable_amount", "inspector/disconnect_cable"});
      CHECK(rig.panel().content_height() <= inner.h());

      rig.state().selected_cable = -1;
      rig.state().bay = InspectorBay::Control;
      rig.state().selected_control_slot = 0;
      rig.settle();
      check_px(rig.ui(), int(rig.rect("inspector/control/remove").x0) + 3,
               int(rig.rect("inspector/control/remove").y0) + 3, c.accent);
      check_px(rig.ui(), int(rig.rect("inspector/control/label_input").x0) + 4,
               int(rig.rect("inspector/control/label_input").y0) + 4, c.panel);
      check_px(rig.ui(), int(rig.rect("inspector/control/widget_control").x0) + 3,
               int(rig.rect("inspector/control/widget_control").y0) + 3, c.panel);
      check_px(rig.ui(), int(rig.rect("inspector/control/visible_check/box").cx()),
               int(rig.rect("inspector/control/visible_check/box").cy()), c.ink);
      check_page_rects(rig, inner, scroll);
      check_rows_non_overlapping(rig, {"inspector/control/heading", "inspector/control/source",
                                       "inspector/control/range", "inspector/control/default",
                                       "inspector/control/slot", "inspector/control/label",
                                       "inspector/control/group", "inspector/control/widget",
                                       "inspector/control/curve", "inspector/control/visible",
                                       "inspector/control/remove"});
      CHECK(rig.panel().content_height() <= inner.h());
    }
  }
}

TEST_CASE("T7 idle redraw: 0 changed frames over 30 idle ticks in every Inspector page") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  rig.state().bay = InspectorBay::Patch;
  rig.state().selected_modules = {1};
  rig.settle();
  auto count_idle_changes = [&]() {
    const uint64_t h0 = rig.ui().draw_hash();
    int changed = 0;
    for (int i = 0; i < 30; ++i) {
      rig.ui().step();
      if (rig.ui().draw_hash() != h0) ++changed;
    }
    return changed;
  };
  CHECK(count_idle_changes() == 0);

  rig.state().selected_modules.clear();
  rig.state().selected_cable = 0;
  rig.settle();
  CHECK(count_idle_changes() == 0);

  rig.state().selected_cable = -1;
  rig.state().bay = InspectorBay::Control;
  rig.state().selected_control_slot = 0;
  rig.settle();
  CHECK(count_idle_changes() == 0);

  rig.state().bay = InspectorBay::Patch;
  rig.state().selected_modules.clear();
  rig.settle();
  CHECK(count_idle_changes() == 0);
}

TEST_CASE("T7 scrolling: overflowing real Parameter tables clip, scroll with the wheel and show a scrollbar") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  rig.state().bay = InspectorBay::Patch;
  rig.state().selected_modules = {10};
  rig.settle();
  const Rect scroll = rig.rect("inspector/scroll");
  const float inner_h = scroll.h() - 24.0f;
  CHECK(rig.panel().content_height() > inner_h);
  REQUIRE(rig.has("inspector/scrollbar"));
  REQUIRE(rig.has("inspector/scrollbar/thumb"));
  const Rect thumb0 = rig.rect("inspector/scrollbar/thumb");
  const Rect bands0 = rig.rect("inspector/param/bands");
  CHECK(bands0.y0 >= scroll.y0);
  rig.wheel(scroll.cx(), scroll.cy(), 0.0f, -12.0f);
  rig.settle();
  const Rect thumb1 = rig.rect("inspector/scrollbar/thumb");
  CHECK(thumb1.y0 > thumb0.y0);
  if (rig.has("inspector/param/bands")) CHECK(rig.rect("inspector/param/bands").y0 < bands0.y0);
  bool found_lower = false;
  const std::string prefix = "inspector/param/";
  for (const std::string& name : rig.names()) {
    if (name.rfind(prefix, 0) == 0 && name.find('/', prefix.size()) == std::string::npos &&
        name != "inspector/param/bands") {
      const Rect r = rig.rect(name);
      if (r.y0 >= scroll.y0 && r.y1 <= scroll.y1) found_lower = true;
    }
  }
  CHECK(found_lower);
  for (const std::string& name : rig.names()) {
    const Rect r = rig.rect(name);
    CHECK(r.x0 >= -0.5f);
    CHECK(r.y0 >= -0.5f);
    CHECK(r.x1 <= 800.5f);
    CHECK(r.y0 <= 500.5f);
  }
}
