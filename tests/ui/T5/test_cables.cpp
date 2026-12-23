// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/cables.h>
#include <patchbay/cable_layer.h>
#include <patchbay/canvas.h>
#include <patchbay/patch_editor.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::ParamInfo;
using pmo::Patch;
using pmo::PatchCable;
using pmo::Unit;
using t5test::fixture_path;
using t5test::slurp;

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

CanvasPoint endpoint_center(const std::vector<CanvasBox>& boxes, uint32_t module, PortKind kind,
                            std::string_view port) {
  bool found = false;
  const CanvasPoint p = port_world_center(boxes, CableEndpoint{module, kind, std::string(port)}, &found);
  REQUIRE(found);
  return p;
}

int attached_to_module(const Patch& patch, uint32_t module) {
  int n = 0;
  for (const PatchCable& c : patch.cables)
    if (c.from.module == module || c.to.module == module) ++n;
  return n;
}

}

TEST_CASE("T5 cable rules come from the real Registry and PatchEditor check_cable") {
  pmo::ensure_builtin_modules();
  const auto& reg = pmo::Registry::global();
  int types = 0;
  for (const auto& entry : reg.entries()) {
    REQUIRE(entry.info != nullptr);
    ++types;
    const pmo::ModuleInfo& info = *entry.info;
    PatchEditor ed(reg);
    REQUIRE(ed.add_module("noise", 0.0, 0.0) == 1);
    REQUIRE(ed.add_module(entry.info->type, 200.0, 0.0) == 2);
    const CableEndpoint source{1, PortKind::Outlet, "out"};
    for (const pmo::PortInfo& inlet : info.inlets) {
      INFO(info.type << " inlet " << inlet.id);
      const CableConnection c = resolve_cable_connection(ed, source, CableEndpoint{2, PortKind::Inlet, inlet.id});
      CHECK(c.ok);
      CHECK_FALSE(c.reversed);
      CHECK(c.from_module == 1);
      CHECK(c.from_outlet == "out");
      CHECK(c.to_module == 2);
      CHECK(c.to_inlet == inlet.id);
      CHECK(c.to_param.empty());
      CHECK(ed.check_cable(1, "out", 2, inlet.id, "").ok);
    }
    for (const ParamInfo& param : info.params) {
      INFO(info.type << " param " << param.id);
      const CableEndpoint target{2, PortKind::Parameter, param.id};
      const CableConnection c = resolve_cable_connection(ed, source, target);
      const CableCheck check = ed.check_cable(1, "out", 2, "", param.id);
      CHECK(c.ok == check.ok);
      if (param.unit == Unit::Choice) {
        CHECK_FALSE(c.ok);
        CHECK_FALSE(check.ok);
        CHECK(c.reason == "A Choice takes no Cables.");
        CHECK(check.reason == c.reason);
      } else {
        CHECK(c.ok);
        CHECK(check.ok);
        CHECK(c.to_param == param.id);
        CHECK(c.to_inlet.empty());
      }
      const CableConnection reverse = resolve_cable_connection(ed, target, source);
      CHECK(reverse.ok == c.ok);
      if (c.ok) {
        CHECK(reverse.reversed);
        CHECK(reverse.from_module == 1);
        CHECK(reverse.from_outlet == "out");
        CHECK(reverse.to_module == 2);
        CHECK(reverse.to_param == param.id);
      }
    }
  }
  CHECK(types == 27);

  PatchEditor ed(reg);
  REQUIRE(ed.add_module("lfo", 60.0, 80.0) == 1);
  REQUIRE(ed.add_module("vca", 300.0, 80.0) == 2);
  const CableEndpoint out{1, PortKind::Outlet, "out"};
  CHECK(resolve_cable_connection(ed, out, {2, PortKind::Outlet, "out"}).reason ==
        "A Cable runs from an Outlet to an Inlet or a Parameter.");
  CHECK(resolve_cable_connection(ed, out, {2, PortKind::Inlet, "nope"}).reason ==
        "That Module has no such Inlet.");
  CHECK(resolve_cable_connection(ed, out, {2, PortKind::Parameter, "nope"}).reason ==
        "That Module has no such Parameter.");
  CHECK(resolve_cable_connection(ed, {1, PortKind::Outlet, "nope"}, {2, PortKind::Inlet, "in"}).reason ==
        "A Cable runs from an Outlet to an Inlet or a Parameter.");
  CHECK(resolve_cable_connection(ed, {1, PortKind::Outlet, "out"}, {2, PortKind::Inlet, "in"}).ok);
  CHECK(resolve_cable_connection(ed, out, {1, PortKind::Inlet, "reset"}).ok);
  REQUIRE(ed.add_cable(1, "out", 2, "in", ""));
  REQUIRE(ed.add_cable(1, "out", 2, "in", ""));
  CHECK(ed.patch().cables.size() == 2);
  CHECK_FALSE(ed.check_cable(1, "out", 2, "", "nope").ok);
  CHECK(ed.check_cable(1, "out", 1, "reset", "").ok);

  REQUIRE(ed.set_cable_amount(0, -1.5));
  CHECK(ed.patch().cables[0].amount == doctest::Approx(-1.5));
  REQUIRE(ed.add_cable(1, "out", 2, "", "gain"));
  REQUIRE(ed.set_cable_amount(2, 2.0));
  CHECK(ed.patch().cables[2].amount == doctest::Approx(2.0));
  CHECK_FALSE(ed.set_cable_amount(2, std::nan("")));
  CHECK_FALSE(ed.set_cable_amount(2, HUGE_VAL));
  CHECK(ed.patch().cables[2].amount == doctest::Approx(2.0));
  CHECK_FALSE(ed.set_cable_amount(99, 1.0));
}

