// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/menus.h>
#include <tad/popups.h>

#include "harness.h"

using namespace pmo::ui;
using t6btest::WindowRig;
using t6btest::cable_click_point;
using t6btest::fixture_path;
using t6btest::inside;
using t6btest::menu_index;
using t6btest::slurp;

namespace {

CanvasPoint background_point(const WindowRig& rig) {
  for (float y = 80.0f; y < float(rig.height()) - 40.0f; y += 24.0f)
    for (float x = 40.0f; x < float(rig.width()) - 40.0f; x += 24.0f) {
      if (rig.bay().hit_test({x, y}).kind != HitKind::Background) continue;
      if (rig.bay().hit_test_cable({x, y}) >= 0) continue;
      bool near_box = false;
      for (const CanvasBox& b : rig.bay().boxes()) {
        const Rect r = rig.bay().box_rect_screen(b.module);
        if (x >= r.x0 - 10.0f && x <= r.x1 + 10.0f && y >= r.y0 - 10.0f && y <= r.y1 + 10.0f) near_box = true;
      }
      if (!near_box) return {x, y};
    }
  return {700.0f, 460.0f};
}

bool has_label_prefix(const std::vector<MenuItem>& items, std::string_view prefix) {
  for (const MenuItem& item : items)
    if (item.label.rfind(prefix, 0) == 0) return true;
  return false;
}

int index_prefix(const std::vector<MenuItem>& items, std::string_view prefix) {
  for (size_t i = 0; i < items.size(); ++i)
    if (items[i].label.rfind(prefix, 0) == 0) return int(i);
  return -1;
}

void click_menu(const WindowRig& rig, const std::string& name) {
  const_cast<WindowRig&>(rig).h().click("patchbay/menu/item/" + std::to_string(menu_index(rig.bay().context_menu_items(), name)));
}

}

TEST_CASE("T6b Add-Module modal: Tab, search, groups, keyboard pick, click pick, hidden Types and undo") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.fit();
  rig.app().set_inspector_open(false);
  rig.h().settle();
  REQUIRE(rig.bay().boxes().size() == 10);

  rig.h().move(260.0f, 220.0f);
  rig.h().tap(ImGuiKey_Tab);
  REQUIRE(rig.bay().add_module_modal_open());
  REQUIRE(rig.h().has("patchbay/add_modal"));
  CHECK(rig.h().has("patchbay/add_modal/header"));
  CHECK(rig.h().has("patchbay/add_modal/search"));
  CHECK(rig.h().has("patchbay/add_modal/list"));
  CHECK(rig.h().has("patchbay/add_modal/item/note_in"));
  CHECK(rig.h().has("patchbay/add_modal/item/audio_in"));
  CHECK(inside(rig.h().rect("patchbay/add_modal"), rig.h().viewport()));

  rig.h().type("vca");
  REQUIRE(rig.h().has("patchbay/add_modal/item/vca"));
  CHECK_FALSE(rig.h().has("patchbay/add_modal/item/audio_in"));
  CHECK(rig.h().has("patchbay/add_modal/group/0"));
  const size_t modules = rig.ed().patch().modules.size();
  rig.h().tap(ImGuiKey_Enter);
  CHECK_FALSE(rig.bay().add_module_modal_open());
  CHECK(rig.ed().patch().modules.size() == modules + 1);
  const pmo::PatchModule* added = rig.ed().find_module(11);
  REQUIRE(added != nullptr);
  CHECK(added->type == "vca");
  CHECK(added->label.has_value());
  if (added->label) CHECK(*added->label == "VCA 2");
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{11});
  CHECK(rig.app().state().toast == "ADDED VCA 2");
  REQUIRE(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().modules.size() == modules);

  rig.h().move(200.0f, 200.0f);
  rig.h().tap(ImGuiKey_Tab);
  REQUIRE(rig.bay().add_module_modal_open());
  rig.h().type("reverb");
  REQUIRE(rig.h().has("patchbay/add_modal/item/reverb"));
  rig.h().click("patchbay/add_modal/item/reverb");
  rig.h().settle();
  CHECK_FALSE(rig.bay().add_module_modal_open());
  CHECK(rig.ed().patch().modules.size() == modules + 1);
  CHECK(rig.app().state().toast == "ADDED REVERB 2");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);

  rig.h().tap(ImGuiKey_Tab);
  REQUIRE(rig.bay().add_module_modal_open());
  rig.h().type("string");
  REQUIRE(rig.h().has("patchbay/add_modal/item/string"));
  rig.h().click("patchbay/add_modal/item/string");
  rig.h().settle();
  CHECK_FALSE(rig.bay().add_module_modal_open());
  CHECK(rig.ed().patch().modules.size() == modules + 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);

  rig.h().tap(ImGuiKey_Tab);
  REQUIRE(rig.bay().add_module_modal_open());
  rig.h().type("no_such_module");
  CHECK(rig.h().has("patchbay/add_modal/empty"));
  CHECK_FALSE(rig.h().has("patchbay/add_modal/item/no_such_module"));
  rig.h().type("midi_out");
  CHECK(rig.h().has("patchbay/add_modal/empty"));
  rig.h().tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.bay().add_module_modal_open());
  CHECK(rig.ed().patch().modules.size() == modules);
}

