// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <imgui.h>
#include <pmo/gui/patchbay_canvas.h>
#include <pmo/gui/ui.h>

#include <set>
#include <string>

#include "gui_test_util.h"

using namespace pmo::gui;
using PC = PatchbayCanvas;

namespace {
struct Rig {
  Ui ui;
  PatchbayCanvas canvas;
  PortId out{}, in{};
  static UiConfig cfg() {
    UiConfig c;
    c.width = 600;
    c.height = 300;
    return c;
  }
  Rig() : ui(cfg()) {
    BoxId a = canvas.add_box("A", 30, 40);
    BoxId b = canvas.add_box("B", 380, 160);
    out = canvas.add_outlet(a, "out");
    in = canvas.add_inlet(b, "in");
    ui.set_scene([this] { canvas.draw("pb"); });
    ui.settle();
  }
  Rect r(const std::string& n) { return ui.widgets().rect(n); }
  std::pair<float, float> mid() {
    const Rect o = r(PC::outlet_name("A", "out")), i = r(PC::inlet_name("B", "in"));
    return {0.5f * (o.cx() + i.cx()), 0.5f * (o.cy() + i.cy())};
  }
};
}

TEST_CASE("a screenshot straight after drag() shows the new Cable") {
  Rig g;
  const Image before = g.ui.image();
  const Rect o = g.r(PC::outlet_name("A", "out")), i = g.r(PC::inlet_name("B", "in"));
  g.ui.drag(o.cx(), o.cy(), i.cx(), i.cy());
  REQUIRE(g.canvas.cables().size() == 1);
  const auto [mx, my] = g.mid();
  int changed = 0;
  for (int y = int(my) - 6; y <= int(my) + 6; ++y)
    for (int x = int(mx) - 6; x <= int(mx) + 6; ++x)
      if (!pmog::eq(g.ui.image().at(x, y), before.at(x, y))) ++changed;
  CHECK(changed > 4);
  CHECK(g.ui.draw_hash() == g.ui.previous_draw_hash());
}

TEST_CASE("settle() waits for a result that needs several frames") {
  Ui ui(Rig::cfg());
  int frame = 0;
  float x = 20;
  ui.set_scene([&] {
    ++frame;
    if (frame < 8) x += 10;
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(x, 20), ImVec2(x + 30, 50), IM_COL32(200, 40, 40, 255));
  });
  ui.settle();
  CHECK(ui.draw_hash() == ui.previous_draw_hash());
  CHECK(x == doctest::Approx(90.0f));
}

TEST_CASE("Cables are anti-aliased") {
  Rig g;
  const Rect o = g.r(PC::outlet_name("A", "out")), i = g.r(PC::inlet_name("B", "in"));
  g.canvas.add_cable(g.out, g.in);
  g.ui.settle();
  std::set<int> levels;
  const auto [mx, my] = g.mid();
  for (int y = int(my) - 20; y <= int(my) + 20; ++y)
    for (int x = int(mx) - 20; x <= int(mx) + 20; ++x) {
      const Rgba p = g.ui.image().at(x, y);
      levels.insert(int(p.r) + 256 * int(p.g) + 65536 * int(p.b));
    }
  (void)o;
  (void)i;
  CHECK(levels.size() >= 8);
}

TEST_CASE("a click on a Cable and the Delete key delete it") {
  Rig g;
  g.canvas.add_cable(g.out, g.in);
  g.ui.settle();
  int deleted = 0;
  g.canvas.set_on_cable_deleted([&](const Cable&) { ++deleted; });
  const auto [mx, my] = g.mid();
  g.ui.click(mx, my);
  g.ui.key(ImGuiKey_Delete, true);
  g.ui.step();
  g.ui.key(ImGuiKey_Delete, false);
  g.ui.settle();
  CHECK(deleted == 1);
  CHECK(g.canvas.cables().empty());
}
