// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_shell.h"

#include <clapwrapper/wrapper_host.h>

#include "pmo_gl_tracker.h"

#include <patchbay/patchbay.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace pmo::shell::detail {

namespace {

uint32_t np_count(const clap_plugin_t*, bool is_input) { return is_input ? 1 : 0; }
bool np_get(const clap_plugin_t* p, uint32_t index, bool is_input, clap_note_port_info_t* info) {
  if (index != 0 || !is_input) return false;
  std::memset(info, 0, sizeof(*info));
  info->id = 0;
  info->supported_dialects =
      CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE;
  const char* flavor = wrapper_flavor(self(p)->host);
  info->preferred_dialect = (flavor != nullptr &&
                             (std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_AUV2) == 0 ||
                              std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_AUV3) == 0))
                                ? CLAP_NOTE_DIALECT_MIDI_MPE
                                : CLAP_NOTE_DIALECT_CLAP;
  std::snprintf(info->name, sizeof(info->name), "Notes");
  return true;
}

uint32_t lat_get(const clap_plugin_t* p) {
  Shell* s = self(p);
  if (s->engine && s->active.load(std::memory_order_acquire)) return uint32_t(s->engine->latency());
  return computed_latency(s->patch.settings, s->sample_rate);
}

bool voice_get(const clap_plugin_t* p, clap_voice_info_t* info) {
  if (info == nullptr) return false;
  Shell* s = self(p);
  const uint32_t polyphony = uint32_t(s->patch.settings.polyphony);
  info->voice_count = polyphony;
  info->voice_capacity = polyphony;
  info->flags = CLAP_VOICE_INFO_SUPPORTS_OVERLAPPING_NOTES;
  return true;
}

uint32_t vst3_midi_channels(const clap_plugin_t*, uint32_t) { return 16; }
uint32_t vst3_note_expressions(const clap_plugin_t*) {
  return AS_VST3_NOTE_EXPRESSION_TUNING | AS_VST3_NOTE_EXPRESSION_BRIGHTNESS |
         AS_VST3_NOTE_EXPRESSION_PRESSURE;
}

uint32_t probe_widget_count(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->widget_count() : 0u;
}

const char* probe_widget_name(const clap_plugin_t* p, uint32_t index) {
  Shell* s = self(p);
  return s->gui ? s->gui->widget_name(index) : nullptr;
}

bool probe_widget_rect(const clap_plugin_t* p, const char* name, float* x0, float* y0, float* x1,
                       float* y1) {
  Shell* s = self(p);
  return s->gui && s->gui->widget_rect(name, x0, y0, x1, y1);
}

void probe_inject_mouse_pos(const clap_plugin_t* p, float x, float y) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_mouse_pos(x, y);
}

void probe_inject_mouse_button(const clap_plugin_t* p, int button, bool down) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_mouse_button(button, down);
}

void probe_inject_mouse_wheel(const clap_plugin_t* p, float dx, float dy) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_mouse_wheel(dx, dy);
}

void probe_inject_key(const clap_plugin_t* p, int key, bool down) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_key(key, down);
}

void probe_inject_text(const clap_plugin_t* p, const char* utf8) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_text(utf8);
}

uint32_t probe_live_imgui_contexts(const clap_plugin_t*) { return pmo::gui::live_imgui_contexts(); }
uint32_t probe_live_gl_objects(const clap_plugin_t*) { return pmo::gui::live_gl_objects(); }

uint64_t probe_rendered_frames(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->rendered_frames() : 0u;
}

bool probe_read_framebuffer(const clap_plugin_t* p, uint8_t* rgba, uint32_t capacity, uint32_t* width,
                            uint32_t* height) {
  Shell* s = self(p);
  return s->gui && s->gui->read_framebuffer(rgba, capacity, width, height);
}

void probe_display_size(const clap_plugin_t* p, float* width, float* height) {
  Shell* s = self(p);
  if (s->gui) {
    s->gui->display_size(width, height);
  } else {
    if (width) *width = 0.0f;
    if (height) *height = 0.0f;
  }
}

float probe_display_scale(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->display_scale() : 1.0f;
}

float probe_framebuffer_scale(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->framebuffer_scale() : 1.0f;
}

int probe_swap_interval(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->swap_interval() : -1;
}

const char* probe_class_name(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->class_name() : nullptr;
}

uint64_t probe_structure_revision(const clap_plugin_t* p) { return self(p)->editor.structure_revision(); }
uint64_t probe_edit_revision(const clap_plugin_t* p) { return self(p)->editor.edit_revision(); }

bool probe_param_value(const clap_plugin_t* p, uint32_t module, const char* param, double* value) {
  Shell* s = self(p);
  if (param == nullptr || value == nullptr) return false;
  const pmo::PatchModule* m = s->editor.find_module(module);
  if (m == nullptr) return false;
  const auto at = m->params.find(param);
  if (at == m->params.end()) return false;
  *value = at->second;
  return true;
}

const char* probe_message(const clap_plugin_t* p) { return self(p)->editor.message().c_str(); }