TEST_CASE("T5 feedback flags match core compilation order and allow self and summed cables") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(ed.load(slurp(fixture_path("crossing_feedback.json"))).ok);
  const std::vector<bool> flags = cable_feedback_flags(ed.patch());
  REQUIRE(flags.size() == 7);
  CHECK(flags == std::vector<bool>{false, false, false, false, true, false, false});
  for (size_t i = 0; i < flags.size(); ++i) CHECK(cable_is_feedback(ed.patch(), i) == flags[i]);
  CHECK_FALSE(cable_is_feedback(ed.patch(), 99));

  PatchEditor direct(pmo::Registry::global());
  REQUIRE(direct.add_module("vca", 0.0, 0.0) == 1);
  REQUIRE(direct.add_module("drive", 200.0, 0.0) == 2);
  REQUIRE(direct.add_cable(1, "out", 2, "in", ""));
  REQUIRE(direct.add_cable(2, "out", 1, "in", ""));
  REQUIRE(direct.add_cable(2, "out", 2, "out_dummy", "") == false);
  REQUIRE(direct.add_cable(2, "out", 2, "in", ""));
  REQUIRE(direct.add_cable(1, "out", 2, "in", ""));
  const std::vector<bool> dflags = cable_feedback_flags(direct.patch());
  REQUIRE(dflags.size() == 4);
  CHECK(dflags == std::vector<bool>{false, true, true, false});
  REQUIRE(direct.add_cable(1, "out", 1, "in", ""));
  CHECK(cable_is_feedback(direct.patch(), 4));
  CHECK(cable_feedback_flags(direct.patch()) == std::vector<bool>{false, true, true, false, true});
}

TEST_CASE("T5 routing is orthogonal, connects real port centres and finds crossings and junctions") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(ed.load(slurp(fixture_path("crossing_feedback.json"))).ok);
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  REQUIRE(boxes.size() == 6);
  const CableRouteResult result = route_cables(ed.patch(), boxes);
  REQUIRE(result.routes.size() == ed.patch().cables.size());
  const std::vector<bool> flags = cable_feedback_flags(ed.patch());
  for (size_t i = 0; i < result.routes.size(); ++i) {
    INFO("route " << i);
    const CableRoute& route = result.routes[i];
    const PatchCable& cable = ed.patch().cables[i];
    CHECK(route.index == i);
    CHECK(route.feedback == flags[i]);
    REQUIRE(route.points.size() >= 2);
    CHECK(orthogonal(route.points));
    const CanvasPoint from = endpoint_center(boxes, cable.from.module, PortKind::Outlet, cable.from.outlet);
    const CanvasPoint to = cable.to.param.empty()
                               ? endpoint_center(boxes, cable.to.module, PortKind::Inlet, cable.to.inlet)
                               : endpoint_center(boxes, cable.to.module, PortKind::Parameter, cable.to.param);
    CHECK(route.points.front().x == doctest::Approx(from.x).epsilon(0.0001));
    CHECK(route.points.front().y == doctest::Approx(from.y).epsilon(0.0001));
    CHECK(route.points.back().x == doctest::Approx(to.x).epsilon(0.0001));
    CHECK(route.points.back().y == doctest::Approx(to.y).epsilon(0.0001));
    for (const CanvasPoint& p : route.points) {
      CHECK(std::isfinite(p.x));
      CHECK(std::isfinite(p.y));
    }
  }
  CHECK_FALSE(result.junctions.empty());
  CHECK_FALSE(result.crossings.empty());

  const CableRoute& horizontal = result.routes[3];
  const CanvasPoint mid{0.5f * (horizontal.points.front().x + horizontal.points.back().x),
                        0.5f * (horizontal.points.front().y + horizontal.points.back().y)};
  CHECK(hit_test_cables(result, mid) == 3);
  CHECK(hit_test_cables(result, {mid.x, mid.y + 5.0f}) == 3);
  CHECK(hit_test_cables(result, {mid.x, mid.y + 10.0f}) == -1);
  CHECK(polyline_distance(horizontal.points, mid) == doctest::Approx(0.0f).epsilon(0.0001));
  CHECK(polyline_distance(horizontal.points, {mid.x, mid.y + 5.0f}) == doctest::Approx(5.0f).epsilon(0.0001));

  const std::vector<CanvasPoint> preview = route_preview_points({10.0f, 20.0f}, {114.0f, 76.0f});
  REQUIRE(preview.size() >= 2);
  CHECK(orthogonal(preview));
  CHECK(preview.front().x == doctest::Approx(10.0f));
  CHECK(preview.front().y == doctest::Approx(20.0f));
  CHECK(preview.back().x == doctest::Approx(114.0f));
  CHECK(preview.back().y == doctest::Approx(76.0f));
  CHECK(preview[1].x == doctest::Approx(62.0f));
}

