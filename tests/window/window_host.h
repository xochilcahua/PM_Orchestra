// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void* pmo_test_window_create(uint32_t width, uint32_t height);
void pmo_test_window_destroy(void* view);
void pmo_test_window_pump(void* view);
void pmo_test_window_fire_timers(void);
void pmo_test_window_resize(void* view, uint32_t width, uint32_t height);
void pmo_test_run_loop(double seconds);
void pmo_test_announce_quit(void);
void* pmo_test_keep_drawing_view(void* view);
void pmo_test_let_go(void* kept);
void pmo_test_announce_screen_change(void);
bool pmo_test_window_leave_screen(void* view);
bool pmo_test_objc_class_exists(const char* name);
bool pmo_test_objc_prefixed_class_exists(const char* suffix);
void pmo_test_fire_mac_callbacks_on_pugl_removal(bool on);

#ifdef __cplusplus
}
#endif
