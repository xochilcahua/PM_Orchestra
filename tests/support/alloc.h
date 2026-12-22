// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <malloc.h>
#endif

namespace pmo_test {

inline void* aligned_new_allocate(std::size_t size, std::size_t align) {
  if (size == 0) size = 1;
#if defined(_WIN32)
  const std::size_t a = align < alignof(std::max_align_t) ? alignof(std::max_align_t) : align;
  return _aligned_malloc(size, a);
#else
  if (align <= alignof(std::max_align_t)) return std::malloc(size);
  const std::size_t a = align < sizeof(void*) ? sizeof(void*) : align;
  const std::size_t rounded = (size + a - 1) / a * a;
  return std::aligned_alloc(a, rounded);
#endif
}

inline void aligned_new_free(void* p) {
#if defined(_WIN32)
  _aligned_free(p);
#else
  std::free(p);
#endif
}

}
