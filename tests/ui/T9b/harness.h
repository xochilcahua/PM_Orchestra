// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>
#include <chrome/app.h>
#include <controlbay/controlbay.h>
#include <controlbay/deck.h>
#include <controlbay/layouts.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <inspector/expose.h>
#include <output_meter/output_meter.h>
#include <patchbay/patch_editor.h>
#include <pmo/controllers.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace t9btest {

using pmo::gui::Rect;
using pmo::gui::Rgba;
using pmo::ui::ControlBayLayout;
using pmo::ui::ControlBayLayoutKind;
using pmo::ui::ControlBayView;
using pmo::ui::MeterFeed;
using pmo::ui::PerformanceDeckState;
using pmo::ui::Theme;
using pmo::ui::ThemeMode;
using pmo::ControlWidget;
using pmo::ui::FontSet;

inline std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

inline bool rgba_eq(Rgba a, pmo::ui::Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

class Harness {
 public:
  Harness(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
          std::string_view accent = "#C93B2B")
      : w_(width), h_(height), ui_(make_cfg(width, height, dpi, mode, accent)) {
    pmo::ensure_builtin_modules();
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
      begin_host();
      body();
      end_host();
    });
  }

  void settle() { ui_.settle(); }
  void step() { ui_.step(); }
  bool has(const std::string& name) const { return ui_.widgets().has(name); }
  Rect rect(const std::string& name) const { return ui_.widgets().rect(name); }
  std::vector<std::string> names() const { return ui_.widgets().names(); }
  void click(const std::string& name) { ui_.click(name); }
  void click(float x, float y) { ui_.click(x, y); }
  void move(float x, float y) {
    ui_.mouse_move(x, y);
    ui_.settle();
  }
  void drag(float x0, float y0, float x1, float y1, int frames = 10) {
    ui_.mouse_move(x0, y0);
    ui_.settle();
    ui_.mouse_button(0, true);
    ui_.step();
    for (int i = 1; i <= frames; ++i) {
      const float t = float(i) / float(frames);
      ui_.mouse_move(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
      ui_.step();
    }
    ui_.mouse_button(0, false);
    ui_.step();
    ui_.mouse_move(x1, y1);
    ui_.settle();
  }
  void wheel(float x, float y, float dy) {
    move(x, y);
    ImGui::GetIO().AddMouseWheelEvent(0.0f, dy);
    settle();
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
  void focus_lost() {
    ImGui::GetIO().AddFocusEvent(false);
    ui_.step();
  }
  void focus_gained() {
    ImGui::GetIO().AddFocusEvent(true);
    ui_.step();
  }
  Rgba px(int x, int y) const { return ui_.image().at(x, y); }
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

  void begin_host() {
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigInputTextCursorBlink = false;
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(float(w_), float(h_)));
    if (ImGui::GetFrameCount() < 4) ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##pmo_t9b_host", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
  }

  void end_host() {
    ImGui::End();
    ImGui::PopStyleVar(2);
  }

  int w_;
  int h_;
  Theme theme_;
  FontSet fonts_;
  bool fonts_loaded_ = false;
  pmo::gui::Ui ui_;
};

inline uint32_t add_real_module(pmo::ui::PatchEditor& ed, const char* type, const char* label = nullptr) {
  const uint32_t id = ed.add_module(type, 40.0, 40.0);
  REQUIRE_MESSAGE(id != 0, "real Module type " << type << " is not registered");
  if (label != nullptr && *label != '\0') {
    pmo::Patch p = ed.patch();
    for (pmo::PatchModule& m : p.modules)
      if (m.id == id) m.label = std::string(label);
    ed.replace_patch(p);
  }
  return id;
}

inline uint32_t add_audio_out(pmo::ui::PatchEditor& ed) { return add_real_module(ed, "audio_out"); }

inline uint32_t find_audio_out(const pmo::ui::PatchEditor& ed, const pmo::ModuleInfo* info = nullptr) {
  for (const pmo::PatchModule& m : ed.patch().modules) {
    const pmo::ModuleInfo* mi = info != nullptr ? info : ed.info_of(m.id);
    if (mi != nullptr && std::string_view(mi->type) == "audio_out") return m.id;
  }
  return 0;
}

inline void set_patch_name(pmo::ui::PatchEditor& ed, std::string name) {
  pmo::Patch p = ed.patch();
  p.name = std::move(name);
  ed.replace_patch(p);
}

inline int expose_param(pmo::ui::PatchEditor& ed, uint32_t module, const char* param) {
  const int slot = ed.expose(module, param);
  REQUIRE_MESSAGE(slot >= 0, "real Parameter " << param << " could not be exposed: " << ed.message());
  return slot;
}

