// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <imgui.h>
#include <patchbay/cables.h>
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
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t5test::Rig;
using t5test::inside;
using t5test::overlaps;
using t5test::slurp;
using t5test::fixture_path;

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T5_SANITIZED 1
#endif
#endif
#ifndef PMO_T5_SANITIZED
#define PMO_T5_SANITIZED 0
#endif

namespace {

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

void golden_shot(const std::string& name, const char* fixture, int width, int height, float dpi, ThemeMode mode,
                 const char* accent, int selected_cable, std::set<uint32_t> selected_modules) {
  Rig rig(width, height, dpi, mode, accent);
  REQUIRE(rig.load_fixture(fixture));
  rig.bay().set_selected_cable(selected_cable);
  rig.bay().set_selected_modules(std::move(selected_modules));
  rig.fit();
  const Rect viewport{0.0f, 0.0f, float(width), float(height)};
  std::vector<Rect> boxes;
  for (const CanvasBox& b : rig.bay().boxes()) {
    const Rect r = rig.h().rect("patchbay/box/" + std::to_string(b.module));
    CHECK(inside(r, viewport));
    boxes.push_back(r);
  }
  for (size_t i = 0; i < boxes.size(); ++i)
    for (size_t j = i + 1; j < boxes.size(); ++j) CHECK_FALSE(overlaps(boxes[i], boxes[j]));
  for (const CableRoute& route : rig.bay().cable_routes().routes) {
    CHECK(rig.h().has("patchbay/cable/" + std::to_string(route.index)));
    const Rect bounds = rig.h().rect("patchbay/cable/" + std::to_string(route.index));
    CHECK(bounds.x0 >= -1.0f);
    CHECK(bounds.y0 >= -1.0f);
    CHECK(bounds.x1 <= float(width) + 1.0f);
    CHECK(bounds.y1 <= float(height) + 1.0f);
  }
  ensure_evidence();
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  REQUIRE(rig.h().write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto res = pmo::gui::check_golden(rig.h().ui().image(), golden, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

std::vector<double> measure_clean(PatchEditor& ed, int width, int height, bool move_each_frame) {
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
    t5test::host_begin(width, height);
    bay.draw("patchbay", viewport);
    t5test::host_end();
    ImGui::Render();
  };
  for (int i = 0; i < 6; ++i) frame();
  std::vector<double> runs;
  for (int i = 0; i < 9; ++i) {
    if (move_each_frame) ed.move_module(1, 56.0 + double(i % 2) * 24.0, 56.0);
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

TEST_CASE("T5 goldens: crossings, feedback, selected cable and active modules in light plus one dark sample") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    golden_shot("cables_crossings_light_" + tag + "_1x", "crossing_feedback.json", size.first, size.second, 1.0f,
                ThemeMode::Light, "#C93B2B", -1, {});
    golden_shot("cables_crossings_light_" + tag + "_2x", "crossing_feedback.json", size.first, size.second, 2.0f,
                ThemeMode::Light, "#C93B2B", -1, {});
  }
  golden_shot("cables_crossings_dark_800x500_1x", "crossing_feedback.json", 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5",
              -1, {});
  golden_shot("cables_cable_selected_light_800x500_1x", "crossing_feedback.json", 800, 500, 1.0f, ThemeMode::Light,
              "#C93B2B", 3, {});
  golden_shot("cables_module_active_light_800x500_1x", "crossing_feedback.json", 800, 500, 1.0f, ThemeMode::Light,
              "#C93B2B", -1, {1});
}

TEST_CASE("T5 frame: 100 Modules and 200 routed Cables stay within the 4 ms CPU frame budget") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(ed.load(slurp(fixture_path("stress100_200.json"))).ok);
  REQUIRE(ed.patch().modules.size() == 100);
  REQUIRE(ed.patch().cables.size() == 200);
  const double budget = PMO_T5_SANITIZED ? 40.0 : 4.0;
  ensure_evidence();
  std::ofstream out(std::string(PMO_EVIDENCE_DIR) + "/perf_100_modules_200_cables.txt", std::ios::trunc);
  out << "fixture=stress100_200.json\nmodules=100\ncables=200\nplatform=" << (sizeof(void*) == 8 ? "64-bit" : "32-bit")
      << "\nwarmups=6\nruns=9\n";
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    const std::vector<double> runs = measure_clean(ed, size.first, size.second, false);
    const double median = runs[4];
    std::printf("BENCH t5_cables_100_200 size=%s median_ms=%.4f budget_ms=%.1f\n", tag.c_str(), median, budget);
    out << "static_size=" << tag << "\nstatic_min_ms=" << runs.front() << "\nstatic_median_ms=" << median
        << "\nstatic_max_ms=" << runs.back() << "\n";
    CHECK(median > 0.0);
    CHECK(std::isfinite(median));
    CHECK(median <= budget);
    ed.move_module(1, 56.0, 56.0);
    const std::vector<double> moving = measure_clean(ed, size.first, size.second, true);
    const double moving_median = moving[4];
    std::printf("BENCH t5_cables_100_200_move size=%s median_ms=%.4f budget_ms=%.1f\n", tag.c_str(), moving_median,
                budget);
    out << "moving_size=" << tag << "\nmoving_min_ms=" << moving.front() << "\nmoving_median_ms=" << moving_median
        << "\nmoving_max_ms=" << moving.back() << "\n";
    CHECK(moving_median > 0.0);
    CHECK(std::isfinite(moving_median));
    CHECK(moving_median <= budget);
  }
  out << "budget_ms=" << budget << "\n";
}

TEST_CASE("T5 idle redraw: cached routes draw 0 changed frames over 30 idle ticks") {
  Rig rig;
  REQUIRE(rig.load_fixture("stress100_200.json"));
  rig.fit();
  const uint64_t hash = rig.h().ui().draw_hash();
  for (int i = 0; i < 30; ++i) {
    rig.h().step();
    CHECK(rig.h().ui().draw_hash() == hash);
  }
}