TEST_CASE("T6b canvas and module context menus: add, arrange, undo, density, duplicate, delete, extension and bypass") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.fit();
  rig.app().set_inspector_open(false);
  rig.h().settle();

  const CanvasPoint bg = background_point(rig);
  rig.h().right_click(bg.x, bg.y);
  REQUIRE(rig.bay().context_menu_open());
  REQUIRE(rig.h().has("patchbay/menu"));
  const std::vector<MenuItem> canvas_items = rig.bay().context_menu_items();
  CHECK(menu_index(canvas_items, "ADD MODULE...") >= 0);
  CHECK(menu_index(canvas_items, "AUTO-ARRANGE ALL") >= 0);
  CHECK(menu_index(canvas_items, "UNDO") >= 0);
  CHECK(menu_index(canvas_items, "REDO") >= 0);
  CHECK_FALSE(has_label_prefix(canvas_items, "BYPASS"));
  CHECK(inside(rig.h().rect("patchbay/menu"), rig.h().viewport()));

  rig.h().click("patchbay/menu/item/" + std::to_string(menu_index(canvas_items, "ADD MODULE...")));
  rig.h().settle();
  CHECK_FALSE(rig.bay().context_menu_open());
  CHECK(rig.bay().add_module_modal_open());
  rig.h().tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.bay().add_module_modal_open());

  rig.h().right_click(bg.x, bg.y);
  REQUIRE(rig.bay().context_menu_open());
  rig.h().click("patchbay/menu/item/" + std::to_string(menu_index(rig.bay().context_menu_items(), "AUTO-ARRANGE ALL")));
  rig.h().settle();
  CHECK(rig.app().state().toast == "ARRANGED ALL (SHIFT+A)");
  REQUIRE(rig.history().can_undo());
  rig.h().right_click(bg.x, bg.y);
  REQUIRE(rig.bay().context_menu_open());
  rig.h().click("patchbay/menu/item/" + std::to_string(menu_index(rig.bay().context_menu_items(), "UNDO")));
  rig.h().settle();
  CHECK(rig.app().state().toast == "UNDO: AUTO-ARRANGE ALL");
  rig.h().right_click(bg.x, bg.y);
  REQUIRE(rig.bay().context_menu_open());
  rig.h().click("patchbay/menu/item/" + std::to_string(menu_index(rig.bay().context_menu_items(), "REDO")));
  rig.h().settle();
  CHECK(rig.app().state().toast == "REDO: AUTO-ARRANGE ALL");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);

  rig.fit();
  rig.select_module(1);
  const Rect hdr = rig.h().rect("patchbay/box/1/header");
  rig.h().right_click(hdr.cx(), hdr.cy());
  REQUIRE(rig.bay().context_menu_open());
  const std::vector<MenuItem> mod_items = rig.bay().context_menu_items();
  CHECK(menu_index(mod_items, "CYCLE VIEW DENSITY") >= 0);
  CHECK(menu_index(mod_items, "DUPLICATE") >= 0);
  CHECK(menu_index(mod_items, "DELETE") >= 0);
  CHECK(menu_index(mod_items, "OPEN MODES EDITOR") < 0);
  CHECK(menu_index(mod_items, "BYPASS MODULE") >= 0);
  CHECK(menu_index(mod_items, "SIMULATE MODULE ERROR") < 0);
  CHECK(menu_index(mod_items, "CLEAR ERROR STATE") < 0);

  rig.h().click("patchbay/menu/item/" + std::to_string(menu_index(mod_items, "CYCLE VIEW DENSITY")));
  rig.h().settle();
  CHECK(*rig.ed().find_module(1)->density == pmo::ModuleDensity::Compact);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(*rig.ed().find_module(1)->density == pmo::ModuleDensity::Expanded);

  const size_t modules = rig.ed().patch().modules.size();
  rig.h().right_click(rig.box_rect(1).x0 + 30.0f, rig.box_rect(1).y0 + 10.0f);
  REQUIRE(rig.bay().context_menu_open());
  rig.h().click("patchbay/menu/item/" + std::to_string(menu_index(rig.bay().context_menu_items(), "DUPLICATE")));
  rig.h().settle();
  CHECK(rig.ed().patch().modules.size() == modules + 1);
  CHECK(rig.app().state().toast == "DUPLICATED ANALOG OSC 2");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().modules.size() == modules);

  rig.h().right_click(rig.box_rect(2).x0 + 30.0f, rig.box_rect(2).y0 + 10.0f);
  REQUIRE(rig.bay().context_menu_open());
  rig.h().click("patchbay/menu/item/" + std::to_string(menu_index(rig.bay().context_menu_items(), "DELETE")));
  rig.h().settle();
  CHECK(rig.ed().find_module(2) == nullptr);
  CHECK(rig.app().state().toast == "DELETED MODULE");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().find_module(2) != nullptr);

  rig.fit();
  uint32_t opened = 0;
  rig.bay().set_on_open_editor([&](uint32_t id) { opened = id; });
  rig.h().right_click(rig.box_rect(8).x0 + 30.0f, rig.box_rect(8).y0 + 10.0f);
  REQUIRE(rig.bay().context_menu_open());
  const std::vector<MenuItem> modal_items = rig.bay().context_menu_items();
  REQUIRE(menu_index(modal_items, "OPEN MODES EDITOR") >= 0);
  rig.h().click("patchbay/menu/item/" + std::to_string(menu_index(modal_items, "OPEN MODES EDITOR")));
  rig.h().settle();
  CHECK(opened == 8);

  uint32_t extended = 0;
  rig.bay().set_module_menu_extension([&](std::vector<MenuItem>& items, uint32_t id) {
    MenuItem custom;
    custom.label = "CUSTOM TOOL";
    custom.on_click = [&, id] { extended = id; };
    items.insert(items.begin(), custom);
  });
  rig.h().right_click(rig.box_rect(1).x0 + 30.0f, rig.box_rect(1).y0 + 10.0f);
  REQUIRE(rig.bay().context_menu_open());
  REQUIRE(rig.h().has("patchbay/menu/item/0"));
  CHECK(rig.bay().context_menu_items()[0].label == "CUSTOM TOOL");
  rig.h().click("patchbay/menu/item/0");
  rig.h().settle();
  CHECK(extended == 1);
}