inline int expose_param_index(pmo::ui::PatchEditor& ed, uint32_t module, size_t index) {
  const pmo::ModuleInfo* info = ed.info_of(module);
  REQUIRE(info != nullptr);
  REQUIRE(index < info->params.size());
  return expose_param(ed, module, info->params[index].id);
}

inline void expose_first_n(pmo::ui::PatchEditor& ed, uint32_t module, int n) {
  const pmo::ModuleInfo* info = ed.info_of(module);
  REQUIRE(info != nullptr);
  REQUIRE(int(info->params.size()) >= n);
  for (int i = 0; i < n; ++i) expose_param_index(ed, module, size_t(i));
}

inline void group_control(pmo::ui::PatchEditor& ed, int slot, std::string_view group) {
  REQUIRE(pmo::ui::set_exposed_group(ed, slot, group));
}

inline void build_empty(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "EMPTY CONTROL BAY");
  add_real_module(ed, "analog_filter");
}

inline void build_one(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "ONE CONTROL");
  const uint32_t id = add_real_module(ed, "analog_filter");
  expose_param(ed, id, "cutoff");
  group_control(ed, 0, "TIMBRE");
}

inline void build_three(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "THREE CONTROLS");
  const uint32_t a = add_real_module(ed, "analog_filter");
  const uint32_t b = add_real_module(ed, "drive");
  const uint32_t c = add_real_module(ed, "filter");
  expose_param(ed, a, "cutoff");
  group_control(ed, 0, "TIMBRE");
  expose_param(ed, b, "drive");
  group_control(ed, 1, "DRIVE");
  expose_param(ed, c, "cutoff");
  group_control(ed, 2, "FILTER");
}

inline void build_four(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "FOUR GROUP MACRO");
  const uint32_t a = add_real_module(ed, "analog_filter");
  const uint32_t b = add_real_module(ed, "drive");
  const uint32_t c = add_real_module(ed, "filter");
  const uint32_t d = add_real_module(ed, "vca");
  add_real_module(ed, "envelope");
  expose_param(ed, a, "cutoff");
  group_control(ed, 0, "TIMBRE");
  expose_param(ed, b, "drive");
  group_control(ed, 1, "DRIVE");
  expose_param(ed, c, "cutoff");
  group_control(ed, 2, "FILTER");
  expose_param(ed, d, "gain");
  group_control(ed, 3, "LEVEL");
  REQUIRE(ed.set_slot(3, 63));
}

inline void build_five(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "FIVE CONTROLS");
  const uint32_t a = add_real_module(ed, "analog_filter");
  const uint32_t b = add_real_module(ed, "drive");
  const uint32_t c = add_real_module(ed, "filter");
  const uint32_t d = add_real_module(ed, "vca");
  const uint32_t e = add_real_module(ed, "mixer");
  expose_param(ed, a, "cutoff");
  group_control(ed, 0, "TIMBRE");
  expose_param(ed, b, "drive");
  group_control(ed, 1, "DRIVE");
  expose_param(ed, c, "cutoff");
  group_control(ed, 2, "FILTER");
  expose_param(ed, d, "gain");
  group_control(ed, 3, "LEVEL");
  expose_param(ed, e, "level1");
  group_control(ed, 4, "MIX");
}

inline void build_twelve(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "TWELVE CONTROLS");
  const uint32_t a = add_real_module(ed, "analog_filter");
  const uint32_t b = add_real_module(ed, "drive");
  const uint32_t c = add_real_module(ed, "filter");
  expose_first_n(ed, a, 4);
  expose_first_n(ed, b, 4);
  expose_first_n(ed, c, 4);
  for (int i = 0; i < 4; ++i) group_control(ed, i, "TIMBRE");
  for (int i = 4; i < 8; ++i) group_control(ed, i, "DRIVE");
  for (int i = 8; i < 12; ++i) group_control(ed, i, "FILTER");
  add_real_module(ed, "envelope");
  add_real_module(ed, "lfo");
}

