// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <cstdlib>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace t2btest {

using pmo::gui::Rect;
using pmo::ui::FontSet;
using pmo::ui::Theme;
using pmo::ui::ThemeMode;

inline void host_begin(int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigInputTextCursorBlink = false;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(float(width), float(height)));
  if (ImGui::GetFrameCount() < 4) ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##pmo_t2b_host", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                   ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
}

inline void host_end() {
  ImGui::End();
  ImGui::PopStyleVar(2);
}

inline pmo::gui::Ui make_harness_ui(int width, int height, float dpi, ThemeMode mode, std::string_view accent) {
  Theme t;
  t.set_mode(mode);
  t.set_accent(accent);
  const pmo::ui::Color bg = t.colors().color.bg;
  pmo::gui::UiConfig cfg;
  cfg.width = width;
  cfg.height = height;
  cfg.dpi_scale = dpi;
  cfg.clear = {bg.r, bg.g, bg.b, bg.a};
  return pmo::gui::Ui(cfg);
}

class Harness {
 public:
  Harness(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
          std::string_view accent = "#C93B2B", int scale = 100)
      : w_(width), h_(height), ui_(make_harness_ui(width, height, dpi, mode, accent)) {
    theme_.set_mode(mode);
    theme_.set_accent(accent);
    theme_.set_scale_percent(scale);
  }

  pmo::gui::Ui& ui() { return ui_; }
  const pmo::gui::Ui& ui() const { return ui_; }
  Theme& theme() { return theme_; }
  const Theme& theme() const { return theme_; }
  FontSet& fonts() { return fonts_; }
  const FontSet& fonts() const { return fonts_; }
  int width() const { return w_; }
  int height() const { return h_; }

  void set_scene(std::function<void()> body) {
    ui_.set_scene([this, body = std::move(body)] {
      ImGuiIO& io = ImGui::GetIO();
      io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
      if (!fonts_loaded_) {
        fonts_ = pmo::ui::load_tad_fonts(io, false);
        fonts_loaded_ = true;
      }
      theme_.apply_to_context(&fonts_);
      const float density = io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
      ImGui::SetFontRasterizerDensity(density);
      host_begin(w_, h_);
      body();
      host_end();
    });
  }

  void settle() { ui_.settle(); }
  bool has(const std::string& name) const { return ui_.widgets().has(name); }
  Rect rect(const std::string& name) const { return ui_.widgets().rect(name); }
  void click(const std::string& name) { ui_.click(name); }
  void click(float x, float y) { ui_.click(x, y); }
  void right_click(const std::string& name) { ui_.right_click(name); }

  void move(float x, float y) {
    ui_.mouse_move(x, y);
    ui_.settle();
  }

  void key_tap(ImGuiKey key) {
    ui_.key(key, true);
    ui_.step();
    ui_.key(key, false);
    ui_.settle();
  }

  void key_down(ImGuiKey key) { ui_.key(key, true); }
  void key_up(ImGuiKey key) { ui_.key(key, false); }

  void type(const std::string& text) {
    ui_.type_text(text);
    ui_.settle();
  }

  void select_all() {
    ui_.key(ImGuiMod_Ctrl, true);
    ui_.step();
    ui_.key(ImGuiKey_A, true);
    ui_.step();
    ui_.key(ImGuiKey_A, false);
    ui_.step();
    ui_.key(ImGuiMod_Ctrl, false);
    ui_.settle();
  }

  pmo::gui::Rgba px(int x, int y) const { return ui_.image().at(x, y); }
  bool write_png(const std::string& path) const { return ui_.write_png(path); }

 private:
  int w_;
  int h_;
  Theme theme_;
  FontSet fonts_;
  bool fonts_loaded_ = false;
  pmo::gui::Ui ui_;
};

inline bool rgba_eq(pmo::gui::Rgba a, pmo::ui::Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

inline bool rgba_near(pmo::gui::Rgba a, pmo::ui::Color b, int tol = 6) {
  return std::abs(int(a.r) - int(b.r)) <= tol && std::abs(int(a.g) - int(b.g)) <= tol &&
         std::abs(int(a.b) - int(b.b)) <= tol;
}

inline void check_px(const Harness& h, int x, int y, pmo::ui::Color want) {
  INFO("pixel " << x << "," << y);
  CHECK(rgba_eq(h.px(x, y), want));
}

inline void check_px(const pmo::gui::Ui& ui, int x, int y, pmo::ui::Color want) {
  INFO("pixel " << x << "," << y);
  CHECK(rgba_eq(ui.image().at(x, y), want));
}

inline void check_px_near(const Harness& h, int x, int y, pmo::ui::Color want, int tol = 8) {
  INFO("pixel " << x << "," << y << " near");
  CHECK(rgba_near(h.px(x, y), want, tol));
}

inline int count_color(const Harness& h, const Rect& area, pmo::ui::Color want) {
  int n = 0;
  for (int y = int(area.y0); y < int(area.y1); ++y)
    for (int x = int(area.x0); x < int(area.x1); ++x)
      if (rgba_eq(h.px(x, y), want)) ++n;
  return n;
}

inline void tap(Harness& h, ImGuiKey key) { h.key_tap(key); }

}
