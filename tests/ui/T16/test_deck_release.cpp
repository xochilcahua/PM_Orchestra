// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <imgui.h>

#include "../T17/harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t17test::WindowRig;

namespace {

void start_pitch_drag(WindowRig& rig, float& sent) {
  REQUIRE(rig.has("controlbay/deck/pitch_bend/bar"));
  const Rect bar = rig.rect("controlbay/deck/pitch_bend/bar");
  rig.ui().mouse_move(bar.cx(), bar.cy());
  rig.ui().step();
  rig.ui().mouse_button(0, true);
  rig.ui().step();
  rig.ui().step();
  rig.ui().mouse_move(bar.x0 + bar.w() * 0.83f, bar.cy());
  rig.ui().step();
  rig.ui().step();
  REQUIRE(rig.control().state().deck.dragging_pitch);
  sent = rig.control().state().deck.sent_pitch;
  CHECK(sent > 0.5f);
}

void release_mouse(WindowRig& rig) {
  rig.ui().mouse_button(0, false);
  rig.ui().step();
  rig.settle();
}

void check_released(WindowRig& rig) {
  CHECK_FALSE(rig.control().state().deck.dragging_pitch);
  float value = 42.0f;
  CHECK(rig.controllers().take(pmo::Controller::PitchBend, value));
  CHECK(value == doctest::Approx(0.0f).epsilon(1e-6));
}

void reset_control(WindowRig& rig) {
  rig.app().select_bay(Bay::Control);
  rig.settle();
  float dropped = 0.0f;
  (void)rig.controllers().take(pmo::Controller::PitchBend, dropped);
  rig.control().state().deck.dragging_pitch = false;
}

}

TEST_CASE("T16 Pitch Bend releases on bay switch, dialogs, Inspector, undo, Open and focus loss") {
  WindowRig rig(900, 600, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  REQUIRE(rig.load_fixture("bypass.json"));
  rig.app().select_bay(Bay::Control);
  rig.settle();

  {
    float sent = 0.0f;
    start_pitch_drag(rig, sent);
    rig.h().tap(ImGuiKey_2);
    rig.settle();
    check_released(rig);
    release_mouse(rig);
    reset_control(rig);
  }
  {
    float sent = 0.0f;
    start_pitch_drag(rig, sent);
    rig.bay().open_add_module_modal(CanvasPoint{400.0f, 250.0f});
    rig.settle();
    check_released(rig);
    rig.bay().close_add_module_modal();
    release_mouse(rig);
    reset_control(rig);
  }
  {
    float sent = 0.0f;
    start_pitch_drag(rig, sent);
    rig.h().tap(ImGuiKey_N);
    rig.settle();
    check_released(rig);
    release_mouse(rig);
    rig.h().tap(ImGuiKey_N);
    reset_control(rig);
  }
  {
    float sent = 0.0f;
    rig.history().clear();
    rig.history().record("EDIT GAIN");
    REQUIRE(rig.ed().set_param(2, "gain", 0.7));
    REQUIRE(rig.history().can_undo());
    start_pitch_drag(rig, sent);
    rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
    rig.settle();
    check_released(rig);
    release_mouse(rig);
    reset_control(rig);
  }
  {
    float sent = 0.0f;
    start_pitch_drag(rig, sent);
    rig.app().set_file_path(std::string(PMO_FIXTURES_DIR) + "/bypass.json");
    REQUIRE(rig.app().open_file());
    rig.settle();
    check_released(rig);
    release_mouse(rig);
    reset_control(rig);
  }
  {
    float sent = 0.0f;
    start_pitch_drag(rig, sent);
    ImGui::GetIO().AddFocusEvent(false);
    rig.ui().step();
    rig.ui().step();
    check_released(rig);
    ImGui::GetIO().AddFocusEvent(true);
    release_mouse(rig);
    reset_control(rig);
  }
  {
    float sent = 0.0f;
    start_pitch_drag(rig, sent);
    rig.control().cancel_drag();
    rig.settle();
    check_released(rig);
    release_mouse(rig);
  }
}
