// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <imgui.h>
#include <inspector/inspector.h>
#include <patchbay/cables.h>
#include <patchbay/patchbay.h>
#include <pmo/registry.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::Registry;
using t5test::AmountRig;
using t5test::Harness;
using t5test::Rig;
using t5test::count_exact;
using t5test::count_near;
using t5test::upper;

namespace {

bool orthogonal(const std::vector<CanvasPoint>& pts) {
  for (size_t i = 1; i < pts.size(); ++i) {
    const float dx = std::abs(pts[i].x - pts[i - 1].x);
    const float dy = std::abs(pts[i].y - pts[i - 1].y);
    if (dx > 0.01f && dy > 0.01f) return false;
    if (dx <= 0.01f && dy <= 0.01f) return false;
  }
  return true;
}

bool point_in_box_overlay(const Rig& rig, CanvasPoint p) {
  for (const CanvasBox& b : rig.bay().boxes()) {
    const Rect r = rig.bay().box_rect_screen(b.module);
    if (p.x >= r.x0 - 3.0f && p.x <= r.x1 + 3.0f && p.y >= r.y0 - 3.0f && p.y <= r.y1 + 3.0f) return true;
  }
  return false;
}

bool only_cable_near(const Rig& rig, size_t index, CanvasPoint p) {
  for (size_t other = 0; other < rig.ed().patch().cables.size(); ++other)
    if (other != index && polyline_distance(rig.bay().cable_points_screen(other), p) < 3.5) return false;
  return true;
}

CanvasPoint cable_click_point(const Rig& rig, size_t index) {
  const std::vector<CanvasPoint> pts = rig.bay().cable_points_screen(index);
  REQUIRE(pts.size() >= 2);
  for (const float t : {0.5f, 0.25f, 0.75f, 0.9f})
    for (size_t i = 1; i < pts.size(); ++i) {
      const CanvasPoint at{pts[i - 1].x + t * (pts[i].x - pts[i - 1].x), pts[i - 1].y + t * (pts[i].y - pts[i - 1].y)};
      if (at.x > 30.0f && at.x < 770.0f && at.y > 30.0f && at.y < 450.0f && !point_in_box_overlay(rig, at) &&
          only_cable_near(rig, index, at))
        return at;
    }
  FAIL("no cable point outside boxes");
  return {0.0f, 0.0f};
}

void check_attached(const Rig& rig, const PatchCable& cable) {
  const CableRouteResult& routes = rig.bay().cable_routes();
  REQUIRE(routes.routes.size() == rig.ed().patch().cables.size());
  for (const CableRoute& route : routes.routes) {
    if (route.points.empty()) continue;
    const PatchCable& c = rig.ed().patch().cables[route.index];
    const CanvasBox* from_box = rig.bay().find_box(c.from.module);
    const CanvasBox* to_box = rig.bay().find_box(c.to.module);
    REQUIRE(from_box != nullptr);
    REQUIRE(to_box != nullptr);
    const CanvasPort* from = find_canvas_port(*from_box, PortKind::Outlet, c.from.outlet);
    const CanvasPort* to = c.to.param.empty() ? find_canvas_port(*to_box, PortKind::Inlet, c.to.inlet)
                                             : find_canvas_port(*to_box, PortKind::Parameter, c.to.param);
    REQUIRE(from != nullptr);
    REQUIRE(to != nullptr);
    CHECK(route.points.front().x == doctest::Approx(from->center.x).epsilon(0.001));
    CHECK(route.points.front().y == doctest::Approx(from->center.y).epsilon(0.001));
    CHECK(route.points.back().x == doctest::Approx(to->center.x).epsilon(0.001));
    CHECK(route.points.back().y == doctest::Approx(to->center.y).epsilon(0.001));
    CHECK(orthogonal(route.points));
  }
  (void)cable;
}

void settle_cable_state(Rig& rig, const char* fixture) {
  REQUIRE(rig.load_fixture(fixture));
}

}

