// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
#include <xmmintrin.h>
#elif !(defined(__aarch64__) || defined(_M_ARM64))
#error "pmo::DenormalGuard: unsupported architecture"
#endif

namespace pmo {

class DenormalGuard {
 public:
  DenormalGuard() {
#if defined(__aarch64__)
    uint64_t fpcr;
    asm volatile("mrs %0, fpcr" : "=r"(fpcr) : : "memory");
    saved_ = fpcr;
    fpcr |= (1ull << 24);
    asm volatile("msr fpcr, %0" : : "r"(fpcr) : "memory");
#else
    saved_ = _mm_getcsr();
    _mm_setcsr(saved_ | 0x8040u);
#endif
  }
  ~DenormalGuard() {
#if defined(__aarch64__)
    asm volatile("msr fpcr, %0" : : "r"(saved_) : "memory");
#else
    _mm_setcsr(saved_);
#endif
  }
  DenormalGuard(const DenormalGuard&) = delete;
  DenormalGuard& operator=(const DenormalGuard&) = delete;

 private:
#if defined(__aarch64__)
  uint64_t saved_;
#else
  unsigned int saved_;
#endif
};

}