TEST_CASE("T6b port and cable context menus disconnect through history and no menu appears on an unattached port") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.fit();
  rig.app().set_inspector_open(false);
  rig.h().settle();

  const CanvasPoint inlet = rig.port_point(3, PortKind::Inlet, "in");
  rig.h().right_click(inlet.x, inlet.y);
  REQUIRE(rig.bay().context_menu_open());
  const std::vector<MenuItem> port_items = rig.bay().context_menu_items();
  CHECK(has_label_prefix(port_items, "DISCONNECT "));
  const int first = index_prefix(port_items, "DISCONNECT ");
  REQUIRE(first >= 0);
  const size_t cables = rig.ed().patch().cables.size();
  rig.h().click("patchbay/menu/item/" + std::to_string(first));
  rig.h().settle();
  CHECK(rig.ed().patch().cables.size() == cables - 1);
  CHECK(rig.app().state().toast == "DISCONNECTED CABLE");
  REQUIRE(rig.history().can_undo());
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().cables.size() == cables);

  const CanvasPoint outlet = rig.port_point(1, PortKind::Outlet, "out");
  rig.h().right_click(outlet.x, outlet.y);
  REQUIRE(rig.bay().context_menu_open());
  const int out_item = menu_index(rig.bay().context_menu_items(), "DISCONNECT 1 CABLE(S)");
  REQUIRE(out_item >= 0);
  rig.h().click("patchbay/menu/item/" + std::to_string(out_item));
  rig.h().settle();
  CHECK(rig.ed().patch().cables.size() == cables - 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().cables.size() == cables);

  rig.fit();
  const CanvasPoint free_inlet = rig.port_point(4, PortKind::Inlet, "in");
  rig.h().right_click(free_inlet.x, free_inlet.y);
  CHECK_FALSE(rig.bay().context_menu_open());

  rig.bay().set_selected_modules({4});
  rig.h().settle();
  const CanvasPoint mid = cable_click_point(rig, 0);
  rig.h().right_click(mid.x, mid.y);
  REQUIRE(rig.bay().context_menu_open());
  CHECK(rig.bay().selected_cable() == 0);
  CHECK(rig.bay().selected_modules().empty());
  const std::vector<MenuItem> cable_items = rig.bay().context_menu_items();
  CHECK(has_label_prefix(cable_items, "INSPECT CABLE"));
  const int disconnect = menu_index(cable_items, "DISCONNECT CABLE");
  REQUIRE(disconnect >= 0);
  rig.h().click("patchbay/menu/item/" + std::to_string(disconnect));
  rig.h().settle();
  CHECK(rig.ed().patch().cables.size() == cables - 1);
  CHECK(rig.app().state().toast == "DISCONNECTED CABLE");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().cables.size() == cables);
}

