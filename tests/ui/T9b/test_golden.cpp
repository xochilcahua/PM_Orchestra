// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <imgui.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <pmo/controllers.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using namespace t9btest;

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T9B_SANITIZED 1
#endif
#endif
#ifndef PMO_T9B_SANITIZED
#define PMO_T9B_SANITIZED 0
#endif

namespace {

void build_deck_macro(PatchEditor& ed) {
  build_four(ed);
  add_audio_out(ed);
}

void build_deck_no_out(PatchEditor& ed) { build_four(ed); }

struct GoldenCase {
  const char* name;
  void (*build)(PatchEditor&);
  int width;
  int height;
  float dpi;
  ThemeMode mode;
  const char* accent;
  bool active;
  bool clip;
};

void golden_shot(const GoldenCase& c) {
  DeckRig rig(c.width, c.height, c.dpi, c.mode, c.accent);
  rig.reset_patch();
  c.build(rig.ed());
  if (c.clip) REQUIRE(rig.ed().set_safety_limiter(false));
  if (c.active) {
    rig.publish(pmo::Controller::PitchBend, 0.4f);
    rig.publish(pmo::Controller::ModWheel, 0.55f);
    rig.publish(pmo::Controller::Expression, 0.35f);
  }
  rig.reload();
  if (c.clip) {
    rig.feed().publish(2.0f, 2.0f, 1.0f, 1.0f);
    rig.settle();
  } else if (c.active) {
    rig.feed().publish(1.5f, 0.7f, 1.0f, 0.45f);
    rig.settle();
  }
  const ControlBayLayout& l = rig.layout();
  for (const ControlBayItemLayout& item : l.items) {
    if (!l.scrollable) CHECK_FALSE(overlaps(item.cell, l.deck));
    CHECK(item.cell.x0 >= l.content.x0 - 0.01f);
    CHECK(item.cell.x1 <= l.content.x1 + 0.01f);
  }
  CHECK(inside(l.deck, l.stage));
  for (const std::string& n : rig.names()) {
    if (n.rfind("controlbay/", 0) != 0) continue;
    const Rect r = rig.rect(n);
    CHECK(r.x0 >= -0.5f);
    CHECK(r.x1 <= float(c.width) + 0.5f);
    CHECK(r.y0 >= -0.5f);
    CHECK(r.y1 <= float(c.height) + 0.5f);
  }
  ensure_evidence();
  std::filesystem::create_directories(PMO_GOLDEN_DIR);
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + c.name + ".png";
  CHECK(rig.write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + c.name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + c.name + "-diff.png";
  const auto res = pmo::gui::check_golden(rig.ui().image(), golden, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

double measure_frame(PatchEditor& ed, int width, int height) {
  ImGuiContext* ctx = ImGui::CreateContext();
  ImGui::SetCurrentContext(ctx);
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.DisplaySize = ImVec2(float(width), float(height));
  io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
  io.DeltaTime = 1.0f / 60.0f;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
  io.ConfigMacOSXBehaviors = false;
  ImGui::GetStyle().AntiAliasedLinesUseTex = false;
  const FontSet fonts = load_tad_fonts(io, false);
  Theme theme;
  theme.apply_to_context(&fonts);
  ControlBayView view(ed, theme, fonts);
  const Rect stage{0.0f, 44.0f, float(width), float(height)};
  const Rect viewport{0.0f, 0.0f, float(width), float(height)};
  auto frame = [&] {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(float(width), float(height)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##t9b_perf", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    view.draw("controlbay", stage, viewport, true);
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::Render();
  };
  for (int i = 0; i < 6; ++i) frame();
  std::vector<double> runs;
  for (int i = 0; i < 9; ++i) {
    const auto t0 = std::chrono::steady_clock::now();
    frame();
    const auto t1 = std::chrono::steady_clock::now();
    runs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
  }
  ImGui::DestroyContext(ctx);
  std::sort(runs.begin(), runs.end());
  return runs[4];
}

}

TEST_CASE("T9b goldens: Control Bay with the Performance Deck in light and one dark sample") {
  const GoldenCase cases[] = {
      {"deck_light_800x500_1x", build_deck_macro, 800, 500, 1.0f, ThemeMode::Light, "#C93B2B", false, false},
      {"deck_light_800x500_2x", build_deck_macro, 800, 500, 2.0f, ThemeMode::Light, "#C93B2B", false, false},
      {"deck_light_1344x756_1x", build_deck_macro, 1344, 756, 1.0f, ThemeMode::Light, "#C93B2B", false, false},
      {"deck_light_1344x756_2x", build_deck_macro, 1344, 756, 2.0f, ThemeMode::Light, "#C93B2B", false, false},
      {"deck_active_light_800x500_1x", build_deck_macro, 800, 500, 1.0f, ThemeMode::Light, "#C93B2B", true, false},
      {"deck_active_light_1344x756_1x", build_deck_macro, 1344, 756, 1.0f, ThemeMode::Light, "#C93B2B", true, false},
      {"deck_clip_light_800x500_1x", build_deck_macro, 800, 500, 1.0f, ThemeMode::Light, "#C93B2B", true, true},
      {"deck_no_audio_out_light_800x500_1x", build_deck_no_out, 800, 500, 1.0f, ThemeMode::Light, "#C93B2B", false,
       false},
      {"deck_dark_800x500_1x", build_deck_macro, 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5", true, false},
  };
  for (const GoldenCase& c : cases) {
    INFO(c.name);
    golden_shot(c);
  }
}

TEST_CASE("T9b frame check: 100-Module background with 64 controls and the deck stays within 4 ms") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  build_hundred(ed);
  add_audio_out(ed);
  REQUIRE(ed.patch().modules.size() == 101);
  REQUIRE(ed.patch().exposed.size() == 64);
  const double budget = PMO_T9B_SANITIZED ? 40.0 : 4.0;
  ensure_evidence();
  std::ofstream out(std::string(PMO_EVIDENCE_DIR) + "/perf_100_modules.txt", std::ios::trunc);
  out << "modules=101\ncontrols=64\nwarmups=6\nruns=9\n";
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    std::vector<double> runs;
    for (int i = 0; i < 9; ++i) runs.push_back(measure_frame(ed, size.first, size.second));
    std::sort(runs.begin(), runs.end());
    const double median = runs[4];
    std::printf("BENCH t9b_controlbay_deck_100 size=%s median_ms=%.4f budget_ms=%.1f\n", tag.c_str(), median, budget);
    out << "size=" << tag << "\nmin_ms=" << runs.front() << "\nmedian_ms=" << median << "\nmax_ms=" << runs.back()
        << "\n";
    CHECK(median > 0.0);
    CHECK(std::isfinite(median));
    CHECK(median <= budget);
  }
  out << "budget_ms=" << budget << "\n";
}
