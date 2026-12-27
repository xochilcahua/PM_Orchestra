// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/registry.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t17test::WindowRig;

namespace {

struct Wire {
  int from;
  std::string outlet;
  int to;
  std::string port;
  double amount = 1.0;
};

std::string patch_of(const std::vector<Wire>& wires) {
  const auto module = [](int id, const std::string& type, int x, int y) {
    return "{\"id\":" + std::to_string(id) + ",\"type\":\"" + type + "\",\"density\":\"min\",\"pos\":[" +
           std::to_string(x) + "," + std::to_string(y) + "]}";
  };
  std::string text = "{\"format\":1,\"modules\":[" + module(1, "lfo", 40, 60) + "," + module(2, "noise", 40, 260) +
                     "," + module(3, "vca", 420, 60) + "," + module(4, "audio_out", 720, 60) + "," +
                     module(5, "mixer", 420, 260) + "],\"cables\":[";
  for (size_t i = 0; i < wires.size(); ++i) {
    const Wire& w = wires[i];
    const std::string kind = w.port == "gain" ? "param" : "inlet";
    text += std::string(i ? "," : "") + "{\"from\":{\"module\":" + std::to_string(w.from) + ",\"outlet\":\"" +
            w.outlet + "\"},\"to\":{\"module\":" + std::to_string(w.to) + ",\"" + kind + "\":\"" + w.port +
            "\"},\"amount\":" + std::to_string(w.amount) + "}";
  }
  return text + "],\"exposed\":[]}";
}

struct CableRig {
  explicit CableRig(const std::vector<Wire>& wires, ThemeMode mode = ThemeMode::Light, bool pictures = false)
      : rig(1100, 700, 1.0f, mode, "#C93B2B", 60, pictures) {
    REQUIRE(rig.load_text(patch_of(wires)));
    rig.app().set_inspector_open(false);
    rig.settle();
    rig.bay().set_view({0.0f, 0.0f, 1.0f});
    rig.history().clear();
    rig.settle();
    before = rig.saved();
  }

  CanvasPoint port(uint32_t module, PortKind kind, const std::string& id) {
    return rig.bay().port_center_screen(module, kind, id);
  }

  CanvasPoint body(uint32_t module) {
    const Rect header = rig.rect("patchbay/box/" + std::to_string(module) + "/header");
    return {header.cx() + 0.2f * header.w(), header.cy()};
  }

  void hold(CanvasPoint from, CanvasPoint to) {
    rig.move(from.x, from.y);
    rig.ui().mouse_button(0, true);
    rig.step();
    for (int i = 1; i <= 8; ++i) {
      rig.ui().mouse_move(from.x + (to.x - from.x) * float(i) / 8.0f, from.y + (to.y - from.y) * float(i) / 8.0f);
      rig.step();
    }
    rig.step();
  }

  void let_go() {
    rig.ui().mouse_button(0, false);
    rig.step();
    rig.settle();
  }

  void drag(CanvasPoint from, CanvasPoint to) {
    hold(from, to);
    let_go();
  }

  const std::vector<pmo::PatchCable>& cables() { return rig.ed().patch().cables; }

  void check_untouched() {
    CHECK(rig.saved() == before);
    CHECK(rig.history().undo_depth() == 0);
  }

  void check_undo_and_redo(const std::string& label) {
    const std::string after = rig.saved();
    REQUIRE(rig.history().undo_depth() == 1);
    REQUIRE(rig.history().undo());
    CHECK(rig.history().last_label() == label);
    CHECK(rig.saved() == before);
    REQUIRE(rig.history().redo());
    CHECK(rig.saved() == after);
  }

  std::string toast() { return rig.app().state().toast; }

  WindowRig rig;
  std::string before;
};

void check_cable(const pmo::PatchCable& c, uint32_t from, const std::string& outlet, uint32_t to,
                 const std::string& inlet, const std::string& param = "") {
  CHECK(c.from.module == from);
  CHECK(c.from.outlet == outlet);
  CHECK(c.to.module == to);
  CHECK(c.to.inlet == inlet);
  CHECK(c.to.param == param);
}

}

