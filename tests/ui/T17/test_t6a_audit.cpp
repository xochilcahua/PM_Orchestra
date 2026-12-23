// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <wavetable/wavetable.h>

#include "harness.h"

using namespace pmo::ui;
using t17test::WindowRig;

namespace {

void ctrl_z_mid_drag(WindowRig& rig) {
  rig.press(ImGuiMod_Ctrl);
  rig.press(ImGuiKey_Z);
  rig.release(ImGuiKey_Z);
  rig.release(ImGuiMod_Ctrl);
  rig.settle();
}

void drag_with_ctrl_z(WindowRig& rig, float x0, float y0, float x1, float y1) {
  rig.move(x0, y0);
  rig.ui().mouse_button(0, true);
  rig.step();
  rig.move(x0 + (x1 - x0) * 0.35f, y0 + (y1 - y0) * 0.35f);
  ctrl_z_mid_drag(rig);
  rig.move(x0 + (x1 - x0) * 0.75f, y0 + (y1 - y0) * 0.75f);
  rig.move(x1, y1);
  rig.ui().mouse_button(0, false);
  rig.step();
  rig.settle();
}

void seed_step(WindowRig& rig, uint32_t module = 4, const char* param = "level", double value = 0.4) {
  rig.history().clear();
  rig.history().group("SEED EDIT", [&] { rig.ed().set_param(module, param, value); });
  rig.settle();
}

void expect_undo_steps_to_start(WindowRig& rig, const std::string& start, const std::string& before_drag,
                                const char* what) {
  CAPTURE(what);
  CHECK(rig.saved() != before_drag);
  CHECK(rig.history().undo_depth() == 2);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == before_drag);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
}

}

TEST_CASE("T17 Ctrl+Z during Mode Table and Wavetable edits undoes through V14PatchBay") {
  WindowRig rig(1200, 850);
  const std::string patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "rate_class": "normal", "seed": 0, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "modal", "pos": [60, 120],
       "data": {"table_a": {"format": 1, "name": "A", "shape": "sin",
         "modes": [{"ratio": 1, "gain": 1, "t60": 4, "k": 1}]}}},
      {"id": 2, "type": "wavetable", "pos": [320, 120]}
    ],
    "cables": [],
    "exposed": []
  })";
  REQUIRE(rig.load_text(patch));
  rig.app().set_inspector_open(false);
  rig.settle();
  const std::string start = rig.saved();
  REQUIRE(rig.has("patchbay/box/1/header/editor"));
  rig.click("patchbay/box/1/header/editor");
  rig.settle();
  REQUIRE(rig.has("modetable/tab/list"));
  const std::string before_mode = rig.saved();
  rig.history().clear();
  rig.click("modetable/tab/list");
  rig.settle();
  REQUIRE(rig.has("modetable/add_mode"));
  rig.click("modetable/add_mode");
  rig.settle();
  CHECK(rig.saved() != before_mode);
  CHECK(rig.history().undo_depth() == 1);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.history().last_label() == "EDIT MODE TABLE");
  CHECK(rig.saved() == before_mode);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.saved() != before_mode);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  rig.click("modetable/close");
  rig.settle();
  CHECK_FALSE(rig.has("modetable/close"));

  REQUIRE(rig.has("patchbay/box/2/header/editor"));
  rig.click("patchbay/box/2/header/editor");
  rig.settle();
  REQUIRE(rig.has("wavetable/close"));
  const std::string before_wave = rig.saved();
  rig.history().clear();
  REQUIRE(!pmo::wavetable::factory_tables().empty());
  const std::string pick = pmo::wavetable::factory_tables().front().name;
  REQUIRE(rig.has("wavetable/item/" + pick));
  rig.click("wavetable/item/" + pick);
  rig.settle();
  CHECK(rig.saved() != before_wave);
  CHECK(rig.history().undo_depth() == 1);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.history().last_label() == "SELECT WAVETABLE");
  CHECK(rig.saved() == before_wave);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.saved() != before_wave);
}

