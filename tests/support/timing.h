// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <ctime>

#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace pmo_test {

#if defined(_WIN32)
inline double calibrate_cycles_per_second() {
  LARGE_INTEGER frequency{};
  if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return 0.0;
  double best = 0.0;
  for (int trial = 0; trial < 5; ++trial) {
    LARGE_INTEGER start{}, end{};
    ULONG64 c0 = 0, c1 = 0;
    QueryPerformanceCounter(&start);
    if (!QueryThreadCycleTime(GetCurrentThread(), &c0)) return 0.0;
    do {
      QueryPerformanceCounter(&end);
    } while (double(end.QuadPart - start.QuadPart) / double(frequency.QuadPart) < 0.002);
    if (!QueryThreadCycleTime(GetCurrentThread(), &c1)) return 0.0;
    const double seconds = double(end.QuadPart - start.QuadPart) / double(frequency.QuadPart);
    if (seconds > 0.0) {
      const double rate = double(c1 - c0) / seconds;
      if (rate > best) best = rate;
    }
  }
  return best;
}

inline double thread_cpu_seconds() {
  static const double cycles_per_second = calibrate_cycles_per_second();
  ULONG64 cycles = 0;
  if (cycles_per_second <= 0.0 || !QueryThreadCycleTime(GetCurrentThread(), &cycles))
    return double(std::clock()) / double(CLOCKS_PER_SEC);
  return double(cycles) / cycles_per_second;
}
#else
inline double thread_cpu_seconds() {
  timespec ts{};
  if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == 0)
    return double(ts.tv_sec) + double(ts.tv_nsec) * 1e-9;
  return double(std::clock()) / double(CLOCKS_PER_SEC);
}
#endif

}
