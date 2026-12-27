// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <clap/clap.h>

#define PMO_HOST_LOCK_EXT "org.pmorchestra.host-lock/1"

typedef struct pmo_host_lock {
  void* context;
  bool (*try_lock)(void* context);
  void (*unlock)(void* context);
} pmo_host_lock_t;

typedef struct pmo_plugin_host_lock {
  void (*set)(const clap_plugin_t* plugin, const pmo_host_lock_t* lock);
} pmo_plugin_host_lock_t;

#define PMO_ACTIVE_LATENCY_EXT "org.pmorchestra.active-latency/1"

typedef struct pmo_plugin_active_latency {
  double (*seconds)(const clap_plugin_t* plugin);
} pmo_plugin_active_latency_t;

#ifdef __cplusplus
template <class Mutex>
void pmo_share_host_lock(const clap_plugin_t* plugin, Mutex& mutex) {
  auto* target = static_cast<const pmo_plugin_host_lock_t*>(plugin->get_extension(plugin, PMO_HOST_LOCK_EXT));
  if (target == nullptr) return;
  const pmo_host_lock_t lock = {&mutex, [](void* m) { return static_cast<Mutex*>(m)->try_lock(); },
                                [](void* m) { static_cast<Mutex*>(m)->unlock(); }};
  target->set(plugin, &lock);
}
#endif
