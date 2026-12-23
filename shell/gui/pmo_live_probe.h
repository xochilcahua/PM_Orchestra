// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <clap/clap.h>

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PMO_LIVE_PROBE_EXT "org.pmorchestra.live-probe/1"

typedef struct pmo_live_probe {
  bool (*edit_param)(const clap_plugin_t*, uint32_t, const char*, double);
  bool (*read_param)(const clap_plugin_t*, uint32_t, const char*, double*);
  uint64_t (*edit_revision)(const clap_plugin_t*);
  void (*set_controller)(const clap_plugin_t*, int, float);
  void (*release_controller)(const clap_plugin_t*, int);
  float (*controller_position)(const clap_plugin_t*, int);
  bool (*set_exposed_group)(const clap_plugin_t*, int, const char*);
  bool (*set_exposed_widget)(const clap_plugin_t*, int, int);
  bool (*set_exposed_curve)(const clap_plugin_t*, int, int);
  bool (*set_exposed_visible)(const clap_plugin_t*, int, bool);
  bool (*set_cable_amount)(const clap_plugin_t*, uint32_t, double);
  bool (*load_starter)(const clap_plugin_t*, int);
  void* (*editor)(const clap_plugin_t*);
  bool (*engine_param)(const clap_plugin_t*, uint32_t, const char*, double*);
} pmo_live_probe_t;

#ifdef __cplusplus
}
#endif