TEST_CASE("T5 drag creates Inlet and Parameter cables through PatchEditor with one signal look") {
  Rig rig;
  REQUIRE(rig.load_fixture("interaction.json"));
  std::vector<std::string> toasts;
  std::vector<int> selected;
  rig.bay().set_on_toast([&](std::string_view m) { toasts.emplace_back(m); });
  rig.bay().set_on_select_cable([&](int i) { selected.push_back(i); });

  const CanvasPoint out = rig.port_screen(1, PortKind::Outlet, "out");
  const CanvasPoint in = rig.port_screen(2, PortKind::Inlet, "in");
  rig.h().drag(out.x, out.y, in.x, in.y, 0, 8);
  REQUIRE(rig.ed().patch().cables.size() == 1);
  const PatchCable& cable = rig.ed().patch().cables[0];
  CHECK(cable.from.module == 1);
  CHECK(cable.from.outlet == "out");
  CHECK(cable.to.module == 2);
  CHECK(cable.to.inlet == "in");
  CHECK(cable.to.param.empty());
  CHECK(cable.amount == doctest::Approx(1.0));
  CHECK(rig.bay().selected_cable() == 0);
  CHECK(rig.bay().selected_modules().empty());
  CHECK_FALSE(toasts.empty());
  if (!toasts.empty()) CHECK(toasts.back() == "CONNECTED CABLE");
  CHECK_FALSE(selected.empty());
  if (!selected.empty()) CHECK(selected.back() == 0);
  check_attached(rig, cable);

  const CanvasPoint gain = rig.port_screen(2, PortKind::Parameter, "gain");
  rig.h().drag(out.x, out.y, gain.x, gain.y, 0, 8);
  REQUIRE(rig.ed().patch().cables.size() == 2);
  CHECK(rig.ed().patch().cables[1].to.module == 2);
  CHECK(rig.ed().patch().cables[1].to.param == "gain");
  CHECK(rig.ed().patch().cables[1].to.inlet.empty());
  CHECK(rig.bay().selected_cable() == 1);
  if (!toasts.empty()) CHECK(toasts.back() == "CONNECTED CABLE");
  check_attached(rig, rig.ed().patch().cables[1]);

  const ColorTokens& col = rig.h().theme().colors().color;
  rig.bay().set_selected_cable(-1);
  rig.h().settle();
  const CanvasPoint p0 = cable_click_point(rig, 0);
  const CanvasPoint p1 = cable_click_point(rig, 1);
  CHECK(count_exact(rig.h(), {p0.x - 3.0f, p0.y - 3.0f, p0.x + 3.0f, p0.y + 3.0f}, col.cable_audio) > 0);
  CHECK(count_exact(rig.h(), {p1.x - 3.0f, p1.y - 3.0f, p1.x + 3.0f, p1.y + 3.0f}, col.cable_audio) > 0);
  rig.bay().set_selected_cable(1);
  rig.h().settle();
  CHECK(count_exact(rig.h(), {p1.x - 3.0f, p1.y - 3.0f, p1.x + 3.0f, p1.y + 3.0f}, col.cable_selected) > 0);
  CHECK(count_exact(rig.h(), {p0.x - 3.0f, p0.y - 3.0f, p0.x + 3.0f, p0.y + 3.0f}, col.cable_audio) > 0);

  Rig dark(800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
  REQUIRE(dark.load_fixture("amount.json"));
  const ColorTokens& dc = dark.h().theme().colors().color;
  const CanvasPoint d0 = cable_click_point(dark, 0);
  const CanvasPoint d1 = cable_click_point(dark, 1);
  CHECK(count_exact(dark.h(), {d0.x - 3.0f, d0.y - 3.0f, d0.x + 3.0f, d0.y + 3.0f}, dc.cable_audio) > 0);
  CHECK(count_exact(dark.h(), {d1.x - 3.0f, d1.y - 3.0f, d1.x + 3.0f, d1.y + 3.0f}, dc.cable_audio) > 0);
  CHECK(count_exact(dark.h(), {d1.x - 3.0f, d1.y - 3.0f, d1.x + 3.0f, d1.y + 3.0f}, dc.cable_modulation) == 0);
}

TEST_CASE("T5 drag from Inlet detaches and re-patches, empty release disconnects, a new Cable replaces several") {
  {
    Rig rig;
    REQUIRE(rig.load_fixture("interaction.json"));
    std::vector<std::string> toasts;
    rig.bay().set_on_toast([&](std::string_view m) { toasts.emplace_back(m); });
    REQUIRE(rig.ed().add_cable(1, "out", 2, "in", ""));
    REQUIRE(rig.ed().add_cable(2, "out", 3, "in", ""));
    rig.h().settle();
    const CanvasPoint in2 = rig.port_screen(2, PortKind::Inlet, "in");
    const CanvasPoint in4 = rig.port_screen(4, PortKind::Inlet, "in");
    rig.h().drag(in2.x, in2.y, in4.x, in4.y, 0, 8);
    REQUIRE(rig.ed().patch().cables.size() == 2);
    CHECK(rig.ed().patch().cables[0].from.module == 2);
    CHECK(rig.ed().patch().cables[0].to.module == 3);
    CHECK(rig.ed().patch().cables[1].from.module == 1);
    CHECK(rig.ed().patch().cables[1].from.outlet == "out");
    CHECK(rig.ed().patch().cables[1].to.module == 4);
    CHECK(rig.ed().patch().cables[1].to.inlet == "in");
    CHECK(rig.bay().selected_cable() == 1);
    if (!toasts.empty()) CHECK(toasts.back() == "CONNECTED CABLE");
  }
  {
    Rig rig;
    REQUIRE(rig.load_fixture("interaction.json"));
    std::vector<std::string> toasts;
    rig.bay().set_on_toast([&](std::string_view m) { toasts.emplace_back(m); });
    REQUIRE(rig.ed().add_cable(1, "out", 2, "in", ""));
    rig.h().settle();
    const CanvasPoint in2 = rig.port_screen(2, PortKind::Inlet, "in");
    rig.h().drag(in2.x, in2.y, 700.0f, 450.0f, 0, 8);
    CHECK(rig.ed().patch().cables.empty());
    CHECK(rig.bay().selected_cable() == -1);
    if (!toasts.empty()) CHECK(toasts.back() == "DISCONNECTED CABLE");
  }
  {
    Rig rig;
    REQUIRE(rig.load_fixture("interaction.json"));
    std::vector<std::string> toasts;
    rig.bay().set_on_toast([&](std::string_view m) { toasts.emplace_back(m); });
    REQUIRE(rig.ed().add_cable(1, "out", 2, "in", ""));
    REQUIRE(rig.ed().add_cable(4, "out", 2, "in", ""));
    rig.h().settle();
    const CanvasPoint in2 = rig.port_screen(2, PortKind::Inlet, "in");
    const CanvasPoint out3 = rig.port_screen(3, PortKind::Outlet, "out");
    rig.h().drag(in2.x, in2.y, out3.x, out3.y, 0, 8);
    REQUIRE(rig.ed().patch().cables.size() == 1);
    CHECK(rig.ed().patch().cables[0].from.module == 3);
    CHECK(rig.ed().patch().cables[0].to.module == 2);
    CHECK(rig.ed().patch().cables[0].to.inlet == "in");
    REQUIRE_FALSE(toasts.empty());
    CHECK(toasts.back() == "REPLACED 2 CABLES");
  }
}

TEST_CASE("T5 invalid drops toast core message and empty drops start add-and-connect") {
  {
    Rig rig;
    REQUIRE(rig.load_fixture("interaction.json"));
    std::vector<std::string> toasts;
    rig.bay().set_on_toast([&](std::string_view m) { toasts.emplace_back(m); });
    const CanvasPoint out1 = rig.port_screen(1, PortKind::Outlet, "out");
    const CanvasPoint out2 = rig.port_screen(2, PortKind::Outlet, "out");
    rig.h().drag(out1.x, out1.y, out2.x, out2.y, 0, 8);
    CHECK(rig.ed().patch().cables.empty());
    CHECK(rig.bay().selected_cable() == -1);
    REQUIRE_FALSE(toasts.empty());
    CHECK(toasts.back() == "A CABLE RUNS FROM AN OUTLET TO AN INLET OR A PARAMETER.");
  }
  {
    Rig rig;
    REQUIRE(rig.load_fixture("interaction.json"));
    CanvasPoint got_screen{};
    CableDragAnchor got_anchor{};
    int calls = 0;
    rig.bay().set_on_add_module_and_connect([&](CanvasPoint p, CableDragAnchor a) {
      ++calls;
      got_screen = p;
      got_anchor = a;
    });
    const CanvasPoint out1 = rig.port_screen(1, PortKind::Outlet, "out");
    rig.h().drag(out1.x, out1.y, 700.0f, 450.0f, 0, 8);
    CHECK(calls == 1);
    CHECK(got_anchor.kind == PortKind::Outlet);
    CHECK(got_anchor.module == 1);
    CHECK(got_anchor.port == "out");
    CHECK(got_screen.x == doctest::Approx(700.0f).epsilon(0.02));
    CHECK(got_screen.y == doctest::Approx(450.0f).epsilon(0.02));
    CHECK(rig.ed().patch().cables.empty());

    const CanvasPoint in2 = rig.port_screen(2, PortKind::Inlet, "in");
    rig.h().drag(in2.x, in2.y, 100.0f, 450.0f, 0, 8);
    CHECK(calls == 2);
    CHECK(got_anchor.kind == PortKind::Inlet);
    CHECK(got_anchor.module == 2);
    CHECK(got_anchor.port == "in");
    CHECK(rig.ed().patch().cables.empty());
  }
  {
    Rig rig;
    REQUIRE(rig.load_fixture("interaction.json"));
    std::vector<std::string> toasts;
    rig.bay().set_on_toast([&](std::string_view m) { toasts.emplace_back(m); });
    const CanvasPoint out1 = rig.port_screen(1, PortKind::Outlet, "out");
    const CanvasPoint in1 = rig.port_screen(1, PortKind::Inlet, "reset");
    rig.h().drag(out1.x, out1.y, in1.x, in1.y, 0, 8);
    REQUIRE(rig.ed().patch().cables.size() == 1);
    CHECK(cable_is_feedback(rig.ed().patch(), 0));
    if (!toasts.empty()) CHECK(toasts.back() == "CONNECTED FEEDBACK LOOP");

    const CanvasPoint in2 = rig.port_screen(2, PortKind::Inlet, "in");
    rig.h().drag(out1.x, out1.y, in2.x, in2.y, 0, 8);
    REQUIRE(rig.ed().patch().cables.size() == 2);
    if (!toasts.empty()) CHECK(toasts.back() == "CONNECTED CABLE");
    rig.h().drag(out1.x, out1.y, in2.x, in2.y, 0, 8);
    CHECK(rig.ed().patch().cables.size() == 2);
    REQUIRE_FALSE(toasts.empty());
    CHECK(toasts.back() == "ALREADY CONNECTED");
  }
}

TEST_CASE("T5 cable click selects, double-click disconnects and background clears selection") {
  Rig rig;
  REQUIRE(rig.load_fixture("interaction.json"));
  std::vector<std::string> toasts;
  std::vector<int> selected;
  rig.bay().set_on_toast([&](std::string_view m) { toasts.emplace_back(m); });
  rig.bay().set_on_select_cable([&](int i) { selected.push_back(i); });
  REQUIRE(rig.ed().add_cable(1, "out", 2, "in", ""));
  REQUIRE(rig.ed().add_cable(2, "out", 3, "in", ""));
  rig.h().settle();
  const ColorTokens& col = rig.h().theme().colors().color;
  const CanvasPoint p0 = cable_click_point(rig, 0);
  rig.h().click(p0.x, p0.y);
  rig.h().settle();
  CHECK(rig.bay().selected_cable() == 0);
  CHECK(rig.bay().selected_modules().empty());
  if (!selected.empty()) CHECK(selected.back() == 0);
  CHECK(count_exact(rig.h(), {p0.x - 3.0f, p0.y - 3.0f, p0.x + 3.0f, p0.y + 3.0f}, col.cable_selected) > 0);

  rig.h().double_click(p0.x, p0.y);
  rig.h().settle();
  CHECK(rig.ed().patch().cables.size() == 1);
  CHECK(rig.bay().selected_cable() == -1);
  if (!toasts.empty()) CHECK(toasts.back() == "DISCONNECTED CABLE");

  const CanvasPoint p1 = cable_click_point(rig, 0);
  rig.h().click(p1.x, p1.y + 5.0f);
  rig.h().settle();
  CHECK(rig.bay().selected_cable() == 0);
  rig.h().click(p1.x, p1.y + 20.0f);
  rig.h().settle();
  CHECK(rig.bay().selected_cable() == -1);

  rig.h().click(p1.x, p1.y);
  rig.h().settle();
  CHECK(rig.bay().selected_cable() == 0);
  const Rect b1 = rig.h().rect("patchbay/box/1");
  rig.h().click(b1.x0 + b1.w() * 0.55f, b1.y0 + b1.h() * 0.65f);
  rig.h().settle();
  CHECK(rig.bay().selected_cable() == -1);
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{1});
}