TEST_CASE("T6b context menus close on Escape and outside click and empty wire drop opens Add and Connect") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.fit();
  rig.app().set_inspector_open(false);
  rig.h().settle();

  const CanvasPoint bg = background_point(rig);
  rig.h().right_click(bg.x, bg.y);
  REQUIRE(rig.bay().context_menu_open());
  rig.h().tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.bay().context_menu_open());
  rig.h().right_click(bg.x, bg.y);
  REQUIRE(rig.bay().context_menu_open());
  const Rect menu = rig.h().rect("patchbay/menu");
  const float ox = menu.x0 > 20.0f ? menu.x0 - 12.0f : std::min(float(rig.width()) - 8.0f, menu.x1 + 12.0f);
  const float oy = menu.y1 + 12.0f < float(rig.height()) - 8.0f ? menu.y1 + 12.0f : menu.y0 - 12.0f;
  rig.h().click(ox, oy);
  rig.h().settle();
  CHECK_FALSE(rig.bay().context_menu_open());

  const size_t modules = rig.ed().patch().modules.size();
  const size_t cables = rig.ed().patch().cables.size();
  const CanvasPoint outlet = rig.port_point(1, PortKind::Outlet, "out");
  rig.h().drag(outlet.x, outlet.y, bg.x, bg.y, 10);
  REQUIRE(rig.bay().add_module_modal_open());
  rig.h().type("vca");
  REQUIRE(rig.h().has("patchbay/add_modal/item/vca"));
  rig.h().tap(ImGuiKey_Enter);
  CHECK_FALSE(rig.bay().add_module_modal_open());
  CHECK(rig.ed().patch().modules.size() == modules + 1);
  CHECK(rig.ed().patch().cables.size() == cables + 1);
  const uint32_t id = rig.ed().patch().modules.back().id;
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{id});
  CHECK(rig.app().state().toast == "ADDED & CONNECTED VCA 2");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().modules.size() == modules);
  CHECK(rig.ed().patch().cables.size() == cables);
}
