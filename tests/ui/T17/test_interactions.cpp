// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/bypass.h>
#include <patchbay/menus.h>
#include <patchbay/shortcuts.h>

#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t17test::WindowRig;
using t17test::inside;
using t17test::menu_index;

namespace {

void open_module_menu(WindowRig& rig, uint32_t module) {
  const Rect header = rig.rect("patchbay/box/" + std::to_string(module) + "/header");
  rig.right_click(header.cx(), header.cy());
  rig.settle();
  REQUIRE(rig.bay().context_menu_open());
}

void click_menu(WindowRig& rig, const std::string& label) {
  const int index = menu_index(rig.bay().context_menu_items(), label);
  REQUIRE(index >= 0);
  rig.click("patchbay/menu/item/" + std::to_string(index));
  rig.settle();
}

}

TEST_CASE("T17 module menu: Bypass/Enable toggles selected Modules, forbidden types omit it and error simulation is gone") {
  WindowRig rig(900, 600);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().set_inspector_open(false);
  rig.settle();
  rig.fit();
  const std::string start = rig.saved();
  rig.history().clear();

  open_module_menu(rig, 2);
  const std::vector<MenuItem> items = rig.bay().context_menu_items();
  const int bypass = menu_index(items, "BYPASS MODULE");
  REQUIRE(bypass >= 0);
  CHECK(items[size_t(bypass)].shortcut == "B");
  CHECK(menu_index(items, "ENABLE MODULE") < 0);
  CHECK(menu_index(items, "SIMULATE MODULE ERROR") < 0);
  CHECK(menu_index(items, "CLEAR ERROR STATE") < 0);
  CHECK(inside(rig.rect("patchbay/menu"), rig.h().viewport()));
  click_menu(rig, "BYPASS MODULE");
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK(rig.history().undo_depth() == 1);
  CHECK(rig.app().state().toast == "BYPASSED VCA");
  CHECK(rig.has("patchbay/box/2/header/bypass_tag"));

  open_module_menu(rig, 2);
  CHECK(menu_index(rig.bay().context_menu_items(), "BYPASS MODULE") < 0);
  CHECK(menu_index(rig.bay().context_menu_items(), "ENABLE MODULE") >= 0);
  click_menu(rig, "ENABLE MODULE");
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  CHECK_FALSE(*rig.ed().find_module(2)->bypass);
  CHECK(rig.history().undo_depth() == 2);
  CHECK(rig.app().state().toast == "ENABLED VCA");
  CHECK_FALSE(rig.has("patchbay/box/2/header/bypass_tag"));

  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK(rig.history().last_label() == "ENABLE MODULE(S)");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  CHECK(rig.history().undo_depth() == 0);
  CHECK(rig.history().last_label() == "BYPASS MODULE(S)");

  open_module_menu(rig, 1);
  const std::vector<MenuItem> audio_in = rig.bay().context_menu_items();
  CHECK(menu_index(audio_in, "BYPASS MODULE") < 0);
  CHECK(menu_index(audio_in, "ENABLE MODULE") < 0);
  CHECK(menu_index(audio_in, "SIMULATE MODULE ERROR") < 0);
  CHECK(menu_index(audio_in, "CLEAR ERROR STATE") < 0);
  rig.tap(ImGuiKey_Escape);

  rig.bay().set_module_error(2, "DSP GUARD: REAL MODULE ERROR");
  rig.settle();
  REQUIRE(rig.has("patchbay/box/2/error_bar"));
  open_module_menu(rig, 2);
  const std::vector<MenuItem> errored = rig.bay().context_menu_items();
  CHECK(menu_index(errored, "SIMULATE MODULE ERROR") < 0);
  CHECK(menu_index(errored, "CLEAR ERROR STATE") < 0);
  CHECK(menu_index(errored, "BYPASS MODULE") >= 0);
  rig.tap(ImGuiKey_Escape);
  CHECK(rig.has("patchbay/box/2/error_bar"));
  rig.bay().clear_module_error(2);
}

TEST_CASE("T17 module menu multi-selection toggles every bypassable Module as one undo step") {
  WindowRig rig(900, 600);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().set_inspector_open(false);
  rig.settle();
  rig.fit();
  rig.bay().set_selected_modules({2, 4});
  rig.settle();
  const std::string start = rig.saved();
  rig.history().clear();

  open_module_menu(rig, 2);
  click_menu(rig, "BYPASS MODULE");
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  REQUIRE(rig.ed().find_module(4)->bypass.has_value());
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK(*rig.ed().find_module(4)->bypass);
  CHECK(rig.history().undo_depth() == 1);
  CHECK(rig.app().state().toast == "BYPASSED 2 MODULES");

  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  CHECK(rig.history().undo_depth() == 0);
  CHECK(rig.history().last_label() == "BYPASS MODULE(S)");

  open_module_menu(rig, 4);
  click_menu(rig, "BYPASS MODULE");
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  REQUIRE(rig.ed().find_module(4)->bypass.has_value());
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK(*rig.ed().find_module(4)->bypass);
  CHECK(rig.history().undo_depth() == 1);
}

