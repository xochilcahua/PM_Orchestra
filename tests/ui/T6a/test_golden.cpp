// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/app.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/module_box.h>
#include <patchbay/patchbay.h>
#include <patchbay/patch_editor.h>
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
using pmo::ui::CanvasBox;
using pmo::Patch;
using pmo::Registry;
using t6atest::Harness;
using t6atest::inside;
using t6atest::overlaps;
using t6atest::slurp;
using t6atest::fixture_path;

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T6A_SANITIZED 1
#endif
#endif
#ifndef PMO_T6A_SANITIZED
#define PMO_T6A_SANITIZED 0
#endif

namespace {

enum class Page { Arranged, Pasted };

class GoldenRig {
 public:
  GoldenRig(int width, int height, float dpi, ThemeMode mode, const char* accent)
      : width_(width),
        height_(height),
        h_(width, height, dpi, mode, accent),
        ed_(Registry::global()),
        history_(ed_),
        bay_(ed_, h_.theme(), h_.fonts()),
        commands_(ed_, history_, &bay_),
        app_(ed_) {
    pmo::ensure_builtin_modules();
    commands_.set_on_toast([this](std::string_view text) { app_.show_toast(text); });
    app_.state().inspector_open = false;
    h_.set_scene([this] {
      app_.draw(h_.theme(), h_.fonts(), float(width_), float(height_),
                [this](const Rect& stage) { bay_.draw("patchbay", stage); });
    });
    h_.settle();
  }

  void build(Page page) {
    const std::string text = slurp(fixture_path("golden.json"));
    REQUIRE_FALSE(text.empty());
    const pmo::LoadResult loaded = ed_.load(text);
    REQUIRE_MESSAGE(loaded.ok, loaded.error);
    h_.settle();
    commands_.auto_arrange_all();
    h_.settle();
    bay_.fit_view();
    h_.settle();
    if (page == Page::Pasted) {
      bay_.set_selected_modules({1, 2});
      h_.settle();
      REQUIRE(commands_.copy_selected());
      const CloneResult pasted = commands_.paste();
      REQUIRE(pasted.clones.size() == 2);
      const std::string paste_message = commands_.message();
      commands_.auto_arrange_all();
      h_.settle();
      bay_.fit_view();
      h_.settle();
      app_.show_toast(paste_message);
      h_.settle();
    }
  }

  Harness& h() { return h_; }
  const Harness& h() const { return h_; }
  PatchEditor& ed() { return ed_; }
  PatchBay& bay() { return bay_; }
  PatchCommands& commands() { return commands_; }
  chrome::App& app() { return app_; }
  int width() const { return width_; }
  int height() const { return height_; }

 private:
  int width_;
  int height_;
  Harness h_;
  PatchEditor ed_;
  PatchHistory history_;
  PatchBay bay_;
  PatchCommands commands_;
  chrome::App app_;
};

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

void golden_shot(const std::string& name, Page page, int width, int height, float dpi, ThemeMode mode,
                 const char* accent) {
  GoldenRig rig(width, height, dpi, mode, accent);
  rig.build(page);
  const Rect canvas = rig.h().rect("patchbay/canvas");
  REQUIRE(rig.h().has("topbar/toast"));
  const Rect toast = rig.h().rect("topbar/toast");
  CHECK(toast.x0 >= 0.0f);
  CHECK(toast.y0 >= 0.0f);
  CHECK(toast.x1 <= float(width) + 0.5f);
  CHECK(toast.y1 <= float(height) + 0.5f);
  CHECK(rig.h().has("topbar/name"));
  const Rect topbar = rig.h().rect("topbar");
  CHECK(toast.y0 >= topbar.y0 - 0.5f);
  CHECK(toast.y1 <= topbar.y1 + 0.5f);
  const Rect inspector = rig.h().rect("inspector");
  std::vector<Rect> boxes;
  for (const CanvasBox& b : rig.bay().boxes()) {
    const Rect r = rig.h().rect("patchbay/box/" + std::to_string(b.module));
    INFO("box " << b.module << " " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
    CHECK(inside(r, canvas));
    CHECK(r.x0 >= 0.0f);
    CHECK(r.y0 >= topbar.y1 - 0.5f);
    CHECK(r.x1 <= float(width) + 0.5f);
    CHECK(r.y1 <= float(height) + 0.5f);
    CHECK_FALSE(overlaps(r, inspector));
    boxes.push_back(r);
  }
  CHECK(boxes.size() == (page == Page::Pasted ? size_t(6) : size_t(4)));
  for (size_t i = 0; i < boxes.size(); ++i)
    for (size_t j = i + 1; j < boxes.size(); ++j) CHECK_FALSE(overlaps(boxes[i], boxes[j]));
  ensure_evidence();
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  REQUIRE(rig.h().write_png(out));
  const std::string golden_path = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto result = pmo::gui::check_golden(rig.h().ui().image(), golden_path, diff, 2);
  CHECK_MESSAGE(result.ok, result.message);
}

std::vector<double> measure_frame(PatchEditor& ed, int width, int height) {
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
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), Registry::global());
  bay.set_view(fit_canvas_view(boxes, Rect{0.0f, 0.0f, float(width), float(height)}, 1.0f));
  const Rect viewport{0.0f, 0.0f, float(width), float(height)};
  auto frame = [&] {
    ImGui::NewFrame();
    t6atest::host_begin(width, height);
    bay.draw("patchbay", viewport);
    t6atest::host_end();
    ImGui::Render();
  };
  for (int i = 0; i < 6; ++i) frame();
  std::vector<double> runs;
  for (int i = 0; i < 9; ++i) {
    const auto start = std::chrono::steady_clock::now();
    frame();
    const auto stop = std::chrono::steady_clock::now();
    runs.push_back(std::chrono::duration<double, std::milli>(stop - start).count());
  }
  ImGui::DestroyContext(ctx);
  std::sort(runs.begin(), runs.end());
  return runs;
}

}

