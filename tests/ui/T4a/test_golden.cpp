// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <imgui.h>
#include <patchbay/canvas.h>
#include <patchbay/patch_editor.h>
#include <patchbay/patchbay.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t4atest::CanvasRig;
using t4atest::inside;
using t4atest::overlaps;

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T4A_SANITIZED 1
#endif
#endif
#ifndef PMO_T4A_SANITIZED
#define PMO_T4A_SANITIZED 0
#endif

namespace {

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

void golden_shot(const std::string& name, const char* fixture, int width, int height, float dpi, ThemeMode mode,
                 const char* accent, bool fit) {
  CanvasRig rig(fixture, width, height, dpi, mode, accent);
  if (fit) rig.fit();
  const Rect viewport{0.0f, 0.0f, float(width), float(height)};
  for (const CanvasBox& b : rig.bay().boxes()) {
    const Rect r = rig.h().rect("patchbay/box/" + std::to_string(b.module));
    CHECK(inside(r, viewport));
  }
  if (rig.h().has("patchbay/empty/card")) {
    const Rect card = rig.h().rect("patchbay/empty/card");
    const Rect pill = rig.h().rect("patchbay/zoom_pill");
    CHECK(inside(card, viewport));
    CHECK(inside(pill, viewport));
    CHECK_FALSE(overlaps(card, pill));
  }
  ensure_evidence();
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  CHECK(rig.h().write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto res = pmo::gui::check_golden(rig.h().ui().image(), golden, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

std::vector<double> measure_clean(pmo::ui::PatchEditor& ed, int width, int height) {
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
  PatchBay bay(ed, theme, fonts);
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  bay.set_view(fit_canvas_view(boxes, Rect{0.0f, 0.0f, float(width), float(height)}, 1.0f));
  const Rect viewport{0.0f, 0.0f, float(width), float(height)};
  auto frame = [&] {
    ImGui::NewFrame();
    t4atest::host_begin(width, height);
    bay.draw("patchbay", viewport);
    t4atest::host_end();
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
  return runs;
}

}

TEST_CASE("T4a goldens: empty, small and stress light pages plus one dark sample") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    golden_shot("canvas_empty_light_" + tag + "_1x", "empty.json", size.first, size.second, 1.0f, ThemeMode::Light,
                "#C93B2B", false);
    golden_shot("canvas_empty_light_" + tag + "_2x", "empty.json", size.first, size.second, 2.0f, ThemeMode::Light,
                "#C93B2B", false);
    golden_shot("canvas_small_light_" + tag + "_1x", "small.json", size.first, size.second, 1.0f, ThemeMode::Light,
                "#C93B2B", true);
    golden_shot("canvas_small_light_" + tag + "_2x", "small.json", size.first, size.second, 2.0f, ThemeMode::Light,
                "#C93B2B", true);
    golden_shot("canvas_stress_light_" + tag + "_1x", "stress100.json", size.first, size.second, 1.0f,
                ThemeMode::Light, "#C93B2B", true);
    golden_shot("canvas_stress_light_" + tag + "_2x", "stress100.json", size.first, size.second, 2.0f,
                ThemeMode::Light, "#C93B2B", true);
  }
  golden_shot("canvas_small_dark_800x500_1x", "small.json", 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5", true);
}

TEST_CASE("T4a frame: 100 Modules stay within the 4 ms CPU frame budget against the recorded baseline") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(t4atest::load_fixture(ed, "stress100.json"));
  REQUIRE(ed.patch().modules.size() == 100);
  const double budget = PMO_T4A_SANITIZED ? 40.0 : 4.0;
  ensure_evidence();
  std::ofstream out(std::string(PMO_EVIDENCE_DIR) + "/perf_100_modules.txt", std::ios::trunc);
  out << "fixture=stress100.json\nmodules=100\nplatform=" << (sizeof(void*) == 8 ? "64-bit" : "32-bit")
      << "\nwarmups=6\nruns=9\n";
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    const std::vector<double> runs = measure_clean(ed, size.first, size.second);
    const double median = runs[4];
    std::printf("BENCH t4a_canvas_100 size=%s median_ms=%.4f budget_ms=%.1f\n", tag.c_str(), median, budget);
    out << "size=" << tag << "\nmin_ms=" << runs.front() << "\nmedian_ms=" << median
        << "\nmax_ms=" << runs.back() << "\n";
    CHECK(median > 0.0);
    CHECK(std::isfinite(median));
    CHECK(median <= budget);
  }
  out << "budget_ms=" << budget << "\n";
}
