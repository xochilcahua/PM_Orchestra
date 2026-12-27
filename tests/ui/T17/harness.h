// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <chrome/app.h>
#include <controlbay/controlbay.h>
#include <inspector/inspector.h>
#include <output_meter/output_meter.h>
#include <modetable/mode_table_editor.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <patchbay/patchbay.h>
#include <pmo/controllers.h>
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <tad/tokens.h>
#include <wavetable/wavetable_picker.h>

#include <v14_patchbay.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace t17test {

using pmo::gui::Rect;
using pmo::gui::Rgba;
using pmo::ui::Color;
using pmo::ui::FontSet;
using pmo::ui::Theme;
using pmo::ui::ThemeMode;

inline std::string slurp(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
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
  ImGui::Begin("##pmo_t17_host", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                   ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
}

inline void host_end() {
  ImGui::End();
  ImGui::PopStyleVar(2);
}

inline bool inside(const Rect& inner, const Rect& outer) {
  return inner.x0 >= outer.x0 - 0.01f && inner.y0 >= outer.y0 - 0.01f && inner.x1 <= outer.x1 + 0.01f &&
         inner.y1 <= outer.y1 + 0.01f;
}

inline bool overlaps(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 - 0.01f && a.x1 > b.x0 + 0.01f && a.y0 < b.y1 - 0.01f && a.y1 > b.y0 + 0.01f;
}

inline int menu_index(const std::vector<pmo::ui::MenuItem>& items, std::string_view label) {
  for (size_t i = 0; i < items.size(); ++i)
    if (items[i].label == label) return int(i);
  return -1;
}

inline bool rgba_eq(Rgba a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

inline Color blend(Color fg, Color bg, float alpha) {
  auto ch = [alpha](uint8_t f, uint8_t b) {
    return uint8_t(std::clamp(int(std::lround(float(f) * alpha + float(b) * (1.0f - alpha))), 0, 255));
  };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
}

class Harness {
 public:
  Harness(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
          std::string_view accent = "#C93B2B", bool rasterize = true)
      : w_(width), h_(height), ui_(make_cfg(width, height, dpi, mode, accent, rasterize)) {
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
  Rect viewport() const { return {0.0f, 0.0f, float(w_), float(h_)}; }

  void set_root_scene(std::function<void()> body) {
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
  void right_click(float x, float y) { ui_.right_click(x, y); }
  void move(float x, float y) {
    ui_.mouse_move(x, y);
    ui_.settle();
  }
  void wheel(float x, float y, float dy) {
    ui_.mouse_move(x, y);
    ImGui::GetIO().AddMouseWheelEvent(0.0f, dy);
    ui_.settle();
  }
  void drag(float x0, float y0, float x1, float y1, int frames = 10) {
    ui_.drag(x0, y0, x1, y1, frames);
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
  void chord(ImGuiKey modifier, ImGuiKey key) {
    press(modifier);
    press(key);
    release(key);
    release(modifier);
    settle();
  }
  void type(const std::string& text) {
    ui_.type_text(text);
    ui_.settle();
  }
  bool write_png(const std::string& path) const { return ui_.write_png(path); }

 private:
  static pmo::gui::UiConfig make_cfg(int width, int height, float dpi, ThemeMode mode, std::string_view accent,
                                     bool rasterize) {
    pmo::ui::Theme t;
    t.set_mode(mode);
    t.set_accent(accent);
    const pmo::ui::Color bg = t.colors().color.bg;
    pmo::gui::UiConfig cfg;
    cfg.width = width;
    cfg.height = height;
    cfg.dpi_scale = dpi;
    cfg.clear = {bg.r, bg.g, bg.b, bg.a};
    cfg.rasterize = rasterize;
    return cfg;
  }

  int w_;
  int h_;
  Theme theme_;
  FontSet fonts_;
  bool fonts_loaded_ = false;
  pmo::gui::Ui ui_;
};

class WindowRig {
 public:
  explicit WindowRig(int width = 800, int height = 500, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
                     std::string_view accent = "#C93B2B", std::size_t history_limit = 60, bool rasterize = true,
                     pmo::ui::AudioMidiHost* audio_midi = nullptr,
                     pmo::ui::HostMode host = pmo::ui::HostMode::Plugin)
      : width_(width),
        height_(height),
        h_(width, height, dpi, mode, accent, rasterize),
        ed_(pmo::Registry::global()),
        modetable_(ed_),
        wavetable_(ed_),
        app_(ed_),
        v14_(ed_, h_.theme(), h_.fonts(), modetable_, wavetable_, app_, 
             audio_midi != nullptr ? pmo::ui::HostMode::Standalone : host, audio_midi,
             history_limit),
        control_(ed_, h_.theme(), h_.fonts(), &feed_, &controllers_) {
    pmo::ensure_builtin_modules();
    v14_.attach_controlbay(control_);
    v14_.bay().set_graphics_budget(1e9);
    h_.set_root_scene([this] {
      app_.draw(h_.theme(), h_.fonts(), float(width_), float(height_),
                [this](const Rect& stage) { v14_.draw(stage, h_.viewport()); });
      v14_.handle_shortcuts();
      v14_.draw_editors();
    });
    h_.settle();
  }

  bool load_fixture(const char* name) { return load_text(slurp(fixture_path(name))); }

  bool load_text(std::string_view text) {
    const pmo::LoadResult result = ed_.load(text);
    if (!result.ok) return false;
    v14_.bay().set_view({0.0f, 0.0f, 1.0f});
    v14_.history().clear();
    app_.mark_saved();
    h_.settle();
    app_.mark_saved();
    return true;
  }

  Harness& h() { return h_; }
  const Harness& h() const { return h_; }
  pmo::ui::PatchEditor& ed() { return ed_; }
  const pmo::ui::PatchEditor& ed() const { return ed_; }
  pmo::ui::PatchHistory& history() { return v14_.history(); }
  pmo::ui::PatchBay& bay() { return v14_.bay(); }
  pmo::ui::PatchCommands& commands() { return v14_.commands(); }
  pmo::ui::InspectorPanel& inspector() { return v14_.inspector(); }
  pmo::ui::chrome::App& app() { return app_; }
  const pmo::ui::chrome::App& app() const { return app_; }
  pmo::ui::ControlBayView& control() { return control_; }
  const pmo::ui::ControlBayView& control() const { return control_; }
  pmo::gui::V14PatchBay& v14() { return v14_; }
  pmo::ui::ModeTableEditor& modetable() { return modetable_; }
  pmo::ui::WavetablePicker& wavetable() { return wavetable_; }
  pmo::LiveControllers& controllers() { return controllers_; }
  pmo::ui::MeterFeed& feed() { return feed_; }
  pmo::gui::Ui& ui() { return h_.ui(); }
  const pmo::gui::Ui& ui() const { return h_.ui(); }
  int width() const { return width_; }
  int height() const { return height_; }
  std::string saved() const { return ed_.save(); }
  Rect box_rect(uint32_t id) const { return h_.rect("patchbay/box/" + std::to_string(id)); }

  void tap(ImGuiKey key) { h_.tap(key); }
  void press(ImGuiKey key) { h_.press(key); }
  void release(ImGuiKey key) { h_.release(key); }
  void chord(ImGuiKey modifier, ImGuiKey key) { h_.chord(modifier, key); }
  void type(const std::string& text) { h_.type(text); }
  void move(float x, float y) { h_.move(x, y); }
  void wheel(float x, float y, float dy) { h_.wheel(x, y, dy); }
  void click(const std::string& name) { h_.click(name); }
  void click_file(const std::string& name) {
    const pmo::ui::chrome::Bay before = app_.bay();
    app_.select_bay(pmo::ui::chrome::Bay::Preset);
    settle();
    click(name);
    app_.select_bay(before);
    settle();
  }
  void click(float x, float y) { h_.click(x, y); }
  void right_click(float x, float y) { h_.right_click(x, y); }
  void drag(float x0, float y0, float x1, float y1, int frames = 10) { h_.drag(x0, y0, x1, y1, frames); }
  void settle() {
    v14_.take_file_answers();
    h_.settle();
  }
  void step() { h_.step(); }
  bool has(const std::string& name) const { return h_.has(name); }
  Rect rect(const std::string& name) const { return h_.rect(name); }
  Rgba px(int x, int y) const { return h_.ui().image().at(x, y); }

  void select_module(uint32_t id) {
    bay().set_selected_modules({id});
    bay().set_selected_cable(-1);
    h_.settle();
  }

  void fit() {
    bay().fit_view();
    h_.settle();
  }

 private:
  int width_;
  int height_;
  Harness h_;
  pmo::ui::PatchEditor ed_;
  pmo::ui::ModeTableEditor modetable_;
  pmo::ui::WavetablePicker wavetable_;
  pmo::ui::chrome::App app_;
  pmo::gui::V14PatchBay v14_;
  pmo::LiveControllers controllers_;
  pmo::ui::MeterFeed feed_;
  pmo::ui::ControlBayView control_;
};

}
