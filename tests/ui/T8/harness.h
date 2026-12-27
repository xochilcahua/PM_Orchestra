// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <cmath>
#include <functional>
#include <string>
#include <string_view>

namespace t8test {

using Rect = pmo::gui::Rect;

inline bool near(float a, float b, float eps = 0.75f) { return std::fabs(a - b) <= eps; }

inline void host_begin(int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigInputTextCursorBlink = false;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(float(width), float(height)));
  if (ImGui::GetFrameCount() < 4) ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##pmo_t8_host", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                   ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
}

inline void host_end() {
  ImGui::End();
  ImGui::PopStyleVar(2);
}

class Harness {
 public:
  Harness(int width, int height, pmo::ui::ThemeMode mode = pmo::ui::ThemeMode::Light,
          std::string_view accent = "#C93B2B", int scale = 100, float dpi = 1.0f)
      : w_(width), h_(height), ui_(make_cfg(width, height, mode, accent, dpi)) {
    theme_.set_mode(mode);
    theme_.set_accent(accent);
    theme_.set_scale_percent(scale);
  }

  pmo::gui::Ui& ui() { return ui_; }
  const pmo::gui::Ui& ui() const { return ui_; }
  pmo::ui::Theme& theme() { return theme_; }
  const pmo::ui::Theme& theme() const { return theme_; }
  pmo::ui::FontSet& fonts() { return fonts_; }
  const pmo::ui::FontSet& fonts() const { return fonts_; }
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
  void drag(float x0, float y0, float x1, float y1) { ui_.drag(x0, y0, x1, y1); }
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
  static pmo::gui::UiConfig make_cfg(int width, int height, pmo::ui::ThemeMode mode, std::string_view accent,
                                     float dpi) {
    const pmo::ui::ResolvedColors colors = pmo::ui::resolve_colors(mode, accent);
    pmo::gui::UiConfig cfg;
    cfg.width = width;
    cfg.height = height;
    cfg.dpi_scale = dpi;
    cfg.clear = {colors.color.bg.r, colors.color.bg.g, colors.color.bg.b, colors.color.bg.a};
    return cfg;
  }

  int w_;
  int h_;
  pmo::ui::Theme theme_;
  pmo::ui::FontSet fonts_;
  bool fonts_loaded_ = false;
  pmo::gui::Ui ui_;
};

inline bool rgba_eq(pmo::gui::Rgba a, pmo::ui::Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

inline int count_color(const pmo::gui::Image& img, const Rect& area, pmo::ui::Color want, int tol = 6) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(img.width, int(std::ceil(area.x1)));
  const int y1 = std::min(img.height, int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const pmo::gui::Rgba p = img.at(x, y);
      if (std::abs(int(p.r) - int(want.r)) <= tol && std::abs(int(p.g) - int(want.g)) <= tol &&
          std::abs(int(p.b) - int(want.b)) <= tol)
        ++n;
    }
  return n;
}

inline void check_px(const Harness& h, int x, int y, pmo::ui::Color want) {
  INFO("pixel " << x << "," << y);
  CHECK(rgba_eq(h.px(x, y), want));
}

inline pmo::ui::Color fade(pmo::ui::Color fg, pmo::ui::Color bg, float alpha) {
  auto ch = [alpha](uint8_t f, uint8_t b) {
    return uint8_t(std::clamp(int(std::lround(float(f) * alpha + float(b) * (1.0f - alpha))), 0, 255));
  };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
}

}
