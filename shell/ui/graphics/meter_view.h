// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <output_meter/output_meter.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace pmo::ui {

enum class MeterScale : int { Db = 0, Plain = 1 };

struct MeterHoldState {
  float hold_peak = 0.0f;
  double remaining_seconds = 0.0;
  uint32_t bad_count = 0;
};

inline bool meter_is_finite(float x) noexcept {
  uint32_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  return (bits & 0x7F800000u) != 0x7F800000u;
}

inline bool meter_is_finite_double(double x) noexcept {
  uint64_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  return (bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
}

inline float meter_bar_fraction(float level, MeterScale scale) noexcept {
  if (!meter_is_finite(level)) return 0.0f;
  const float mag = std::fabs(level);
  if (scale == MeterScale::Plain) return std::clamp(mag, 0.0f, 1.0f);
  return meter_fraction(mag);
}

inline void meter_reset_hold(MeterHoldState& state, float current_peak = 0.0f) noexcept {
  const float clean = (meter_is_finite(current_peak) && current_peak > 0.0f) ? current_peak : 0.0f;
  state.hold_peak = clean;
  state.remaining_seconds = 0.0;
  state.bad_count = 0u;
}

inline void meter_update_hold(MeterHoldState& state, float peak, double hold_seconds,
                              double dt_seconds, uint32_t new_bad_count) noexcept {
  const float clean_peak = (meter_is_finite(peak) && peak > 0.0f) ? peak : 0.0f;
  state.bad_count += new_bad_count;
  if (!meter_is_finite_double(hold_seconds) || hold_seconds <= 0.0) {
    state.hold_peak = clean_peak;
    state.remaining_seconds = 0.0;
    return;
  }
  const double dt = (meter_is_finite_double(dt_seconds) && dt_seconds > 0.0) ? dt_seconds : 0.0;
  if (clean_peak >= state.hold_peak) {
    state.hold_peak = clean_peak;
    state.remaining_seconds = hold_seconds;
    return;
  }
  state.remaining_seconds = std::min(state.remaining_seconds, hold_seconds);
  if (state.remaining_seconds > dt) {
    state.remaining_seconds -= dt;
  } else {
    state.hold_peak = clean_peak;
    state.remaining_seconds = 0.0;
  }
}

inline bool meter_is_clipping(float peak) noexcept {
  return meter_is_finite(peak) && peak > 1.0f;
}

inline std::string meter_format_db(float level) {
  const float mag = meter_is_finite(level) ? std::fabs(level) : 0.0f;
  if (!(mag > 0.0f)) return "-INF";
  double db = 20.0 * std::log10(double(mag));
  if (db < -120.0) return "-INF";
  if (db > -0.05 && db < 0.0) db = 0.0;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.1f dB", db);
  return buf;
}

inline std::string meter_format_plain(float value) {
  if (!meter_is_finite(value)) return "NaN";
  double v = double(value);
  if (std::fabs(v) < 0.00005) v = 0.0;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.4f", v);
  return buf;
}

inline std::string meter_format_level(float level, MeterScale scale) {
  return scale == MeterScale::Db ? meter_format_db(level) : meter_format_plain(level);
}

inline std::string meter_format_value(float value) { return meter_format_plain(value); }

}