TEST_CASE("T6a goldens: arranged and pasted command states in light at both sizes plus one dark sample") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    golden_shot("commands_arranged_light_" + tag + "_1x", Page::Arranged, size.first, size.second, 1.0f,
                ThemeMode::Light, "#C93B2B");
    golden_shot("commands_arranged_light_" + tag + "_2x", Page::Arranged, size.first, size.second, 2.0f,
                ThemeMode::Light, "#C93B2B");
    golden_shot("commands_pasted_light_" + tag + "_1x", Page::Pasted, size.first, size.second, 1.0f,
                ThemeMode::Light, "#C93B2B");
    golden_shot("commands_pasted_light_" + tag + "_2x", Page::Pasted, size.first, size.second, 2.0f,
                ThemeMode::Light, "#C93B2B");
  }
  golden_shot("commands_arranged_dark_800x500_1x", Page::Arranged, 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
}

TEST_CASE("T6a frame: 100-Module arrange and frame stay within the 4 ms budget") {
  pmo::ensure_builtin_modules();
  const double budget = PMO_T6A_SANITIZED ? 40.0 : 4.0;
  const std::string text = slurp(fixture_path("stress100.json"));
  REQUIRE_FALSE(text.empty());
  PatchEditor ed(Registry::global());
  REQUIRE(ed.load(text).ok);
  REQUIRE(ed.patch().modules.size() == 100);
  const Patch original = ed.patch();
  PatchHistory history(ed, 60);
  PatchCommands commands(ed, history);
  std::vector<double> arrange_runs;
  for (int i = 0; i < 9; ++i) {
    ed.replace_patch(original);
    history.clear();
    const auto start = std::chrono::steady_clock::now();
    CHECK(commands.auto_arrange_all());
    const auto stop = std::chrono::steady_clock::now();
    arrange_runs.push_back(std::chrono::duration<double, std::milli>(stop - start).count());
  }
  std::sort(arrange_runs.begin(), arrange_runs.end());
  const double arrange_median = arrange_runs[4];
  REQUIRE(ed.patch().modules.size() == 100);
  ensure_evidence();
  std::ofstream out(std::string(PMO_EVIDENCE_DIR) + "/perf_100_modules.txt", std::ios::trunc);
  out << "fixture=stress100.json\nmodules=100\nplatform=" << (sizeof(void*) == 8 ? "64-bit" : "32-bit") << "\n";
  out << "arrange_warmups=0\narrange_runs=9\narrange_min_ms=" << arrange_runs.front()
      << "\narrange_median_ms=" << arrange_median << "\narrange_max_ms=" << arrange_runs.back() << "\n";
  std::printf("BENCH t6a_arrange_100 median_ms=%.4f budget_ms=%.1f\n", arrange_median, budget);
  CHECK(arrange_median > 0.0);
  CHECK(std::isfinite(arrange_median));
  CHECK(arrange_median <= budget);
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    const std::vector<double> runs = measure_frame(ed, size.first, size.second);
    const double median = runs[4];
    std::printf("BENCH t6a_frame_100 size=%s median_ms=%.4f budget_ms=%.1f\n", tag.c_str(), median, budget);
    out << "size=" << tag << "\nframe_min_ms=" << runs.front() << "\nframe_median_ms=" << median
        << "\nframe_max_ms=" << runs.back() << "\n";
    CHECK(median > 0.0);
    CHECK(std::isfinite(median));
    CHECK(median <= budget);
  }
  out << "budget_ms=" << budget << "\n";
}

TEST_CASE("T6a idle redraw: the command scene produces no draw-list changes over 30 idle ticks") {
  GoldenRig rig(800, 500, 1.0f, ThemeMode::Light, "#C93B2B");
  rig.build(Page::Pasted);
  rig.app().clear_toast();
  rig.h().settle();
  const uint64_t last = rig.h().ui().draw_hash();
  int changed = 0;
  for (int i = 0; i < 30; ++i) {
    rig.h().step();
    if (rig.h().ui().draw_hash() != last) ++changed;
  }
  CHECK(changed == 0);
}
