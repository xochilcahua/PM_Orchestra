// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <clap/ext/gui.h>
#include <pmo/gui/ui.h>

#include <patchbay/patch_editor.h>

#include <cstdint>
#include <memory>
#include <string>

namespace pmo {
class LiveControllers;
}

namespace pmo::ui {
class AudioMidiHost;
class MeterFeed;
}

namespace pmo::gui {

class PluginGui {
 public:
  explicit PluginGui(ui::PatchEditor& editor, ui::MeterFeed* meter = nullptr,
                     LiveControllers* controllers = nullptr, bool standalone = false,
                     ui::AudioMidiHost* audio_midi = nullptr);
  ~PluginGui();
  PluginGui(const PluginGui&) = delete;
  PluginGui& operator=(const PluginGui&) = delete;

  bool ok() const;
  bool set_parent(const clap_window_t* window);
  bool show();
  bool hide();
  bool set_size(uint32_t width, uint32_t height);
  bool get_size(uint32_t* width, uint32_t* height) const;
  bool set_scale(double scale);
  bool adjust_size(uint32_t* width, uint32_t* height) const;
  void tick();

  uint32_t widget_count() const;
  const char* widget_name(uint32_t index) const;
  bool widget_rect(const char* name, float* x0, float* y0, float* x1, float* y1) const;
  void inject_mouse_pos(float x, float y);
  void inject_mouse_button(int button, bool down);
  void inject_mouse_wheel(float dx, float dy);
  void inject_key(int imgui_key, bool down);
  void inject_text(const char* utf8);
  uint64_t rendered_frames() const;
  bool read_framebuffer(uint8_t* rgba, uint32_t capacity, uint32_t* width, uint32_t* height);
  void display_size(float* width, float* height) const;
  float display_scale() const;
  float framebuffer_scale() const;
  int swap_interval() const;
  const char* class_name() const;
  bool param_value(uint32_t module, const char* param, double* value) const;
  uint64_t last_render_ns() const;
  uint64_t redraw_requests() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

uint32_t live_imgui_contexts();

}
