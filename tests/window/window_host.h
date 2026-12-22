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
bool pmo_test_objc_class_exists(const char* name);
bool pmo_test_objc_prefixed_class_exists(const char* suffix);

#ifdef __cplusplus
}
#endif
