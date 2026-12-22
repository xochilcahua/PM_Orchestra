// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <imgui.h>
#include <pmo/gui/ui.h>

#include "gui_test_util.h"

using namespace pmo::gui;

namespace {
constexpr Rgba kClear{32, 64, 96, 255};

UiConfig small_cfg() {
  UiConfig c;
  c.width = 160;
  c.height = 120;
  c.clear = kClear;
  return c;
}
}

TEST_CASE("an empty scene is the clear colour everywhere, with the configured size") {
  Ui ui(small_cfg());
  ui.set_scene([] {});
  ui.settle();
  const Image& im = ui.image();
  REQUIRE(im.width == 160);
  REQUIRE(im.height == 120);
  REQUIRE(im.rgba.size() == size_t(160) * 120 * 4);
  for (int y = 0; y < im.height; ++y)
    for (int x = 0; x < im.width; ++x) {
      Rgba p = im.at(x, y);
      INFO("pixel " << x << "," << y);
      REQUIRE(pmog::eq(p, kClear));
      REQUIRE(p.a == 255);
    }
}

TEST_CASE("a solid rectangle has exact pixel values inside and the clear colour outside") {
  Ui ui(small_cfg());
  const Rgba fill{200, 100, 50, 255};
  ui.set_scene([&] {
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(10, 12), ImVec2(50, 42),
                                                  IM_COL32(fill.r, fill.g, fill.b, 255));
  });
  ui.settle();
  const Image& im = ui.image();
  int inside = 0;
  for (int y = 0; y < im.height; ++y)
    for (int x = 0; x < im.width; ++x) {
      const bool in = x >= 10 && x < 50 && y >= 12 && y < 42;
      INFO("pixel " << x << "," << y);
      if (in) {
        ++inside;
        REQUIRE(pmog::eq(im.at(x, y), fill));
      } else {
        REQUIRE(pmog::eq(im.at(x, y), kClear));
      }
    }
  CHECK(inside == 40 * 30);
}

TEST_CASE("alpha blending: half-transparent rectangle over the clear colour") {
  Ui ui(small_cfg());
  ui.set_scene([] {
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(20, 20), ImVec2(60, 60), IM_COL32(255, 0, 0, 128));
  });
  ui.settle();
  const float a = 128.0f / 255.0f;
  const int er = int(std::lround(255 * a + kClear.r * (1 - a)));
  const int eg = int(std::lround(0 * a + kClear.g * (1 - a)));
  const int eb = int(std::lround(0 * a + kClear.b * (1 - a)));
  Rgba p = ui.image().at(30, 30);
  CHECK(std::abs(int(p.r) - er) <= 1);
  CHECK(std::abs(int(p.g) - eg) <= 1);
  CHECK(std::abs(int(p.b) - eb) <= 1);
  CHECK(pmog::eq(ui.image().at(19, 30), kClear));
}

TEST_CASE("a scissor rectangle clips exactly") {
  Ui ui(small_cfg());
  const Rgba fill{10, 220, 30, 255};
  ui.set_scene([&] {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->PushClipRect(ImVec2(20, 25), ImVec2(45, 40), true);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(160, 120), IM_COL32(fill.r, fill.g, fill.b, 255));
    dl->PopClipRect();
  });
  ui.settle();
  const Image& im = ui.image();
  int filled = 0;
  for (int y = 0; y < im.height; ++y)
    for (int x = 0; x < im.width; ++x) {
      const bool in = x >= 20 && x < 45 && y >= 25 && y < 40;
      INFO("pixel " << x << "," << y);
      if (in) {
        ++filled;
        REQUIRE(pmog::eq(im.at(x, y), fill));
      } else {
        REQUIRE(pmog::eq(im.at(x, y), kClear));
      }
    }
  CHECK(filled == 25 * 15);
}

TEST_CASE("a line of text renders with non-zero coverage inside its recorded rectangle only") {
  Ui ui(small_cfg());
  ui.set_scene([] {
    ImGui::SetNextWindowPos(ImVec2(20, 30));
    ImGui::SetNextWindowSize(ImVec2(120, 40));
    ImGui::Begin("textwin", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextUnformatted("Hello Cable");
    name_item("label");
    ImGui::End();
  });
  ui.settle();
  REQUIRE(ui.widgets().has("label"));
  const Rect r = ui.widgets().rect("label");
  CHECK(r.w() > 20.0f);
  CHECK(r.h() > 5.0f);
  const Image& im = ui.image();
  const Rect wide = pmog::expand(r, 1.0f);
  int inside = 0;
  for (int y = 0; y < im.height; ++y)
    for (int x = 0; x < im.width; ++x) {
      const bool differs = !pmog::eq(im.at(x, y), kClear);
      if (r.contains(float(x), float(y)) && differs) ++inside;
      if (!wide.contains(float(x), float(y))) {
        INFO("pixel " << x << "," << y << " outside the text rectangle");
        REQUIRE_FALSE(differs);
      }
    }
  CHECK(inside >= 20);
}
