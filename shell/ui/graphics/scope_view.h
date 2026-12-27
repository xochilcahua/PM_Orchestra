// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace pmo::ui {

enum class ScopeTrigger : int { Free = 0, Rise = 1, Fall = 2, Auto = 3 };

struct ScopeColumn {
  float y_min = 0.0f;
  float y_max = 0.0f;
  bool has_value = false;
  bool has_bad = false;
};

struct ScopeWindow {
  size_t start = 0;
  size_t count = 0;
  size_t trigger_offset = 0;
  bool triggered = false;
};

inline bool scope_is_finite(float x) noexcept {
  uint32_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  return (bits & 0x7F800000u) != 0x7F800000u;
}

inline bool scope_is_finite_double(double x) noexcept {
  uint64_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  return (bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
}

inline uint32_t scope_window_frames(double time_seconds, double sample_rate,
                                    uint32_t max_window) noexcept {
  if (max_window == 0u) return 0u;
  if (!scope_is_finite_double(time_seconds) || !scope_is_finite_double(sample_rate) ||
      time_seconds <= 0.0 || sample_rate <= 0.0)
    return 1u;
  const double raw = std::round(time_seconds * sample_rate);
  if (raw < 1.0) return 1u;
  if (raw > double(max_window)) return max_window;
  return uint32_t(raw);
}

inline uint32_t scope_pre_trigger_frames(uint32_t window_frames) noexcept {
  return uint32_t(std::floor(double(window_frames) * 0.1));
}

inline float scope_normalize_y(float sample, float scale) noexcept {
  if (!scope_is_finite(sample)) return 0.5f;
  const float s = (scope_is_finite(scale) && scale > 0.0f) ? scale : 1.0f;
  return std::clamp(0.5f + 0.5f * (sample / s), 0.0f, 1.0f);
}

inline ScopeWindow scope_choose_window(std::span<const float> samples, uint32_t window_frames,
                                       ScopeTrigger trigger, float level,
                                       double sample_rate) noexcept {
  ScopeWindow out{};
  const size_t n = samples.size();
  if (n == 0 || window_frames == 0u) return out;
  const size_t w = std::min<size_t>(size_t(window_frames), n);
  const size_t pre = scope_pre_trigger_frames(uint32_t(w));
  const ScopeWindow free_window{n - w, w, 0, false};

  if (trigger == ScopeTrigger::Free || !scope_is_finite(level) || n < 2 || w < 2) {
    return free_window;
  }

  const bool rising = (trigger == ScopeTrigger::Rise || trigger == ScopeTrigger::Auto);
  const size_t post = w - pre;
  if (n <= post) return free_window;
  const size_t hi = n - post;
  size_t lo = std::max<size_t>(1, pre);
  if (trigger == ScopeTrigger::Auto) {
    const double sr = (scope_is_finite_double(sample_rate) && sample_rate > 0.0) ? sample_rate : 0.0;
    const size_t auto_by_time = size_t(std::max(0.0, std::round(0.1 * sr)));
    const size_t auto_span = std::max(size_t(2) * size_t(window_frames), auto_by_time);
    const size_t auto_floor = n > auto_span ? n - auto_span : 0;
    lo = std::max(lo, auto_floor);
  }
  if (hi >= lo) {
    for (size_t i = hi;; --i) {
      const float prev = samples[i - 1];
      const float cur = samples[i];
      if (scope_is_finite(prev) && scope_is_finite(cur)) {
        const bool hit = rising ? (prev <= level && cur > level) : (prev >= level && cur < level);
        if (hit) {
          out.start = i - pre;
          out.count = w;
          out.trigger_offset = pre;
          out.triggered = true;
          return out;
        }
      }
      if (i == lo) break;
    }
  }
  return free_window;
}

inline void scope_build_columns(std::span<const float> window, float scale, int plot_width,
                                std::vector<ScopeColumn>& out, bool& out_has_bad) {
  out.clear();
  out_has_bad = false;
  if (plot_width <= 0 || window.empty()) return;
  out.resize(size_t(plot_width));
  const size_t n = window.size();
  const float s = (scope_is_finite(scale) && scale > 0.0f) ? scale : 1.0f;
  for (size_t i = 0; i < n; ++i) {
    const size_t col_idx = std::min(size_t(plot_width - 1),
                                    size_t((uint64_t(i) * uint64_t(plot_width)) / uint64_t(n)));
    ScopeColumn& c = out[col_idx];
    const float x = window[i];
    if (!scope_is_finite(x)) {
      c.has_bad = true;
      out_has_bad = true;
      continue;
    }
    const float y = scope_normalize_y(x, s);
    if (!c.has_value) {
      c.y_min = y;
      c.y_max = y;
      c.has_value = true;
    } else {
      if (y < c.y_min) c.y_min = y;
      if (y > c.y_max) c.y_max = y;
    }
  }
}

inline bool scope_has_non_finite(std::span<const float> window) noexcept {
  for (float x : window) {
    if (!scope_is_finite(x)) return true;
  }
  return false;
}

inline const char* scope_trigger_label(ScopeTrigger trigger) noexcept {
  switch (trigger) {
    case ScopeTrigger::Free: return "FREE";
    case ScopeTrigger::Rise: return "RISE";
    case ScopeTrigger::Fall: return "FALL";
    case ScopeTrigger::Auto: return "AUTO";
  }
  return "AUTO";
}

inline std::string scope_scale_text(float scale) {
  const float s = (scope_is_finite(scale) && scale > 0.0f) ? scale : 1.0f;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "\xC2\xB1%.3g", double(s));
  return buf;
}

inline std::string scope_time_text(double seconds) {
  char buf[32];
  const double ms = seconds * 1000.0;
  if (ms >= 1000.0)
    std::snprintf(buf, sizeof(buf), "%.3g S", seconds);
  else if (ms >= 99.5)
    std::snprintf(buf, sizeof(buf), "%.0f MS", ms);
  else
    std::snprintf(buf, sizeof(buf), "%.2g MS", ms);
  return buf;
}

}
