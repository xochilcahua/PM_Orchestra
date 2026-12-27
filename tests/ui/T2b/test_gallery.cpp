// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/shortcut.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "gallery.h"
#include "harness.h"

using namespace pmo::ui;
using t2btest::GalleryPage;
using t2btest::GalleryState;
using t2btest::Rect;
using t2btest::check_px;
using t2btest::host_begin;
using t2btest::host_end;

namespace t2btest {

struct GalleryRig {
  int w;
  int h;
  GalleryState st;
  pmo::gui::Ui ui;

  GalleryRig(int width, int height, GalleryPage page, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
             std::string_view accent = "#C93B2B")
      : w(width),
        h(height),
        st(),
        ui(make_cfg(width, height, dpi)) {
    init_gallery(st, page);
    st.theme.set_mode(mode);
    st.theme.set_accent(accent);
    st.theme.set_scale_percent(100);
    if (mode == ThemeMode::Dark) open_color_picker(st.color, accent);
    ui.set_scene([this] {
      host_begin(w, h);
      draw_gallery(st, w, h);
      host_end();
    });
    ui.settle();
  }

  static pmo::gui::Ui make_cfg(int width, int height, float dpi) {
    pmo::gui::UiConfig c;
    c.width = width;
    c.height = height;
    c.dpi_scale = dpi;
    return pmo::gui::Ui(c);
  }

  bool has(const std::string& n) const { return ui.widgets().has(n); }
  Rect rect(const std::string& n) const { return ui.widgets().rect(n); }
};

}