TEST_CASE("T17 shortcut D toggles selection, respects text fields and menus and ignores forbidden or empty selections") {
  WindowRig rig(900, 600);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().set_inspector_open(false);
  rig.settle();
  rig.fit();
  const std::string start = rig.saved();
  rig.bay().clear_selection();
  rig.settle();
  rig.history().clear();
  rig.tap(ImGuiKey_D);
  CHECK(rig.saved() == start);
  CHECK(rig.history().undo_depth() == 0);

  rig.select_module(2);
  rig.history().clear();
  rig.tap(ImGuiKey_D);
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK(rig.history().undo_depth() == 1);
  CHECK(rig.app().state().toast == "BYPASSED VCA");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  CHECK(rig.history().last_label() == "BYPASS MODULE(S)");

  rig.bay().set_selected_modules({2, 4});
  rig.settle();
  rig.history().clear();
  const std::string mixture_start = rig.saved();
  REQUIRE(rig.ed().set_bypass(2, true));
  rig.history().clear();
  rig.tap(ImGuiKey_D);
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  REQUIRE(rig.ed().find_module(4)->bypass.has_value());
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK(*rig.ed().find_module(4)->bypass);
  CHECK(rig.history().undo_depth() == 1);
  CHECK(rig.app().state().toast == "BYPASSED 2 MODULES");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved().find("\"id\": 4") != std::string::npos);
  CHECK_FALSE(rig.ed().find_module(4)->bypass.value_or(false));
  CHECK(rig.history().last_label() == "BYPASS MODULE(S)");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  REQUIRE(rig.ed().find_module(4)->bypass.has_value());
  CHECK(*rig.ed().find_module(4)->bypass);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  rig.history().clear();
  rig.ed().set_bypass(2, false);
  rig.bay().clear_selection();
  rig.settle();
  CHECK(rig.saved() != mixture_start);

  rig.select_module(1);
  rig.history().clear();
  const std::string before_forbidden = rig.saved();
  const std::string toast_before = rig.app().state().toast;
  rig.tap(ImGuiKey_D);
  CHECK(rig.saved() == before_forbidden);
  CHECK(rig.history().undo_depth() == 0);
  CHECK(rig.app().state().toast == toast_before);

  rig.bay().set_selected_modules({2, 3});
  rig.settle();
  rig.history().clear();
  const std::string mixed_start = rig.saved();
  rig.tap(ImGuiKey_D);
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK_FALSE(rig.ed().find_module(3)->bypass.value_or(false));
  CHECK(rig.history().undo_depth() == 1);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == mixed_start);
  rig.history().clear();

  rig.select_module(2);
  rig.app().select_bay(pmo::ui::chrome::Bay::Preset);
  rig.settle();
  rig.click("file/path");
  rig.type("d");
  rig.tap(ImGuiKey_D);
  CHECK_FALSE(rig.ed().find_module(2)->bypass.value_or(false));
  CHECK(rig.history().undo_depth() == 0);
  rig.tap(ImGuiKey_Escape);
  rig.app().select_bay(pmo::ui::chrome::Bay::Patch);
  rig.settle();

  rig.select_module(2);
  open_module_menu(rig, 2);
  rig.tap(ImGuiKey_D);
  CHECK_FALSE(rig.ed().find_module(2)->bypass.value_or(false));
  CHECK(rig.history().undo_depth() == 0);
  CHECK(rig.bay().context_menu_open());
  rig.tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.bay().context_menu_open());

  PatchShortcutInput in;
  in.patch_bay_active = true;
  in.has_selection = true;
  in.selected_count = 1;
  const PatchShortcutResult r = match_patch_shortcut(int(ImGuiKey_D), in);
  CHECK(r.handled);
  CHECK(r.action == PatchShortcutAction::ToggleBypass);
  in.has_selection = false;
  in.selected_count = 0;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_D), in).handled);
}

TEST_CASE("T17 Inspector bypass checkbox toggles real Modules, rejects forbidden types and stays out of multi-selection") {
  WindowRig rig(1000, 650);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.settle();
  const std::string start = rig.saved();
  rig.select_module(2);
  REQUIRE(rig.has("inspector/bypass"));
  REQUIRE(rig.has("inspector/bypass/check"));
  CHECK(inside(rig.rect("inspector/bypass"), rig.rect("inspector")));
  CHECK(rig.rect("inspector/bypass").y0 > rig.rect("inspector/param/gain").y1);
  rig.history().clear();
  rig.click("inspector/bypass/check");
  rig.settle();
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK(rig.history().undo_depth() == 1);
  CHECK(rig.app().state().toast == "BYPASSED VCA");
  CHECK(rig.has("patchbay/box/2/header/bypass_tag"));

  rig.click("inspector/bypass/check");
  rig.settle();
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  CHECK_FALSE(*rig.ed().find_module(2)->bypass);
  CHECK(rig.history().undo_depth() == 2);
  CHECK(rig.app().state().toast == "ENABLED VCA");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(*rig.ed().find_module(2)->bypass);
  CHECK(rig.history().last_label() == "ENABLE MODULE(S)");
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  CHECK(rig.history().last_label() == "BYPASS MODULE(S)");

  rig.select_module(3);
  REQUIRE(rig.has("inspector/bypass"));
  REQUIRE(rig.has("inspector/bypass/check"));
  rig.history().clear();
  rig.click("inspector/bypass/check");
  rig.settle();
  CHECK_FALSE(rig.ed().find_module(3)->bypass.value_or(false));
  CHECK(rig.history().undo_depth() == 0);
  CHECK(rig.saved() == start);

  rig.bay().set_selected_modules({2, 4});
  rig.settle();
  CHECK_FALSE(rig.has("inspector/bypass"));
  CHECK(rig.has("inspector/heading"));
}