TEST_CASE("T17 Ctrl+Z during Patch Bay drags is ignored and each drag stays one undo step") {
  {
    WindowRig rig(1000, 650);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(false);
    rig.settle();
    rig.fit();
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    rig.select_module(2);
    const Rect header = rig.rect("patchbay/box/2/header");
    const double x0 = rig.ed().find_module(2)->pos[0];
    const double y0 = rig.ed().find_module(2)->pos[1];
    drag_with_ctrl_z(rig, header.x0 + header.w() * 0.45f, header.cy(),
                     header.x0 + header.w() * 0.45f + 60.0f, header.cy() + 40.0f);
    CHECK(rig.ed().find_module(2)->pos[0] != doctest::Approx(x0));
    CHECK(rig.ed().find_module(2)->pos[1] != doctest::Approx(y0));
    expect_undo_steps_to_start(rig, start, before_drag, "module move");
  }
  {
    WindowRig rig(1000, 650);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(false);
    rig.settle();
    rig.fit();
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    const size_t cables = rig.ed().patch().cables.size();
    const CanvasPoint out = rig.bay().port_center_screen(1, PortKind::Outlet, "left");
    const CanvasPoint gain = rig.bay().port_center_screen(2, PortKind::Parameter, "gain");
    drag_with_ctrl_z(rig, out.x, out.y, gain.x, gain.y);
    CHECK(rig.ed().patch().cables.size() == cables + 1);
    expect_undo_steps_to_start(rig, start, before_drag, "new cable");
  }
  {
    WindowRig rig(1000, 650);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(false);
    rig.settle();
    rig.fit();
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    const size_t cables = rig.ed().patch().cables.size();
    const CanvasPoint from = rig.bay().port_center_screen(2, PortKind::Inlet, "in");
    const CanvasPoint to = rig.bay().port_center_screen(4, PortKind::Inlet, "in");
    drag_with_ctrl_z(rig, from.x, from.y, to.x, to.y);
    CHECK(rig.ed().patch().cables.size() == cables);
    CHECK(rig.saved() != before_drag);
    expect_undo_steps_to_start(rig, start, before_drag, "re-patch cable");
  }
  {
    WindowRig rig(1000, 650);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(false);
    rig.settle();
    rig.fit();
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    REQUIRE(rig.has("patchbay/box/2/param/gain/svg"));
    const double gain0 = rig.ed().find_module(2)->params.at("gain");
    const Rect knob = rig.rect("patchbay/box/2/param/gain/svg");
    drag_with_ctrl_z(rig, knob.cx(), knob.cy(), knob.cx(), knob.cy() - 34.0f);
    CHECK(rig.ed().find_module(2)->params.at("gain") != doctest::Approx(gain0));
    expect_undo_steps_to_start(rig, start, before_drag, "patch bay knob");
  }
  {
    WindowRig rig(1000, 650);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(false);
    rig.settle();
    rig.fit();
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    rig.select_module(2);
    const Rect box = rig.rect("patchbay/box/2/header");
    const double x0 = rig.ed().find_module(2)->pos[0];
    rig.move(box.x0 + box.w() * 0.45f, box.cy());
    rig.tap(ImGuiKey_G);
    rig.move(box.x0 + box.w() * 0.45f + 30.0f, box.cy() + 20.0f);
    ctrl_z_mid_drag(rig);
    rig.move(box.x0 + box.w() * 0.45f + 60.0f, box.cy() + 40.0f);
    rig.tap(ImGuiKey_Enter);
    rig.settle();
    CHECK(rig.ed().find_module(2)->pos[0] != doctest::Approx(x0));
    expect_undo_steps_to_start(rig, start, before_drag, "grab move");
  }
}

TEST_CASE("T17 Ctrl+Z during Inspector drags is ignored and each drag stays one undo step") {
  {
    WindowRig rig(1000, 700);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(true);
    rig.settle();
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    rig.select_module(2);
    rig.inspector().state().selected_param = "gain";
    rig.settle();
    REQUIRE(rig.has("inspector/param/gain/control"));
    const double gain0 = rig.ed().find_module(2)->params.at("gain");
    const Rect control = rig.rect("inspector/param/gain/control");
    drag_with_ctrl_z(rig, control.cx(), control.cy(), control.cx(), control.cy() + 24.0f);
    CHECK(rig.ed().find_module(2)->params.at("gain") != doctest::Approx(gain0));
    expect_undo_steps_to_start(rig, start, before_drag, "inspector parameter");
  }
  {
    WindowRig rig(1000, 700);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(true);
    rig.settle();
    rig.bay().set_selected_cable(0);
    rig.settle();
    REQUIRE(rig.has("inspector/cable_amount/track"));
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    const double amount0 = rig.ed().patch().cables[0].amount;
    const Rect track = rig.rect("inspector/cable_amount/track");
    drag_with_ctrl_z(rig, track.x0 + track.w() * 0.25f, track.cy(), track.x0 + track.w() * 0.6f, track.cy());
    CHECK(rig.ed().patch().cables[0].amount != doctest::Approx(amount0));
    expect_undo_steps_to_start(rig, start, before_drag, "inspector cable amount");
  }
  {
    WindowRig rig(1000, 700);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().set_inspector_open(true);
    rig.settle();
    REQUIRE(rig.has("inspector/tabs_switcher/seg/1"));
    rig.click("inspector/tabs_switcher/seg/1");
    rig.settle();
    REQUIRE(rig.has("inspector/patch_settings/glide/track"));
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    const double glide0 = rig.ed().patch().settings.glide_time;
    const Rect track = rig.rect("inspector/patch_settings/glide/track");
    drag_with_ctrl_z(rig, track.x0 + track.w() * 0.25f, track.cy(), track.x0 + track.w() * 0.7f, track.cy());
    CHECK(rig.ed().patch().settings.glide_time != doctest::Approx(glide0));
    expect_undo_steps_to_start(rig, start, before_drag, "patch settings glide");
  }
}