TEST_CASE("T5 selection highlighting traces modules, bypassed modules and selected cables") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(ed.load(slurp(fixture_path("crossing_feedback.json"))).ok);
  const CableHighlight selected = selected_cable_highlight(ed.patch(), 0);
  CHECK(selected.cables == std::set<size_t>{0});
  CHECK(selected.ports == std::set<CablePortKey>{{1, PortKind::Outlet, "out"}, {2, PortKind::Inlet, "in"}});
  CHECK(selected_cable_highlight(ed.patch(), -1).cables.empty());
  CHECK(selected_cable_highlight(ed.patch(), 99).cables.empty());

  const CableHighlight traced = trace_cable_highlight(ed.patch(), {1});
  CHECK(traced.cables == std::set<size_t>{0, 2, 4, 5});
  CHECK(traced.ports.count({1, PortKind::Outlet, "out"}) == 1);
  CHECK(traced.ports.count({2, PortKind::Inlet, "in"}) == 1);
  CHECK(traced.ports.count({2, PortKind::Parameter, "drive"}) == 1);

  Patch bypassed = ed.patch();
  bypassed.modules[1].bypass = true;
  const CableHighlight through = trace_cable_highlight(bypassed, {1});
  CHECK(through.cables == std::set<size_t>{0, 1, 2, 4, 5});
  CHECK(through.cables.count(6) == 0);
  const CableHighlight upstream = trace_cable_highlight(bypassed, {3});
  CHECK(upstream.cables == std::set<size_t>{1});
}

TEST_CASE("T5 router caches unchanged routes and reroutes only moved cables") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(ed.load(slurp(fixture_path("stress100_200.json"))).ok);
  REQUIRE(ed.patch().modules.size() == 100);
  REQUIRE(ed.patch().cables.size() == 200);
  std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  REQUIRE(boxes.size() == 100);
  CableRouter router;
  router.update(ed.patch(), boxes);
  CHECK(router.last_routed_cables() == 200);
  CHECK(router.result().routes.size() == 200);
  for (const CableRoute& route : router.result().routes) {
    REQUIRE(route.points.size() >= 2);
    CHECK(orthogonal(route.points));
  }
  router.update(ed.patch(), boxes);
  CHECK(router.last_routed_cables() == 0);

  const std::vector<CanvasPoint> untouched_before = router.result().routes[199].points;
  const std::vector<CanvasPoint> moved_before = router.result().routes[0].points;
  REQUIRE(router.result().routes[0].index == 0);
  REQUIRE(ed.patch().cables[0].from.module == 1);
  for (CanvasBox& box : boxes)
    if (box.module == 1) t5test::translate_box(box, 36.0f, -14.0f);
  router.update(ed.patch(), boxes);
  const int affected = attached_to_module(ed.patch(), 1);
  CHECK(affected == 9);
  CHECK(router.last_routed_cables() == size_t(affected));
  CHECK(router.result().routes[199].points.size() == untouched_before.size());
  for (size_t i = 0; i < untouched_before.size(); ++i) {
    CHECK(router.result().routes[199].points[i].x == doctest::Approx(untouched_before[i].x));
    CHECK(router.result().routes[199].points[i].y == doctest::Approx(untouched_before[i].y));
  }
  const CableRoute& moved = router.result().routes[0];
  const PatchCable& mc = ed.patch().cables[0];
  const CanvasPoint from = endpoint_center(boxes, mc.from.module, PortKind::Outlet, mc.from.outlet);
  const CanvasPoint to = endpoint_center(boxes, mc.to.module, PortKind::Inlet, mc.to.inlet);
  CHECK(moved.points.front().x == doctest::Approx(from.x).epsilon(0.0001));
  CHECK(moved.points.front().y == doctest::Approx(from.y).epsilon(0.0001));
  CHECK(moved.points.back().x == doctest::Approx(to.x).epsilon(0.0001));
  CHECK(moved.points.back().y == doctest::Approx(to.y).epsilon(0.0001));
  CHECK_FALSE(moved_before.front().x == moved.points.front().x);
  router.update(ed.patch(), boxes);
  CHECK(router.last_routed_cables() == 0);
  router.invalidate();
  router.update(ed.patch(), boxes);
  CHECK(router.last_routed_cables() == 200);
  CHECK(router.update_count() == 6);
}
