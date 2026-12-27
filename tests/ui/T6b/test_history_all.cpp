// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <algorithm>
#include <chrome/app.h>
#include <filesystem>
#include <fstream>

#include "harness.h"

using namespace pmo::ui;
using t6btest::WindowRig;
using t6btest::cable_click_point;
using t6btest::fixture_path;
using t6btest::slurp;

namespace {

void reset_view(WindowRig& rig) {
  rig.bay().set_view({0.0f, 0.0f, 1.0f});
  rig.h().settle();
}

void write_file(const std::string& path, const std::string& text) {
  std::filesystem::create_directories(std::filesystem::path(path).parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
}

}

TEST_CASE("T6b history: Patch Bay box controls, density, module drag and Cables each make one undo step") {
  WindowRig rig(900, 600);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.app().set_inspector_open(false);
  reset_view(rig);
  rig.history().clear();
  rig.h().settle();
  REQUIRE(rig.h().has("patchbay/box/1/param/coarse/svg"));

  const std::string start = rig.saved();
  const double coarse0 = rig.ed().find_module(1)->params.at("coarse");
  const Rect knob = rig.h().rect("patchbay/box/1/param/coarse/svg");
  rig.h().drag(knob.cx(), knob.cy(), knob.cx(), knob.cy() - 40.0f, 12);
  const double coarse1 = rig.ed().find_module(1)->params.at("coarse");
  CHECK(coarse1 != doctest::Approx(coarse0));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().find_module(1)->params.at("coarse") == doctest::Approx(coarse0));
  CHECK(rig.saved() == start);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.ed().find_module(1)->params.at("coarse") == doctest::Approx(coarse1));
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);

  reset_view(rig);
  rig.history().clear();
  REQUIRE(rig.h().has("patchbay/box/1/header/density"));
  rig.h().click("patchbay/box/1/header/density");
  rig.h().settle();
  CHECK(*rig.ed().find_module(1)->density == pmo::ModuleDensity::Compact);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(*rig.ed().find_module(1)->density == pmo::ModuleDensity::Expanded);
  CHECK(rig.saved() == start);

  reset_view(rig);
  rig.history().clear();
  rig.bay().set_selected_modules({1});
  rig.bay().set_snap_to_grid(false);
  rig.h().settle();
  const Rect hdr = rig.h().rect("patchbay/box/1/header");
  const double x0 = rig.ed().find_module(1)->pos[0];
  const double y0 = rig.ed().find_module(1)->pos[1];
  rig.h().drag(hdr.x0 + 60.0f, hdr.cy(), hdr.x0 + 60.0f + 60.0f, hdr.cy() + 40.0f, 12);
  CHECK(rig.ed().find_module(1)->pos[0] == doctest::Approx(x0 + 60.0));
  CHECK(rig.ed().find_module(1)->pos[1] == doctest::Approx(y0 + 40.0));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().find_module(1)->pos[0] == doctest::Approx(x0));
  CHECK(rig.ed().find_module(1)->pos[1] == doctest::Approx(y0));
  CHECK(rig.saved() == start);

  reset_view(rig);
  rig.history().clear();
  const size_t cables = rig.ed().patch().cables.size();
  const CanvasPoint out = rig.port_point(1, PortKind::Outlet, "out");
  const CanvasPoint gain = rig.port_point(3, PortKind::Parameter, "gain");
  rig.h().drag(out.x, out.y, gain.x, gain.y, 12);
  REQUIRE(rig.ed().patch().cables.size() == cables);
  CHECK(rig.ed().patch().cables.back().from.module == 1);
  CHECK(rig.ed().patch().cables.back().to.param == "gain");
  CHECK(rig.saved() != start);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().cables.size() == cables);
  CHECK(rig.saved() == start);

  reset_view(rig);
  rig.history().clear();
  const CanvasPoint in3 = rig.port_point(3, PortKind::Inlet, "in");
  const CanvasPoint gain3 = rig.port_point(3, PortKind::Parameter, "gain");
  rig.h().drag(in3.x, in3.y, gain3.x, gain3.y, 12);
  REQUIRE(rig.ed().patch().cables.size() == cables - 1);
  const auto into_module_3 = [&](const pmo::PatchCable& c) { return c.to.module == 3; };
  const auto& moved = rig.ed().patch().cables;
  REQUIRE(std::count_if(moved.begin(), moved.end(), into_module_3) == 1);
  CHECK(std::find_if(moved.begin(), moved.end(), into_module_3)->to.param == "gain");
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);

  reset_view(rig);
  rig.history().clear();
  const CanvasPoint mid = cable_click_point(rig, 0);
  rig.h().click(mid.x, mid.y);
  rig.h().click(mid.x, mid.y);
  rig.h().settle();
  CHECK(rig.ed().patch().cables.size() == cables - 1);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
}

