// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

#if defined(_WIN32) && (defined(_M_X64) || defined(_M_IX86) || defined(_M_AMD64))
#include <intrin.h>
#endif

namespace pmo {

inline bool cpu_has_avx2() {
#if defined(_WIN32) && (defined(_M_X64) || defined(_M_IX86) || defined(_M_AMD64))
  int info[4] = {};
  __cpuidex(info, 0, 0);
  if (info[0] < 7) return false;
  __cpuidex(info, 1, 0);
  const bool osxsave = (info[2] & (1 << 27)) != 0;
  const bool avx = (info[2] & (1 << 28)) != 0;
  if (!osxsave || !avx) return false;
  const uint64_t xcr0 = static_cast<uint64_t>(_xgetbv(0));
  if ((xcr0 & 0x6u) != 0x6u) return false;
  __cpuidex(info, 7, 0);
  return (info[1] & (1 << 5)) != 0;
#elif defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
  return __builtin_cpu_supports("avx2") != 0;
#else
  return false;
#endif
}

}
