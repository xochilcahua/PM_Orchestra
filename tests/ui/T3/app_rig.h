// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrome/app.h>
#include <patchbay/patch_editor.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "harness.h"

namespace t3test {

inline std::string source_path(const std::string& relative) { return std::string(PMO_SOURCE_DIR) + "/" + relative; }

inline std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

inline void spit(const std::string& path, const std::string& text) {
  std::filesystem::create_directories(std::filesystem::path(path).parent_path());
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f << text;
}

class AppRig {
 public:
  AppRig(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
         std::string_view accent = "#C93B2B")
      : w_(width), h_(height), ed_(pmo::Registry::global()), app_(ed_), ui_(make_cfg(width, height, dpi)) {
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
      app_.draw(theme_, fonts_, float(w_), float(h_), [this](const Rect& stage) {
        if (draw_bay) draw_bay(stage);
        if (app_.bay() == pmo::ui::chrome::Bay::Preset)
          app_.draw_file_controls({stage.x0 + 20.0f, stage.y0 + 14.0f, stage.x1 - 40.0f, stage.y0 + 44.0f}, theme_,
                                  fonts_);
      });
    });
  }

  void load_three(const char* name = "THREE") {
    const auto r = ed_.load(slurp(source_path("tests/ui/fixtures/three.json")));
    REQUIRE_MESSAGE(r.ok, r.error);
    pmo::Patch p = ed_.patch();
    if (name != nullptr && name[0] != '\0')
      p.name = name;
    ed_.replace_patch(p);
    app_.mark_saved();
  }

  pmo::ui::chrome::App& app() { return app_; }
  pmo::ui::PatchEditor& ed() { return ed_; }
  pmo::gui::Ui& ui() { return ui_; }
  const pmo::gui::Ui& ui() const { return ui_; }
  Theme& theme() { return theme_; }
  const Theme& theme() const { return theme_; }
  FontSet& fonts() { return fonts_; }
  const FontSet& fonts() const { return fonts_; }
  int width() const { return w_; }
  int height() const { return h_; }
  std::function<void(const Rect&)> draw_bay;

  void settle() { ui_.settle(); }
  bool has(const std::string& name) const { return ui_.widgets().has(name); }
  Rect rect(const std::string& name) const { return ui_.widgets().rect(name); }
  void click(const std::string& name) { ui_.click(name); }
  void click_file(const std::string& name) {
    const pmo::ui::chrome::Bay before = app_.bay();
    app_.select_bay(pmo::ui::chrome::Bay::Preset);
    settle();
    click(name);
    app_.select_bay(before);
    settle();
  }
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
  void set_path_and_type(const std::string& path) {
    app_.select_bay(pmo::ui::chrome::Bay::Preset);
    settle();
    click("file/path");
    type(path);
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
  pmo::ui::PatchEditor ed_;
  pmo::ui::chrome::App app_;
  pmo::gui::Ui ui_;
};

}