TEST_CASE("T6b history: Inspector Parameter, expose, Cable Amount, disconnect and Control fields undo") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.app().set_inspector_open(true);
  rig.h().settle();
  rig.select_module(4);
  rig.inspector().state().selected_param = "cutoff";
  rig.h().settle();
  REQUIRE(rig.h().has("inspector/param/cutoff/control"));
  const std::string start = rig.saved();
  const double cutoff0 = rig.ed().find_module(4)->params.at("cutoff");
  rig.history().clear();
  const Rect value = rig.h().rect("inspector/param/cutoff/control");
  rig.h().drag(value.cx(), value.cy(), value.cx(), value.cy() + 24.0f, 12);
  CHECK(rig.ed().find_module(4)->params.at("cutoff") != doctest::Approx(cutoff0));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  CHECK(rig.ed().find_module(4)->params.at("cutoff") == doctest::Approx(cutoff0));

  rig.h().click("inspector/param/cutoff/control");
  rig.h().tap(ImGuiKey_Enter);
  REQUIRE(rig.h().has("inspector/param/cutoff/control/edit"));
  rig.h().type("880 hz");
  rig.h().tap(ImGuiKey_Enter);
  CHECK(rig.ed().find_module(4)->params.at("cutoff") == doctest::Approx(81.0).epsilon(0.001));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);

  rig.history().clear();
  rig.h().click("inspector/param/response/control");
  REQUIRE(rig.h().has("inspector/param/response/control/option/2"));
  rig.h().click("inspector/param/response/control/option/2");
  rig.h().settle();
  CHECK(rig.ed().find_module(4)->params.at("response") == doctest::Approx(2.0));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);

  rig.history().clear();
  rig.h().click("inspector/param/resonance/key");
  rig.h().settle();
  REQUIRE(rig.h().has("inspector/expose"));
  const size_t exposed = rig.ed().patch().exposed.size();
  rig.h().click("inspector/expose");
  rig.h().settle();
  CHECK(rig.ed().patch().exposed.size() == exposed + 1);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().exposed.size() == exposed);
  CHECK(rig.saved() == start);

  rig.bay().set_selected_cable(0);
  rig.h().settle();
  REQUIRE(rig.h().has("inspector/cable_amount/value"));
  rig.history().clear();
  rig.h().click("inspector/cable_amount/value");
  REQUIRE(rig.h().has("inspector/cable_amount/edit"));
  rig.h().type("0.5");
  rig.h().tap(ImGuiKey_Enter);
  CHECK(rig.ed().patch().cables[0].amount == doctest::Approx(0.5));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().cables[0].amount == doctest::Approx(1.0));
  CHECK(rig.saved() == start);

  rig.history().clear();
  const size_t cables = rig.ed().patch().cables.size();
  rig.h().click("inspector/disconnect_cable");
  rig.h().settle();
  CHECK(rig.ed().patch().cables.size() == cables - 1);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);

  rig.app().select_bay(pmo::ui::chrome::Bay::Control);
  rig.h().settle();
  rig.inspector().state().selected_control_slot = 0;
  rig.h().settle();
  REQUIRE(rig.h().has("inspector/control/label_input"));

  auto undo_same = [&] {
    rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
    CHECK(rig.saved() == start);
    rig.history().clear();
  };

  rig.history().clear();
  rig.h().click("inspector/control/label_input");
  rig.h().type("BRILLIANCE");
  rig.h().tap(ImGuiKey_Enter);
  CHECK(rig.ed().exposed_in_slot(0)->label == "BRILLIANCE");
  CHECK(rig.history().undo_depth() == 1);
  undo_same();

  rig.inspector().state().selected_control_slot = 0;
  rig.h().settle();
  rig.history().clear();
  rig.h().click("inspector/control/slot_stepper/plus");
  rig.h().settle();
  REQUIRE(rig.ed().exposed_in_slot(1) != nullptr);
  CHECK(rig.ed().exposed_in_slot(0) == nullptr);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  rig.history().clear();
  rig.inspector().state().selected_control_slot = 0;
  rig.h().settle();

  rig.h().click("inspector/control/group_input");
  rig.h().type("bright");
  rig.h().tap(ImGuiKey_Enter);
  CHECK(*rig.ed().exposed_in_slot(0)->group == "BRIGHT");
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  rig.history().clear();

  rig.inspector().state().selected_control_slot = 0;
  rig.h().settle();
  rig.h().click("inspector/control/widget_control");
  REQUIRE(rig.h().has("inspector/control/widget_control/option/1"));
  rig.h().click("inspector/control/widget_control/option/1");
  rig.h().settle();
  CHECK(rig.ed().exposed_in_slot(0)->widget.has_value());
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  rig.history().clear();

  rig.inspector().state().selected_control_slot = 0;
  rig.h().settle();
  rig.h().click("inspector/control/curve_control");
  REQUIRE(rig.h().has("inspector/control/curve_control/option/2"));
  rig.h().click("inspector/control/curve_control/option/1");
  rig.h().settle();
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  rig.history().clear();

  rig.inspector().state().selected_control_slot = 0;
  rig.h().settle();
  rig.h().click("inspector/control/visible_check");
  rig.h().settle();
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  rig.history().clear();

  rig.inspector().state().selected_control_slot = 0;
  rig.h().settle();
  rig.h().click("inspector/control/remove");
  rig.h().settle();
  CHECK(rig.ed().exposed_in_slot(0) == nullptr);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
}

