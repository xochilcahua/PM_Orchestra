// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>

namespace t10test {

using pmo::gui::Rect;
using pmo::ui::Color;
using pmo::ui::FontSet;
using pmo::ui::Theme;
using pmo::ui::ThemeMode;

inline std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

inline std::string fixture_path(const char* name) { return std::string(PMO_FIXTURES_DIR) + "/" + name; }

inline void host_begin(int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigInputTextCursorBlink = false;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(float(width), float(height)));
  if (ImGui::GetFrameCount() < 4) ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##pmo_t10_host", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                   ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
}

inline void host_end() {
  ImGui::End();
  ImGui::PopStyleVar(2);
}

inline void fill_bg(const Theme& theme, int w, int h) {
  ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(float(w), float(h)),
                                            pmo::ui::to_u32(theme.colors().color.bg));
}

inline bool rgba_eq(pmo::gui::Rgba a, Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

class Harness {
 public:
  Harness(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
          std::string_view accent = "#C93B2B")
      : w_(width), h_(height), ui_(make_cfg(width, height, dpi)) {
    theme_.set_mode(mode);
    theme_.set_accent(accent);
  }

  pmo::gui::Ui& ui() { return ui_; }
  const pmo::gui::Ui& ui() const { return ui_; }
  Theme& theme() { return theme_; }
  const Theme& theme() const { return theme_; }
  FontSet& fonts() { return fonts_; }
  const FontSet& fonts() const { return fonts_; }
  int width() const { return w_; }
  int height() const { return h_; }
  Rect viewport() const { return Rect{0.0f, 0.0f, float(w_), float(h_)}; }

  void set_scene(std::function<void()> body) {
    ui_.set_scene([this, body = std::move(body)] {
      if (!fonts_loaded_) {
        fonts_ = pmo::ui::load_tad_fonts(ImGui::GetIO(), false);
        fonts_loaded_ = true;
      }
      theme_.apply_to_context(&fonts_);
      const float density =
          ImGui::GetIO().DisplayFramebufferScale.x > 0.0f ? ImGui::GetIO().DisplayFramebufferScale.x : 1.0f;
      ImGui::SetFontRasterizerDensity(density);
      host_begin(w_, h_);
      fill_bg(theme_, w_, h_);
      body();
      host_end();
    });
  }

  void settle() { ui_.settle(); }
  void step() { ui_.step(); }
  bool has(const std::string& name) const { return ui_.widgets().has(name); }
  Rect rect(const std::string& name) const { return ui_.widgets().rect(name); }
  void click(float x, float y) { ui_.click(x, y); }
  void click(const std::string& name) { ui_.click(name); }
  void move(float x, float y) {
    ui_.mouse_move(x, y);
    ui_.settle();
  }
  void drag(float x0, float y0, float x1, float y1, int frames = 10) {
    ui_.drag(x0, y0, x1, y1, frames);
  }
  void wheel(float x, float y, float dy) {
    move(x, y);
    ImGui::GetIO().AddMouseWheelEvent(0.0f, dy);
    settle();
  }
  void key_down(ImGuiKey key) {
    ui_.key(key, true);
    ui_.step();
  }
  void key_up(ImGuiKey key) {
    ui_.key(key, false);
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
  void shift_down() { key_down(ImGuiMod_Shift); }
  void shift_up() { key_up(ImGuiMod_Shift); }
  pmo::gui::Rgba px(int x, int y) const { return ui_.image().at(x, y); }
  bool write_png(const std::string& path) const { return ui_.write_png(path); }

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

inline void check_px(const Harness& h, int x, int y, Color want) {
  INFO("pixel " << x << "," << y);
  CHECK(rgba_eq(h.px(x, y), want));
}

inline int count_color(const Harness& h, const Rect& area, Color want) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(h.width(), int(std::ceil(area.x1)));
  const int y1 = std::min(h.height(), int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (rgba_eq(h.px(x, y), want)) ++n;
  return n;
}

inline bool inside(const Rect& inner, const Rect& outer) {
  return inner.x0 >= outer.x0 - 0.01f && inner.y0 >= outer.y0 - 0.01f && inner.x1 <= outer.x1 + 0.01f &&
         inner.y1 <= outer.y1 + 0.01f;
}

inline bool overlaps(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 && a.x1 > b.x0 && a.y0 < b.y1 && a.y1 > b.y0;
}

inline void check_rect_near(const Rect& actual, const Rect& want, float eps = 0.02f) {
  CHECK(actual.x0 == doctest::Approx(want.x0).epsilon(eps));
  CHECK(actual.y0 == doctest::Approx(want.y0).epsilon(eps));
  CHECK(actual.x1 == doctest::Approx(want.x1).epsilon(eps));
  CHECK(actual.y1 == doctest::Approx(want.y1).epsilon(eps));
}

inline void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

}