uint64_t probe_last_render_ns(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->last_render_ns() : 0u;
}

uint64_t probe_redraw_requests(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->redraw_requests() : 0u;
}

bool probe_live_edit_param(const clap_plugin_t* p, uint32_t module, const char* param, double value) {
  Shell* s = self(p);
  if (param == nullptr || !std::isfinite(value)) return false;
  return s->editor.set_param(module, param, value);
}

uint64_t probe_live_edit_revision(const clap_plugin_t* p) { return self(p)->editor.edit_revision(); }

void probe_set_controller(const clap_plugin_t* p, int which, float value) {
  if (which < 0 || which > 2) return;
  self(p)->controllers.set(static_cast<pmo::Controller>(which), value);
}

void probe_release_controller(const clap_plugin_t* p, int which) {
  if (which < 0 || which > 2) return;
  self(p)->controllers.release(static_cast<pmo::Controller>(which));
}

float probe_controller_position(const clap_plugin_t* p, int which) {
  if (which < 0 || which > 2) return 0.0f;
  return self(p)->controllers.position(static_cast<pmo::Controller>(which));
}

bool probe_set_exposed_group(const clap_plugin_t* p, int slot, const char* group) {
  if (group == nullptr) return false;
  return self(p)->editor.set_exposed_group(slot, group);
}

bool probe_set_exposed_widget(const clap_plugin_t* p, int slot, int widget) {
  if (widget < 0 || widget > 4) return false;
  return self(p)->editor.set_exposed_widget(slot, static_cast<pmo::ControlWidget>(widget));
}

bool probe_set_exposed_curve(const clap_plugin_t* p, int slot, int curve) {
  if (curve < 0 || curve > 2) return false;
  return self(p)->editor.set_exposed_curve(slot, static_cast<pmo::ControlCurve>(curve));
}

bool probe_set_exposed_visible(const clap_plugin_t* p, int slot, bool visible) {
  return self(p)->editor.set_exposed_visible(slot, visible);
}

bool probe_set_cable_amount(const clap_plugin_t* p, uint32_t index, double amount) {
  if (!std::isfinite(amount)) return false;
  return self(p)->editor.set_cable_amount(index, amount);
}

void* probe_editor(const clap_plugin_t* p) { return &self(p)->editor; }

bool probe_engine_param(const clap_plugin_t* p, uint32_t module, const char* param, double* value) {
  Shell* s = self(p);
  if (param == nullptr || value == nullptr || !s->engine || !s->active.load(std::memory_order_acquire))
    return false;
  const pmo::ModuleInfo* info = s->editor.info_of(module);
  if (info == nullptr) return false;
  const int index = pmo::index_of(info->params, param);
  if (index < 0) return false;
  float current = 0.0f;
  if (!s->engine->param_value(module, index, &current)) return false;
  *value = double(current);
  return true;
}

bool probe_load_starter(const clap_plugin_t* p, int kind) {
  if (kind < 0 || kind > 2) return false;
  Shell* s = self(p);
  pmo::ui::Theme theme;
  pmo::ui::FontSet fonts;
  pmo::ui::PatchBay bay(s->editor, theme, fonts);
  bay.load_starter(static_cast<pmo::ui::StarterPatch>(kind));
  return true;
}

}

const clap_plugin_note_ports_t kNotePorts = {np_count, np_get};
const clap_plugin_latency_t kLatency = {lat_get};
const clap_plugin_voice_info_t kVoiceInfo = {voice_get};
const clap_plugin_as_vst3_t kVst3Info = {vst3_midi_channels, vst3_note_expressions};

const pmo_window_probe_t kProbe = {
    probe_widget_count,        probe_widget_name,       probe_widget_rect,
    probe_inject_mouse_pos,    probe_inject_mouse_button, probe_inject_key,
    probe_inject_text,         probe_live_imgui_contexts, probe_live_gl_objects,
    probe_rendered_frames,     probe_read_framebuffer,  probe_display_size,
    probe_display_scale,       probe_framebuffer_scale, probe_swap_interval,
    probe_class_name,          probe_structure_revision, probe_edit_revision,
    probe_param_value,         probe_message,           probe_last_render_ns,
    probe_redraw_requests,     probe_inject_mouse_wheel};

const pmo_live_probe_t kLiveProbe = {probe_live_edit_param,      probe_param_value,
                                    probe_live_edit_revision,  probe_set_controller,
                                    probe_release_controller,   probe_controller_position,
                                    probe_set_exposed_group,   probe_set_exposed_widget,
                                    probe_set_exposed_curve,   probe_set_exposed_visible,
                                    probe_set_cable_amount,    probe_load_starter,
                                    probe_editor,              probe_engine_param};

const pmo_plugin_active_latency_t kActiveLatency = {
    [](const clap_plugin_t* p) { return self(p)->latency_seconds.load(std::memory_order_acquire); }};
const pmo_plugin_host_lock_t kHostLock = {
    [](const clap_plugin_t* p, const pmo_host_lock_t* lock) { self(p)->host_lock = *lock; }};

}
