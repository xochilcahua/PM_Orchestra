// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/inspector_shell.h>
#include <tad/tokens.h>

#include "harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t6btest::Harness;
using t6btest::WindowRig;
using t6btest::inside;

TEST_CASE("T6b tooltips: unsaved dot shows Unsaved changes and hides when not hovered") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.h().settle();
  CHECK_FALSE(rig.app().unsaved());
  CHECK_FALSE(rig.h().has("topbar/unsaved"));
  REQUIRE(rig.commands().add_module("vca", 240.0, 260.0) != 0);
  rig.h().settle();
  REQUIRE(rig.app().unsaved());
  REQUIRE(rig.h().has("topbar/unsaved"));
  CHECK_FALSE(rig.app().state().unsaved_tooltip.visible);
  const Rect dot = rig.h().rect("topbar/unsaved");
  rig.h().move(dot.cx(), dot.cy());
  rig.h().settle();
  REQUIRE(rig.h().has("topbar/unsaved_tooltip"));
  CHECK(rig.app().state().unsaved_tooltip.visible);
  CHECK(rig.app().state().unsaved_tooltip.text == "Unsaved changes");
  const Rect tip = rig.h().rect("topbar/unsaved_tooltip");
  CHECK(inside(tip, rig.h().viewport()));
  CHECK(tip.w() > dot.w());
  const ColorTokens& c = rig.h().theme().colors().color;
  CHECK(rig.h().ui().image().at(int(tip.x0) + 2, int(tip.y0) + 2).r == c.panel.r);
  rig.h().move(600.0f, 400.0f);
  rig.h().settle();
  CHECK_FALSE(rig.app().state().unsaved_tooltip.visible);
  CHECK_FALSE(rig.h().has("topbar/unsaved_tooltip"));
}

TEST_CASE("T6b tooltips: Inspector handle shows Collapse and Expand Inspector (P)") {
  Harness h(800, 500);
  InspectorShellState state;
  state.open = true;
  state.behavior = InspectorBehavior::Overlay;
  h.set_scene([&] {
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(800.0f, 500.0f),
                                              to_u32(h.theme().colors().color.bg));
    draw_inspector_shell("inspector", Rect{0.0f, 0.0f, 800.0f, 500.0f}, state, h.theme(), h.fonts());
  });
  h.settle();
  REQUIRE(h.has("inspector/handle"));
  CHECK_FALSE(h.has("inspector/handle_tooltip"));
  Rect handle = h.rect("inspector/handle");
  h.move(handle.cx(), handle.cy());
  h.settle();
  REQUIRE(h.has("inspector/handle_tooltip"));
  CHECK(state.tooltip.visible);
  CHECK(state.tooltip.text == "Collapse Inspector (P)");
  CHECK(inside(h.rect("inspector/handle_tooltip"), h.viewport()));
  h.click("inspector/handle");
  h.settle();
  CHECK_FALSE(state.open);
  handle = h.rect("inspector/handle");
  h.move(400.0f, 400.0f);
  h.settle();
  CHECK_FALSE(state.tooltip.visible);
  h.move(handle.cx(), handle.cy());
  h.settle();
  REQUIRE(h.has("inspector/handle_tooltip"));
  CHECK(state.tooltip.text == "Expand Inspector (P)");
}

TEST_CASE("T6b tooltips: a port says what it takes when the pointer rests on it, and not on the way past") {
  WindowRig rig(1344, 756);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.h().settle();
  const std::string port = "patchbay/box/1/port/inlet/pitch";
  const char* tip = "patchbay/port_tooltip";
  REQUIRE(rig.h().has(port));
  const Rect pin = rig.h().rect(port);
  rig.h().move(pin.cx(), pin.cy());
  CHECK_FALSE(rig.h().has(tip));
  for (int i = 0; i < 60; ++i) rig.h().step();
  REQUIRE(rig.h().has(tip));
  CHECK(inside(rig.h().rect(tip), rig.h().viewport()));
  rig.h().move(pin.cx() + 60.0f, pin.cy() + 200.0f);
  rig.h().step();
  CHECK_FALSE(rig.h().has(tip));
}
