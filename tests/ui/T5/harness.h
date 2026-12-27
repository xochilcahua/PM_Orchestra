// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <inspector/inspector.h>
#include <patchbay/cables.h>
#include <patchbay/cable_layer.h>
#include <patchbay/patch_editor.h>
#include <patchbay/patchbay.h>
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace t5test {

using pmo::gui::Rect;
using pmo::ui::CanvasPoint;
using pmo::ui::Color;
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
  ImGui::Begin("##pmo_t5_host", nullptr,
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

inline std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

class Harness {
 public:
  Harness(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
          std::string_view accent = "#C93B2B")
      : w_(width), h_(height), ui_(make_cfg(width, height, dpi, mode, accent)) {
    theme_.set_mode(mode);
    theme_.set_accent(accent);
  }

  pmo::gui::Ui& ui() { return ui_; }
  const pmo::gui::Ui& ui() const { return ui_; }
  Theme& theme() { return theme_; }
  FontSet& fonts() { return fonts_; }
  int width() const { return w_; }
  int height() const { return h_; }

  void set_scene(std::function<void()> body) {
    ui_.set_scene([this, body = std::move(body)] {
      if (!fonts_loaded_) {
        fonts_ = pmo::ui::load_tad_fonts(ImGui::GetIO(), false);
        fonts_loaded_ = true;
      }
      theme_.apply_to_context(&fonts_);
      const float density = ImGui::GetIO().DisplayFramebufferScale.x > 0.0f
                                ? ImGui::GetIO().DisplayFramebufferScale.x
                                : 1.0f;
      ImGui::SetFontRasterizerDensity(density);
      host_begin(w_, h_);
      body();
      host_end();
    });
  }

  void step() { ui_.step(); }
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

  void press(ImGuiKey key) {
    ui_.key(key, true);
    ui_.step();
  }

  void release(ImGuiKey key) {
    ui_.key(key, false);
    ui_.step();
  }

  void tap(ImGuiKey key) {
    press(key);
    release(key);
    settle();
  }

  void type_text(const std::string& text) {
    ui_.type_text(text);
    ui_.settle();
  }

  void submit_text(const std::string& text) {
    type_text(text);
    press(ImGuiKey_Enter);
    release(ImGuiKey_Enter);
    settle();
  }

  void wheel(float x, float y, float dx, float dy) {
    move(x, y);
    ImGui::GetIO().AddMouseWheelEvent(dx, dy);
    settle();
  }

  void drag(float x0, float y0, float x1, float y1, int button = 0, int frames = 10) {
    ui_.mouse_move(x0, y0);
    ui_.settle();
    ui_.mouse_button(button, true);
    ui_.step();
    for (int i = 1; i <= frames; ++i) {
      const float t = float(i) / float(frames);
      ui_.mouse_move(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
      ui_.step();
    }
    ui_.mouse_button(button, false);
    ui_.step();
    ui_.mouse_move(x1 + 1.0f, y1);
    ui_.settle();
  }

  void double_click(float x, float y) {
    click(x, y);
    click(x, y);
  }

  pmo::gui::Rgba px(int x, int y) const { return ui_.image().at(x, y); }
  bool write_png(const std::string& path) const { return ui_.write_png(path); }

 private:
  static pmo::gui::UiConfig make_cfg(int width, int height, float dpi, ThemeMode mode, std::string_view accent) {
    pmo::ui::Theme t;
    t.set_mode(mode);
    t.set_accent(accent);
    const pmo::ui::Color bg = t.colors().color.bg;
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
  pmo::gui::Ui ui_;
};

class Rig {
 public:
  explicit Rig(int width = 800, int height = 500, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
               std::string_view accent = "#C93B2B")
      : h_(width, height, dpi, mode, accent), ed_(pmo::Registry::global()), bay_(ed_, h_.theme(), h_.fonts()) {
    pmo::ensure_builtin_modules();
    bay_.set_graphics_budget(1e9);
    h_.set_scene([this, width, height] { bay_.draw("patchbay", Rect{0.0f, 0.0f, float(width), float(height)}); });
    h_.settle();
  }

  Harness& h() { return h_; }
  pmo::ui::PatchEditor& ed() { return ed_; }
  const pmo::ui::PatchEditor& ed() const { return ed_; }
  pmo::ui::PatchBay& bay() { return bay_; }
  const pmo::ui::PatchBay& bay() const { return bay_; }

  bool load_fixture(const char* name) {
    const std::string text = slurp(fixture_path(name));
    if (text.empty()) return false;
    const bool ok = ed_.load(text).ok;
    bay_.clear_selection();
    bay_.set_selected_cable(-1);
    bay_.set_view({0.0f, 0.0f, 1.0f});
    h_.settle();
    return ok;
  }

  void fit() {
    bay_.fit_view();
    h_.settle();
  }

  void reset_view() {
    bay_.reset_view();
    h_.settle();
  }

  CanvasPoint port_screen(uint32_t module, pmo::ui::PortKind kind, std::string_view port) {
    return bay_.port_center_screen(module, kind, port);
  }

 private:
  Harness h_;
  pmo::ui::PatchEditor ed_;
  pmo::ui::PatchBay bay_;
};

class AmountRig {
 public:
  explicit AmountRig(int width = 800, int height = 500)
      : h_(width, height), ed_(pmo::Registry::global()), panel_(ed_) {
    pmo::ensure_builtin_modules();
    panel_.state().bay = pmo::ui::InspectorBay::Patch;
    h_.set_scene([this, width, height] {
      panel_.draw_content(Rect{0.0f, 0.0f, float(width), float(height)}, h_.theme(), h_.fonts());
    });
    h_.settle();
  }

  Harness& h() { return h_; }
  pmo::ui::PatchEditor& ed() { return ed_; }
  pmo::ui::InspectorPanel& panel() { return panel_; }

  bool load_fixture(const char* name) {
    const std::string text = slurp(fixture_path(name));
    if (text.empty()) return false;
    const bool ok = ed_.load(text).ok;
    h_.settle();
    return ok;
  }

 private:
  Harness h_;
  pmo::ui::PatchEditor ed_;
  pmo::ui::InspectorPanel panel_;
};

inline bool rgba_eq(pmo::gui::Rgba a, Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

inline bool rgba_near(pmo::gui::Rgba a, Color b, int tol = 6) {
  return std::abs(int(a.r) - int(b.r)) <= tol && std::abs(int(a.g) - int(b.g)) <= tol &&
         std::abs(int(a.b) - int(b.b)) <= tol;
}

inline void check_px(const Harness& h, int x, int y, Color want) {
  INFO("pixel " << x << "," << y);
  CHECK(rgba_eq(h.px(x, y), want));
}

inline int count_near(const Harness& h, const Rect& area, Color c, int tol = 6) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(h.width(), int(std::ceil(area.x1)));
  const int y1 = std::min(h.height(), int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (rgba_near(h.px(x, y), c, tol)) ++n;
  return n;
}

inline int count_exact(const Harness& h, const Rect& area, Color c) {
  int n = 0;
  const int x0 = std::max(0, int(std::floor(area.x0)));
  const int y0 = std::max(0, int(std::floor(area.y0)));
  const int x1 = std::min(h.width(), int(std::ceil(area.x1)));
  const int y1 = std::min(h.height(), int(std::ceil(area.y1)));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (rgba_eq(h.px(x, y), c)) ++n;
  return n;
}

inline bool inside(const Rect& inner, const Rect& outer) {
  return inner.x0 >= outer.x0 - 0.01f && inner.y0 >= outer.y0 - 0.01f && inner.x1 <= outer.x1 + 0.01f &&
         inner.y1 <= outer.y1 + 0.01f;
}

inline bool overlaps(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 - 0.01f && a.x1 > b.x0 + 0.01f && a.y0 < b.y1 - 0.01f && a.y1 > b.y0 + 0.01f;
}

inline Rect cableroute_bounds(const std::vector<CanvasPoint>& pts) {
  Rect r{pts.front().x, pts.front().y, pts.front().x, pts.front().y};
  for (const CanvasPoint& p : pts) {
    r.x0 = std::min(r.x0, p.x);
    r.y0 = std::min(r.y0, p.y);
    r.x1 = std::max(r.x1, p.x);
    r.y1 = std::max(r.y1, p.y);
  }
  return r;
}

inline void translate_box(pmo::ui::CanvasBox& box, float dx, float dy) {
  box.world.x0 += dx;
  box.world.x1 += dx;
  box.world.y0 += dy;
  box.world.y1 += dy;
  auto shift = [&](std::vector<pmo::ui::CanvasPort>& ports) {
    for (pmo::ui::CanvasPort& p : ports) {
      p.center.x += dx;
      p.center.y += dy;
      p.pin.x0 += dx;
      p.pin.x1 += dx;
      p.pin.y0 += dy;
      p.pin.y1 += dy;
    }
  };
  shift(box.inlets);
  shift(box.outlets);
  shift(box.parameters);
}

}