TEST_CASE("a Cable dropped on a used Inlet or Parameter replaces the old one in one undo step") {
  for (const std::string port : {"in", "gain"}) {
    CAPTURE(port);
    CableRig r({{1, "out", 3, port, 0.25}, {3, "out", 4, "left"}});
    int edits = 0;
    const auto passed_on = r.rig.ed().on_edit;
    r.rig.ed().on_edit = [&](const Edit& edit) {
      ++edits;
      if (passed_on) passed_on(edit);
    };
    const PortKind kind = port == "gain" ? PortKind::Parameter : PortKind::Inlet;
    r.drag(r.port(2, PortKind::Outlet, "out"), r.port(3, kind, port));
    CHECK(edits == 1);
    REQUIRE(r.cables().size() == 2);
    check_cable(r.cables()[0], 3, "out", 4, "left");
    check_cable(r.cables()[1], 2, "out", 3, port == "gain" ? "" : port, port == "gain" ? port : "");
    CHECK(r.cables()[1].amount == doctest::Approx(1.0));
    CHECK(r.rig.bay().selected_cable() == 1);
    CHECK(r.toast() == "REPLACED LFO OUT");
    r.check_undo_and_redo("REPLACE CABLE");
  }
}

TEST_CASE("the replaced Cable is faded and dashed while dragging, and the message names its source") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    CableRig r({{1, "out", 3, "in"}, {3, "out", 4, "left"}}, mode, true);
    const Color ink = r.rig.h().theme().colors().color.cable_audio;
    const auto solid_pixels = [&](size_t cable) {
      const std::vector<CanvasPoint> pts = r.rig.bay().cable_points_screen(cable);
      int solid = 0, all = 0;
      for (size_t i = 1; i < pts.size(); ++i) {
        const float length = std::hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
        for (float d = 8.0f; d < length - 8.0f; d += 1.0f) {
          const float t = d / length;
          ++all;
          solid += t17test::rgba_eq(r.rig.px(int(pts[i - 1].x + (pts[i].x - pts[i - 1].x) * t),
                                             int(pts[i - 1].y + (pts[i].y - pts[i - 1].y) * t)),
                                    ink);
        }
      }
      REQUIRE(all > 20);
      return double(solid) / all;
    };
    CHECK(solid_pixels(0) > 0.9);
    r.hold(r.port(2, PortKind::Outlet, "out"), r.port(3, PortKind::Inlet, "in"));
    CHECK(r.rig.bay().cable_drop_text() == "IN / REPLACES LFO OUT");
    CHECK(r.rig.has("patchbay/cable_target"));
    CHECK(solid_pixels(0) < 0.05);
    CHECK(solid_pixels(1) > 0.9);
    std::filesystem::create_directories(PMO_EVIDENCE_DIR);
    r.rig.ui().write_png(std::string(PMO_EVIDENCE_DIR) + "/replace_" +
                         (mode == ThemeMode::Light ? "light" : "dark") + ".png");
    const CanvasPoint away{560.0f, 620.0f};
    r.rig.ui().mouse_move(away.x, away.y);
    r.rig.step();
    r.rig.step();
    CHECK(r.rig.bay().cable_drop_text().empty());
    CHECK(solid_pixels(0) > 0.9);
    r.rig.tap(ImGuiKey_Escape);
    r.let_go();
    r.check_untouched();
  }
}

TEST_CASE("the message about the replaced Cable stays inside the window") {
  CableRig r({{1, "out", 4, "left"}});
  r.rig.ed().move_module(4, 1000.0, 60.0);
  r.rig.settle();
  r.hold(r.port(2, PortKind::Outlet, "out"), r.port(4, PortKind::Inlet, "left"));
  const Rect tag = r.rig.rect("patchbay/cable_target");
  const Rect canvas = r.rig.rect("patchbay/canvas");
  CHECK(tag.x0 >= canvas.x0);
  CHECK(tag.x1 <= canvas.x1);
  r.let_go();
}