TEST_CASE("T5 wire drag preview stays anchored and module drag keeps cables attached without jumps") {
  {
    Rig rig;
    REQUIRE(rig.load_fixture("interaction.json"));
    const CanvasPoint out = rig.port_screen(1, PortKind::Outlet, "out");
    const CanvasPoint in = rig.port_screen(2, PortKind::Inlet, "in");
    const CanvasPoint anchor_world = rig.bay().client_to_world(out);
    rig.h().ui().mouse_move(out.x, out.y);
    rig.h().settle();
    rig.h().ui().mouse_button(0, true);
    rig.h().step();
    REQUIRE(rig.bay().cable_drag_active());
    REQUIRE(rig.bay().cable_routes().routes.empty());
    REQUIRE_FALSE(rig.bay().cable_preview_points().empty());
    CHECK(rig.bay().cable_preview_points().front().x == doctest::Approx(anchor_world.x).epsilon(0.001));
    CHECK(rig.bay().cable_preview_points().front().y == doctest::Approx(anchor_world.y).epsilon(0.001));
    CHECK(rig.h().has("patchbay/cable_preview"));
    for (const CanvasPoint& target : {CanvasPoint{400.0f, 250.0f}, CanvasPoint{in.x, in.y},
                                      CanvasPoint{in.x + 80.0f, in.y + 120.0f}, CanvasPoint{in.x, in.y}}) {
      rig.h().ui().mouse_move(target.x, target.y);
      rig.h().step();
      CHECK(rig.bay().cable_drag_active());
      const std::vector<CanvasPoint> preview = rig.bay().cable_preview_points();
      REQUIRE(preview.size() >= 2);
      CHECK(orthogonal(preview));
      CHECK(preview.front().x == doctest::Approx(anchor_world.x).epsilon(0.001));
      CHECK(preview.front().y == doctest::Approx(anchor_world.y).epsilon(0.001));
      const CanvasPoint w = rig.bay().client_to_world(target);
      CHECK(preview.back().x == doctest::Approx(w.x).epsilon(0.001));
      CHECK(preview.back().y == doctest::Approx(w.y).epsilon(0.001));
      CHECK(rig.ed().patch().cables.empty());
    }
    rig.h().ui().mouse_button(0, false);
    rig.h().step();
    rig.h().settle();
    CHECK_FALSE(rig.bay().cable_drag_active());
    CHECK(rig.bay().cable_preview_points().empty());
    CHECK(rig.ed().patch().cables.size() == 1);
    CHECK(rig.bay().selected_cable() == 0);
  }
  {
    Rig rig;
    REQUIRE(rig.load_fixture("interaction.json"));
    REQUIRE(rig.ed().add_cable(1, "out", 2, "in", ""));
    rig.bay().set_snap_to_grid(false);
    const auto clear_of_the_drop = rig.ed().find_module(2)->pos;
    rig.ed().move_module(2, clear_of_the_drop[0] + 80.0, clear_of_the_drop[1]);
    rig.h().settle();
    const Rect header = rig.h().rect("patchbay/box/1/header");
    const CanvasPoint start{header.x0 + header.w() * 0.7f, header.cy()};
    rig.h().ui().mouse_move(start.x, start.y);
    rig.h().settle();
    rig.h().ui().mouse_button(0, true);
    rig.h().step();
    check_attached(rig, rig.ed().patch().cables[0]);
    CanvasPoint prev = rig.bay().cable_routes().routes[0].points.front();
    const CanvasPoint last_box = {rig.bay().box_rect_screen(1).x0, rig.bay().box_rect_screen(1).y0};
    for (int i = 1; i <= 8; ++i) {
      const float t = float(i) / 8.0f;
      rig.h().ui().mouse_move(start.x + 80.0f * t, start.y + 40.0f * t);
      rig.h().step();
      if (i >= 2) {
        const CableRouteResult& routes = rig.bay().cable_routes();
        REQUIRE(routes.routes.size() == 1);
        REQUIRE(routes.routes[0].points.size() >= 2);
        check_attached(rig, rig.ed().patch().cables[0]);
        const CanvasPoint now = routes.routes[0].points.front();
        CHECK(now.x >= prev.x - 0.01f);
        CHECK(now.y >= prev.y - 0.01f);
        CHECK(now.x - prev.x <= 15.0f);
        CHECK(now.y - prev.y <= 15.0f);
        prev = now;
      } else if (i == 1) {
        const CableRouteResult& routes = rig.bay().cable_routes();
        REQUIRE(routes.routes.size() == 1);
        REQUIRE(routes.routes[0].points.size() >= 2);
        prev = routes.routes[0].points.front();
      }
    }
    const std::vector<CanvasPoint> during = rig.bay().cable_routes().routes[0].points;
    rig.h().ui().mouse_button(0, false);
    rig.h().step();
    rig.h().settle();
    check_attached(rig, rig.ed().patch().cables[0]);
    const std::vector<CanvasPoint> after = rig.bay().cable_routes().routes[0].points;
    REQUIRE(after.size() == during.size());
    for (size_t i = 0; i < after.size(); ++i) {
      CHECK(after[i].x == doctest::Approx(during[i].x).epsilon(0.001));
      CHECK(after[i].y == doctest::Approx(during[i].y).epsilon(0.001));
    }
    const Rect moved = rig.bay().box_rect_screen(1);
    CHECK(moved.x0 > last_box.x + 1.0f);
    CHECK(rig.ed().patch().modules[0].pos[0] == doctest::Approx(40.0 + 80.0));
    CHECK(rig.ed().patch().modules[0].pos[1] == doctest::Approx(60.0 + 40.0));
  }
}

