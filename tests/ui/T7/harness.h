// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <chrome/inspector_shell.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <inspector/inspector.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace t7test {

using pmo::gui::Rect;
using pmo::gui::Rgba;
using pmo::ui::Color;
using pmo::ui::FontSet;
using pmo::ui::InspectorPanel;
using pmo::ui::Theme;
using pmo::ui::ThemeMode;

inline float line_h(float size) { return size * 1.35f; }

inline std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

inline Rgba blend(Color fg, Color bg, float alpha) {
  const int a = int(std::lround(double(alpha) * double(fg.a)));
  auto ch = [a](uint8_t f, uint8_t b) { return uint8_t((int(f) * a + int(b) * (255 - a) + 127) / 255); };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
}

inline bool rgba_eq(Rgba a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

inline void check_px(const pmo::gui::Ui& ui, int x, int y, Color want) {
  INFO("pixel " << x << "," << y);
  CHECK(rgba_eq(ui.image().at(x, y), want));
}

inline void check_rect_near(const Rect& actual, const Rect& expected, float tol = 2.0f) {
  INFO("actual " << actual.x0 << "," << actual.y0 << " " << actual.x1 << "," << actual.y1
                 << " expected " << expected.x0 << "," << expected.y0 << " " << expected.x1 << "," << expected.y1);
  CHECK(std::abs(actual.x0 - expected.x0) <= tol);
  CHECK(std::abs(actual.y0 - expected.y0) <= tol);
  CHECK(std::abs(actual.x1 - expected.x1) <= tol);
  CHECK(std::abs(actual.y1 - expected.y1) <= tol);
}

inline bool inside(const Rect& inner, const Rect& outer) {
  return inner.x0 >= outer.x0 - 0.01f && inner.y0 >= outer.y0 - 0.01f && inner.x1 <= outer.x1 + 0.01f &&
         inner.y1 <= outer.y1 + 0.01f;
}

inline bool overlaps(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 - 0.01f && a.x1 > b.x0 + 0.01f && a.y0 < b.y1 - 0.01f && a.y1 > b.y0 + 0.01f;
}

inline void host_begin(int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigInputTextCursorBlink = false;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(float(width), float(height)));
  if (ImGui::GetFrameCount() < 4) ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##pmo_t7_host", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                   ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
}

inline void host_end() {
  ImGui::End();
  ImGui::PopStyleVar(2);
}

