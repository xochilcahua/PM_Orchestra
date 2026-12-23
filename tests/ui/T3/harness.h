// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace t3test {

using pmo::gui::Rect;
using pmo::gui::Rgba;
using pmo::ui::Color;
using pmo::ui::FontSet;
using pmo::ui::Theme;
using pmo::ui::ThemeMode;

inline float line_h(float size) { return size * 1.35f; }

inline float text_w(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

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

inline void check_px(const pmo::gui::Ui& ui, int x, int y, Rgba want) {
  INFO("pixel " << x << "," << y);
  CHECK(ui.image().at(x, y) == want);
}

inline void check_rect_near(const Rect& actual, const Rect& expected, float tol = 2.0f) {
  CHECK(std::abs(actual.x0 - expected.x0) <= tol);
  CHECK(std::abs(actual.y0 - expected.y0) <= tol);
  CHECK(std::abs(actual.x1 - expected.x1) <= tol);
  CHECK(std::abs(actual.y1 - expected.y1) <= tol);
}

inline void host_begin(int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigInputTextCursorBlink = false;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(float(width), float(height)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##pmo_t3_host", nullptr,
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
  Harness(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
          std::string_view accent = "#C93B2B")
      : w_(width), h_(height), ui_(make_cfg(width, height, dpi)) {
    theme_.set_mode(mode);
    theme_.set_accent(accent);
    theme_.set_scale_percent(100);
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
      io.ConfigInputTextCursorBlink = false;
      if (!fonts_loaded_) {
        fonts_ = pmo::ui::load_tad_fonts(io, false);
        fonts_loaded_ = true;
      }
      theme_.apply_to_context(&fonts_);
      const float density = io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
      ImGui::SetFontRasterizerDensity(density);
      body();
    });
  }

  void settle() { ui_.settle(); }
  bool has(const std::string& name) const { return ui_.widgets().has(name); }
  Rect rect(const std::string& name) const { return ui_.widgets().rect(name); }
  void click(const std::string& name) { ui_.click(name); }
  void click(float x, float y) { ui_.click(x, y); }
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

 private:
  static pmo::gui::UiConfig make_cfg(int width, int height, float dpi) {
    pmo::gui::UiConfig c;
    c.width = width;
    c.height = height;
    c.dpi_scale = dpi;
    return c;
  }
  int w_;
  int h_;
  Theme theme_;
  FontSet fonts_;
  bool fonts_loaded_ = false;
  pmo::gui::Ui ui_;
};

}