inline void build_twenty(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "TWENTY CONTROLS");
  const uint32_t a = add_real_module(ed, "analog_filter");
  const uint32_t b = add_real_module(ed, "drive");
  const uint32_t c = add_real_module(ed, "filter");
  const uint32_t d = add_real_module(ed, "mixer");
  const uint32_t e = add_real_module(ed, "wavetable");
  expose_first_n(ed, a, 4);
  expose_first_n(ed, b, 4);
  expose_first_n(ed, c, 4);
  expose_first_n(ed, d, 4);
  expose_first_n(ed, e, 4);
  for (int i = 0; i < 4; ++i) group_control(ed, i, "TIMBRE");
  for (int i = 4; i < 8; ++i) group_control(ed, i, "DRIVE");
  for (int i = 8; i < 12; ++i) group_control(ed, i, "FILTER");
  for (int i = 12; i < 16; ++i) group_control(ed, i, "MIX");
  for (int i = 16; i < 20; ++i) group_control(ed, i, "OSC");
  add_real_module(ed, "lfo");
}

inline void build_sixtyfour(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "SIXTY FOUR CONTROLS");
  for (int i = 0; i < 16; ++i) {
    const uint32_t id = add_real_module(ed, "analog_filter");
    expose_first_n(ed, id, 4);
    char group[32];
    std::snprintf(group, sizeof group, "FILTER %02d", i + 1);
    for (int k = 0; k < 4; ++k) group_control(ed, i * 4 + k, group);
  }
  REQUIRE(ed.patch().exposed.size() == 64);
}

inline void apply_long_names(pmo::ui::PatchEditor& ed) {
  pmo::Patch p = ed.patch();
  p.name = "AN EXTREMELY LONG PATCH NAME THAT MUST WRAP OR ELLIPSIZE WITHOUT CLIPPING OR OVERLAP";
  for (pmo::PatchModule& m : p.modules) {
    const pmo::ModuleInfo* info = ed.info_of(m.id);
    if (info != nullptr && std::string_view(info->type) != "envelope" && std::string_view(info->type) != "lfo" &&
        std::string_view(info->type) != "audio_out")
      m.label = "VERY LONG MODULE LABEL FOR CONTROL GROUP " + std::to_string(m.id);
  }
  ed.replace_patch(p);
  std::vector<int> slots;
  for (const pmo::ExposedControl& e : ed.patch().exposed) slots.push_back(e.slot);
  for (int slot : slots) {
    ed.set_label(slot, "AN EXTREMELY LONG EXPOSED CONTROL LABEL " + std::to_string(slot));
    pmo::ui::set_exposed_group(
        ed, slot,
        "AN EXTREMELY LONG GROUP NAME THAT MUST NOT OVERLAP SLOT NUMBERS " + std::to_string(slot));
  }
}

inline void build_hundred(pmo::ui::PatchEditor& ed) {
  set_patch_name(ed, "HUNDRED MODULE BACKGROUND");
  for (int i = 0; i < 16; ++i) {
    const uint32_t id = add_real_module(ed, "analog_filter");
    expose_first_n(ed, id, 4);
  }
  const auto entries = pmo::Registry::global().entries();
  REQUIRE(!entries.empty());
  for (int i = 16; i < 100; ++i) {
    const auto& entry = entries[size_t(i) % entries.size()];
    REQUIRE(entry.info != nullptr);
    const uint32_t id = ed.add_module(entry.info->type, 40.0, 40.0);
    REQUIRE(id != 0);
  }
  REQUIRE(ed.patch().modules.size() == 100);
  REQUIRE(ed.patch().exposed.size() == 64);
}

class DeckRig {
 public:
  struct PumpResult {
    bool changed[3] = {false, false, false};
    float value[3] = {0.0f, 0.0f, 1.0f};
  };

  DeckRig(int width, int height, float dpi = 1.0f, ThemeMode mode = ThemeMode::Light,
          std::string_view accent = "#C93B2B")
      : w_(width), h_(height), harness_(width, height, dpi, mode, accent), ed_(pmo::Registry::global()), app_(ed_) {
    pmo::ensure_builtin_modules();
    app_.select_bay(pmo::ui::chrome::Bay::Control);
    view_ = std::make_unique<ControlBayView>(ed_, harness_.theme(), harness_.fonts(), &feed_, &controllers_);
    harness_.set_scene([this] {
      app_.draw(harness_.theme(), harness_.fonts(), float(w_), float(h_), [this](const Rect& stage) {
        view_->draw("controlbay", stage, Rect{0.0f, 0.0f, float(w_), float(h_)}, app_.inspector_open());
      });
    });
    harness_.settle();
  }

  Harness& harness() { return harness_; }
  pmo::ui::PatchEditor& ed() { return ed_; }
  pmo::ui::chrome::App& app() { return app_; }
  pmo::LiveControllers& controllers() { return controllers_; }
  MeterFeed& feed() { return feed_; }
  ControlBayView& view() { return *view_; }
  const ControlBayView& view() const { return *view_; }
  const ControlBayLayout& layout() const { return view_->layout(); }
  int width() const { return w_; }
  int height() const { return h_; }
  const Theme& theme() const { return harness_.theme(); }
  const FontSet& fonts() const { return harness_.fonts(); }