TEST_CASE("T17 Ctrl+Z during Control Bay drags is ignored and each drag stays one undo step") {
  {
    WindowRig rig(1344, 756);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().select_bay(pmo::ui::chrome::Bay::Control);
    rig.settle();
    REQUIRE(rig.has("controlbay/control/0/svg"));
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    const double gain0 = rig.ed().find_module(2)->params.at("gain");
    const Rect knob = rig.rect("controlbay/control/0/svg");
    drag_with_ctrl_z(rig, knob.cx(), knob.cy(), knob.cx(), knob.cy() - 30.0f);
    CHECK(rig.ed().find_module(2)->params.at("gain") != doctest::Approx(gain0));
    expect_undo_steps_to_start(rig, start, before_drag, "control bay knob");
  }
  {
    WindowRig rig(1344, 756);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().select_bay(pmo::ui::chrome::Bay::Control);
    rig.settle();
    REQUIRE(rig.has("controlbay/deck/master/track"));
    const std::string start = rig.saved();
    seed_step(rig);
    const std::string before_drag = rig.saved();
    const double gain0 = rig.ed().find_module(3)->params.at("gain");
    const Rect track = rig.rect("controlbay/deck/master/track");
    drag_with_ctrl_z(rig, track.x0 + track.w() * 0.25f, track.cy(), track.x0 + track.w() * 0.75f, track.cy());
    CHECK(rig.ed().find_module(3)->params.at("gain") != doctest::Approx(gain0));
    expect_undo_steps_to_start(rig, start, before_drag, "deck master");
  }
  {
    WindowRig rig(1344, 756);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.app().select_bay(pmo::ui::chrome::Bay::Control);
    rig.settle();
    REQUIRE(rig.has("controlbay/deck/pitch_bend/bar"));
    seed_step(rig);
    const std::string before_drag = rig.saved();
    const Rect bar = rig.rect("controlbay/deck/pitch_bend/bar");
    drag_with_ctrl_z(rig, bar.x0 + bar.w() * 0.2f, bar.cy(), bar.x0 + bar.w() * 0.8f, bar.cy());
    CHECK(rig.saved() == before_drag);
    CHECK(rig.history().undo_depth() == 1);
    rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
    CHECK(rig.history().undo_depth() == 0);
  }
  {
    WindowRig rig(1344, 756);
    const std::string patch = R"({
      "format": 1,
      "settings": {"polyphony": 4, "block_size": 16, "rate_class": "normal", "seed": 3, "safety_limiter": false},
      "modules": [
        {"id": 1, "type": "envelope", "pos": [80, 120],
         "params": {"attack": 0.02, "decay": 0.25, "sustain": 0.4, "release": 0.5, "attack_curve": 0.25}}
      ],
      "cables": [],
      "exposed": [{"module": 1, "param": "sustain", "label": "SUSTAIN", "slot": 0}]
    })";
    REQUIRE(rig.load_text(patch));
    rig.app().select_bay(pmo::ui::chrome::Bay::Control);
    rig.settle();
    REQUIRE(rig.has("controlbay/envelope/node/attack"));
    const std::string start = rig.saved();
    rig.history().clear();
    const double attack0 = rig.ed().find_module(1)->params.at("attack");
    const Rect node = rig.rect("controlbay/envelope/node/attack");
    drag_with_ctrl_z(rig, node.cx(), node.cy(), node.cx() + 40.0f, node.cy());
    CHECK(rig.ed().find_module(1)->params.at("attack") != doctest::Approx(attack0));
    CHECK(rig.saved() != start);
    CHECK(rig.history().undo_depth() == 1);
    rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
    CHECK(rig.saved() == start);
  }
  {
    WindowRig rig(1344, 756);
    const std::string patch = R"({
      "format": 1,
      "settings": {"polyphony": 4, "block_size": 16, "rate_class": "normal", "seed": 3, "safety_limiter": false},
      "modules": [
        {"id": 1, "type": "lfo", "pos": [80, 120],
         "params": {"shape": 0, "rate": 1.0, "sync": 0, "division": 10.0}}
      ],
      "cables": [],
      "exposed": [{"module": 1, "param": "division", "label": "DIV", "slot": 0}]
    })";
    REQUIRE(rig.load_text(patch));
    rig.app().select_bay(pmo::ui::chrome::Bay::Control);
    rig.settle();
    REQUIRE(rig.has("controlbay/lfo/1/rate/svg"));
    const std::string start = rig.saved();
    seed_step(rig, 1, "division", 5.0);
    const std::string before_drag = rig.saved();
    const double rate0 = rig.ed().find_module(1)->params.at("rate");
    const Rect knob = rig.rect("controlbay/lfo/1/rate/svg");
    drag_with_ctrl_z(rig, knob.cx(), knob.cy(), knob.cx(), knob.cy() - 25.0f);
    CHECK(rig.ed().find_module(1)->params.at("rate") != doctest::Approx(rate0));
    expect_undo_steps_to_start(rig, start, before_drag, "lfo rate");
  }
}
