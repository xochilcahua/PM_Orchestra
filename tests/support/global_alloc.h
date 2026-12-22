// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

#include "support/alloc.h"

namespace pmo_test {

inline std::atomic<long> g_news{0};
inline std::atomic<long> g_deletes{0};
inline std::atomic<long> g_audio_news{0};
inline std::atomic<long> g_audio_deletes{0};
inline thread_local bool g_on_audio_thread = false;

namespace alloc_detail {

inline void note_allocate() noexcept {
  g_news.fetch_add(1, std::memory_order_relaxed);
  if (g_on_audio_thread) g_audio_news.fetch_add(1, std::memory_order_relaxed);
}

inline void note_free() noexcept {
  g_deletes.fetch_add(1, std::memory_order_relaxed);
  if (g_on_audio_thread) g_audio_deletes.fetch_add(1, std::memory_order_relaxed);
}

inline void* default_allocate(std::size_t n) noexcept {
  if (n == 0) n = 1;
  return std::malloc(n);
}

inline void default_free(void* p) noexcept { std::free(p); }

inline void* aligned_allocate(std::size_t n, std::size_t align) noexcept {
  return aligned_new_allocate(n, align);
}

inline void aligned_free(void* p) noexcept { aligned_new_free(p); }

inline void release_default(void* p) noexcept {
  note_free();
  default_free(p);
}

inline void release_aligned(void* p) noexcept {
  note_free();
  aligned_free(p);
}

}

}

void* operator new(std::size_t n) {
  pmo_test::alloc_detail::note_allocate();
  if (void* p = pmo_test::alloc_detail::default_allocate(n)) return p;
  throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  pmo_test::alloc_detail::note_allocate();
  return pmo_test::alloc_detail::default_allocate(n);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
  return ::operator new(n, std::nothrow);
}
void* operator new(std::size_t n, std::align_val_t a) {
  pmo_test::alloc_detail::note_allocate();
  if (void* p = pmo_test::alloc_detail::aligned_allocate(n, std::size_t(a))) return p;
  throw std::bad_alloc();
}
void* operator new[](std::size_t n, std::align_val_t a) { return ::operator new(n, a); }
void* operator new(std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
  pmo_test::alloc_detail::note_allocate();
  return pmo_test::alloc_detail::aligned_allocate(n, std::size_t(a));
}
void* operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
  return ::operator new(n, a, std::nothrow);
}
void operator delete(void* p) noexcept { pmo_test::alloc_detail::release_default(p); }
void operator delete[](void* p) noexcept { pmo_test::alloc_detail::release_default(p); }
void operator delete(void* p, std::size_t) noexcept { pmo_test::alloc_detail::release_default(p); }
void operator delete[](void* p, std::size_t) noexcept { pmo_test::alloc_detail::release_default(p); }
void operator delete(void* p, std::align_val_t) noexcept { pmo_test::alloc_detail::release_aligned(p); }
void operator delete[](void* p, std::align_val_t) noexcept { pmo_test::alloc_detail::release_aligned(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
  pmo_test::alloc_detail::release_aligned(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept {
  pmo_test::alloc_detail::release_aligned(p);
}
