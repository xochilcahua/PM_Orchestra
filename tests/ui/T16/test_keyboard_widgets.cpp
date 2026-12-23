// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/module.h>

#include <set>

#include "../T17/harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t17test::WindowRig;

TEST_CASE("T16 widget keys do not reach Patch Bay shortcuts over module knobs and Inspector parameters") {
  WindowRig rig(900, 600, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().set_inspector_open(true);
  rig.select_module(2);
  rig.settle();
  const pmo::ParamInfo* info = rig.ed().param_info(2, "gain");
  REQUIRE(info != nullptr);
  const double def = double(info->def);
  const double min_v = double(info->min);

  REQUIRE(rig.has("patchbay/box/2/param/gain/svg"));
  for (const ImGuiKey key : {ImGuiKey_Delete, ImGuiKey_Backspace, ImGuiKey_Home}) {
    INFO("module knob key " << int(key));
    REQUIRE(rig.ed().set_param(2, "gain", 0.2));
    rig.select_module(2);
    rig.bay().set_view({20.0f, 10.0f, 1.1f});
    rig.settle();
    const CanvasView view_before = rig.bay().view();
    const Rect knob = rig.rect("patchbay/box/2/param/gain/svg");
    rig.h().move(knob.cx(), knob.cy());
    rig.settle();
    rig.h().tap(key);
    CHECK(rig.ed().patch().modules.size() == 4);
    REQUIRE(rig.ed().find_module(2) != nullptr);
    CHECK(rig.bay().selected_modules() == std::set<uint32_t>{2});
    if (key == ImGuiKey_Home)
      CHECK(rig.ed().find_module(2)->params.at("gain") == doctest::Approx(min_v).epsilon(1e-9));
    else
      CHECK(rig.ed().find_module(2)->params.at("gain") == doctest::Approx(def).epsilon(1e-9));
    CHECK(rig.bay().view().zoom == doctest::Approx(view_before.zoom));
    CHECK(rig.bay().view().pan_x == doctest::Approx(view_before.pan_x));
    CHECK(rig.bay().view().pan_y == doctest::Approx(view_before.pan_y));
  }

  rig.h().click("patchbay/box/2/header");
  rig.settle();
  REQUIRE(rig.has("inspector/param/gain/control"));
  const Rect row = rig.rect("inspector/param/gain/control");
  for (const ImGuiKey key : {ImGuiKey_Delete, ImGuiKey_Backspace, ImGuiKey_Home}) {
    INFO("inspector parameter key " << int(key));
    REQUIRE(rig.ed().set_param(2, "gain", 0.2));
    rig.select_module(2);
    rig.bay().set_view({20.0f, 10.0f, 1.1f});
    rig.settle();
    const CanvasView view_before = rig.bay().view();
    rig.h().move(row.cx(), row.cy());
    rig.settle();
    rig.h().tap(key);
    CHECK(rig.ed().patch().modules.size() == 4);
    REQUIRE(rig.ed().find_module(2) != nullptr);
    CHECK(rig.bay().selected_modules() == std::set<uint32_t>{2});
    if (key == ImGuiKey_Home)
      CHECK(rig.ed().find_module(2)->params.at("gain") == doctest::Approx(min_v).epsilon(1e-9));
    else
      CHECK(rig.ed().find_module(2)->params.at("gain") == doctest::Approx(def).epsilon(1e-9));
    CHECK(rig.bay().view().zoom == doctest::Approx(view_before.zoom));
    CHECK(rig.bay().view().pan_x == doctest::Approx(view_before.pan_x));
    CHECK(rig.bay().view().pan_y == doctest::Approx(view_before.pan_y));
  }
}

TEST_CASE("T16 widget keys stay local across Control Bay knobs and deck master") {
  WindowRig rig(900, 600, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().select_bay(Bay::Control);
  rig.settle();
  REQUIRE(rig.has("controlbay/control/0/svg"));
  REQUIRE(rig.has("controlbay/deck/master/track"));
  const Rect knob = rig.rect("controlbay/control/0/svg");
  const pmo::ParamInfo* gain_info = rig.ed().param_info(2, "gain");
  REQUIRE(gain_info != nullptr);
  for (const ImGuiKey key : {ImGuiKey_Delete, ImGuiKey_Backspace, ImGuiKey_Home}) {
    INFO("control bay knob key " << int(key));
    REQUIRE(rig.ed().set_param(2, "gain", 0.2));
    rig.bay().set_selected_modules({2});
    rig.h().move(knob.cx(), knob.cy());
    rig.settle();
    rig.h().tap(key);
    CHECK(rig.ed().patch().modules.size() == 4);
    REQUIRE(rig.ed().find_module(2) != nullptr);
    CHECK(rig.bay().selected_modules() == std::set<uint32_t>{2});
    const double want = key == ImGuiKey_Home ? double(gain_info->min) : double(gain_info->def);
    CHECK(rig.ed().find_module(2)->params.at("gain") == doctest::Approx(want).epsilon(1e-9));
  }
  const Rect track = rig.rect("controlbay/deck/master/track");
  const pmo::ParamInfo* out_info = rig.ed().param_info(3, "gain");
  REQUIRE(out_info != nullptr);
  for (const ImGuiKey key : {ImGuiKey_Delete, ImGuiKey_Backspace, ImGuiKey_Home}) {
    INFO("deck master key " << int(key));
    REQUIRE(rig.ed().set_param(3, "gain", -12.0));
    rig.bay().set_selected_modules({2});
    rig.h().move(track.cx(), track.cy());
    rig.settle();
    rig.h().tap(key);
    CHECK(rig.ed().patch().modules.size() == 4);
    REQUIRE(rig.ed().find_module(3) != nullptr);
    const double want = key == ImGuiKey_Home ? double(out_info->min) : double(out_info->def);
    CHECK(rig.ed().find_module(3)->params.at("gain") == doctest::Approx(want).epsilon(1e-9));
  }
}

TEST_CASE("T16 shortcut keys stay owned over envelope cells and open dropdowns") {
  {
    WindowRig rig(1344, 756, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
    REQUIRE(rig.load_fixture("commands.json"));
    rig.app().select_bay(Bay::Control);
    rig.bay().set_selected_modules({2});
    rig.settle();
    REQUIRE(rig.has("controlbay/envelope/cell/1"));
    const pmo::ParamInfo* attack = rig.ed().param_info(2, "attack");
    REQUIRE(attack != nullptr);
    for (const ImGuiKey key : {ImGuiKey_Delete, ImGuiKey_Backspace}) {
      INFO("envelope cell key " << int(key));
      REQUIRE(rig.ed().set_param(2, "attack", 0.123));
      rig.bay().set_selected_modules({2});
      rig.settle();
      const Rect cell = rig.rect("controlbay/envelope/cell/1");
      rig.h().move(cell.cx(), cell.cy());
      rig.settle();
      rig.h().tap(key);
      CHECK(rig.ed().patch().modules.size() == 10);
      REQUIRE(rig.ed().find_module(2) != nullptr);
      CHECK(rig.bay().selected_modules() == std::set<uint32_t>{2});
      CHECK(rig.ed().find_module(2)->params.at("attack") == doctest::Approx(double(attack->def)).epsilon(1e-9));
    }
  }
  {
    WindowRig rig(1344, 756, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
    REQUIRE(rig.load_fixture("commands.json"));
    rig.app().set_inspector_open(false);
    rig.bay().set_selected_modules({4});
    rig.bay().set_view({0.0f, 0.0f, 1.0f});
    rig.settle();
    REQUIRE(rig.has("patchbay/box/4/param/response"));
    rig.h().click("patchbay/box/4/param/response");
    rig.settle();
    REQUIRE(rig.has("patchbay/box/4/param/response/option/0"));
    const CanvasView before = rig.bay().view();
    rig.h().move(rig.rect("patchbay/box/4/param/response/option/0").cx(),
                 rig.rect("patchbay/box/4/param/response/option/0").cy());
    rig.settle();
    for (const ImGuiKey key : {ImGuiKey_Home, ImGuiKey_Delete}) {
      INFO("open dropdown key " << int(key));
      rig.h().tap(key);
      CHECK(rig.ed().patch().modules.size() == 10);
      CHECK(rig.bay().selected_modules() == std::set<uint32_t>{4});
      CHECK(rig.bay().view().zoom == doctest::Approx(before.zoom));
      CHECK(rig.bay().view().pan_x == doctest::Approx(before.pan_x));
      CHECK(rig.bay().view().pan_y == doctest::Approx(before.pan_y));
      CHECK(rig.has("patchbay/box/4/param/response/option/0"));
    }
    rig.h().tap(ImGuiKey_Escape);
    CHECK_FALSE(rig.has("patchbay/box/4/param/response/option/0"));
    CHECK(rig.bay().selected_modules() == std::set<uint32_t>{4});
  }
}
