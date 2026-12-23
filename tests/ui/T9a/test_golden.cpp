// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <imgui.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>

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
using namespace t9atest;

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T9A_SANITIZED 1
#endif
#endif
#ifndef PMO_T9A_SANITIZED
#define PMO_T9A_SANITIZED 0
#endif

namespace {

const ControlBayBoxLayout* find_box(const ControlBayLayout& l, std::string_view group) {
  for (const ControlBayBoxLayout& b : l.boxes)
    if (b.group == group) return &b;
  return nullptr;
}

int count_color(const Rig& rig, const Rect& area, Color want) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(rig.width(), int(std::ceil(area.x1)));
  const int y1 = std::min(rig.height(), int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (rgba_eq(rig.px(x, y), want)) ++n;
  return n;
}

void golden_shot(const std::string& name, void (*build)(PatchEditor&), int width, int height, float dpi,
                 ThemeMode mode, const char* accent) {
  Rig rig(width, height, dpi, mode, accent);
  rig.ed().replace_patch(pmo::Patch{});
  rig.reload();
  build(rig.ed());
  rig.reload();
  const ControlBayLayout& l = rig.layout();
  for (const ControlBayItemLayout& item : l.items) {
    CHECK(item.cell.x0 >= l.content.x0 - 0.01f);
    CHECK(item.cell.x1 <= l.content.x1 + 0.01f);
    CHECK(item.slot_rect.x1 <= l.content.x1 + 0.01f);
  }
  for (const std::string& n : rig.names()) {
    if (n.rfind("controlbay/", 0) != 0) continue;
    const Rect r = rig.rect(n);
    CHECK(r.x0 >= -0.5f);
    CHECK(r.x1 <= float(width) + 0.5f);
  }
  ensure_evidence();
  std::filesystem::create_directories(PMO_GOLDEN_DIR);
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  CHECK(rig.write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto res = pmo::gui::check_golden(rig.ui().image(), golden, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

struct GoldenCase {
  const char* name;
  void (*build)(PatchEditor&);
};

void build_long_macro(PatchEditor& ed) {
  build_four(ed);
  apply_long_names(ed);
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
    ImGui::Begin("##t9a_perf", nullptr,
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

TEST_CASE("T9a goldens: empty, one, four-group, default grid and 64-control layouts light at both sizes") {
  const GoldenCase cases[] = {{"empty", build_empty},
                              {"one", build_one},
                              {"macro", build_four},
                              {"grid", build_twelve},
                              {"dense", build_sixtyfour}};
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    for (const GoldenCase& c : cases) {
      for (float dpi : {1.0f, 2.0f}) {
        const std::string dpi_tag = dpi == 1.0f ? "1x" : "2x";
        golden_shot(std::string("controlbay_") + c.name + "_light_" + tag + "_" + dpi_tag, c.build, size.first,
                    size.second, dpi, ThemeMode::Light, "#C93B2B");
      }
    }
  }
  golden_shot("controlbay_long_light_800x500_1x", build_long_macro, 800, 500, 1.0f, ThemeMode::Light, "#C93B2B");
  golden_shot("controlbay_long_light_1344x756_1x", build_long_macro, 1344, 756, 1.0f, ThemeMode::Light, "#C93B2B");
  golden_shot("controlbay_macro_dark_800x500_1x", build_four, 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
}

TEST_CASE("T9a colour checks: control bay uses light and dark theme tokens") {
  for (ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    const char* accent = mode == ThemeMode::Light ? "#C93B2B" : "#3B6EA5";
    Rig rig(1344, 756, 1.0f, mode, accent);
    rig.ed().replace_patch(pmo::Patch{});
    rig.reload();
    build_four(rig.ed());
    rig.reload();
    const ControlBayLayout& l = rig.layout();
    REQUIRE(l.kind == ControlBayLayoutKind::Macro);
    const ControlBayBoxLayout* box = find_box(l, "TIMBRE");
    REQUIRE(box != nullptr);
    const ColorTokens& c = rig.theme().colors().color;
    const float gap_x = (box->rect.x1 + l.glyph.cell.x0) * 0.5f;
    check_px(rig, int(gap_x), int(box->rect.cy()), c.bg);
    check_px(rig, int(box->rect.x0), int(box->rect.y0 + 100.0f), c.border);
    check_px(rig, int(box->header.x0 + 2.0f), int(box->header.y0 + 2.0f), c.module_header_bg);
    check_px(rig, int(box->body.x0 + 3.0f), int(box->body.y0 + 3.0f), c.panel);
    CHECK(count_color(rig, box->header, c.module_header_text) > 0);
    CHECK(count_color(rig, l.envelope_box, c.accent) > 0);
  }
}

TEST_CASE("T9a frame check: 100-Module background with 64 controls stays within 4 ms") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  build_hundred(ed);
  REQUIRE(ed.patch().modules.size() == 100);
  REQUIRE(ed.patch().exposed.size() == 64);
  const double budget = PMO_T9A_SANITIZED ? 40.0 : 4.0;
  ensure_evidence();
  std::ofstream out(std::string(PMO_EVIDENCE_DIR) + "/perf_100_modules.txt", std::ios::trunc);
  out << "modules=100\ncontrols=64\nwarmups=6\nruns=9\n";
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    std::vector<double> runs;
    for (int i = 0; i < 9; ++i) runs.push_back(measure_frame(ed, size.first, size.second));
    std::sort(runs.begin(), runs.end());
    const double median = runs[4];
    std::printf("BENCH t9a_controlbay_100 size=%s median_ms=%.4f budget_ms=%.1f\n", tag.c_str(), median, budget);
    out << "size=" << tag << "\nmin_ms=" << runs.front() << "\nmedian_ms=" << median << "\nmax_ms=" << runs.back()
        << "\n";
    CHECK(median > 0.0);
    CHECK(std::isfinite(median));
    CHECK(median <= budget);
  }
  out << "budget_ms=" << budget << "\n";
}
