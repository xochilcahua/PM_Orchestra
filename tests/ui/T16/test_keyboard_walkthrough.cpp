// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "../T17/harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t17test::WindowRig;

namespace {

std::string slurp_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}

TEST_CASE("T16 keyboard-only walkthrough: add Module, set a value, toggle Inspector, switch bays and save") {
  const std::string save_path = std::string(PMO_TEST_TMP_DIR) + "/t16_keyboard_save.json";
  std::error_code ec;
  std::filesystem::remove(save_path, ec);
  WindowRig rig(900, 600, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().set_file_path(save_path);
  rig.settle();
  REQUIRE(rig.app().bay() == Bay::Patch);
  REQUIRE(rig.ed().patch().modules.size() == 4);

  rig.h().tap(ImGuiKey_Tab);
  REQUIRE(rig.bay().add_module_modal_open());
  rig.h().type("vca");
  rig.h().tap(ImGuiKey_Enter);
  rig.settle();
  CHECK_FALSE(rig.bay().add_module_modal_open());
  REQUIRE(rig.ed().patch().modules.size() == 5);
  CHECK(rig.app().state().toast == "ADDED VCA 2");

  rig.h().tap(ImGuiKey_1);
  rig.settle();
  REQUIRE(rig.app().bay() == Bay::Control);
  const double gain_before = rig.ed().find_module(2)->params.at("gain");
  rig.h().tap(ImGuiKey_Tab);
  rig.h().tap(ImGuiKey_RightArrow);
  rig.h().tap(ImGuiKey_RightArrow);
  rig.settle();
  const double gain_after = rig.ed().find_module(2)->params.at("gain");
  CHECK(gain_after > gain_before);

  REQUIRE(rig.app().inspector_open());
  rig.h().tap(ImGuiKey_N);
  CHECK_FALSE(rig.app().inspector_open());
  rig.h().tap(ImGuiKey_N);
  CHECK(rig.app().inspector_open());

  rig.h().tap(ImGuiKey_2);
  CHECK(rig.app().bay() == Bay::Patch);
  rig.h().tap(ImGuiKey_1);
  CHECK(rig.app().bay() == Bay::Control);
  rig.h().tap(ImGuiKey_2);
  CHECK(rig.app().bay() == Bay::Patch);
  CHECK(rig.app().unsaved());

  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_S);
  rig.settle();
  REQUIRE(std::filesystem::exists(save_path));
  CHECK(slurp_file(save_path) == rig.ed().save());
  CHECK_FALSE(rig.app().unsaved());
}
