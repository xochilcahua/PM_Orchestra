// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <chrome/app.h>
#include <controlbay/controlbay.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <inspector/inspector.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/history_bindings.h>
#include <patchbay/patch_editor.h>
#include <patchbay/patchbay.h>
#include <patchbay/shortcuts.h>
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
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace t6btest {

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

inline void host_begin(int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigInputTextCursorBlink = false;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(float(width), float(height)));
  if (ImGui::GetFrameCount() < 4) ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##pmo_t6b_host", nullptr,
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
  Rect viewport() const { return {0.0f, 0.0f, float(w_), float(h_)}; }

  void set_scene(std::function<void()> body) {
    ui_.set_scene([this, body = std::move(body)] {
      root_prepare();
      host_begin(w_, h_);
      body();
      host_end();
    });
  }

  void set_root_scene(std::function<void()> body) {
    ui_.set_scene([this, body = std::move(body)] {
      root_prepare();
      body();
    });
  }

  void root_prepare() {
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
  }

  void step() { ui_.step(); }
  void settle() { ui_.settle(); }
  bool has(const std::string& name) const { return ui_.widgets().has(name); }
  Rect rect(const std::string& name) const { return ui_.widgets().rect(name); }
  std::vector<std::string> names() const { return ui_.widgets().names(); }
  void click(const std::string& name) { ui_.click(name); }
  void click(float x, float y) { ui_.click(x, y); }
  void right_click(float x, float y) { ui_.right_click(x, y); }
  void right_click(const std::string& name) { ui_.right_click(name); }
  void move(float x, float y) {
    ui_.mouse_move(x, y);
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

class WindowRig {
 public:
  explicit WindowRig(int width = 800, int height = 500, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
                     std::string_view accent = "#C93B2B")
      : width_(width),
        height_(height),
        h_(width, height, dpi, mode, accent),
        ed_(pmo::Registry::global()),
        history_(ed_),
        bay_(ed_, h_.theme(), h_.fonts()),
        commands_(ed_, history_, &bay_),
        app_(ed_),
        inspector_(ed_),
        view_(ed_, h_.theme(), h_.fonts()),
        settings_binding_(ed_, &history_) {
    pmo::ensure_builtin_modules();
    app_.set_history(&history_);
    bay_.set_history(&history_);
    bay_.set_commands(&commands_);
    bay_.set_on_open_editor([this](uint32_t id) { open_editor(id); });
    commands_.set_on_toast([this](std::string_view text) { app_.show_toast(text); });
    inspector_.set_history(&history_);
    inspector_.hooks().open_editor = [this](uint32_t id) { open_editor(id); };
    inspector_.hooks().toast = [this](std::string_view text) { app_.show_toast(text); };
    inspector_.hooks().error = [this](std::string_view text) { app_.show_toast(text, pmo::ui::chrome::ToastKind::Error); };
    inspector_.hooks().draw_patch_tab = [this](const Rect& rect) -> float {
      return settings_binding_
          .draw("inspector/patch_settings", rect, h_.viewport(), patch_settings_state_, h_.theme(), h_.fonts())
          .height;
    };
    view_.set_history(&history_);
    app_.set_inspector_content([this] { return inspector_.content(h_.theme(), h_.fonts()); });
    shortcut_context_.editor = &ed_;
    shortcut_context_.history = &history_;
    shortcut_context_.commands = &commands_;
    shortcut_context_.bay = &bay_;
    shortcut_context_.editor_open = [this] { return editor_open_; };
    shortcut_context_.close_editor = [this] {
      editor_open_ = false;
      editor_module_ = 0;
    };
    shortcut_context_.open_editor = [this](uint32_t id) { open_editor(id); };
    shortcut_context_.switch_bay = [this](int bay) { app_.select_bay(pmo::ui::chrome::Bay(bay)); };
    shortcut_context_.status = [this](std::string_view text) { app_.show_toast(text); };
    bay_.set_graphics_budget(1e9);
    h_.set_root_scene([this] {
      sync();
      shortcut_context_.patch_bay_active = app_.bay() == pmo::ui::chrome::Bay::Patch;
      app_.draw(h_.theme(), h_.fonts(), float(width_), float(height_), [this](const Rect& stage) {
        if (app_.bay() == pmo::ui::chrome::Bay::Control) {
          view_.draw("controlbay", stage, h_.viewport(), app_.inspector_open());
        } else if (app_.bay() == pmo::ui::chrome::Bay::Patch) {
          bay_.draw("patchbay", stage);
        } else {
          app_.draw_file_controls({stage.x0 + 20.0f, stage.y0 + 14.0f, stage.x1 - 40.0f, stage.y0 + 44.0f}, h_.theme(),
                                  h_.fonts());
        }
      });
      pmo::ui::handle_patch_shortcuts(shortcut_context_);
    });
    h_.settle();
  }

  bool load_fixture(const char* name) {
    const std::string text = slurp(fixture_path(name));
    if (text.empty()) return false;
    return load_text(text);
  }

  bool load_text(std::string_view text) {
    const pmo::LoadResult result = ed_.load(text);
    if (!result.ok) return false;
    bay_.set_view({0.0f, 0.0f, 1.0f});
    history_.clear();
    app_.mark_saved();
    h_.settle();
    app_.mark_saved();
    return true;
  }

  Harness& h() { return h_; }
  const Harness& h() const { return h_; }
  pmo::ui::PatchEditor& ed() { return ed_; }
  pmo::ui::PatchHistory& history() { return history_; }
  pmo::ui::PatchBay& bay() { return bay_; }
  const pmo::ui::PatchBay& bay() const { return bay_; }
  pmo::ui::PatchCommands& commands() { return commands_; }
  pmo::ui::chrome::App& app() { return app_; }
  pmo::ui::InspectorPanel& inspector() { return inspector_; }
  pmo::ui::ControlBayView& control() { return view_; }
  pmo::ui::PatchSettingsPanelState& patch_settings_state() { return patch_settings_state_; }
  const pmo::ui::PatchSettingsPanelState& patch_settings_state() const { return patch_settings_state_; }
  pmo::ui::PatchShortcutContext& shortcut_context() { return shortcut_context_; }
  bool editor_open() const { return editor_open_; }
  uint32_t editor_module() const { return editor_module_; }
  const std::vector<uint32_t>& editor_opens() const { return editor_opens_; }
  std::string saved() const { return ed_.save(); }
  int width() const { return width_; }
  int height() const { return height_; }
  Rect box_rect(uint32_t id) const { return h_.rect("patchbay/box/" + std::to_string(id)); }
  pmo::ui::CanvasPoint port_point(uint32_t module, pmo::ui::PortKind kind, std::string_view port) const {
    return bay_.port_center_screen(module, kind, port);
  }
  void open_editor(uint32_t id) {
    editor_open_ = true;
    editor_module_ = id;
    editor_opens_.push_back(id);
  }

  void tap(ImGuiKey key) { h_.tap(key); }
  void press(ImGuiKey key) { h_.press(key); }
  void release(ImGuiKey key) { h_.release(key); }
  void chord(ImGuiKey modifier, ImGuiKey key) { h_.chord(modifier, key); }
  void type(const std::string& text) { h_.type(text); }
  void move(float x, float y) { h_.move(x, y); }
  void click(const std::string& name) { h_.click(name); }
  void click_file(const std::string& name) {
    const pmo::ui::chrome::Bay before = app_.bay();
    app_.select_bay(pmo::ui::chrome::Bay::Preset);
    h_.settle();
    click(name);
    app_.select_bay(before);
    h_.settle();
  }
  void click(float x, float y) { h_.click(x, y); }
  void right_click(float x, float y) { h_.right_click(x, y); }

  void select_module(uint32_t id) {
    bay_.set_selected_modules({id});
    bay_.set_selected_cable(-1);
    h_.settle();
  }

  void fit() {
    bay_.fit_view();
    h_.settle();
  }

  void sync() {
    const bool control = app_.bay() == pmo::ui::chrome::Bay::Control;
    inspector_.state().bay = control ? pmo::ui::InspectorBay::Control : pmo::ui::InspectorBay::Patch;
    if (control) {
      inspector_.state().selected_modules.clear();
      inspector_.state().selected_cable = -1;
    } else {
      inspector_.state().selected_modules = bay_.selected_modules();
      inspector_.state().selected_cable = bay_.selected_cable();
    }
    if (editor_open_) inspector_.state().open_editor_module = editor_module_;
    else inspector_.state().open_editor_module = 0;
  }

 private:
  int width_;
  int height_;
  Harness h_;
  pmo::ui::PatchEditor ed_;
  pmo::ui::PatchHistory history_;
  pmo::ui::PatchBay bay_;
  pmo::ui::PatchCommands commands_;
  pmo::ui::chrome::App app_;
  pmo::ui::InspectorPanel inspector_;
  pmo::ui::ControlBayView view_;
  pmo::ui::PatchSettingsBinding settings_binding_;
  pmo::ui::PatchSettingsPanelState patch_settings_state_;
  pmo::ui::PatchShortcutContext shortcut_context_;
  bool editor_open_ = false;
  uint32_t editor_module_ = 0;
  std::vector<uint32_t> editor_opens_;
};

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

inline pmo::ui::CanvasPoint cable_click_point(const WindowRig& rig, size_t index) {
  const std::vector<pmo::ui::CanvasPoint> pts = rig.bay().cable_points_screen(index);
  REQUIRE(pts.size() >= 2);
  for (size_t i = 1; i < pts.size(); ++i) {
    const pmo::ui::CanvasPoint mid{0.5f * (pts[i].x + pts[i - 1].x), 0.5f * (pts[i].y + pts[i - 1].y)};
    if (mid.x > 30.0f && mid.x < float(rig.width()) - 30.0f && mid.y > 70.0f &&
        mid.y < float(rig.height()) - 30.0f) {
      if (rig.bay().hit_test(mid).kind == pmo::ui::HitKind::Background) return mid;
    }
  }
  FAIL("no cable point outside boxes");
  return {0.0f, 0.0f};
}

}
