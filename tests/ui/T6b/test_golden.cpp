// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/app.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/patchbay.h>
#include <pmo/gui/golden.h>
#include <tad/font.h>
#include <tad/shortcut.h>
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
using pmo::gui::Rect;
using pmo::Registry;
using t6btest::Harness;
using t6btest::WindowRig;
using t6btest::fixture_path;
using t6btest::inside;
using t6btest::slurp;

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T6B_SANITIZED 1
#endif
#endif
#ifndef PMO_T6B_SANITIZED
#define PMO_T6B_SANITIZED 0
#endif

namespace {

enum class Page { AddModal, ModuleMenu, CanvasMenu, Tooltip };

CanvasPoint deterministic_background(const WindowRig& rig) {
  for (float y = 80.0f; y < float(rig.height()) - 40.0f; y += 24.0f)
    for (float x = 40.0f; x < float(rig.width()) - 40.0f; x += 24.0f) {
      if (rig.bay().hit_test({x, y}).kind != HitKind::Background) continue;
      if (rig.bay().hit_test_cable({x, y}) >= 0) continue;
      bool near_box = false;
      for (const CanvasBox& b : rig.bay().boxes()) {
        const Rect r = rig.bay().box_rect_screen(b.module);
        if (x >= r.x0 - 10.0f && x <= r.x1 + 10.0f && y >= r.y0 - 10.0f && y <= r.y1 + 10.0f) near_box = true;
      }
      if (!near_box) return {x, y};
    }
  return {700.0f, 460.0f};
}

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

void build_page(WindowRig& rig, Page page) {
  REQUIRE(rig.load_fixture("commands.json"));
  rig.app().set_inspector_open(false);
  rig.h().settle();
  if (page == Page::AddModal) {
    rig.bay().set_view({0.0f, 0.0f, 1.0f});
    rig.h().settle();
    rig.h().move(300.0f, 220.0f);
    rig.h().tap(ImGuiKey_Tab);
    REQUIRE(rig.bay().add_module_modal_open());
    return;
  }
  if (page == Page::ModuleMenu) {
    rig.bay().set_view({0.0f, 0.0f, 1.0f});
    rig.h().settle();
    rig.select_module(1);
    const Rect header = rig.h().rect("patchbay/box/1/header");
    rig.h().right_click(header.cx(), header.cy());
    REQUIRE(rig.bay().context_menu_open());
    return;
  }
  if (page == Page::CanvasMenu) {
    rig.fit();
    REQUIRE(rig.commands().auto_arrange_all());
    rig.h().settle();
    REQUIRE(rig.commands().undo());
    rig.h().settle();
    rig.fit();
    rig.app().show_toast("UNDO: AUTO-ARRANGE ALL");
    rig.h().settle();
    const CanvasPoint bg = deterministic_background(rig);
    rig.h().right_click(bg.x, bg.y);
    REQUIRE(rig.bay().context_menu_open());
    return;
  }
  rig.h().settle();
  REQUIRE(rig.commands().add_module("vca", 240.0, 260.0) != 0);
  rig.app().show_toast("ADDED VCA 2");
  rig.h().settle();
  const Rect dot = rig.h().rect("topbar/unsaved");
  rig.h().move(dot.cx(), dot.cy());
  rig.h().settle();
  REQUIRE(rig.h().has("topbar/unsaved_tooltip"));
}

struct ScopedMacSymbols {
  bool previous = mac_shortcut_symbols();
  explicit ScopedMacSymbols(bool enabled) { set_mac_shortcut_symbols(enabled); }
  ~ScopedMacSymbols() { set_mac_shortcut_symbols(previous); }
};

void golden_shot(const std::string& name, Page page, int width, int height, float dpi, ThemeMode mode,
                 const char* accent) {
  const ScopedMacSymbols mac_symbols(true);
  WindowRig rig(width, height, dpi, mode, accent);
  build_page(rig, page);
  const Rect viewport{0.0f, 0.0f, float(width), float(height)};
  if (page == Page::AddModal) {
    REQUIRE(rig.h().has("patchbay/add_modal"));
    CHECK(inside(rig.h().rect("patchbay/add_modal"), viewport));
    CHECK(rig.h().has("patchbay/add_modal/search"));
    CHECK(rig.h().has("patchbay/add_modal/item/note_in"));
  } else if (page == Page::ModuleMenu || page == Page::CanvasMenu) {
    REQUIRE(rig.h().has("patchbay/menu"));
    CHECK(inside(rig.h().rect("patchbay/menu"), viewport));
  } else {
    REQUIRE(rig.h().has("topbar/unsaved_tooltip"));
    CHECK(inside(rig.h().rect("topbar/unsaved_tooltip"), viewport));
  }
  ensure_evidence();
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  REQUIRE(rig.h().write_png(out));
  const std::string golden_path = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto result = pmo::gui::check_golden(rig.h().ui().image(), golden_path, diff, 2);
  CHECK_MESSAGE(result.ok, result.message);
}

double measure_frame(PatchEditor& ed, PatchHistory& history, int width, int height) {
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
  PatchCommands commands(ed, history, &bay);
  bay.set_history(&history);
  bay.set_commands(&commands);
  chrome::App app(ed);
  app.set_history(&history);
  InspectorPanel inspector(ed);
  inspector.set_history(&history);
  app.set_inspector_content([&] { return inspector.content(theme, fonts); });
  const Rect stage{0.0f, 44.0f, float(width), float(height)};
  bay.fit_view();
  auto frame = [&] {
    ImGui::NewFrame();
    t6btest::host_begin(width, height);
    app.draw(theme, fonts, float(width), float(height),
             [&](const Rect& s) { bay.draw("patchbay", s); });
    t6btest::host_end();
    ImGui::Render();
  };
  (void)stage;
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
  return runs[4];
}

}