TEST_CASE("nothing is planned any more once a Cable is dropped or let go") {
  for (const bool escape : {false, true}) {
    CAPTURE(escape);
    CableRig r({{2, "out", 3, "in"}, {1, "out", 3, "gain"}});
    const CanvasPoint to = r.port(3, PortKind::Parameter, "gain");
    r.hold(r.port(2, PortKind::Outlet, "out"), to);
    REQUIRE_FALSE(r.rig.bay().cable_drop_text().empty());
    if (escape) {
      r.rig.tap(ImGuiKey_Escape);
    } else {
      r.rig.ui().mouse_button(0, false);
      r.rig.step();
    }
    CHECK(r.rig.bay().cable_drop_text().empty());
    r.rig.ui().mouse_button(0, false);
    r.rig.step();
  }
}

TEST_CASE("a Cable dropped on a Module takes a free matching Inlet and never replaces") {
  SUBCASE("the Inlet with the Outlet's name first") {
    CableRig r({{5, "left", 3, "in"}});
    r.drag(r.port(5, PortKind::Outlet, "right"), r.body(4));
    REQUIRE(r.cables().size() == 2);
    check_cable(r.cables()[1], 5, "right", 4, "right");
    r.check_undo_and_redo("CONNECT CABLE");
  }
  SUBCASE("the next channel, not the right side of a used one") {
    CableRig r({{1, "out", 5, "in1_l"}});
    r.hold(r.port(2, PortKind::Outlet, "out"), r.body(5));
    CHECK(r.rig.bay().cable_drop_text() == "IN 2 L");
    r.let_go();
    REQUIRE(r.cables().size() == 2);
    check_cable(r.cables()[0], 1, "out", 5, "in1_l");
    check_cable(r.cables()[1], 2, "out", 5, "in2_l");
  }
  SUBCASE("no free Inlet connects nothing and says so") {
    CableRig r({{1, "out", 3, "in"}});
    r.hold(r.port(2, PortKind::Outlet, "out"), r.body(3));
    CHECK(r.rig.bay().cable_drop_text().empty());
    r.let_go();
    r.check_untouched();
    CHECK(r.toast() == "NO FREE INLET ON VCA");
    CHECK_FALSE(r.rig.has("patchbay/add_modal"));
  }
  SUBCASE("a carried Cable stays where it was when there is no free Inlet") {
    CableRig r({{1, "out", 3, "in"}, {2, "out", 4, "left"}});
    r.drag(r.port(4, PortKind::Inlet, "left"), r.body(3));
    r.check_untouched();
    CHECK(r.toast() == "NO FREE INLET ON VCA");
  }
  SUBCASE("its own Module is not fed back by accident") {
    CableRig r({});
    r.drag(r.port(3, PortKind::Outlet, "out"), r.body(3));
    r.check_untouched();
    CHECK(r.toast() == "DROP ON AN INLET TO CONNECT VCA TO ITSELF");
  }
  SUBCASE("from a free Inlet back to a Module's Outlet") {
    CableRig r({});
    r.drag(r.port(3, PortKind::Inlet, "in"), r.body(2));
    REQUIRE(r.cables().size() == 1);
    check_cable(r.cables()[0], 2, "out", 3, "in");
  }
}

TEST_CASE("a carried Cable replaces the one on the new port and keeps its amount") {
  CableRig r({{1, "out", 3, "in", 0.25}, {2, "out", 4, "left", 0.5}});
  r.drag(r.port(3, PortKind::Inlet, "in"), r.port(4, PortKind::Inlet, "left"));
  REQUIRE(r.cables().size() == 1);
  check_cable(r.cables()[0], 1, "out", 4, "left");
  CHECK(r.cables()[0].amount == doctest::Approx(0.25));
  CHECK(r.toast() == "REPLACED NOISE OUT");
  r.check_undo_and_redo("REPLACE CABLE");
}

