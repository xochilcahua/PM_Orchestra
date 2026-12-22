// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <imgui.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <stdexcept>
#include <string>

#include "gui_test_util.h"

using namespace pmo::gui;

namespace {
UiConfig cfg() {
  UiConfig c;
  c.width = 320;
  c.height = 200;
  return c;
}

struct ButtonScene {
  int go_clicks = 0;
  int other_clicks = 0;
  float offset_x = 0;
  void operator()() {
    ImGui::SetNextWindowPos(ImVec2(10 + offset_x, 10));
    ImGui::SetNextWindowSize(ImVec2(280, 120));
    ImGui::Begin("w", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
    if (ImGui::Button("Go")) ++go_clicks;
    name_item("button/go");
    if (ImGui::Button("Other")) ++other_clicks;
    name_item("button/other");
    ImGui::End();
  }
};
}

TEST_CASE("every named widget has a recorded rectangle, refreshed each frame") {
  Ui ui(cfg());
  ButtonScene s;
  ui.set_scene([&] { s(); });
  ui.settle();
  REQUIRE(ui.widgets().has("button/go"));
  REQUIRE(ui.widgets().has("button/other"));
  CHECK_FALSE(ui.widgets().has("button/missing"));
  CHECK_THROWS_AS(ui.widgets().rect("button/missing"), std::out_of_range);
  auto names = ui.widgets().names();
  CHECK(std::count(names.begin(), names.end(), "button/go") == 1);

  const Rect go = ui.widgets().rect("button/go");
  const Rect other = ui.widgets().rect("button/other");
  CHECK(go.w() > 10.0f);
  CHECK(go.h() > 5.0f);
  CHECK(go.x0 >= 10.0f);
  CHECK(go.x1 <= 290.0f);
  CHECK(other.y0 >= go.y1);
  CHECK(go.x0 < 320.0f);

  s.offset_x = 25;
  ui.settle();
  const Rect moved = ui.widgets().rect("button/go");
  CHECK(std::abs((moved.x0 - go.x0) - 25.0f) <= 1.0f);
}

TEST_CASE("clicking a named button by name runs its callback exactly once") {
  Ui ui(cfg());
  ButtonScene s;
  ui.set_scene([&] { s(); });
  ui.settle();
  REQUIRE(s.go_clicks == 0);
  ui.click("button/go");
  CHECK(s.go_clicks == 1);
  CHECK(s.other_clicks == 0);
  ui.settle();
  CHECK(s.go_clicks == 1);
  ui.click("button/other");
  CHECK(s.go_clicks == 1);
  CHECK(s.other_clicks == 1);
  ui.click(300, 190);
  CHECK(s.go_clicks == 1);
  CHECK(s.other_clicks == 1);
}

TEST_CASE("raw mouse injection is consumed through the ImGui input queue") {
  Ui ui(cfg());
  ButtonScene s;
  ui.set_scene([&] { s(); });
  ui.settle();
  const Rect r = ui.widgets().rect("button/go");
  ui.mouse_move(r.cx(), r.cy());
  ui.settle();
  ui.mouse_button(0, true);
  ui.settle();
  ui.mouse_button(0, false);
  ui.settle();
  CHECK(s.go_clicks == 1);
}

TEST_CASE("keyboard and text injection reach a focused text field") {
  Ui ui(cfg());
  char buf[32] = "";
  ui.set_scene([&] {
    ImGui::SetNextWindowPos(ImVec2(10, 10));
    ImGui::SetNextWindowSize(ImVec2(280, 80));
    ImGui::Begin("w", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
    ImGui::SetNextItemWidth(200);
    ImGui::InputText("##field", buf, sizeof buf);
    name_item("field");
    ImGui::End();
  });
  ui.settle();
  ui.click("field");
  ui.type_text("abc");
  ui.settle();
  CHECK(std::string(buf) == "abc");
  ui.key(ImGuiKey_Backspace, true);
  ui.step();
  ui.key(ImGuiKey_Backspace, false);
  ui.settle();
  CHECK(std::string(buf) == "ab");
}

TEST_CASE("settle() advances 2 or 3 frames and returns on identical draw data") {
  Ui ui(cfg());
  ButtonScene s;
  ui.set_scene([&] { s(); });

  const uint64_t f0 = ui.frame_count();
  const int n = ui.settle();
  CHECK((n == 2 || n == 3));
  CHECK(ui.frame_count() == f0 + uint64_t(n));
  CHECK(ui.draw_hash() == ui.previous_draw_hash());
  const uint64_t stable = ui.draw_hash();

  ui.step();
  CHECK(ui.draw_hash() == stable);
  CHECK(ui.previous_draw_hash() == stable);

  const Rect r = ui.widgets().rect("button/go");
  ui.mouse_move(r.cx(), r.cy());
  const int m = ui.settle();
  CHECK((m == 2 || m == 3));
  CHECK(ui.draw_hash() == ui.previous_draw_hash());
  CHECK(ui.draw_hash() != stable);
}

TEST_CASE("the same scene gives byte-identical PNG files across two Ui instances") {
  auto render = [] {
    Ui ui(cfg());
    ButtonScene s;
    ui.set_scene([&] { s(); });
    ui.settle();
    ui.click("button/go");
    return ui.png_bytes();
  };
  const auto a = render();
  const auto b = render();
  REQUIRE(a.size() > 100);
  CHECK(a == b);
  const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  CHECK(std::equal(sig, sig + 8, a.begin()));
}