TEST_CASE("T5 Cable Amount -2..2 edits both Inlet and Parameter Cables through PatchEditor") {
  AmountRig rig;
  REQUIRE(rig.load_fixture("amount.json"));
  REQUIRE(rig.ed().patch().cables.size() == 2);
  CHECK(rig.ed().patch().cables[0].to.inlet == "in");
  CHECK(rig.ed().patch().cables[1].to.param == "gain");
  CHECK(rig.ed().set_cable_amount(0, -2.0));
  CHECK(rig.ed().patch().cables[0].amount == doctest::Approx(-2.0));
  CHECK(rig.ed().set_cable_amount(1, 2.0));
  CHECK(rig.ed().patch().cables[1].amount == doctest::Approx(2.0));

  std::vector<double> edits;
  rig.ed().on_edit = [&](const Edit& e) {
    if (e.kind == Edit::Structure) edits.push_back(e.value);
  };
  for (int index = 0; index < 2; ++index) {
    rig.panel().state().selected_cable = index;
    rig.h().settle();
    REQUIRE(rig.h().has("inspector/cable_amount"));
    rig.h().click("inspector/cable_amount/value");
    REQUIRE(rig.h().has("inspector/cable_amount/edit"));
    rig.h().type_text("0.5");
    rig.h().press(ImGuiKey_Enter);
    rig.h().release(ImGuiKey_Enter);
    rig.h().settle();
    CHECK(rig.ed().patch().cables[size_t(index)].amount == doctest::Approx(0.5));
    const Rect amount = rig.h().rect("inspector/cable_amount");
    rig.h().move(amount.cx(), amount.cy());
    rig.h().tap(ImGuiKey_End);
    CHECK(rig.ed().patch().cables[size_t(index)].amount == doctest::Approx(2.0));
    rig.h().tap(ImGuiKey_Home);
    CHECK(rig.ed().patch().cables[size_t(index)].amount == doctest::Approx(-2.0));
  }
  CHECK(edits.size() >= 4);
  for (double v : edits) CHECK(v >= -2.0);
}