TEST_CASE("T6b history: Control Bay knob, choice, Envelope drag and LFO pointer edits undo once") {
  WindowRig rig(1344, 756);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.app().set_inspector_open(true);
  rig.app().select_bay(pmo::ui::chrome::Bay::Control);
  rig.h().settle();
  REQUIRE(rig.control().layout().items.size() >= 3);
  REQUIRE(rig.h().has("controlbay/control/0/svg"));

  const std::string start = rig.saved();
  const double cutoff0 = rig.ed().find_module(4)->params.at("cutoff");
  rig.history().clear();
  const Rect knob = rig.h().rect("controlbay/control/0/svg");
  rig.h().drag(knob.cx(), knob.cy(), knob.cx(), knob.cy() - 30.0f, 12);
  CHECK(rig.ed().find_module(4)->params.at("cutoff") != doctest::Approx(cutoff0));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);

  const int choice_slot = rig.ed().expose(4, "response");
  REQUIRE(choice_slot >= 0);
  rig.history().clear();
  rig.h().settle();
  const std::string choice_start = rig.saved();
  REQUIRE(rig.h().has("controlbay/control/" + std::to_string(choice_slot)));
  rig.h().click("controlbay/control/" + std::to_string(choice_slot));
  REQUIRE(rig.h().has("controlbay/control/" + std::to_string(choice_slot) + "/option/2"));
  rig.h().click("controlbay/control/" + std::to_string(choice_slot) + "/option/2");
  rig.h().settle();
  CHECK(rig.ed().find_module(4)->params.at("response") == doctest::Approx(2.0));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == choice_start);

  rig.history().clear();
  rig.h().settle();
  REQUIRE(rig.h().has("controlbay/envelope/node/attack"));
  const double attack0 = rig.ed().find_module(2)->params.at("attack");
  const Rect node = rig.h().rect("controlbay/envelope/node/attack");
  rig.h().drag(node.cx(), node.cy(), node.cx() + 35.0f, node.cy(), 12);
  CHECK(rig.ed().find_module(2)->params.at("attack") != doctest::Approx(attack0));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().find_module(2)->params.at("attack") == doctest::Approx(attack0));
  CHECK(rig.saved() == choice_start);

  rig.history().clear();
  rig.h().settle();
  REQUIRE(rig.h().has("controlbay/lfo/10/rate/svg"));
  const double rate0 = rig.ed().find_module(10)->params.at("rate");
  const Rect lfo_knob = rig.h().rect("controlbay/lfo/10/rate/svg");
  rig.h().drag(lfo_knob.cx(), lfo_knob.cy(), lfo_knob.cx(), lfo_knob.cy() - 25.0f, 12);
  CHECK(rig.ed().find_module(10)->params.at("rate") != doctest::Approx(rate0));
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().find_module(10)->params.at("rate") == doctest::Approx(rate0));
  CHECK(rig.saved() == choice_start);
}

