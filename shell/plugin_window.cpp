// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_shell.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>

namespace pmo::shell::detail {

namespace {

class HostLockAttempt {
 public:
  explicit HostLockAttempt(const pmo_host_lock_t& lock)
      : lock_(lock), owned_(lock.try_lock == nullptr || lock.try_lock(lock.context)) {}
  ~HostLockAttempt() {
    if (owned_ && lock_.unlock != nullptr) lock_.unlock(lock_.context);
  }
  HostLockAttempt(const HostLockAttempt&) = delete;
  HostLockAttempt& operator=(const HostLockAttempt&) = delete;
  explicit operator bool() const { return owned_; }

 private:
  pmo_host_lock_t lock_;
  bool owned_;
};

const char* platform_gui_api() {
#if defined(__APPLE__)
  return CLAP_WINDOW_API_COCOA;
#elif defined(_WIN32)
  return CLAP_WINDOW_API_WIN32;
#else
  return CLAP_WINDOW_API_X11;
#endif
}

bool gui_is_api_supported(const clap_plugin_t*, const char* api, bool is_floating) {
  if (api == nullptr || is_floating) return false;
  return std::strcmp(api, platform_gui_api()) == 0;
}

bool gui_get_preferred_api(const clap_plugin_t*, const char** api, bool* is_floating) {
  if (api == nullptr || is_floating == nullptr) return false;
  *api = platform_gui_api();
  *is_floating = false;
  return true;
}

void request_minimum_size(Shell* s) {
  uint32_t width = 0, height = 0;
  if (!s->gui || !s->gui->take_minimum_request(&width, &height)) return;
  if (s->host == nullptr || s->host->get_extension == nullptr) return;
  auto* gui = static_cast<const clap_host_gui_t*>(s->host->get_extension(s->host, CLAP_EXT_GUI));
  if (gui != nullptr && gui->request_resize != nullptr) gui->request_resize(s->host, width, height);
}

void gui_tick(Shell* s) {
  if (s->engine && s->active.load(std::memory_order_acquire)) drain_returned(s);
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  if (s->gui) s->gui->tick();
  announce_edit(s);
  request_minimum_size(s);
}

bool gui_create(const clap_plugin_t* p, const char* api, bool is_floating) {
  Shell* s = self(p);
  if (s->gui || !gui_is_api_supported(p, api, is_floating)) return false;
  const bool standalone = runs_standalone(s);
  s->gui = std::make_unique<pmo::gui::PluginGui>(s->editor, &s->meter, &s->controllers, standalone,
                                                 s->audio_midi_host.get(), &s->laptop_notes, s->taps);
  if (!s->gui->ok()) {
    s->gui.reset();
    return false;
  }
  s->gui->restore_file_state(s->file_state);
  if (s->gui->runs_own_timer()) {
    s->gui->set_draw_gate([s](const std::function<void()>& draw) {
      const HostLockAttempt lock(s->host_lock);
      if (lock) draw();
      return bool(lock);
    });
    s->gui->set_on_timer([s] {
      const HostLockAttempt lock(s->host_lock);
      if (!lock) return;
      gui_tick(s);
      request_main_if_pending(s);
    });
    return true;
  }
  if (s->host != nullptr && s->host->get_extension != nullptr) {
    auto* ht = static_cast<const clap_host_timer_support_t*>(
        s->host->get_extension(s->host, CLAP_EXT_TIMER_SUPPORT));
    if (ht != nullptr && ht->register_timer != nullptr) {
      if (ht->register_timer(s->host, 16, &s->timer_id)) s->timer_registered = true;
    }
  }
  return true;
}

void gui_destroy(const clap_plugin_t* p) {
  destroy_gui(self(p));
  announce_edit(self(p));
}

bool gui_set_scale(const clap_plugin_t* p, double scale) {
  Shell* s = self(p);
  return s->gui && s->gui->set_scale(scale);
}

bool gui_get_size(const clap_plugin_t* p, uint32_t* width, uint32_t* height) {
  Shell* s = self(p);
  return s->gui && s->gui->get_size(width, height);
}

bool gui_can_resize(const clap_plugin_t*) { return true; }

bool gui_get_resize_hints(const clap_plugin_t*, clap_gui_resize_hints_t* hints) {
  if (hints == nullptr) return false;
  std::memset(hints, 0, sizeof(*hints));
  hints->can_resize_horizontally = true;
  hints->can_resize_vertically = true;
  return true;
}

bool gui_adjust_size(const clap_plugin_t* p, uint32_t* width, uint32_t* height) {
  Shell* s = self(p);
  return s->gui && s->gui->adjust_size(width, height);
}

bool gui_set_size(const clap_plugin_t* p, uint32_t width, uint32_t height) {
  Shell* s = self(p);
  return s->gui && s->gui->set_size(width, height);
}

bool gui_set_parent(const clap_plugin_t* p, const clap_window_t* window) {
  Shell* s = self(p);
  return s->gui && s->gui->set_parent(window);
}

bool gui_show(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui && s->gui->show();
}

bool gui_hide(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui && s->gui->hide();
}

void on_plugin_timer(const clap_plugin_t* p, clap_id timer_id) {
  Shell* s = self(p);
  if (s == nullptr || timer_id != s->timer_id) return;
  gui_tick(s);
  on_main_thread(p);
}

}

const clap_plugin_gui_t kGui = {gui_is_api_supported, gui_get_preferred_api, gui_create,
                                gui_destroy,         gui_set_scale,         gui_get_size,
                                gui_can_resize,      gui_get_resize_hints,  gui_adjust_size,
                                gui_set_size,        gui_set_parent,        nullptr,
                                nullptr,             gui_show,              gui_hide};

const clap_plugin_timer_support_t kTimer = {on_plugin_timer};

}