  void reset_patch(const pmo::Patch& patch = pmo::Patch{}) {
    ed_.replace_patch(patch);
    view_->state().scroll_y = 0.0f;
    view_->state().selected_slot = -1;
    view_->state().deck = PerformanceDeckState{};
    controllers_.reset();
    feed_.clear();
    harness_.settle();
  }

  void reload() {
    view_->state().scroll_y = 0.0f;
    view_->state().selected_slot = -1;
    harness_.settle();
  }
  void settle() { harness_.settle(); }
  void step() { harness_.step(); }
  bool has(const std::string& name) const { return harness_.has(name); }
  Rect rect(const std::string& name) const { return harness_.rect(name); }
  std::vector<std::string> names() const { return harness_.names(); }
  void click(const std::string& name) { harness_.click(name); }
  void click(float x, float y) { harness_.click(x, y); }
  void move(float x, float y) { harness_.move(x, y); }
  void drag(float x0, float y0, float x1, float y1, int frames = 10) {
    harness_.drag(x0, y0, x1, y1, frames);
  }
  void wheel(float x, float y, float dy) { harness_.wheel(x, y, dy); }
  void key_tap(ImGuiKey key) { harness_.key_tap(key); }
  void type(const std::string& text) { harness_.type(text); }
  void focus_lost() { harness_.focus_lost(); }
  void focus_gained() { harness_.focus_gained(); }
  Rgba px(int x, int y) const { return harness_.px(x, y); }
  bool write_png(const std::string& path) const { return harness_.write_png(path); }
  pmo::gui::Ui& ui() { return harness_.ui(); }
  const pmo::gui::Ui& ui() const { return harness_.ui(); }
  const pmo::gui::WidgetRegistry& widgets() const { return harness_.ui().widgets(); }

  void press(float x, float y) {
    ui().mouse_move(x, y);
    settle();
    ui().mouse_button(0, true);
    step();
  }
  void move_to(float x, float y) {
    ui().mouse_move(x, y);
    step();
  }
  void release_button() {
    ui().mouse_button(0, false);
    step();
  }
  void cancel_drag() { view_->cancel_drag(); }

  PumpResult pump() {
    PumpResult out;
    for (int i = 0; i < 3; ++i) {
      float value = 0.0f;
      if (controllers_.take(static_cast<pmo::Controller>(i), value)) {
        out.changed[i] = true;
        out.value[i] = value;
        controllers_.publish(static_cast<pmo::Controller>(i), value);
      } else {
        out.value[i] = controllers_.position(static_cast<pmo::Controller>(i));
      }
    }
    return out;
  }

  void publish(pmo::Controller c, float value) { controllers_.publish(c, value); }

 private:
  int w_;
  int h_;
  Harness harness_;
  pmo::ui::PatchEditor ed_;
  pmo::ui::chrome::App app_;
  pmo::LiveControllers controllers_;
  MeterFeed feed_;
  std::unique_ptr<ControlBayView> view_;
};

inline bool inside(const Rect& inner, const Rect& outer) {
  return inner.x0 >= outer.x0 - 0.01f && inner.y0 >= outer.y0 - 0.01f && inner.x1 <= outer.x1 + 0.01f &&
         inner.y1 <= outer.y1 + 0.01f;
}

inline bool overlaps(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 - 0.01f && a.x1 > b.x0 + 0.01f && a.y0 < b.y1 - 0.01f && a.y1 > b.y0 + 0.01f;
}

inline void check_near(const Rect& actual, const Rect& want, float tol = 2.0f) {
  INFO("actual " << actual.x0 << "," << actual.y0 << " " << actual.x1 << "," << actual.y1 << " expected "
                 << want.x0 << "," << want.y0 << " " << want.x1 << "," << want.y1);
  CHECK(std::abs(actual.x0 - want.x0) <= tol);
  CHECK(std::abs(actual.y0 - want.y0) <= tol);
  CHECK(std::abs(actual.x1 - want.x1) <= tol);
  CHECK(std::abs(actual.y1 - want.y1) <= tol);
}

inline void check_px(const DeckRig& rig, int x, int y, pmo::ui::Color want) {
  INFO("pixel " << x << "," << y);
  CHECK(rgba_eq(rig.px(x, y), want));
}

inline float line_h(float size) { return size * 1.35f; }

inline void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

}