TEST_CASE("T5 a Patch replaced during a Cable drag never loses another Cable") {
  for (bool keep_dragged : {false, true})
    for (bool onto_port : {false, true}) {
      CAPTURE(keep_dragged);
      CAPTURE(onto_port);
      Rig rig;
      REQUIRE(rig.load_fixture("interaction.json"));
      REQUIRE(rig.ed().add_cable(1, "out", 2, "in", ""));
      REQUIRE(rig.ed().add_cable(2, "out", 3, "in", ""));
      rig.h().settle();
      const CanvasPoint in = rig.port_screen(2, PortKind::Inlet, "in");
      const CanvasPoint other = rig.port_screen(4, PortKind::Inlet, "in");
      rig.h().ui().mouse_move(in.x, in.y);
      rig.h().settle();
      rig.h().ui().mouse_button(0, true);
      rig.h().step();
      REQUIRE(rig.bay().cable_drag_active());
      rig.h().ui().mouse_move(in.x + 20.0f, in.y + 60.0f);
      rig.h().step();
      pmo::Patch next = rig.ed().patch();
      std::reverse(next.cables.begin(), next.cables.end());
      if (!keep_dragged) next.cables.pop_back();
      rig.ed().replace_patch_silently(next);
      const CanvasPoint target = onto_port ? other : CanvasPoint{in.x + 40.0f, in.y + 160.0f};
      rig.h().ui().mouse_move(target.x, target.y);
      rig.h().step();
      CHECK(rig.bay().cable_drag_active() == keep_dragged);
      rig.h().ui().mouse_button(0, false);
      rig.h().step();
      rig.h().settle();
      const auto& cables = rig.ed().patch().cables;
      const auto kept = std::count_if(cables.begin(), cables.end(), [](const PatchCable& c) {
        return c.from.module == 2 && c.to.module == 3;
      });
      const auto dragged = std::count_if(cables.begin(), cables.end(), [](const PatchCable& c) {
        return c.from.module == 1 && c.to.module == 2;
      });
      CHECK(kept == 1);
      CHECK(dragged == 0);
      CHECK(cables.size() == (keep_dragged && onto_port ? 2 : 1));
    }
}