TEST_CASE("a Cable that would change nothing makes no undo step") {
  SUBCASE("carried back to its own port") {
    CableRig r({{1, "out", 3, "in", 0.25}});
    const CanvasPoint in = r.port(3, PortKind::Inlet, "in");
    r.hold(in, {in.x - 120.0f, in.y + 90.0f});
    r.rig.ui().mouse_move(in.x, in.y);
    r.rig.step();
    r.let_go();
    r.check_untouched();
  }
  SUBCASE("carried back to its own Module") {
    CableRig r({{1, "out", 3, "in", 0.25}});
    r.drag(r.port(3, PortKind::Inlet, "in"), r.body(3));
    r.check_untouched();
  }
  SUBCASE("drawn again between the same ports") {
    CableRig r({{1, "out", 3, "in", 0.25}});
    r.drag(r.port(1, PortKind::Outlet, "out"), r.port(3, PortKind::Inlet, "in"));
    r.check_untouched();
    CHECK(r.toast() == "ALREADY CONNECTED");
  }
}

TEST_CASE("an older Patch with several Cables on one Inlet keeps them until a new one replaces them all") {
  const std::vector<Wire> summed = {{1, "out", 3, "in", 0.25}, {2, "out", 3, "in", 0.5}, {3, "out", 4, "left"}};
  SUBCASE("from an Outlet") {
    CableRig r(summed);
    REQUIRE(r.cables().size() == 3);
    r.hold(r.port(5, PortKind::Outlet, "left"), r.port(3, PortKind::Inlet, "in"));
    CHECK(r.rig.bay().cable_drop_text() == "IN / REPLACES 2 CABLES");
    r.let_go();
    REQUIRE(r.cables().size() == 2);
    check_cable(r.cables()[1], 5, "left", 3, "in");
    CHECK(r.toast() == "REPLACED 2 CABLES");
    r.check_undo_and_redo("REPLACE CABLE");
  }
  SUBCASE("from the Inlet itself") {
    CableRig r(summed);
    r.hold(r.port(3, PortKind::Inlet, "in"), r.port(5, PortKind::Outlet, "left"));
    CHECK(r.rig.bay().cable_drop_text() == "LEFT / REPLACES 2 CABLES");
    r.let_go();
    REQUIRE(r.cables().size() == 2);
    r.check_undo_and_redo("REPLACE CABLE");
  }
  SUBCASE("from the Inlet to a Module") {
    CableRig r(summed);
    r.drag(r.port(3, PortKind::Inlet, "in"), r.body(5));
    r.check_untouched();
    CHECK(r.toast() == "IN HAS CABLES. DROP ON AN OUTLET TO REPLACE THEM");
  }
  SUBCASE("a pasted copy keeps its own and touches no other") {
    CableRig r(summed);
    r.rig.bay().set_selected_modules({1, 2, 3});
    r.rig.settle();
    r.rig.chord(ImGuiMod_Shift, ImGuiKey_D);
    REQUIRE(r.cables().size() == 5);
    for (size_t i = 0; i < 3; ++i) check_cable(r.cables()[i], uint32_t(summed[i].from), summed[i].outlet,
                                              uint32_t(summed[i].to), summed[i].port);
    CHECK(r.cables()[3].to.module == r.cables()[4].to.module);
    CHECK(r.cables()[3].to.module > 5);
  }
}

TEST_CASE("add and connect from a used Inlet replaces its Cables in one step") {
  CableRig r({{1, "out", 3, "in", 0.25}, {2, "out", 3, "in", 0.5}});
  r.drag(r.port(3, PortKind::Inlet, "in"), {300.0f, 560.0f});
  REQUIRE(r.rig.has("patchbay/add_modal"));
  r.rig.type("analog osc");
  r.rig.tap(ImGuiKey_Enter);
  REQUIRE(r.cables().size() == 1);
  CHECK(r.cables()[0].from.module > 5);
  CHECK(r.cables()[0].to.module == 3);
  REQUIRE(r.rig.history().undo_depth() == 1);
  REQUIRE(r.rig.history().undo());
  CHECK(r.rig.saved() == r.before);
}
