// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <clap/clap.h>

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PMO_WINDOW_PROBE_EXT "org.pmorchestra.window-probe/1"

typedef struct pmo_window_probe {
  uint32_t (*widget_count)(const clap_plugin_t*);
  const char* (*widget_name)(const clap_plugin_t*, uint32_t);
  bool (*widget_rect)(const clap_plugin_t*, const char*, float*, float*, float*, float*);
  void (*inject_mouse_pos)(const clap_plugin_t*, float, float);
  void (*inject_mouse_button)(const clap_plugin_t*, int, bool);
  void (*inject_key)(const clap_plugin_t*, int, bool);
  void (*inject_text)(const clap_plugin_t*, const char*);
  uint32_t (*live_imgui_contexts)(const clap_plugin_t*);
  uint32_t (*live_gl_objects)(const clap_plugin_t*);
  uint64_t (*rendered_frames)(const clap_plugin_t*);
  bool (*read_framebuffer)(const clap_plugin_t*, uint8_t*, uint32_t, uint32_t*, uint32_t*);
  void (*display_size)(const clap_plugin_t*, float*, float*);
  float (*display_scale)(const clap_plugin_t*);
  float (*framebuffer_scale)(const clap_plugin_t*);
  int (*swap_interval)(const clap_plugin_t*);
  const char* (*class_name)(const clap_plugin_t*);
  uint64_t (*structure_revision)(const clap_plugin_t*);
  uint64_t (*edit_revision)(const clap_plugin_t*);
  bool (*param_value)(const clap_plugin_t*, uint32_t, const char*, double*);
  const char* (*message)(const clap_plugin_t*);
  uint64_t (*last_render_ns)(const clap_plugin_t*);
  uint64_t (*redraw_requests)(const clap_plugin_t*);
  void (*inject_mouse_wheel)(const clap_plugin_t*, float, float);
} pmo_window_probe_t;

#ifdef __cplusplus
}
#endif
