// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include "harness.h"

namespace {

using pmo::Json;
using pmo::ui::ThemeMode;
using pmo::ui::chrome::AlertKind;
using t17test::WindowRig;

Json data_of(const pmo::ui::PatchEditor& ed, uint32_t id) {
  const Json* data = ed.data_of(id);
  return data != nullptr ? *data : Json::object();
}

uint32_t open_module_editor(WindowRig& rig, const char* type, const char* window_widget) {
  const uint32_t id = rig.ed().add_module(type, 100.0, 100.0);
  REQUIRE(id != 0);
  rig.app().set_inspector_open(false);
  rig.settle();
  rig.select_module(id);
  rig.tap(ImGuiKey_I);
  REQUIRE(rig.has(window_widget));
  return id;
}

}

TEST_CASE("Curve editor keys do nothing while an alert is visible and work again after it closes") {
  WindowRig rig(1000, 700, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  const uint32_t id = open_module_editor(rig, "curve", "curve_edit/window");
  rig.click("curve_edit/add");
  REQUIRE(rig.has("curve_edit/point/2"));
  rig.click("curve_edit/point/1");
  const Json before = data_of(rig.ed(), id);
  REQUIRE(before.at("points").size() == 3);
  rig.app().show_alert(AlertKind::Error, "Blocked");
  rig.settle();
  REQUIRE(rig.app().state().alert.visible);
  rig.tap(ImGuiKey_Delete);
  CHECK(data_of(rig.ed(), id) == before);
  rig.app().dismiss_alert();
  rig.settle();
  CHECK_FALSE(rig.app().state().alert.visible);
  rig.tap(ImGuiKey_Delete);
  CHECK(data_of(rig.ed(), id).at("points").size() == 2);
}

TEST_CASE("Sequencer editor keys do nothing while an alert is visible and work again after it closes") {
  WindowRig rig(1000, 700, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  const uint32_t id = open_module_editor(rig, "sequencer", "seq/window");
  rig.click("seq/value/0");
  const Json before = data_of(rig.ed(), id);
  rig.app().show_alert(AlertKind::Error, "Blocked");
  rig.settle();
  REQUIRE(rig.app().state().alert.visible);
  rig.tap(ImGuiKey_RightBracket);
  CHECK(data_of(rig.ed(), id) == before);
  rig.app().dismiss_alert();
  rig.settle();
  CHECK_FALSE(rig.app().state().alert.visible);
  rig.tap(ImGuiKey_RightBracket);
  CHECK(data_of(rig.ed(), id).at("steps").at(0).at("length").get<int>() == 2);
}

TEST_CASE("Segments editor keys do nothing while an alert is visible and work again after it closes") {
  WindowRig rig(1000, 700, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  const uint32_t id = open_module_editor(rig, "segments", "seg/window");
  rig.click("seg/point/1");
  const Json before = data_of(rig.ed(), id);
  rig.app().show_alert(AlertKind::Error, "Blocked");
  rig.settle();
  REQUIRE(rig.app().state().alert.visible);
  rig.tap(ImGuiKey_Delete);
  CHECK(data_of(rig.ed(), id) == before);
  rig.app().dismiss_alert();
  rig.settle();
  CHECK_FALSE(rig.app().state().alert.visible);
  rig.tap(ImGuiKey_Delete);
  CHECK(data_of(rig.ed(), id).at("points").size() == 3);
}

TEST_CASE("Expression editor keys do nothing while an alert is visible and work again after it closes") {
  WindowRig rig(1000, 700, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  const uint32_t id = open_module_editor(rig, "expression", "expr/window");
  rig.click("expr/input");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_A);
  rig.tap(ImGuiKey_Backspace);
  rig.type("b");
  rig.click("expr/title");
  const Json before = data_of(rig.ed(), id);
  rig.app().show_alert(AlertKind::Error, "Blocked");
  rig.settle();
  REQUIRE(rig.app().state().alert.visible);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Enter);
  CHECK(data_of(rig.ed(), id) == before);
  rig.app().dismiss_alert();
  rig.settle();
  CHECK_FALSE(rig.app().state().alert.visible);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Enter);
  CHECK(data_of(rig.ed(), id).at("expr").get<std::string>() == "b");
}
