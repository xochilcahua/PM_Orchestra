// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <imgui.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/patchbay_canvas.h>
#include <pmo/gui/ui.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "gui_test_util.h"

using namespace pmo::gui;
using PC = PatchbayCanvas;

namespace {

UiConfig cfg() {
  UiConfig c;
  c.width = 800;
  c.height = 400;
  return c;
}

struct Three {
  PatchbayCanvas canvas;
  PortId osc_out{}, filter_in{}, filter_out{}, out_in{};
  explicit Three(bool with_boxes = true, bool with_cables = true) {
    if (!with_boxes) return;
    BoxId a = canvas.add_box("Osc", 40, 60);
    BoxId b = canvas.add_box("Filter", 300, 40);
    BoxId c = canvas.add_box("Out", 560, 120);
    osc_out = canvas.add_outlet(a, "out");
    filter_in = canvas.add_inlet(b, "in");
    filter_out = canvas.add_outlet(b, "out");
    out_in = canvas.add_inlet(c, "in");
    if (with_cables) {
      canvas.add_cable(osc_out, filter_in);
      canvas.add_cable(filter_out, out_in);
    }
  }
};

void scene(Ui& ui, PatchbayCanvas& pc) { ui.set_scene([&pc] { pc.draw("patchbay"); }); }

std::vector<uint8_t> read_file(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int diff_count(const Image& a, const Image& b, int x0, int y0, int x1, int y1) {
  int n = 0;
  for (int y = std::max(0, y0); y < std::min(a.height, y1); ++y)
    for (int x = std::max(0, x0); x < std::min(a.width, x1); ++x)
      if (!pmog::eq(a.at(x, y), b.at(x, y))) ++n;
  return n;
}

Rect R(Ui& ui, const std::string& n) { return ui.widgets().rect(n); }

}

TEST_CASE("model: add and remove Cables, with creation and deletion callbacks") {
  Three t(true, false);
  std::vector<Cable> created, deleted;
  t.canvas.set_on_cable_created([&](const Cable& c) { created.push_back(c); });
  t.canvas.set_on_cable_deleted([&](const Cable& c) { deleted.push_back(c); });
  CHECK(t.canvas.cables().empty());

  CableId id = t.canvas.add_cable(t.osc_out, t.filter_in);
  REQUIRE(t.canvas.cables().size() == 1);
  CHECK(t.canvas.cables()[0].id == id);
  CHECK(t.canvas.cables()[0].outlet == t.osc_out);
  CHECK(t.canvas.cables()[0].inlet == t.filter_in);

  CHECK_THROWS_AS(t.canvas.add_cable(t.filter_in, t.osc_out), std::invalid_argument);
  CHECK_THROWS_AS(t.canvas.add_cable(t.osc_out, t.filter_in), std::invalid_argument);
  CHECK(t.canvas.cables().size() == 1);

  CHECK_FALSE(t.canvas.remove_cable(id + 1000));
  CHECK(t.canvas.remove_cable(id));
  CHECK(t.canvas.cables().empty());
  REQUIRE(deleted.size() == 1);
  CHECK(deleted[0].id == id);
  CHECK(deleted[0].outlet == t.osc_out);
  CHECK(deleted[0].inlet == t.filter_in);
}

TEST_CASE("three boxes and two Cables: structure, then evidence PNG and golden") {
  Ui ui(cfg());
  Three t;
  scene(ui, t.canvas);
  ui.settle();

  REQUIRE(t.canvas.cables().size() == 2);
  CHECK(t.canvas.cables()[0].outlet == t.osc_out);
  CHECK(t.canvas.cables()[0].inlet == t.filter_in);
  CHECK(t.canvas.cables()[1].outlet == t.filter_out);
  CHECK(t.canvas.cables()[1].inlet == t.out_in);

  const char* titles[] = {"Osc", "Filter", "Out"};
  std::vector<Rect> boxes;
  for (const char* title : titles) {
    REQUIRE(ui.widgets().has(PC::box_name(title)));
    Rect r = R(ui, PC::box_name(title));
    CHECK(r.w() > 20.0f);
    CHECK(r.h() > 20.0f);
    CHECK(r.x0 >= 0.0f);
    CHECK(r.y0 >= 0.0f);
    CHECK(r.x1 <= 800.0f);
    CHECK(r.y1 <= 400.0f);
    boxes.push_back(r);
  }
  CHECK(std::abs(boxes[0].x0 - 40.0f) <= 20.0f);
  CHECK(std::abs(boxes[0].y0 - 60.0f) <= 20.0f);
  CHECK(std::abs(boxes[1].x0 - 300.0f) <= 20.0f);
  CHECK(std::abs(boxes[2].x0 - 560.0f) <= 20.0f);
  CHECK(boxes[0].x1 < boxes[1].x0);
  CHECK(boxes[1].x1 < boxes[2].x0);

  struct PortCheck { const char* box; const char* port; bool outlet; int box_index; };
  const PortCheck ports[] = {{"Osc", "out", true, 0}, {"Filter", "in", false, 1}, {"Filter", "out", true, 1},
                             {"Out", "in", false, 2}};
  for (const auto& p : ports) {
    const std::string n = p.outlet ? PC::outlet_name(p.box, p.port) : PC::inlet_name(p.box, p.port);
    INFO(n);
    REQUIRE(ui.widgets().has(n));
    Rect r = R(ui, n);
    CHECK(r.w() > 2.0f);
    CHECK(r.h() > 2.0f);
    const Rect& b = boxes[size_t(p.box_index)];
    CHECK(r.x0 < b.x1);
    CHECK(r.x1 > b.x0);
    CHECK(r.y0 < b.y1);
    CHECK(r.y1 > b.y0);
  }
  CHECK(R(ui, PC::outlet_name("Osc", "out")).cx() > boxes[0].cx());
  CHECK(R(ui, PC::inlet_name("Filter", "in")).cx() < boxes[1].cx());

  Ui bare_ui(cfg());
  Three none(false, false);
  scene(bare_ui, none.canvas);
  bare_ui.settle();
  Ui nocable_ui(cfg());
  Three nocables(true, false);
  scene(nocable_ui, nocables.canvas);
  nocable_ui.settle();

  const Image& im = ui.image();
  for (size_t i = 0; i < boxes.size(); ++i) {
    INFO("box " << i << " differs from the empty canvas");
    const Rect& b = boxes[i];
    CHECK(diff_count(nocable_ui.image(), bare_ui.image(), int(b.x0), int(b.y0), int(b.x1), int(b.y1)) >= 20);
  }
  const int gapAB = diff_count(im, nocable_ui.image(), int(boxes[0].x1), 0, int(boxes[1].x0), 330);
  const int gapBC = diff_count(im, nocable_ui.image(), int(boxes[1].x1), 0, int(boxes[2].x0), 330);
  CHECK(gapAB >= 20);
  CHECK(gapBC >= 20);
  CHECK(diff_count(im, nocable_ui.image(), 0, 0, int(boxes[0].x0) - 2, 400) == 0);
  CHECK(diff_count(im, nocable_ui.image(), int(boxes[2].x1) + 2, 0, 800, 400) == 0);
  CHECK(diff_count(im, nocable_ui.image(), 0, 330, 800, 400) == 0);
  const Rect o = R(ui, PC::outlet_name("Osc", "out"));
  CHECK(diff_count(im, nocable_ui.image(), int(o.x1), int(o.cy()) - 12, int(o.x1) + 12, int(o.cy()) + 12) >= 1);

  std::filesystem::create_directories(PMO_EVIDENCE_DIR);
  const std::string png = std::string(PMO_EVIDENCE_DIR) + "/three-boxes.png";
  REQUIRE(ui.write_png(png));
  CHECK(read_file(png) == ui.png_bytes());

  GoldenResult g = check_golden(im, std::string(PMO_GOLDEN_DIR) + "/three-boxes.png",
                                std::string(PMO_EVIDENCE_DIR) + "/three-boxes-diff.png", 2);
  INFO(g.message);
  CHECK(g.ok);
}

TEST_CASE("the same scene is byte-identical twice in one run") {
  auto render = [] {
    Ui ui(cfg());
    Three t;
    scene(ui, t.canvas);
    ui.settle();
    return ui.png_bytes();
  };
  const auto a = render();
  const auto b = render();
  REQUIRE(a.size() > 1000);
  CHECK(a == b);
  CHECK(read_file(std::string(PMO_EVIDENCE_DIR) + "/three-boxes.png") == a);
}

TEST_CASE("an injected drag from an Outlet to an Inlet creates exactly one Cable") {
  Ui ui(cfg());
  Three t(true, false);
  std::vector<Cable> created;
  t.canvas.set_on_cable_created([&](const Cable& c) { created.push_back(c); });
  scene(ui, t.canvas);
  ui.settle();
  REQUIRE(t.canvas.cables().empty());

  const Rect from = R(ui, PC::outlet_name("Osc", "out"));
  const Rect to = R(ui, PC::inlet_name("Filter", "in"));
  ui.drag(from.cx(), from.cy(), to.cx(), to.cy(), 10);
  ui.settle();

  REQUIRE(t.canvas.cables().size() == 1);
  CHECK(t.canvas.cables()[0].outlet == t.osc_out);
  CHECK(t.canvas.cables()[0].inlet == t.filter_in);
  REQUIRE(created.size() == 1);
  CHECK(created[0].id == t.canvas.cables()[0].id);

  ui.drag(from.cx(), from.cy(), to.cx(), to.cy(), 10);
  ui.settle();
  CHECK(t.canvas.cables().size() == 1);
  CHECK(created.size() == 1);
}

TEST_CASE("an injected drag that ends on empty space creates no Cable") {
  Ui ui(cfg());
  Three t(true, false);
  int created = 0;
  t.canvas.set_on_cable_created([&](const Cable&) { ++created; });
  scene(ui, t.canvas);
  ui.settle();

  const Rect from = R(ui, PC::outlet_name("Osc", "out"));
  ui.drag(from.cx(), from.cy(), 420.0f, 360.0f, 10);
  ui.settle();
  CHECK(t.canvas.cables().empty());
  CHECK(created == 0);

  const Rect body = R(ui, PC::box_name("Out"));
  ui.drag(from.cx(), from.cy(), body.cx(), body.y1 - 2.0f, 10);
  ui.settle();
  CHECK(t.canvas.cables().empty());
  CHECK(created == 0);
}

TEST_CASE("the drag helper and rendering are repeatable: two Uis, same drag, same pixels") {
  auto run = [] {
    Ui ui(cfg());
    Three t(true, false);
    scene(ui, t.canvas);
    ui.settle();
    const Rect from = R(ui, PC::outlet_name("Osc", "out"));
    const Rect to = R(ui, PC::inlet_name("Out", "in"));
    ui.drag(from.cx(), from.cy(), to.cx(), to.cy(), 10);
    ui.settle();
    return std::make_pair(t.canvas.cables().size(), ui.png_bytes());
  };
  auto a = run();
  auto b = run();
  CHECK(a.first == 1);
  CHECK(a == b);
}