TEST_CASE("T6b history: Patch Settings and Open and Starter edits are undoable and invalid Open adds nothing") {
  WindowRig rig(1000, 650);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.h().settle();
  const std::string start = rig.saved();
  REQUIRE(rig.h().has("inspector/tabs_switcher/seg/1"));
  rig.h().click("inspector/tabs_switcher/seg/1");
  rig.h().settle();
  REQUIRE(rig.h().has("inspector/patch_settings/limiter"));
  rig.history().clear();
  rig.h().click("inspector/patch_settings/limiter");
  rig.h().settle();
  CHECK(rig.ed().patch().settings.safety_limiter == true);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().settings.safety_limiter == false);
  CHECK(rig.saved() == start);

  rig.history().clear();
  rig.h().click("inspector/patch_settings/mono/seg/0");
  rig.h().settle();
  CHECK(rig.ed().patch().settings.mono == false);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().settings.mono == true);
  CHECK(rig.saved() == start);

  const std::string dir = std::string(PMO_TEST_TMP_DIR) + "/t6b";
  const std::string reopen = dir + "/reopen.json";
  const std::string invalid = dir + "/invalid.json";
  write_file(reopen, slurp(fixture_path("reopen.json")));
  write_file(invalid, "{\"format\": 1, \"modules\": [{\"id\": 1, \"type\": \"no_such_module\"}]}");

  rig.history().clear();
  const uint32_t added = rig.commands().add_module("vca", 240.0, 260.0);
  REQUIRE(added != 0);
  const std::string edited = rig.saved();
  CHECK(rig.history().undo_depth() == 1);
  rig.app().set_file_path(reopen);
  rig.h().settle();
  rig.click_file("file/open");
  rig.h().settle();
  CHECK(rig.ed().patch().name.has_value());
  if (rig.ed().patch().name) CHECK(*rig.ed().patch().name == "REOPENED");
  CHECK(rig.ed().patch().modules.size() == 1);
  CHECK(rig.history().undo_depth() == 2);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.history().last_label() == "OPEN REOPEN.JSON");
  CHECK(rig.saved() == edited);
  CHECK(rig.app().unsaved());
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.ed().patch().name.has_value());
  if (rig.ed().patch().name) CHECK(*rig.ed().patch().name == "REOPENED");
  CHECK_FALSE(rig.app().unsaved());

  const size_t depth = rig.history().undo_depth();
  const std::string reopened = rig.saved();
  rig.app().set_file_path(invalid);
  rig.h().settle();
  rig.click_file("file/open");
  rig.h().settle();
  CHECK(rig.history().undo_depth() == depth);
  CHECK(rig.saved() == reopened);
  CHECK(rig.h().has("alert"));

  rig.app().set_file_path(reopen);
  rig.h().settle();
  rig.h().click("alert/dismiss");
  rig.load_fixture("empty.json");
  rig.h().settle();
  rig.history().clear();
  REQUIRE(rig.h().has("patchbay/starter/synth"));
  rig.h().click("patchbay/starter/synth");
  rig.h().settle();
  CHECK(rig.ed().patch().modules.size() == 6);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.history().last_label() == "LOAD STARTER SYNTH");
  CHECK(rig.ed().patch().modules.empty());
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.ed().patch().modules.size() == 6);

  REQUIRE(rig.commands().add_module("vca", 100.0, 100.0) != 0);
  const std::string before_starter = rig.saved();
  rig.history().clear();
  rig.commands().load_starter(StarterPatch::AudioEffect);
  CHECK(rig.history().undo_depth() == 1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == before_starter);
}
