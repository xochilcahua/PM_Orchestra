// SPDX-License-Identifier: GPL-3.0-or-later
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

std::atomic<long> g_audio_allocs{0};
thread_local bool g_audio_hook = false;

namespace {

void* take_alloc(std::size_t n, std::size_t align) {
  if (g_audio_hook) g_audio_allocs.fetch_add(1, std::memory_order_relaxed);
  if (n == 0) n = 1;
  void* p = align <= alignof(std::max_align_t)
                ? std::malloc(n)
                : std::aligned_alloc(align, (n + align - 1) / align * align);
  if (!p) throw std::bad_alloc();
  return p;
}

}

void* operator new(std::size_t n) { return take_alloc(n, 1); }
void* operator new[](std::size_t n) { return take_alloc(n, 1); }
void* operator new(std::size_t n, std::align_val_t a) { return take_alloc(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return take_alloc(n, std::size_t(a)); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
