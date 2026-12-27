// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/format.h>
#include <tad/theme.h>
#include <tad/tokens.h>
#include <tad/value_widgets.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

#include "gallery.h"

using namespace pmo::ui;
using pmo::gui::Image;
using pmo::gui::Rect;
using pmo::gui::Rgba;
using pmo::gui::Ui;
using pmo::gui::UiConfig;

namespace {

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T2A_SANITIZED 1
#endif
#endif
#ifndef PMO_T2A_SANITIZED
#define PMO_T2A_SANITIZED 0
#endif

Rgba to_rgba(Color c) { return {c.r, c.g, c.b, c.a}; }

Rgba blend_alpha(Color src, Color dst, float alpha) {
  const int a = int(std::lround(double(alpha) * double(src.a)));
  auto ch = [a](uint8_t s, uint8_t d) { return uint8_t((int(s) * a + int(d) * (255 - a) + 127) / 255); };
  return {ch(src.r, dst.r), ch(src.g, dst.g), ch(src.b, dst.b), 255};
}

int count_near(const Image& img, Rect r, Color c, int tol = 0) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(r.x0)));
  const int y0 = std::max(0, int(std::floor(r.y0)));
  const int x1 = std::min(img.width, int(std::ceil(r.x1)));
  const int y1 = std::min(img.height, int(std::ceil(r.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const Rgba p = img.at(x, y);
      if (std::abs(int(p.r) - int(c.r)) <= tol && std::abs(int(p.g) - int(c.g)) <= tol &&
          std::abs(int(p.b) - int(c.b)) <= tol)
        ++n;
    }
  return n;
}

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

struct Fx {
  Theme theme;
  FontSet fonts;
  bool loaded = false;
  Fx() {
    theme.set_mode(ThemeMode::Light);
    theme.set_accent("#C93B2B");
  }
  void setup() {
    ImGuiIO& io = ImGui::GetIO();
    if (!loaded) {
      fonts = load_tad_fonts(io, false);
      loaded = true;
    }
    theme.apply_to_context(&fonts);
    ImGui::SetFontRasterizerDensity(io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f);
  }
};

void begin_scene(Fx& fx, int w, int h) {
  fx.setup();
  ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(float(w), float(h)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::Begin("##value_scene", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar |
                   ImGuiWindowFlags_NoScrollWithMouse);
  const ColorTokens& col = fx.theme.colors().color;
  ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(0, 0), ImVec2(float(w), float(h)), to_u32(col.bg));
}

void end_scene() {
  ImGui::End();
  ImGui::PopStyleVar();
}

ValueSpec make_spec(double min, double max, double def, const char* unit = "", const char* display = "-",
                    pmo::Curve curve = {}, bool centred = false) {
  ValueSpec s;
  s.min = min;
  s.max = max;
  s.default_value = def;
  s.unit = unit;
  s.display_unit = display;
  s.curve = curve;
  s.centred = centred;
  return s;
}

void press_key(Ui& ui, ImGuiKey key) {
  ui.key(key, true);
  ui.step();
  ui.key(key, false);
  ui.settle();
}

void press_shift(Ui& ui, bool down) {
  ui.key(ImGuiMod_Shift, down);
  ui.step();
}

struct RenderResult {
  Image image;
  pmo::gui::WidgetRegistry widgets;
};

RenderResult render_gallery(int w, int h, float dpi, ThemeMode mode, const char* accent, int scale_pct) {
  UiConfig cfg;
  cfg.width = w;
  cfg.height = h;
  cfg.dpi_scale = dpi;
  Ui ui(cfg);
  t2atest::GalleryState gs;
  gs.theme.set_mode(mode);
  gs.theme.set_accent(accent);
  gs.theme.set_scale_percent(scale_pct);
  ui.set_scene([&] { t2atest::draw_gallery(gs, w, h); });
  ui.settle();
  RenderResult out;
  out.image = ui.image();
  out.widgets = ui.widgets();
  return out;
}

void golden_shot(const std::string& name, int w, int h, float dpi, ThemeMode mode, const char* accent) {
  UiConfig cfg;
  cfg.width = w;
  cfg.height = h;
  cfg.dpi_scale = dpi;
  Ui ui(cfg);
  t2atest::GalleryState gs;
  gs.theme.set_mode(mode);
  gs.theme.set_accent(accent);
  gs.theme.set_scale_percent(100);
  ui.set_scene([&] { t2atest::draw_gallery(gs, w, h); });
  ui.settle();
  ensure_evidence();
  CHECK(ui.write_png(std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png"));
  const std::string golden_path = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto res = pmo::gui::check_golden(ui.image(), golden_path, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

double bench_200_widgets_ms() {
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
  ImGui::GetStyle().AntiAliasedLinesUseTex = false;
  io.Fonts->AddFontDefault();
  t2atest::GalleryState gs;
  gs.rebuild_stress_200();
  auto frame = [&] {
    ImGui::NewFrame();
    t2atest::draw_stress_200(gs, 1344, 756);
    ImGui::Render();
  };
  for (int i = 0; i < 6; ++i) frame();
  std::vector<double> samples;
  for (int i = 0; i < 9; ++i) {
    const auto t0 = std::chrono::steady_clock::now();
    frame();
    const auto t1 = std::chrono::steady_clock::now();
    samples.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
  }
  std::sort(samples.begin(), samples.end());
  ImGui::DestroyContext(ctx);
  return samples[samples.size() / 2];
}

}

TEST_CASE("format: Hz and seconds conversion and unit strings match the prototype") {
  CHECK(semitones_to_hz(69) == doctest::Approx(440.0));
  CHECK(semitones_to_hz(81) == doctest::Approx(880.0));
  CHECK(hz_to_semitones(440.0) == doctest::Approx(69.0));
  CHECK(hz_to_semitones(880.0) == doctest::Approx(81.0));
  CHECK(hz_to_semitones(0.1) == doctest::Approx(hz_to_semitones(0.5)));
  CHECK(hz_to_semitones(0.5) == doctest::Approx(69.0 + 12.0 * std::log2(0.5 / 440.0)));

  CHECK(format_hz(1250.0) == "1.25 KHZ");
  CHECK(format_hz(2000.0) == "2.00 KHZ");
  CHECK(format_hz(1000.0) == "1.00 KHZ");
  CHECK(format_hz(440.0) == "440.0 HZ");
  CHECK(format_hz(999.9) == "999.9 HZ");
  CHECK(format_hz(100.0) == "100.0 HZ");
  CHECK(format_hz(82.4069) == "82.41 HZ");
  CHECK(format_hz(0.0) == "0.00 HZ");

  CHECK(format_sec(0.0) == "0 MS");
  CHECK(format_sec(0.005) == "5.0 MS");
  CHECK(format_sec(0.00994) == "9.9 MS");
  CHECK(format_sec(0.01) == "10 MS");
  CHECK(format_sec(0.2504) == "250 MS");
  CHECK(format_sec(1.0) == "1.00 S");
  CHECK(format_sec(2.5) == "2.50 S");
  CHECK(format_sec(10.0) == "10.0 S");
  CHECK(format_sec(30.0) == "30.0 S");

  {
    ValueSpec hz = make_spec(0, 127, 69, "Semitones", "Hz");
    CHECK(format_spec_value(69.0, hz) == "440.0 HZ");
    CHECK(format_spec_value(81.0, hz) == "880.0 HZ");
  }
  {
    ValueSpec sec = make_spec(0, 30, 0, "Seconds", "s / ms", pmo::Curve::middle(0.3f));
    CHECK(format_spec_value(0.0, sec) == "0 MS");
    CHECK(format_spec_value(0.009, sec) == "9.0 MS");
    CHECK(format_spec_value(0.01, sec) == "10 MS");
    CHECK(format_spec_value(0.25, sec) == "250 MS");
    CHECK(format_spec_value(2.0, sec) == "2.00 S");
    CHECK(format_spec_value(12.0, sec) == "12.0 S");
  }
  {
    ValueSpec db = make_spec(-60, 6, 0, "Decibels", "dB", pmo::Curve::linear(), true);
    CHECK(format_spec_value(-12.0, db) == "-12.0 DB");
    CHECK(format_spec_value(0.0, db) == "0.0 DB");
  }
  {
    ValueSpec st = make_spec(-48, 127, 0, "Semitones", "semitones");
    CHECK(format_spec_value(-48.0, st) == "-48 ST");
    CHECK(format_spec_value(0.0, st) == "0 ST");
  }
  {
    ValueSpec ct = make_spec(-100, 100, 0, "", "cents");
    CHECK(format_spec_value(-100.0, ct) == "-100 CT");
    CHECK(format_spec_value(12.4, ct) == "12 CT");
  }
  {
    ValueSpec x = make_spec(0, 4, 0, "", "x");
    CHECK(format_spec_value(1.5, x) == "1.50 X");
  }
  {
    ValueSpec ratio = make_spec(1, 20, 4, "", ": 1");
    CHECK(format_spec_value(4.0, ratio) == "4.0:1");
  }
  {
    ValueSpec rate = make_spec(0, 40000, 0, "", "per second");
    CHECK(format_spec_value(999.0, rate) == "999 /S");
    CHECK(format_spec_value(1000.0, rate) == "1.0K /S");
    CHECK(format_spec_value(1200.0, rate) == "1.2K /S");
  }
  {
    ValueSpec oct = make_spec(0, 4, 0, "", "octaves");
    CHECK(format_spec_value(1.5, oct) == "1.50 OCT");
  }
  {
    ValueSpec cyc = make_spec(0, 1, 0, "", "cycle");
    CHECK(format_spec_value(0.5, cyc) == "50 %");
    CHECK(format_spec_value(0.125, cyc) == "13 %");
  }
  {
    ValueSpec i = make_spec(0, 10, 0);
    i.type = "int";
    CHECK(format_spec_value(3.6, i) == "4");
    CHECK(format_spec_value(-1.5, i) == "-1");
  }
  {
    ValueSpec pct = make_spec(0, 100, 0, "", "%");
    CHECK(format_spec_value(35.4, pct) == "35 %");
    CHECK(format_spec_value(35.6, pct) == "36 %");
  }
  {
    ValueSpec plain = make_spec(0, 10, 0);
    CHECK(format_spec_value(1.234, plain) == "1.23");
    ValueSpec custom = make_spec(0, 24, 8, "", "bits or factor");
    CHECK(format_spec_value(8.0, custom) == "8.00 BITS OR FACTOR");
  }
  {
    ValueSpec color = make_spec(0, 3, 0);
    color.id = "color";
    CHECK(format_spec_value(2.4, color) == "2.40 (PINK)");
    CHECK(format_spec_value(3.0, color) == "3.00 (BROWN)");
    CHECK(format_spec_value(0.0, color) == "0.00 (VIOLET)");
  }
  {
    ValueSpec choice;
    choice.type = "choice";
    choice.choices = {"Sine", "Triangle"};
    CHECK(format_spec_value(1.0, choice) == "TRIANGLE");
  }
}

TEST_CASE("parse: typed values accept units and reject bad text") {
  {
    ValueSpec hz = make_spec(0, 127, 69, "Semitones", "Hz");
    CHECK(parse_user_typed_value("440", hz) == doctest::Approx(69.0));
    CHECK(parse_user_typed_value("440 hz", hz) == doctest::Approx(69.0));
    CHECK(parse_user_typed_value("440hz", hz) == doctest::Approx(69.0));
    CHECK(parse_user_typed_value("1 kHz", hz) == doctest::Approx(hz_to_semitones(1000.0)));
    CHECK(parse_user_typed_value("0.5 khz", hz) == doctest::Approx(hz_to_semitones(500.0)));
    CHECK(std::isnan(parse_user_typed_value("not a number", hz)));
    CHECK(std::isnan(parse_user_typed_value("", hz)));
    CHECK(std::isnan(parse_user_typed_value("   ", hz)));
  }
  {
    ValueSpec sec = make_spec(0, 30, 0, "Seconds", "s / ms");
    CHECK(parse_user_typed_value("250 ms", sec) == doctest::Approx(0.25));
    CHECK(parse_user_typed_value("250ms", sec) == doctest::Approx(0.25));
    CHECK(parse_user_typed_value("0.25 s", sec) == doctest::Approx(0.25));
    CHECK(parse_user_typed_value("0.25", sec) == doctest::Approx(0.25));
    CHECK(parse_user_typed_value("2 ms", sec) == doctest::Approx(0.002));
    CHECK(std::isnan(parse_user_typed_value("1 sec", sec)));
    CHECK(std::isnan(parse_user_typed_value("abc", sec)));
  }
  {
    ValueSpec plain = make_spec(-100, 100, 0);
    CHECK(parse_user_typed_value("-12 dB", plain) == doctest::Approx(-12.0));
    CHECK(parse_user_typed_value("-12db", plain) == doctest::Approx(-12.0));
    CHECK(parse_user_typed_value("1.5 x", plain) == doctest::Approx(1.5));
    CHECK(parse_user_typed_value("4 :1", plain) == doctest::Approx(4.0));
    CHECK(parse_user_typed_value("4:1", plain) == doctest::Approx(4.0));
    CHECK(parse_user_typed_value("50 %", plain) == doctest::Approx(50.0));
    CHECK(parse_user_typed_value("50%", plain) == doctest::Approx(50.0));
    CHECK(parse_user_typed_value("12 st", plain) == doctest::Approx(12.0));
    CHECK(parse_user_typed_value("-5 ct", plain) == doctest::Approx(-5.0));
    CHECK(parse_user_typed_value("2 oct", plain) == doctest::Approx(2.0));
    CHECK(parse_user_typed_value("120 /s", plain) == doctest::Approx(120.0));
    CHECK(parse_user_typed_value("120/s", plain) == doctest::Approx(120.0));
    CHECK(parse_user_typed_value("1.25", plain) == doctest::Approx(1.25));
    CHECK(std::isnan(parse_user_typed_value("junk", plain)));
  }
}

TEST_CASE("a widget puts a value where the shared knob curve puts it") {
  const ValueSpec even = make_spec(-10, 10, 0);
  CHECK(val_to_norm(-20, even) == 0.0);
  CHECK(val_to_norm(20, even) == 1.0);
  CHECK(val_to_norm(0, even) == doctest::Approx(0.5));
  CHECK(norm_to_val(0.25, even) == doctest::Approx(-5.0));
  CHECK(norm_to_val(-1.0, even) == -10.0);
  CHECK(norm_to_val(2.0, even) == 10.0);
  CHECK(val_to_norm(5, make_spec(10, 10, 10)) == 0.0);

  const ValueSpec log = make_spec(1, 100, 10, "", "-", pmo::Curve::logarithmic());
  const ValueSpec time = make_spec(0, 30, 0, "Seconds", "s / ms", pmo::Curve::middle(0.3f));
  const ValueSpec shift = make_spec(-5000, 5000, 0, "", "-", pmo::Curve::two_sided(60.0f), true);
  CHECK(val_to_norm(10, log) == doctest::Approx(0.5));
  CHECK(val_to_norm(0.3, time) == doctest::Approx(0.5));
  CHECK(val_to_norm(0, shift) == 0.5);
  CHECK(val_to_norm(60, shift) == doctest::Approx(0.75));
  for (const ValueSpec* spec : {&log, &time, &shift})
    for (int i = 0; i <= 100; ++i) {
      const double at = double(i) / 100.0;
      CHECK(val_to_norm(norm_to_val(at, *spec), *spec) == doctest::Approx(at));
    }
}

TEST_CASE("a dragged value keeps six digits, however small") {
  CHECK(six_digits(0.000123456789) == doctest::Approx(0.000123457).epsilon(1e-9));
  CHECK(six_digits(-4999.98765) == doctest::Approx(-4999.99).epsilon(1e-9));
  CHECK(six_digits(0.0) == 0.0);
}

TEST_CASE("small times and small cents show the digits that change") {
  const ValueSpec length = make_spec(0.0001, 0.1, 0.01, "Seconds", "s / ms", pmo::Curve::middle(0.005f));
  CHECK(format_spec_value(0.0001, length) == "0.10 MS");
  CHECK(format_spec_value(0.00035, length) == "0.35 MS");
  CHECK(format_spec_value(0.0035, length) == "3.5 MS");
  const ValueSpec cents = make_spec(-100, 100, 0, "", "cents", pmo::Curve::two_sided(20.0f), true);
  CHECK(format_spec_value(0.0, cents) == "0 CT");
  CHECK(format_spec_value(3.4, cents) == "3.4 CT");
  CHECK(format_spec_value(-7.0, cents) == "-7 CT");
  CHECK(format_spec_value(34.4, cents) == "34 CT");
}

TEST_CASE("knob: drag, Shift fine, double-click reset and Backspace hover reset") {
  Fx fx;
  ValueSpec sp = make_spec(0, 100, 40);
  ValueWidgetOptions opts;
  opts.label = "GAIN";
  opts.name = "k";
  ValueWidgetState st;
  double value = 20.0;
  ValueWidgetResult res;
  int before = 0, changes = 0, commits = 0;
  double last_change = -1.0;
  opts.on_before_change = [&] { ++before; };
  opts.on_change = [&](double v) { ++changes; last_change = v; };
  opts.on_commit = [&](double) { ++commits; };
  UiConfig cfg;
  cfg.width = 400;
  cfg.height = 300;
  Ui ui(cfg);
  ui.set_scene([&] {
    begin_scene(fx, 400, 300);
    ImGui::SetCursorScreenPos(ImVec2(20, 20));
    res = draw_knob(ValueUi{fx.theme, fx.fonts}, "k", sp, value, opts, st);
    end_scene();
  });
  ui.settle();
  REQUIRE(ui.widgets().has("k/svg"));
  const Rect svg = ui.widgets().rect("k/svg");
  CHECK(svg.w() == doctest::Approx(62.0f));
  CHECK(svg.h() == doctest::Approx(62.0f));
  REQUIRE(ui.widgets().has("k/readout"));
  CHECK(ui.widgets().rect("k/readout").w() >= 44.0f);
  const float cx = svg.cx(), cy = svg.cy();

  ui.click(cx, cy - 20.0f);
  CHECK(value == 20.0);
  CHECK(before == 0);
  ui.mouse_move(cx, cy);
  for (int i = 0; i < 40; ++i) ui.step();

  ui.drag(cx, cy, cx, cy - 50.0f);
  CHECK(value == doctest::Approx(45.0));
  CHECK(last_change == doctest::Approx(45.0));
  CHECK(before == 1);
  CHECK(commits == 1);
  CHECK(changes >= 1);

  press_shift(ui, true);
  ui.drag(cx, cy, cx, cy - 50.0f);
  press_shift(ui, false);
  CHECK(value == doctest::Approx(50.0));
  CHECK(before == 2);
  CHECK(commits == 2);

  ui.click(cx, cy);
  ui.click(cx, cy);
  CHECK(value == doctest::Approx(40.0));
  CHECK(commits == 3);

  ui.drag(cx, cy, cx, cy - 20.0f);
  REQUIRE(value == doctest::Approx(50.0));
  const int commits_before_reset = commits;
  ui.mouse_move(cx, cy);
  ui.settle();
  press_key(ui, ImGuiKey_Backspace);
  CHECK(value == doctest::Approx(40.0));
  CHECK(commits == commits_before_reset + 1);

  ui.drag(cx, cy, cx, cy - 20.0f);
  REQUIRE(value == doctest::Approx(50.0));
  press_key(ui, ImGuiKey_Delete);
  CHECK(value == doctest::Approx(40.0));
}

TEST_CASE("a double click with a trembling hand resets once and remembers the value from before it") {
  for (const char* widget : {"knob", "vertical", "tick"}) {
    CAPTURE(widget);
    Fx fx;
    ValueSpec sp = make_spec(0, 100, 40);
    ValueWidgetOptions opts;
    opts.label = "GAIN";
    opts.name = "k";
    ValueWidgetState st;
    double value = 20.0;
    std::vector<double> undo;
    int open = 0, commits = 0;
    bool paired = true;
    opts.on_before_change = [&] {
      paired = paired && open == 0;
      ++open;
      undo.push_back(value);
    };
    opts.on_commit = [&](double) {
      paired = paired && open == 1;
      --open;
      ++commits;
    };
    UiConfig cfg;
    cfg.width = 400;
    cfg.height = 300;
    Ui ui(cfg);
    const std::string_view kind = widget;
    ui.set_scene([&] {
      begin_scene(fx, 400, 300);
      ImGui::SetCursorScreenPos(ImVec2(20, 20));
      const ValueUi value_ui{fx.theme, fx.fonts};
      if (kind == "knob") draw_knob(value_ui, "k", sp, value, opts, st);
      if (kind == "vertical") draw_vslider(value_ui, "k", sp, value, opts, st);
      if (kind == "tick") draw_tick_slider(value_ui, "k", sp, value, opts, st);
      end_scene();
    });
    ui.settle();
    const Rect box = ui.widgets().rect(kind == "tick" ? "k/track" : "k/svg");
    ui.mouse_move(box.cx(), box.cy());
    ui.step();
    for (int click = 0; click < 2; ++click) {
      ui.mouse_button(0, true);
      ui.step();
      ui.mouse_move(box.cx() + 1.0f, box.cy() - 1.0f);
      ui.step();
      ui.mouse_button(0, false);
      ui.step();
      ui.mouse_move(box.cx(), box.cy());
      ui.step();
    }
    CHECK(value == doctest::Approx(40.0));
    CHECK(paired);
    CHECK(open == 0);
    CHECK(commits == 1);
    REQUIRE(undo.size() == 1);
    CHECK(undo[0] == 20.0);
  }
}

TEST_CASE("knob: inline typed entry valid, invalid, Escape and blur") {
  Fx fx;
  ValueSpec sp = make_spec(0, 100, 40);
  ValueWidgetOptions opts;
  opts.label = "GAIN";
  opts.name = "k";
  ValueWidgetState st;
  double value = 20.0;
  ValueWidgetResult res;
  int changes = 0;
  opts.on_change = [&](double) { ++changes; };
  UiConfig cfg;
  cfg.width = 400;
  cfg.height = 300;
  Ui ui(cfg);
  ui.set_scene([&] {
    begin_scene(fx, 400, 300);
    ImGui::SetCursorScreenPos(ImVec2(20, 20));
    res = draw_knob(ValueUi{fx.theme, fx.fonts}, "k", sp, value, opts, st);
    end_scene();
  });
  ui.settle();
  REQUIRE(ui.widgets().has("k/readout"));
  const Rect readout = ui.widgets().rect("k/readout");
  const float rx = readout.cx(), ry = readout.cy();

  ui.click(rx, ry);
  REQUIRE(res.editing);
  REQUIRE(ui.widgets().has("k/edit"));
  ui.type_text("75");
  ui.settle();
  ui.key(ImGuiKey_Enter, true);
  ui.step();
  ui.key(ImGuiKey_Enter, false);
  ui.settle();
  CHECK(value == doctest::Approx(75.0));
  CHECK_FALSE(res.editing);
  CHECK_FALSE(ui.widgets().has("k/edit"));

  ui.click(rx, ry);
  REQUIRE(res.editing);
  ui.type_text("999");
  ui.settle();
  ui.key(ImGuiKey_Enter, true);
  ui.step();
  ui.key(ImGuiKey_Enter, false);
  ui.settle();
  CHECK(value == doctest::Approx(75.0));
  CHECK(res.editing);
  CHECK(res.invalid);
  REQUIRE(ui.widgets().has("k/edit"));
  const Rect edit = ui.widgets().rect("k/edit");
  const Image bad_img = ui.image();
  CHECK(count_near(bad_img, {edit.x0, edit.y0, edit.x1, edit.y0 + 1.0f}, fx.theme.colors().color.status_error, 8) > 0);
  for (int i = 0; i < 30; ++i) ui.step();
  ui.settle();
  CHECK_FALSE(res.editing);
  CHECK_FALSE(res.invalid);
  CHECK_FALSE(ui.widgets().has("k/edit"));
  CHECK(value == doctest::Approx(75.0));

  ui.click(rx, ry);
  REQUIRE(res.editing);
  ui.type_text("bad");
  ui.settle();
  ui.key(ImGuiKey_Enter, true);
  ui.step();
  ui.key(ImGuiKey_Enter, false);
  ui.settle();
  CHECK(res.invalid);
  press_key(ui, ImGuiKey_Escape);
  CHECK_FALSE(res.editing);
  CHECK(value == doctest::Approx(75.0));

  ui.click(rx, ry);
  REQUIRE(res.editing);
  ui.type_text("60");
  ui.settle();
  ui.click(380.0f, 280.0f);
  CHECK(value == doctest::Approx(60.0));
  CHECK_FALSE(res.editing);
  CHECK(changes >= 2);
}

TEST_CASE("vslider: a click changes nothing, drag, Shift fine, reset and named parts") {
  Fx fx;
  ValueSpec sp = make_spec(0, 100, 25);
  ValueWidgetOptions opts;
  opts.label = "LEVEL";
  opts.name = "f";
  opts.height = 96.0f;
  ValueWidgetState st;
  double value = 0.0;
  ValueWidgetResult res;
  int before = 0, commits = 0;
  opts.on_before_change = [&] { ++before; };
  opts.on_commit = [&](double) { ++commits; };
  UiConfig cfg;
  cfg.width = 400;
  cfg.height = 300;
  Ui ui(cfg);
  ui.set_scene([&] {
    begin_scene(fx, 400, 300);
    ImGui::SetCursorScreenPos(ImVec2(20, 20));
    res = draw_vslider(ValueUi{fx.theme, fx.fonts}, "f", sp, value, opts, st);
    end_scene();
  });
  ui.settle();
  REQUIRE(ui.widgets().has("f/svg"));
  REQUIRE(ui.widgets().has("f/label"));
  REQUIRE(ui.widgets().has("f/thumb"));
  const Rect svg = ui.widgets().rect("f/svg");
  CHECK(svg.w() == doctest::Approx(26.0f));
  CHECK(svg.h() == doctest::Approx(96.0f));
  CHECK(ui.widgets().rect("f/label").y0 == doctest::Approx(svg.y1 + 4.0f).epsilon(0.01));
  const float cx = svg.cx();
  const float pad = 6.0f;
  const float track_h = 96.0f - pad * 2.0f;

  ui.click(cx, svg.y0 + pad + 0.25f * track_h);
  CHECK(value == 0.0);
  CHECK(before == 0);
  CHECK(commits == 0);

  ui.drag(cx, svg.y1 - pad, cx, svg.y1 - pad - 60.0f);
  CHECK(value == doctest::Approx(30.0));
  ui.drag(cx, svg.y1 - pad, cx, svg.y1 - pad - 40.0f);
  CHECK(value == doctest::Approx(50.0));
  CHECK(before == 2);
  CHECK(commits == 2);

  press_shift(ui, true);
  const int commits_before = commits;
  ui.drag(cx, svg.y0 + pad + 0.50f * track_h, cx, svg.y0 + pad + 0.50f * track_h + 50.0f);
  press_shift(ui, false);
  CHECK(value == doctest::Approx(45.0));
  CHECK(commits == commits_before + 1);

  ui.click(cx, svg.cy());
  ui.click(cx, svg.cy());
  CHECK(value == doctest::Approx(25.0));

  ui.mouse_move(cx, svg.cy());
  ui.settle();
  press_key(ui, ImGuiKey_Backspace);
  CHECK(value == doctest::Approx(25.0));
}

TEST_CASE("tick slider: a click changes nothing, the thumb follows a drag, step snapping, Shift fine, reset and inline edit") {
  Fx fx;
  ValueSpec sp = make_spec(0, 100, 40);
  ValueWidgetOptions opts;
  opts.label = "AMOUNT";
  opts.name = "t";
  opts.width = 200.0f;
  ValueWidgetState st;
  double value = 0.0;
  ValueWidgetResult res;
  int before = 0, commits = 0;
  opts.on_before_change = [&] { ++before; };
  opts.on_commit = [&](double) { ++commits; };
  UiConfig cfg;
  cfg.width = 400;
  cfg.height = 300;
  Ui ui(cfg);
  ui.set_scene([&] {
    begin_scene(fx, 400, 300);
    ImGui::SetCursorScreenPos(ImVec2(20, 20));
    res = draw_tick_slider(ValueUi{fx.theme, fx.fonts}, "t", sp, value, opts, st);
    end_scene();
  });
  ui.settle();
  REQUIRE(ui.widgets().has("t/head"));
  REQUIRE(ui.widgets().has("t/label"));
  REQUIRE(ui.widgets().has("t/value"));
  REQUIRE(ui.widgets().has("t/track"));
  REQUIRE(ui.widgets().has("t/thumb"));
  const Rect head = ui.widgets().rect("t/head");
  const Rect track = ui.widgets().rect("t/track");
  const Rect base = ui.widgets().rect("t");
  CHECK(head.h() == doctest::Approx(15.0f));
  CHECK(track.h() == doctest::Approx(18.0f));
  CHECK(track.y0 == doctest::Approx(head.y1 + 3.0f).epsilon(0.01));
  CHECK(base.w() == doctest::Approx(200.0f));

  const float ty = track.cy();
  ui.click(track.x0 + 0.25f * track.w(), ty);
  CHECK(value == 0.0);
  CHECK(before == 0);
  CHECK(commits == 0);

  const float grip = ui.widgets().rect("t/thumb").cx();
  ui.drag(grip, ty, grip + 0.5f * 190.0f, ty);
  CHECK(value == doctest::Approx(50.0));
  CHECK(ui.widgets().rect("t/thumb").cx() == doctest::Approx(grip + 0.5f * 190.0f));
  CHECK(commits == 1);

  press_shift(ui, true);
  ui.drag(track.cx(), ty, track.cx() + 0.5f * 190.0f, ty);
  press_shift(ui, false);
  CHECK(value == doctest::Approx(60.0));
  CHECK(commits == 2);

  ui.click(track.cx(), ty);
  ui.click(track.cx(), ty);
  CHECK(value == doctest::Approx(40.0));

  opts.step = 5.0f;
  ui.settle();
  ui.drag(track.cx(), ty, track.cx() - 0.037f * 190.0f, ty);
  CHECK(value == doctest::Approx(35.0));
  opts.step = 0.0f;
  ui.settle();

  const Rect val = ui.widgets().rect("t/value");
  value = 20.0;
  ui.settle();
  ui.click(val.cx(), val.cy());
  REQUIRE(res.editing);
  REQUIRE(ui.widgets().has("t/edit"));
  ui.type_text("55");
  ui.settle();
  ui.key(ImGuiKey_Enter, true);
  ui.step();
  ui.key(ImGuiKey_Enter, false);
  ui.settle();
  CHECK(value == doctest::Approx(55.0));
  CHECK_FALSE(res.editing);

  ui.click(val.cx(), val.cy());
  REQUIRE(res.editing);
  ui.type_text("101");
  ui.settle();
  ui.key(ImGuiKey_Enter, true);
  ui.step();
  ui.key(ImGuiKey_Enter, false);
  ui.settle();
  CHECK(value == doctest::Approx(55.0));
  CHECK(res.invalid);
  press_key(ui, ImGuiKey_Escape);
  CHECK_FALSE(res.editing);

  ui.mouse_move(track.cx(), ty);
  ui.settle();
  press_key(ui, ImGuiKey_Backspace);
  CHECK(value == doctest::Approx(40.0));
}

TEST_CASE("keyboard only: Tab focus, arrows, Shift fine, Home, End, Enter edit, Escape and Backspace") {
  Fx fx;
  ValueSpec ksp = make_spec(0, 100, 50);
  ValueSpec fsp = make_spec(0, 100, 50);
  ValueSpec tsp = make_spec(0, 100, 50);
  ValueWidgetOptions kopts, fopts, topts;
  kopts.label = "KNOB";
  kopts.name = "k";
  fopts.label = "FADER";
  fopts.name = "f";
  fopts.height = 72.0f;
  topts.label = "TICK";
  topts.name = "t";
  topts.width = 180.0f;
  ValueWidgetState kst, fst, tst;
  double kv = 50.0, fv = 50.0, tv = 50.0;
  ValueWidgetResult kres, fres, tres;
  UiConfig cfg;
  cfg.width = 500;
  cfg.height = 300;
  Ui ui(cfg);
  ui.set_scene([&] {
    begin_scene(fx, 500, 300);
    ImGui::SetCursorScreenPos(ImVec2(20, 20));
    kres = draw_knob(ValueUi{fx.theme, fx.fonts}, "k", ksp, kv, kopts, kst);
    ImGui::SetCursorScreenPos(ImVec2(140, 20));
    fres = draw_vslider(ValueUi{fx.theme, fx.fonts}, "f", fsp, fv, fopts, fst);
    ImGui::SetCursorScreenPos(ImVec2(220, 20));
    tres = draw_tick_slider(ValueUi{fx.theme, fx.fonts}, "t", tsp, tv, topts, tst);
    end_scene();
  });
  ui.settle();
  REQUIRE(ui.widgets().has("k"));
  REQUIRE(ui.widgets().has("f"));
  REQUIRE(ui.widgets().has("t"));

  press_key(ui, ImGuiKey_Tab);
  CHECK(kres.focused);
  CHECK_FALSE(fres.focused);

  press_key(ui, ImGuiKey_RightArrow);
  CHECK(kv == doctest::Approx(51.0));
  press_key(ui, ImGuiKey_LeftArrow);
  CHECK(kv == doctest::Approx(50.0));
  press_shift(ui, true);
  press_key(ui, ImGuiKey_UpArrow);
  press_shift(ui, false);
  CHECK(kv == doctest::Approx(50.1).epsilon(0.001));
  press_key(ui, ImGuiKey_Home);
  CHECK(kv == doctest::Approx(0.0));
  press_key(ui, ImGuiKey_End);
  CHECK(kv == doctest::Approx(100.0));

  press_key(ui, ImGuiKey_Enter);
  REQUIRE(kres.editing);
  ui.type_text("42");
  ui.settle();
  ui.key(ImGuiKey_Enter, true);
  ui.step();
  ui.key(ImGuiKey_Enter, false);
  ui.settle();
  CHECK(kv == doctest::Approx(42.0));
  CHECK_FALSE(kres.editing);

  press_key(ui, ImGuiKey_Tab);
  CHECK(fres.focused);
  CHECK_FALSE(kres.focused);
  press_key(ui, ImGuiKey_DownArrow);
  CHECK(fv == doctest::Approx(49.0));
  press_key(ui, ImGuiKey_Home);
  CHECK(fv == doctest::Approx(0.0));
  press_key(ui, ImGuiKey_End);
  CHECK(fv == doctest::Approx(100.0));

  press_key(ui, ImGuiKey_Tab);
  CHECK(tres.focused);
  press_key(ui, ImGuiKey_LeftArrow);
  CHECK(tv == doctest::Approx(49.0));
  press_key(ui, ImGuiKey_Backspace);
  CHECK(tv == doctest::Approx(50.0));

  press_key(ui, ImGuiKey_Enter);
  REQUIRE(tres.editing);
  ui.type_text("7");
  ui.settle();
  ui.key(ImGuiKey_Escape, true);
  ui.step();
  ui.key(ImGuiKey_Escape, false);
  ui.settle();
  CHECK_FALSE(tres.editing);
  CHECK(tv == doctest::Approx(50.0));
  CHECK_FALSE(ui.widgets().has("t/edit"));
}

TEST_CASE("states: disabled input, modulated, selected, focus ring and token colours") {
  Fx fx;
  const ColorTokens& col = fx.theme.colors().color;
  ValueSpec sp = make_spec(0, 100, 40);

  UiConfig cfg;
  cfg.width = 520;
  cfg.height = 320;
  Ui ui(cfg);
  struct StateSet {
    ValueSpec ksp = make_spec(0, 100, 40);
    ValueWidgetOptions k0, k1, k2, k3, k4;
    ValueWidgetState s0, s1, s2, s3, s4;
    double v0 = 0.0, v1 = 100.0, v2 = 40.0, v3 = 40.0, v4 = 40.0;
    ValueWidgetResult r0, r1, r2, r3, r4;
    ValueWidgetOptions f0, f1;
    ValueWidgetState fs0, fs1;
    double fv0 = 0.0, fv1 = 50.0;
    ValueWidgetResult fr0, fr1;
    ValueWidgetOptions t0, t1, t2;
    ValueWidgetState ts0, ts1, ts2;
    double tv0 = 50.0, tv1 = -0.5, tv2 = 75.0;
    ValueWidgetResult tr0, tr1, tr2;
  } set;
  set.k0.label = "DEFAULT";
  set.k0.name = "k0";
  set.k1.label = "MODULATED";
  set.k1.name = "k1";
  set.k1.modulated = true;
  set.k2.label = "PLAIN";
  set.k2.name = "k2";
  set.k3.label = "SELECTED";
  set.k3.name = "k3";
  set.k3.selected = true;
  set.k4.label = "DISABLED";
  set.k4.name = "k4";
  set.k4.disabled = true;
  set.f0.label = "FADER";
  set.f0.name = "f0";
  set.f0.height = 80.0f;
  set.f1.label = "F OFF";
  set.f1.name = "f1";
  set.f1.height = 80.0f;
  set.f1.disabled = true;
  set.t0.label = "TICK";
  set.t0.name = "t0";
  set.t0.width = 150.0f;
  set.t1.label = "CENTRED";
  set.t1.name = "t1";
  set.t1.width = 150.0f;
  set.t1.accent_thumb = true;
  ValueSpec centred = make_spec(-1, 1, 0, "", "-", pmo::Curve::linear(), true);
  set.t2.label = "FILL";
  set.t2.name = "t2";
  set.t2.width = 150.0f;

  ui.set_scene([&] {
    begin_scene(fx, 520, 320);
    const ValueUi vui{fx.theme, fx.fonts};
    ImGui::SetCursorScreenPos(ImVec2(10, 10));
    set.r0 = draw_knob(vui, "k0", set.ksp, set.v0, set.k0, set.s0);
    ImGui::SetCursorScreenPos(ImVec2(100, 10));
    set.r1 = draw_knob(vui, "k1", set.ksp, set.v1, set.k1, set.s1);
    ImGui::SetCursorScreenPos(ImVec2(190, 10));
    set.r2 = draw_knob(vui, "k2", set.ksp, set.v2, set.k2, set.s2);
    ImGui::SetCursorScreenPos(ImVec2(280, 10));
    set.r3 = draw_knob(vui, "k3", set.ksp, set.v3, set.k3, set.s3);
    ImGui::SetCursorScreenPos(ImVec2(370, 10));
    set.r4 = draw_knob(vui, "k4", set.ksp, set.v4, set.k4, set.s4);
    ImGui::SetCursorScreenPos(ImVec2(10, 150));
    set.fr0 = draw_vslider(vui, "f0", set.ksp, set.fv0, set.f0, set.fs0);
    ImGui::SetCursorScreenPos(ImVec2(80, 150));
    set.fr1 = draw_vslider(vui, "f1", set.ksp, set.fv1, set.f1, set.fs1);
    ImGui::SetCursorScreenPos(ImVec2(150, 150));
    set.tr0 = draw_tick_slider(vui, "t0", set.ksp, set.tv0, set.t0, set.ts0);
    ImGui::SetCursorScreenPos(ImVec2(150, 210));
    set.tr1 = draw_tick_slider(vui, "t1", centred, set.tv1, set.t1, set.ts1);
    ImGui::SetCursorScreenPos(ImVec2(330, 150));
    set.tr2 = draw_tick_slider(vui, "t2", set.ksp, set.tv2, set.t2, set.ts2);
    end_scene();
  });
  ui.settle();
  for (const char* name : {"k0", "k1", "k2", "k3", "k4", "f0", "f1", "t0", "t1", "t2"})
    REQUIRE(ui.widgets().has(name));
  const Image img = ui.image();

  press_key(ui, ImGuiKey_Tab);
  CHECK(set.r0.focused);
  {
    const Rect k0base = ui.widgets().rect("k0");
    const int ring = count_near(ui.image(), {k0base.x0 - 3, k0base.y0 - 3, k0base.x1 + 3, k0base.y1 + 3}, col.accent, 0);
    CHECK(ring > 0);
  }

  const Rect k0svg = ui.widgets().rect("k0/svg");
  CHECK(count_near(img, {k0svg.cx() - 1, k0svg.cy() - 1, k0svg.cx() + 1, k0svg.cy() + 1}, col.knob_body, 0) == 4);
  const float r = 31.0f - 2.0f - 1.0f;
  auto ndc = [&](int idx) {
    const double ang = (135.0 + double(idx) / 16.0 * 270.0) * 3.14159265358979323846 / 180.0;
    return std::tuple<float, float>{k0svg.cx() + float(std::cos(ang) * r), k0svg.cy() + float(std::sin(ang) * r)};
  };
  {
    auto [ax, ay] = ndc(0);
    CHECK(img.at(int(ax), int(ay)) == to_rgba(col.knob_dot_active));
    auto [ix, iy] = ndc(16);
    CHECK(img.at(int(ix), int(iy)) == to_rgba(col.knob_dot_inactive));
  }
  const Rect k1svg = ui.widgets().rect("k1/svg");
  {
    auto [ax, ay] = ndc(0);
    const float dx = k1svg.cx() - k0svg.cx(), dy = k1svg.cy() - k0svg.cy();
    CHECK(img.at(int(ax + dx), int(ay + dy)) == to_rgba(col.accent));
    CHECK(img.at(int(k1svg.cx()), int(k1svg.y1) - 2) == to_rgba(col.accent));
    REQUIRE(ui.widgets().has("k1/badge/modulated"));
    const Rect badge = ui.widgets().rect("k1/badge/modulated");
    CHECK(count_near(img, badge, col.accent, 4) > 0);
  }
  for (const std::string& name : ui.widgets().names()) CHECK_FALSE(name.ends_with("/badge/exposed"));

  const Rect k3label = ui.widgets().rect("k3/label");
  CHECK(count_near(img, k3label, col.accent, 12) > 0);
  const Rect k0label = ui.widgets().rect("k0/label");
  CHECK(count_near(img, k0label, col.accent, 12) == 0);

  const Rect k4svg = ui.widgets().rect("k4/svg");
  const Rgba disabled_body = blend_alpha(col.knob_body, col.bg, 0.36f);
  const Rgba got_disabled = img.at(int(k4svg.cx()), int(k4svg.cy()));
  CHECK(std::abs(int(got_disabled.r) - int(disabled_body.r)) <= 1);
  CHECK(std::abs(int(got_disabled.g) - int(disabled_body.g)) <= 1);
  CHECK(std::abs(int(got_disabled.b) - int(disabled_body.b)) <= 1);

  const double before_click = set.v0;
  ui.drag(k0svg.cx(), k0svg.cy(), k0svg.cx(), k0svg.cy() - 50.0f);
  CHECK(set.v0 == doctest::Approx(before_click + 25.0));
  const Rect k4base = ui.widgets().rect("k4");
  ui.drag(k4svg.cx(), k4svg.cy(), k4svg.cx(), k4svg.cy() - 35.0f);
  ui.click(k4svg.cx(), k4svg.cy());
  ui.click(k4svg.cx(), k4svg.cy());
  ui.mouse_move(k4svg.cx(), k4svg.cy());
  ui.settle();
  press_key(ui, ImGuiKey_Backspace);
  CHECK(set.v4 == doctest::Approx(40.0));
  CHECK_FALSE(set.s4.editing);
  (void)k4base;

  const Rect f0svg = ui.widgets().rect("f0/svg");
  CHECK(f0svg.w() == doctest::Approx(26.0f));
  const Rect f0thumb = ui.widgets().rect("f0/thumb");
  CHECK(img.at(int(f0thumb.cx()), int(f0thumb.cy())) == to_rgba(col.slider_thumb));
  CHECK(img.at(int(f0svg.cx()), int(f0svg.y0 + 60)) == to_rgba(col.slider_track));
  const Rect f1svg = ui.widgets().rect("f1/svg");
  CHECK(std::abs(int(img.at(int(f1svg.cx()), int(f1svg.y0 + 60)).r) - int(blend_alpha(col.slider_track, col.bg, 0.36f).r)) <= 1);

  const Rect t0track = ui.widgets().rect("t0/track");
  CHECK(img.at(int(t0track.x0 + 0.35f * t0track.w()), int(t0track.y0 + 7)) == to_rgba(col.ink));
  CHECK(img.at(int(t0track.x0 + 0.75f * t0track.w()), int(t0track.y0 + 7)) == to_rgba(col.bg));
  const Rect t0thumb = ui.widgets().rect("t0/thumb");
  CHECK(count_near(img, t0thumb, col.slider_thumb_neutral, 0) > 0);

  const Rect t1track = ui.widgets().rect("t1/track");
  CHECK(img.at(int(t1track.x0 + 0.35f * t1track.w()), int(t1track.y0 + 7)) == to_rgba(col.accent));
  CHECK(img.at(int(t1track.x0 + 0.75f * t1track.w()), int(t1track.y0 + 7)) == to_rgba(col.bg));
  const Rect t1thumb = ui.widgets().rect("t1/thumb");
  CHECK(count_near(img, t1thumb, col.slider_thumb, 0) > 0);

  const Rect t2track = ui.widgets().rect("t2/track");
  CHECK(img.at(int(t2track.x0 + 0.50f * t2track.w()), int(t2track.y0 + 7)) == to_rgba(col.ink));

}

TEST_CASE("gallery: every widget and state is named, laid out without clipping and uses tokens") {
  for (int size = 0; size < 2; ++size) {
    const int w = size == 0 ? 800 : 1344;
    const int h = size == 0 ? 500 : 756;
    INFO("size " << w << "x" << h);
    const RenderResult shot = render_gallery(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 100);
    const auto& reg = shot.widgets;
    const auto layout = t2atest::gallery_layout(w, h, 1.0f);
    for (const auto& n : reg.names()) {
      const Rect r = reg.rect(n);
      INFO(n);
      CHECK(r.x0 >= -1.0f);
      CHECK(r.y0 >= -1.0f);
      CHECK(r.x1 <= float(w) + 1.0f);
      CHECK(r.y1 <= float(h) + 1.0f);
      CHECK(r.x1 > r.x0);
      CHECK(r.y1 > r.y0);
    }
    for (const char* heading : {"gallery/heading/knobs", "gallery/heading/faders", "gallery/heading/ticks",
                                "gallery/title", "gallery/status", "gallery/footer", "gallery/help"})
      REQUIRE(reg.has(heading));

    const char* knobs[] = {"gallery/knob/default", "gallery/knob/centred", "gallery/knob/taper",
                           "gallery/knob/modulated", "gallery/knob/selected",
                           "gallery/knob/disabled", "gallery/knob/focus"};
    const float s = 1.0f;
    for (int i = 0; i < 7; ++i) {
      const std::string base = knobs[i];
      REQUIRE(reg.has(base));
      REQUIRE(reg.has(base + "/svg"));
      REQUIRE(reg.has(base + "/label"));
      REQUIRE(reg.has(base + "/readout"));
      const Rect b = reg.rect(base);
      const Rect svg = reg.rect(base + "/svg");
      const Rect lbl = reg.rect(base + "/label");
      const Rect ro = reg.rect(base + "/readout");
      const float cx = layout.margin + layout.knob_pitch * (float(i) + 0.5f);
      CHECK(svg.w() == doctest::Approx(62.0f * s).epsilon(0.02));
      CHECK(svg.h() == doctest::Approx(62.0f * s).epsilon(0.02));
      CHECK(svg.cx() == doctest::Approx(cx).epsilon(0.02));
      CHECK(svg.y0 == doctest::Approx(layout.knob_top).epsilon(0.02));
      CHECK(lbl.y0 == doctest::Approx(svg.y1 + 3.0f * s).epsilon(0.02));
      CHECK(ro.y0 == doctest::Approx(lbl.y1 + 3.0f * s).epsilon(0.02));
      CHECK(ro.w() >= 44.0f * s);
      CHECK(lbl.x0 >= b.x0 - 0.01f);
      CHECK(lbl.x1 <= b.x1 + 0.01f);
      CHECK(ro.x0 >= b.x0 - 0.01f);
      CHECK(ro.x1 <= b.x1 + 0.01f);
      CHECK(svg.x0 >= b.x0 - 0.01f);
      CHECK(svg.x1 <= b.x1 + 0.01f);
      CHECK(b.x0 >= layout.margin + float(i) * layout.knob_pitch - 0.1f);
      CHECK(b.x1 <= layout.margin + float(i + 1) * layout.knob_pitch + 0.1f);
      CHECK(b.y1 == doctest::Approx(layout.knob_top + layout.knob_wrap_h).epsilon(0.02));
    }
    const char* faders[] = {"gallery/fader/default", "gallery/fader/selected", "gallery/fader/modulated",
                            "gallery/fader/disabled"};
    for (int i = 0; i < 4; ++i) {
      const std::string base = faders[i];
      REQUIRE(reg.has(base));
      REQUIRE(reg.has(base + "/svg"));
      REQUIRE(reg.has(base + "/label"));
      REQUIRE(reg.has(base + "/thumb"));
      const Rect b = reg.rect(base);
      const Rect svg = reg.rect(base + "/svg");
      const Rect lbl = reg.rect(base + "/label");
      const float cx = layout.margin + layout.fader_pitch * (float(i) + 0.5f);
      CHECK(svg.w() == doctest::Approx(26.0f * s).epsilon(0.02));
      CHECK(svg.h() == doctest::Approx(layout.fader_h).epsilon(0.02));
      CHECK(svg.cx() == doctest::Approx(cx).epsilon(0.02));
      CHECK(lbl.y0 == doctest::Approx(svg.y1 + 4.0f * s).epsilon(0.02));
      CHECK(lbl.x0 >= b.x0 - 0.01f);
      CHECK(lbl.x1 <= b.x1 + 0.01f);
      CHECK(b.x0 >= layout.margin + float(i) * layout.fader_pitch - 0.1f);
      CHECK(b.x1 <= layout.margin + float(i + 1) * layout.fader_pitch + 0.1f);
    }
    const char* ticks[] = {"gallery/tick/linear", "gallery/tick/centred", "gallery/tick/taper",
                           "gallery/tick/stepped", "gallery/tick/modulated",
                           "gallery/tick/disabled", "gallery/tick/typed", "gallery/tick/invalid"};
    for (int i = 0; i < 8; ++i) {
      const std::string base = ticks[i];
      REQUIRE(reg.has(base));
      REQUIRE(reg.has(base + "/head"));
      REQUIRE(reg.has(base + "/label"));
      if (i == 7 || i == 8) {
        REQUIRE(reg.has(base + "/edit"));
        const Rect head = reg.rect(base + "/head");
        const Rect ed = reg.rect(base + "/edit");
        CHECK(ed.x0 >= head.x0 - 0.01f);
        CHECK(ed.x1 <= head.x1 + 0.01f);
      } else {
        REQUIRE(reg.has(base + "/value"));
        const Rect val = reg.rect(base + "/value");
        const Rect head = reg.rect(base + "/head");
        CHECK(val.x1 <= head.x1 + 0.01f);
      }
      REQUIRE(reg.has(base + "/track"));
      REQUIRE(reg.has(base + "/thumb"));
      const Rect b = reg.rect(base);
      const Rect head = reg.rect(base + "/head");
      const Rect track = reg.rect(base + "/track");
      const Rect lbl = reg.rect(base + "/label");
      const int col_i = i % 2, row_i = i / 2;
      const float x = layout.right_x + float(col_i) * (layout.tick_w + layout.tick_col_gap);
      const float y = layout.lower_y + float(row_i) * (36.0f * s + layout.tick_row_gap);
      CHECK(b.x0 == doctest::Approx(x).epsilon(0.02));
      CHECK(b.y0 == doctest::Approx(y).epsilon(0.02));
      CHECK(b.w() == doctest::Approx(layout.tick_w).epsilon(0.02));
      CHECK(head.h() == doctest::Approx(15.0f * s).epsilon(0.02));
      CHECK(track.h() == doctest::Approx(18.0f * s).epsilon(0.02));
      CHECK(track.y0 == doctest::Approx(head.y1 + 3.0f * s).epsilon(0.02));
      CHECK(lbl.x0 >= b.x0 - 0.01f);
      CHECK(lbl.x1 <= b.x1 + 0.01f);
      CHECK(b.y1 == doctest::Approx(y + 36.0f * s).epsilon(0.02));
    }
    for (const auto& n : reg.names()) {
      if (n.find("/badge/") != std::string::npos) {
        const Rect r = reg.rect(n);
        CHECK(r.w() == doctest::Approx(5.0f));
        CHECK(r.h() == doctest::Approx(5.0f));
      }
    }
    const std::vector<std::string> bases = {
        "gallery/knob/default", "gallery/knob/centred", "gallery/knob/taper", "gallery/knob/modulated",
        "gallery/knob/selected", "gallery/knob/disabled", "gallery/knob/focus",
        "gallery/fader/default", "gallery/fader/selected", "gallery/fader/modulated", "gallery/fader/disabled",
        "gallery/tick/linear", "gallery/tick/centred", "gallery/tick/taper", "gallery/tick/stepped",
        "gallery/tick/modulated", "gallery/tick/disabled", "gallery/tick/typed",
        "gallery/tick/invalid"};
    for (size_t i = 0; i < bases.size(); ++i)
      for (size_t j = i + 1; j < bases.size(); ++j) {
        const Rect a = reg.rect(bases[i]);
        const Rect b = reg.rect(bases[j]);
        const float ox = std::min(a.x1, b.x1) - std::max(a.x0, b.x0);
        const float oy = std::min(a.y1, b.y1) - std::max(a.y0, b.y0);
        INFO(bases[i] << " vs " << bases[j]);
        CHECK((ox <= 0.01f || oy <= 0.01f));
      }
    const Rect top = reg.rect("gallery/topbar");
    const ColorTokens& col = kTokens.themes[0].color;
    CHECK(shot.image.at(int(top.x0) + 4, int(top.y0) + 4) == to_rgba(col.panel));
    CHECK(shot.image.at(790, 490) == to_rgba(col.bg));
    const Rect ksvg = reg.rect("gallery/knob/default/svg");
    CHECK(shot.image.at(int(ksvg.cx()), int(ksvg.cy())) == to_rgba(col.knob_body));
    const Rect ttrack = reg.rect("gallery/tick/linear/track");
    CHECK(shot.image.at(int(ttrack.x0 + 0.35f * ttrack.w()), int(ttrack.y0 + 9.0f)) == to_rgba(col.ink));
  }
  {
    const RenderResult dark = render_gallery(800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5", 100);
    const ColorTokens& dc = kTokens.themes[1].color;
    const auto& reg = dark.widgets;
    CHECK(dark.image.at(4, 4) == to_rgba(dc.panel));
    CHECK(dark.image.at(790, 490) == to_rgba(dc.bg));
    const Rect ksvg = reg.rect("gallery/knob/default/svg");
    CHECK(dark.image.at(int(ksvg.cx()), int(ksvg.cy())) == to_rgba(dc.knob_body));
    const Rect ttrack = reg.rect("gallery/tick/linear/track");
    CHECK(dark.image.at(int(ttrack.x0 + 0.35f * ttrack.w()), int(ttrack.y0 + 9.0f)) == to_rgba(dc.ink));
    const Rect invalid = reg.rect("gallery/tick/invalid/edit");
    CHECK(count_near(dark.image, {invalid.x0, invalid.y0, invalid.x1, invalid.y0 + 1.0f}, dc.status_error, 8) > 0);
    const Rect focus = reg.rect("gallery/knob/focus");
    CHECK(count_near(dark.image, {focus.x0 - 3, focus.y0 - 3, focus.x1 + 3, focus.y1 + 3}, parse_color("#3B6EA5"), 0) > 0);
  }
  for (int pct : {75, 150, 200}) {
    const float s = float(pct) / 100.0f;
    const int gw = int(std::lround(1344.0f * s));
    const int gh = int(std::lround(756.0f * s));
    INFO("scale " << pct);
    UiConfig cfg;
    cfg.width = gw;
    cfg.height = gh;
    Ui ui(cfg);
    t2atest::GalleryState gs;
    gs.theme.set_scale_percent(pct);
    ui.set_scene([&] { t2atest::draw_gallery(gs, gw, gh); });
    ui.settle();
    const auto& reg = ui.widgets();
    const auto layout = t2atest::gallery_layout(gw, gh, s);
    REQUIRE(reg.has("gallery/knob/default/svg"));
    CHECK(reg.rect("gallery/knob/default/svg").w() == doctest::Approx(62.0f * s).epsilon(0.02));
    CHECK(reg.rect("gallery/fader/default/svg").h() == doctest::Approx(layout.fader_h).epsilon(0.02));
    CHECK(reg.rect("gallery/tick/linear/track").h() == doctest::Approx(18.0f * s).epsilon(0.02));
    for (const auto& n : reg.names()) {
      const Rect r = reg.rect(n);
      CHECK(r.x0 >= -1.0f);
      CHECK(r.y0 >= -1.0f);
      CHECK(r.x1 <= float(gw) + 1.0f);
      CHECK(r.y1 <= float(gh) + 1.0f);
    }
  }
}

TEST_CASE("gallery: reviewed goldens in light and one dark sample at 800x500 and 1344x756, 1x/2x") {
  const struct Case {
    const char* name;
    int w, h;
    float dpi;
    ThemeMode mode;
  } cases[] = {
      {"value_widgets_light_800x500_1x", 800, 500, 1.0f, ThemeMode::Light},
      {"value_widgets_dark_800x500_1x", 800, 500, 1.0f, ThemeMode::Dark},
      {"value_widgets_light_800x500_2x", 800, 500, 2.0f, ThemeMode::Light},
      {"value_widgets_light_1344x756_1x", 1344, 756, 1.0f, ThemeMode::Light},
      {"value_widgets_light_1344x756_2x", 1344, 756, 2.0f, ThemeMode::Light},
  };
  for (const Case& c : cases) {
    INFO(c.name);
    const char* accent = c.mode == ThemeMode::Light ? "#C93B2B" : "#3B6EA5";
    golden_shot(c.name, c.w, c.h, c.dpi, c.mode, accent);
  }
}

TEST_CASE("gallery: idle redraw is zero over 30 idle ticks") {
  UiConfig cfg;
  cfg.width = 800;
  cfg.height = 500;
  Ui ui(cfg);
  t2atest::GalleryState gs;
  ui.set_scene([&] { t2atest::draw_gallery(gs, 800, 500); });
  ui.settle();
  uint64_t last = ui.draw_hash();
  int changed = 0;
  for (int i = 0; i < 30; ++i) {
    ui.step();
    const uint64_t now = ui.draw_hash();
    if (now != last) ++changed;
    last = now;
  }
  CHECK(changed == 0);
}

TEST_CASE("gallery: 200 value widgets fit on screen and render within the frame budget") {
  UiConfig cfg;
  cfg.width = 1344;
  cfg.height = 756;
  Ui ui(cfg);
  t2atest::GalleryState gs;
  gs.rebuild_stress_200();
  ui.set_scene([&] { t2atest::draw_stress_200(gs, 1344, 756); });
  ui.step();
  const auto& reg = ui.widgets();
  int on_screen = 0;
  for (int i = 0; i < 200; ++i) {
    const std::string n = "stress/" + std::to_string(i);
    REQUIRE(reg.has(n));
    const Rect r = reg.rect(n);
    if (r.x0 >= 0.0f && r.y0 >= 0.0f && r.x1 <= 1344.0f && r.y1 <= 756.0f) ++on_screen;
  }
  CHECK(on_screen == 200);
  const double median_ms = bench_200_widgets_ms();
  const double budget = PMO_T2A_SANITIZED ? 40.0 : 4.0;
  ensure_evidence();
  FILE* f = std::fopen((std::string(PMO_EVIDENCE_DIR) + "/frame_200.txt").c_str(), "w");
  if (f) {
    std::fprintf(f, "BENCH t2a_200_widgets median_ms=%.4f budget_ms=%.1f\n", median_ms, budget);
    std::fclose(f);
  }
  std::printf("BENCH t2a_200_widgets median_ms=%.4f budget_ms=%.1f\n", median_ms, budget);
  CHECK(median_ms <= budget);
}

TEST_CASE("a knob with a zero inside its range lights its dots from zero, wherever the curve puts it") {
  Fx fx;
  UiConfig cfg;
  cfg.width = 160;
  cfg.height = 140;
  Ui ui(cfg);
  const ValueSpec gain = make_spec(-60, 6, 0, "Decibels", "dB", pmo::Curve::middle(-12.0f), true);
  ValueWidgetOptions options;
  options.label = "GAIN";
  options.name = "gain";
  ValueWidgetState state;
  double value = 0.0;
  ui.set_scene([&] {
    begin_scene(fx, 160, 140);
    ImGui::SetCursorScreenPos(ImVec2(20, 10));
    draw_knob(ValueUi{fx.theme, fx.fonts}, "gain", gain, value, options, state);
    end_scene();
  });
  const auto lit = [&](double at) {
    value = at;
    ui.settle();
    const Image image = ui.image();
    const Rect svg = ui.widgets().rect("gain/svg");
    const double radius = double(svg.x1 - svg.x0) * 0.5 - 3.0;
    std::string dots;
    for (int i = 0; i < 17; ++i) {
      const double angle = (135.0 + double(i) / 16.0 * 270.0) * 3.14159265358979323846 / 180.0;
      const auto pixel = image.at(int(double(svg.cx()) + std::cos(angle) * radius),
                                  int(double(svg.cy()) + std::sin(angle) * radius));
      dots += pixel == to_rgba(fx.theme.colors().color.knob_dot_active) ? '#' : '.';
    }
    return dots;
  };
  CHECK(lit(0.0) == "............#....");
  CHECK(lit(-12.0) == "........#####....");
  CHECK(lit(6.0) == "............#####");
  CHECK(lit(-60.0) == "#############....");
}