TEST_CASE("T6b goldens: Add modal, module menu, canvas menu and tooltip in light at both sizes plus one dark sample") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    for (float dpi : {1.0f, 2.0f}) {
      const std::string scale = dpi > 1.5f ? "2x" : "1x";
      golden_shot("patchbay_modal_light_" + tag + "_" + scale, Page::AddModal, size.first, size.second, dpi,
                  ThemeMode::Light, "#C93B2B");
      golden_shot("patchbay_module_menu_light_" + tag + "_" + scale, Page::ModuleMenu, size.first, size.second, dpi,
                  ThemeMode::Light, "#C93B2B");
      golden_shot("patchbay_canvas_menu_light_" + tag + "_" + scale, Page::CanvasMenu, size.first, size.second, dpi,
                  ThemeMode::Light, "#C93B2B");
      golden_shot("patchbay_tooltip_light_" + tag + "_" + scale, Page::Tooltip, size.first, size.second, dpi,
                  ThemeMode::Light, "#C93B2B");
    }
  }
  golden_shot("patchbay_module_menu_dark_800x500_1x", Page::ModuleMenu, 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
}

TEST_CASE("T6b frame: 100-Module new window frame stays within the 4 ms budget and idle redraw is zero") {
  pmo::ensure_builtin_modules();
  const double budget = PMO_T6B_SANITIZED ? 40.0 : 4.0;
  PatchEditor ed(Registry::global());
  const std::string text = slurp(fixture_path("stress100.json"));
  REQUIRE_FALSE(text.empty());
  REQUIRE(ed.load(text).ok);
  REQUIRE(ed.patch().modules.size() == 100);
  PatchHistory history(ed);
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const double median = measure_frame(ed, history, size.first, size.second);
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    std::printf("BENCH t6b_frame_100 size=%s median_ms=%.4f budget_ms=%.1f\n", tag.c_str(), median, budget);
    CHECK(median > 0.0);
    CHECK(std::isfinite(median));
    CHECK(median <= budget);
  }

  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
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
