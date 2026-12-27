// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/patchbay.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace t6atest {

using pmo::gui::Rect;
using pmo::ui::Color;
using pmo::ui::FontSet;
using pmo::ui::Theme;
using pmo::ui::ThemeMode;

inline std::string slurp(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

inline std::string fixture_path(const char* name) { return std::string(PMO_FIXTURES_DIR) + "/" + name; }

inline std::string upper(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

inline void host_begin(int width, int height) {
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(float(width), float(height)));
  if (ImGui::GetFrameCount() < 4) ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##pmo_t6a_host", nullptr,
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
      : w_(width), h_(height), ui_(make_cfg(width, height, dpi, mode, accent)) {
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

class CommandRig {
 public:
  explicit CommandRig(int width = 800, int height = 500, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
                      std::string_view accent = "#C93B2B")
      : width_(width),
        height_(height),
        h_(width, height, dpi, mode, accent),
        ed_(pmo::Registry::global()),
        bay_(ed_, h_.theme(), h_.fonts()),
        history_(ed_),
        commands_(ed_, history_, &bay_) {
    pmo::ensure_builtin_modules();
    commands_.set_on_toast([this](std::string_view text) { toasts.emplace_back(text); });
    ed_.on_edit = [this](const pmo::ui::Edit& event) { edit_log.push_back(event); };
    bay_.set_graphics_budget(1e9);
    h_.set_scene([this] { bay_.draw("patchbay", Rect{0.0f, 0.0f, float(width_), float(height_)}); });
    h_.settle();
  }

  bool load_fixture(const char* name) {
    const std::string text = slurp(fixture_path(name));
    if (text.empty()) return false;
    const bool ok = ed_.load(text).ok;
    bay_.set_view({0.0f, 0.0f, 1.0f});
    h_.settle();
    return ok;
  }

  void load_text(std::string_view text) {
    const auto result = ed_.load(text);
    REQUIRE_MESSAGE(result.ok, result.error);
    bay_.set_view({0.0f, 0.0f, 1.0f});
    h_.settle();
  }

  Harness& h() { return h_; }
  pmo::ui::PatchEditor& ed() { return ed_; }
  pmo::ui::PatchBay& bay() { return bay_; }
  pmo::ui::PatchHistory& history() { return history_; }
  pmo::ui::PatchCommands& commands() { return commands_; }
  const std::vector<std::string>& sent_toasts() const { return toasts; }
  std::vector<pmo::ui::Edit>& edits() { return edit_log; }

  std::string saved() const { return ed_.save(); }

  Rect box_rect(uint32_t id) const { return h_.rect("patchbay/box/" + std::to_string(id)); }

 private:
  int width_;
  int height_;
  Harness h_;
  pmo::ui::PatchEditor ed_;
  pmo::ui::PatchBay bay_;
  pmo::ui::PatchHistory history_;
  pmo::ui::PatchCommands commands_;
  std::vector<std::string> toasts;
  std::vector<pmo::ui::Edit> edit_log;
};

inline bool inside(const Rect& inner, const Rect& outer) {
  return inner.x0 >= outer.x0 - 0.01f && inner.y0 >= outer.y0 - 0.01f && inner.x1 <= outer.x1 + 0.01f &&
         inner.y1 <= outer.y1 + 0.01f;
}

inline bool overlaps(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 - 0.01f && a.x1 > b.x0 + 0.01f && a.y0 < b.y1 - 0.01f && a.y1 > b.y0 + 0.01f;
}
}