namespace {

using t2btest::GalleryRig;

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

struct PageExpect {
  const char* name;
  GalleryPage page;
  std::vector<std::string> captions;
  std::vector<std::string> widgets;
};

const std::vector<PageExpect>& page_expectations() {
  static const std::vector<PageExpect> data = {
      {"popups",
       GalleryPage::Popups,
       {"buttons", "checkboxes", "switchers", "steppers", "dropdown_closed", "dropdown_open", "dropdown_twenty",
        "color_picker", "context_menu", "tooltip"},
       {"g/button/primary", "g/button/secondary", "g/button/accent", "g/button/disabled", "g/check/unchecked",
        "g/check/checked", "g/check/disabled", "g/switcher/main", "g/switcher/disabled", "g/stepper/number",
        "g/stepper/choices", "g/stepper/disabled", "g/dropdown/closed", "g/dropdown/disabled", "g/dropdown/open",
        "g/dropdown/open/popup", "g/dropdown/twenty", "g/dropdown/twenty/popup", "g/color", "g/color/sv", "g/context",
        "g/context/item/0", "g/tooltip"}},
      {"dialogs",
       GalleryPage::Dialogs,
       {"dialog", "folder_dialog", "add_module", "add_module_empty"},
       {"g/dialog", "g/dialog/cancel", "g/dialog/confirm", "g/folder", "g/folder/path", "g/folder/quick/0",
        "g/add", "g/add/item/filter", "g/add_empty", "g/add_empty/empty"}},
      {"tables",
       GalleryPage::Tables,
       {"table", "table_invalid", "glyph_builtin", "glyph_parsed", "glyph_warning"},
       {"g/table", "g/table/cell/1/1/input", "g/table_invalid/cell/0/1/input", "g/glyph/builtin/preview",
        "g/glyph/parsed/preview", "g/glyph/warning"}},
  };
  return data;
}

struct ScopedMacSymbols {
  bool previous = mac_shortcut_symbols();
  explicit ScopedMacSymbols(bool enabled) { set_mac_shortcut_symbols(enabled); }
  ~ScopedMacSymbols() { set_mac_shortcut_symbols(previous); }
};

void gallery_golden(const std::string& name, GalleryPage page, int w, int h, float dpi, ThemeMode mode,
                    const char* accent) {
  const ScopedMacSymbols mac_symbols(true);
  GalleryRig rig(w, h, page, dpi, mode, accent);
  ensure_evidence();
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  CHECK(rig.ui.write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto res = pmo::gui::check_golden(rig.ui.image(), golden, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

struct StressState {
  Theme theme;
  FontSet fonts;
  bool fonts_loaded = false;
  std::array<bool, 50> checks{};
  std::array<int, 25> numbers{};
  std::array<StepperState, 25> stepper_states{};
  std::array<int, 15> drops{};
  std::array<DropdownState, 15> drop_states{};
  std::array<int, 10> switches{};
};

void draw_stress(StressState& st, int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigInputTextCursorBlink = false;
  if (!st.fonts_loaded) {
    st.fonts = load_tad_fonts(io, false);
    st.fonts_loaded = true;
  }
  st.theme.apply_to_context(&st.fonts);
  const float density = io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
  ImGui::SetFontRasterizerDensity(density);
  host_begin(width, height);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(float(width), float(height)), to_u32(st.theme.colors().color.bg));
  for (int i = 0; i < 100; ++i) {
    const int c = i % 20, r = i / 20;
    const std::string id = "stress/button/" + std::to_string(i);
    draw_button(id.c_str(), {10.0f + c * 66.0f, 28.0f + r * 26.0f, 72.0f + c * 66.0f, 50.0f + r * 26.0f},
                "BTN", ButtonVariant::Primary, st.theme, st.fonts);
  }
  for (int i = 0; i < 50; ++i) {
    const int c = i % 5, r = i / 5;
    const std::string id = "stress/check/" + std::to_string(i);
    draw_checkbox(id.c_str(), {10.0f + c * 260.0f, 170.0f + r * 24.0f, 250.0f + c * 260.0f, 188.0f + r * 24.0f},
                  "CHECK", &st.checks[size_t(i)], st.theme, st.fonts);
  }
  for (int i = 0; i < 25; ++i) {
    const int c = i % 5, r = i / 5;
    const std::string id = "stress/stepper/" + std::to_string(i);
    draw_stepper(id.c_str(), {10.0f + c * 150.0f, 420.0f + r * 26.0f, 150.0f + c * 150.0f, 442.0f + r * 26.0f},
                 &st.numbers[size_t(i)], 1, 10, st.stepper_states[size_t(i)], st.theme, st.fonts);
  }
  const std::vector<std::string> options{"ONE", "TWO", "THREE"};
  for (int i = 0; i < 15; ++i) {
    const int c = i % 5, r = i / 5;
    const std::string id = "stress/dropdown/" + std::to_string(i);
    draw_dropdown(id.c_str(), {10.0f + c * 180.0f, 560.0f + r * 26.0f, 170.0f + c * 180.0f, 582.0f + r * 26.0f},
                  options, &st.drops[size_t(i)], st.drop_states[size_t(i)], st.theme, st.fonts,
                  {0, 0, float(width), float(height)});
  }
  for (int i = 0; i < 10; ++i) {
    const int c = i % 2, r = i / 2;
    const std::string id = "stress/switcher/" + std::to_string(i);
    draw_switcher(id.c_str(), {920.0f + c * 200.0f, 560.0f + r * 26.0f, 1110.0f + c * 200.0f, 582.0f + r * 26.0f},
                  {"A", "B"}, &st.switches[size_t(i)], st.theme, st.fonts);
  }
  host_end();
}

}

TEST_CASE("gallery fills the window, labels every widget and state and keeps text rectangles inside") {
  for (const PageExpect& page : page_expectations()) {
    for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
      INFO(page.name << " " << size.first << "x" << size.second);
      GalleryRig rig(size.first, size.second, page.page);
      const Color color_bg = rig.st.theme.colors().color.bg;
      check_px(rig.ui, 0, 0, color_bg);
      check_px(rig.ui, size.first - 1, 0, color_bg);
      check_px(rig.ui, 0, size.second - 1, color_bg);
      check_px(rig.ui, size.first - 1, size.second - 1, color_bg);
      std::vector<Rect> captions;
      for (const auto& key : page.captions) {
        const std::string name = "gallery/caption/" + key;
        INFO(name);
        REQUIRE(rig.has(name));
        const Rect r = rig.rect(name);
        CHECK(r.x0 >= 0.0f);
        CHECK(r.y0 >= 0.0f);
        CHECK(r.x1 <= float(size.first) + 0.5f);
        CHECK(r.y1 <= float(size.second) + 0.5f);
        CHECK(r.w() > 10.0f);
        CHECK(r.h() >= 8.0f);
        for (const Rect& other : captions) {
          const float ix = std::min(r.x1, other.x1) - std::max(r.x0, other.x0);
          const float iy = std::min(r.y1, other.y1) - std::max(r.y0, other.y0);
          CHECK((ix <= 0.0f || iy <= 0.0f));
        }
        captions.push_back(r);
      }
      for (const auto& n : page.widgets) {
        INFO(n);
        REQUIRE(rig.has(n));
        const Rect r = rig.rect(n);
        CHECK(r.x0 >= -0.5f);
        CHECK(r.y0 >= -0.5f);
        CHECK(r.x1 <= float(size.first) + 0.5f);
        CHECK(r.y1 <= float(size.second) + 0.5f);
      }
      for (const auto& n : rig.ui.widgets().names()) {
        const Rect r = rig.ui.widgets().rect(n);
        INFO("registry " << n << " " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
        CHECK(r.x0 >= -0.5f);
        CHECK(r.y0 >= -0.5f);
        CHECK(r.x1 <= float(size.first) + 0.5f);
        CHECK(r.y1 <= float(size.second) + 0.5f);
      }
    }
  }
}

TEST_CASE("gallery colour sample points match light and dark tokens") {
  for (ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    const char* accent = mode == ThemeMode::Light ? "#C93B2B" : "#3B6EA5";
    {
      GalleryRig rig(800, 500, GalleryPage::Popups, 1.0f, mode, accent);
      const ColorTokens& c = rig.st.theme.colors().color;
      const Rect b = rig.rect("g/button/primary");
      check_px(rig.ui, int(b.x0) + 2, int(b.y0) + 2, c.button_primary_bg);
      const Rect a = rig.rect("g/button/accent");
      check_px(rig.ui, int(a.x0) + 2, int(a.y0) + 2, c.accent);
      const Rect seg = rig.rect("g/switcher/main/seg/1");
      check_px(rig.ui, int(seg.x0) + 2, int(seg.y0) + 2, c.button_primary_bg);
      const Rect col = rig.rect("g/color");
      check_px(rig.ui, int(col.x0) + 2, int(col.y0) + 2, c.panel);
    }
    {
      GalleryRig rig(800, 500, GalleryPage::Dialogs, 1.0f, mode, accent);
      const ColorTokens& c = rig.st.theme.colors().color;
      const Rect dh = rig.rect("g/dialog/header");
      check_px(rig.ui, int(dh.x0) + 4, int(dh.y0) + 4, c.module_header_bg);
      const Rect mh = rig.rect("g/add/header");
      check_px(rig.ui, int(mh.x0) + 4, int(mh.y0) + 4, c.module_header_bg);
    }
    {
      GalleryRig rig(800, 500, GalleryPage::Tables, 1.0f, mode, accent);
      const ColorTokens& c = rig.st.theme.colors().color;
      const Rect th = rig.rect("g/table/header/0");
      check_px(rig.ui, int(th.x1) - 4, int(th.y0) + 2, c.module_header_bg);
      const Rect gp = rig.rect("g/glyph/builtin/preview");
      check_px(rig.ui, int(gp.x0) + 2, int(gp.y0) + 2, c.bg);
    }
  }
}

TEST_CASE("gallery idle redraw is zero over thirty idle steps") {
  for (const PageExpect& page : page_expectations()) {
    INFO(page.name);
    GalleryRig rig(800, 500, page.page);
    const uint64_t first = rig.ui.draw_hash();
    int changed = 0;
    for (int i = 0; i < 30; ++i) {
      rig.ui.step();
      if (rig.ui.draw_hash() != first) ++changed;
    }
    CHECK(changed == 0);
  }
}

TEST_CASE("gallery goldens: light pages at both sizes and 1x/2x, plus one dark sample") {
  gallery_golden("gallery_popups_light_800x500_1x", GalleryPage::Popups, 800, 500, 1.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_popups_light_800x500_2x", GalleryPage::Popups, 800, 500, 2.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_popups_light_1344x756_1x", GalleryPage::Popups, 1344, 756, 1.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_popups_light_1344x756_2x", GalleryPage::Popups, 1344, 756, 2.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_dialogs_light_800x500_1x", GalleryPage::Dialogs, 800, 500, 1.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_dialogs_light_800x500_2x", GalleryPage::Dialogs, 800, 500, 2.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_dialogs_light_1344x756_1x", GalleryPage::Dialogs, 1344, 756, 1.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_dialogs_light_1344x756_2x", GalleryPage::Dialogs, 1344, 756, 2.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_tables_light_800x500_1x", GalleryPage::Tables, 800, 500, 1.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_tables_light_800x500_2x", GalleryPage::Tables, 800, 500, 2.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_tables_light_1344x756_1x", GalleryPage::Tables, 1344, 756, 1.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_tables_light_1344x756_2x", GalleryPage::Tables, 1344, 756, 2.0f, ThemeMode::Light,
                 "#C93B2B");
  gallery_golden("gallery_popups_dark_800x500_1x", GalleryPage::Popups, 800, 500, 1.0f, ThemeMode::Dark,
                 "#3B6EA5");
}

TEST_CASE("200 widgets on screen meet the 4 ms frame budget") {
  pmo::gui::UiConfig cfg;
  cfg.width = 1344;
  cfg.height = 756;
  pmo::gui::Ui ui(cfg);
  StressState st;
  st.theme.set_mode(ThemeMode::Light);
  for (size_t i = 0; i < st.numbers.size(); ++i) st.numbers[i] = int(i % 10) + 1;
  ui.set_scene([&] { draw_stress(st, 1344, 756); });
  ui.settle();
  REQUIRE(ui.widgets().has("stress/button/99"));
  REQUIRE(ui.widgets().has("stress/check/49"));
  REQUIRE(ui.widgets().has("stress/stepper/24"));
  REQUIRE(ui.widgets().has("stress/dropdown/14"));
  REQUIRE(ui.widgets().has("stress/switcher/9"));

  ImGuiContext* ctx = ImGui::CreateContext();
  ImGui::SetCurrentContext(ctx);
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.DisplaySize = ImVec2(1344.0f, 756.0f);
  io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
  io.DeltaTime = 1.0f / 60.0f;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
  io.ConfigMacOSXBehaviors = false;
  io.Fonts->AddFontDefault();
  StressState bench;
  bench.theme.set_mode(ThemeMode::Light);
  for (size_t i = 0; i < bench.numbers.size(); ++i) bench.numbers[i] = int(i % 10) + 1;
  auto frame = [&] {
    ImGui::NewFrame();
    draw_stress(bench, 1344, 756);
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
  const double median = runs[4];
  const double budget = 4.0;
  std::cout << "BENCH ui_200_widgets median_ms=" << std::fixed << std::setprecision(4) << median
            << " budget_ms=" << budget << " widgets=200\n";
  ensure_evidence();
  std::ofstream f(std::string(PMO_EVIDENCE_DIR) + "/perf_200_widgets.txt", std::ios::trunc);
  f << "widgets=200\nplatform=" << (sizeof(void*) == 8 ? "64-bit" : "32-bit")
    << "\nsize=1344x756\ntheme=light\nruns=9\nbudget_ms=" << budget
    << "\nmeasurement=ImGui NewFrame + draw + Render, same seam as T2a frame benchmark\nmin_ms=" << runs.front()
    << "\nmedian_ms=" << median << "\nmax_ms=" << runs.back() << "\n";
  CHECK(median > 0.0);
  CHECK(std::isfinite(median));
  CHECK(median <= budget);
}