inline std::string slurp(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

inline std::string fixture_path(const char* name) { return std::string(PMO_FIXTURES_DIR) + "/" + name; }

class Rig {
 public:
  explicit Rig(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
               std::string_view accent = "#C93B2B")
      : w_(width), h_(height), ed_(pmo::Registry::global()), panel_(ed_), ui_(make_cfg(width, height, dpi, mode, accent)) {
    pmo::ensure_builtin_modules();
    theme_.set_mode(mode);
    theme_.set_accent(accent);
    theme_.set_scale_percent(100);
    ui_.set_scene([this] {
      ImGuiIO& io = ImGui::GetIO();
      io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
      io.ConfigInputTextCursorBlink = false;
      if (!fonts_loaded_) {
        fonts_ = pmo::ui::load_tad_fonts(io, false);
        fonts_loaded_ = true;
      }
      theme_.apply_to_context(&fonts_);
      const float density = io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
      ImGui::SetFontRasterizerDensity(density);
      host_begin(w_, h_);
      ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(float(w_), float(h_)),
                                                pmo::ui::to_u32(theme_.colors().color.bg));
      shell_state_.open = true;
      shell_state_.behavior = pmo::ui::InspectorBehavior::Overlay;
      const Rect workspace{0.0f, 0.0f, float(w_), float(h_)};
      const pmo::ui::chrome::InspectorContent content = panel_.content(theme_, fonts_);
      pmo::ui::chrome::draw_inspector_shell("inspector", workspace, shell_state_, theme_, fonts_, content);
      host_end();
    });
  }

  bool load_fixture(const char* name) {
    const std::string text = slurp(fixture_path(name));
    if (text.empty()) return false;
    return ed_.load(text).ok;
  }

  InspectorPanel& panel() { return panel_; }
  const InspectorPanel& panel() const { return panel_; }
  pmo::ui::InspectorState& state() { return panel_.state(); }
  pmo::ui::InspectorHooks& hooks() { return panel_.hooks(); }
  pmo::ui::PatchEditor& ed() { return ed_; }
  const pmo::ui::PatchEditor& ed() const { return ed_; }
  pmo::gui::Ui& ui() { return ui_; }
  const pmo::gui::Ui& ui() const { return ui_; }
  Theme& theme() { return theme_; }
  const Theme& theme() const { return theme_; }
  FontSet& fonts() { return fonts_; }
  const FontSet& fonts() const { return fonts_; }
  int width() const { return w_; }
  int height() const { return h_; }
  Rect workspace() const { return {0.0f, 0.0f, float(w_), float(h_)}; }

  void settle() { ui_.settle(); }
  bool has(const std::string& name) const { return ui_.widgets().has(name); }
  Rect rect(const std::string& name) const { return ui_.widgets().rect(name); }
  std::vector<std::string> names() const { return ui_.widgets().names(); }
  void click(const std::string& name) { ui_.click(name); }
  void click(float x, float y) { ui_.click(x, y); }
  void move(float x, float y) {
    ui_.mouse_move(x, y);
    ui_.settle();
  }
  void wheel(float x, float y, float dx, float dy) {
    move(x, y);
    ImGui::GetIO().AddMouseWheelEvent(dx, dy);
    settle();
  }
  void press(ImGuiKey key) {
    ui_.key(key, true);
    ui_.step();
  }
  void release(ImGuiKey key) {
    ui_.key(key, false);
    ui_.step();
  }
  void key_tap(ImGuiKey key) {
    press(key);
    release(key);
    settle();
  }
  void type(const std::string& text) {
    ui_.type_text(text);
    settle();
  }
  void drag(float x0, float y0, float x1, float y1, int button = 0, int frames = 10) {
    ui_.mouse_move(x0, y0);
    settle();
    ui_.mouse_button(button, true);
    ui_.step();
    for (int i = 1; i <= frames; ++i) {
      const float t = float(i) / float(frames);
      ui_.mouse_move(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
      ui_.step();
    }
    ui_.mouse_button(button, false);
    ui_.step();
    ui_.mouse_move(x1, y1);
    settle();
  }
  Rgba px(int x, int y) const { return ui_.image().at(x, y); }
  bool write_png(const std::string& path) const { return ui_.write_png(path); }

  int count_color(const Rect& area, Color want) const {
    int n = 0;
    const int x0 = std::max(0, int(std::floor(area.x0)));
    const int y0 = std::max(0, int(std::floor(area.y0)));
    const int x1 = std::min(w_, int(std::ceil(area.x1)));
    const int y1 = std::min(h_, int(std::ceil(area.y1)));
    for (int y = y0; y < y1; ++y)
      for (int x = x0; x < x1; ++x)
        if (rgba_eq(px(x, y), want)) ++n;
    return n;
  }

 private:
  static pmo::gui::UiConfig make_cfg(int width, int height, float dpi, ThemeMode mode, std::string_view accent) {
    Theme t;
    t.set_mode(mode);
    t.set_accent(accent);
    const Color bg = t.colors().color.bg;
    pmo::gui::UiConfig cfg;
    cfg.width = width;
    cfg.height = height;
    cfg.dpi_scale = dpi;
    cfg.clear = {bg.r, bg.g, bg.b, bg.a};
    return cfg;
  }

  int w_;
  int h_;
  Theme theme_;
  FontSet fonts_;
  bool fonts_loaded_ = false;
  pmo::ui::PatchEditor ed_;
  InspectorPanel panel_;
  pmo::ui::chrome::InspectorShellState shell_state_;
  pmo::gui::Ui ui_;
};

}
