// SPDX-License-Identifier: GPL-3.0-or-later
// Trapezoidal SVF Mode batches adapted from eurorack plaits/dsp/physical_modelling/resonator.h at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT); the original header follows.
/*
 * Copyright 2016 Emilie Gillet.
 *
 * Author: Emilie Gillet (emilie.o.gillet@gmail.com)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * See http://creativecommons.org/licenses/MIT/ for more information.
 */
#pragma once
#include <pmo/math.h>
#include <pmo/modetable.h>
#include <pmo/module.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>

namespace pmo::modal {

constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kLevelGain = 1865.671f;
inline constexpr float kT60Ceiling = 6.0f;
inline constexpr float kLimiterKnee = 0.70794578438413791f;
inline constexpr float kLimiterCeiling = 1.99f;
inline constexpr float kCouplingStateLimit = 1.0e4f;
inline constexpr float kCouplingForceLimit = 1.0e4f;

inline float limiter_above(float x, float a) {
  constexpr float span = kLimiterCeiling - kLimiterKnee;
  const float u = std::min((a - kLimiterKnee) * (1.0f / span), 2.0f);
  const float y = kLimiterKnee + span * (u - 0.25f * u * u);
  return std::copysign(y, x);
}

inline f4 limiter_shape(f4 x) {
  const f4 knee(kLimiterKnee);
  const f4 span(kLimiterCeiling - kLimiterKnee);
  const f4 inv(1.0f / (kLimiterCeiling - kLimiterKnee));
  const f4 a = abs(x);
  const f4 u(simde_mm_min_ps(((a - knee) * inv).v, f4(2.0f).v));
  const f4 y = knee + span * (u - f4(0.25f) * u * u);
  const f4 signed_y(simde_mm_or_ps(y.v, simde_mm_and_ps(x.v, simde_mm_set1_ps(-0.0f))));
  return select(a <= knee, x, signed_y);
}

inline void limit_outputs(float* left, float* right, int frames) {
  bool active = false;
  int i = 0;
  for (; i + 4 <= frames; i += 4) {
    const f4 al = abs(f4::load(left + i));
    const f4 ar = abs(f4::load(right + i));
    if (simde_mm_movemask_ps((max(al, ar) > f4(kLimiterKnee)).v)) {
      active = true;
      break;
    }
  }
  if (!active) {
    for (; i < frames; ++i)
      if (std::fabs(left[i]) > kLimiterKnee || std::fabs(right[i]) > kLimiterKnee) {
        active = true;
        break;
      }
  }
  if (!active) return;
  int j = 0;
  for (; j + 4 <= frames; j += 4) {
    limiter_shape(f4::load(left + j)).store(left + j);
    limiter_shape(f4::load(right + j)).store(right + j);
  }
  for (; j < frames; ++j) {
    const float al = std::fabs(left[j]);
    const float ar = std::fabs(right[j]);
    if (al > kLimiterKnee) left[j] = limiter_above(left[j], al);
    if (ar > kLimiterKnee) right[j] = limiter_above(right[j], ar);
  }
}

struct Coefficients {
  float g = 0.0f;
  float q = 1.0f;
  float r = 0.0f;
  float h = 0.0f;
};

struct DecayConstants {
  float t60 = -1.0f;
  float d = 0.0f;
  float q = 0.0f;
  float gain = 0.0f;
};

struct CouplingStep {
  float d = 0.0f;
  float force = 0.0f;
  float stretch = 0.0f;
};

inline CouplingStep coupling_step(float stretch, float previous_d, float w_a, float w_b,
                                  float g_a, float g_b, float k) {
  const float g = g_a + g_b;
  const float f0 = k * (stretch + previous_d * 0.5f);
  const float d = (w_a - w_b - g * f0) / (1.0f + g * k * 0.5f);
  const float force = f0 + k * d * 0.5f;
  const float next_stretch = stretch + (d + previous_d) * 0.5f;
  return {d, force, next_stretch};
}

inline DecayConstants mode_decay(float sample_rate, float t60) {
  DecayConstants dec;
  dec.t60 = t60;
  dec.gain = std::min(t60, kT60Ceiling) * kLevelGain;
  dec.q = math::exp2(-6.0f * 3.3219280948873623f / (sample_rate * t60));
  const float x = -13.815510557964274f / (sample_rate * t60);
  float one_minus_q = 1.0f - dec.q;
  if (x > -0.5f) {
    const float series = 1.0f + x * (0.5f + x * (1.0f / 6.0f + x * (1.0f / 24.0f +
        x * (1.0f / 120.0f + x * (1.0f / 720.0f + x * (1.0f / 5040.0f + x / 40320.0f))))));
    one_minus_q = -x * series;
  }
  dec.d = one_minus_q;
  return dec;
}

inline Coefficients mode_coefficients_from_g0(float g0, float frequency, const DecayConstants& dec) {
  Coefficients c;
  c.q = dec.q;
  double g = g0;
  const double d = dec.d;
  const double base_r = (1.0 + double(g0) * g0) * d / (double(g0) * (2.0 - d));
  double r = base_r;
  if (base_r > 0.02 && frequency * dec.t60 >= 3.0f) {
    const double q = 1.0 - d;
    const double target_cosine = (1.0 - double(g0) * g0) / (1.0 + double(g0) * g0);
    const double pole_cosine = target_cosine * 2.0 * std::sqrt(q) / (1.0 + q);
    g = std::sqrt((1.0 - pole_cosine) / (1.0 + pole_cosine));
    r = (1.0 + g * g) * d / (g * (2.0 - d));
  }
  c.g = float(g);
  c.r = float(r);
  c.h = float(1.0 / (1.0 + double(c.r) * g + g * g));
  return c;
}

inline Coefficients mode_coefficients_from_decay(float sample_rate, float frequency, const DecayConstants& dec) {
  return mode_coefficients_from_g0(math::tan_pi(frequency / sample_rate), frequency, dec);
}

inline Coefficients mode_coefficients(float sample_rate, float frequency, float t60) {
  return mode_coefficients_from_decay(sample_rate, frequency, mode_decay(sample_rate, t60));
}

inline float nyquist_fade(float frequency, float sample_rate) {
  return std::clamp((0.46f * sample_rate - frequency) / (0.04f * sample_rate), 0.0f, 1.0f);
}

struct ModalInfo {
  enum In { kIn };
  enum Param { kModes, kPitch, kDecay, kDamping, kTone, kStretch, kPosition, kWidth, kBRatio, kCoupling };
  enum Out { kLeft, kRight };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr const char* modes_options[] = {
      "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16",
      "17", "18", "19", "20", "21", "22", "23", "24", "25", "26", "27", "28", "29", "30", "31", "32",
      "33", "34", "35", "36", "37", "38", "39", "40", "41", "42", "43", "44", "45", "46", "47", "48",
      "49", "50", "51", "52", "53", "54", "55", "56", "57", "58", "59", "60", "61", "62", "63", "64"};
  static constexpr ParamInfo params[] = {
      {"modes", "Modes", 0.0f, 63.0f, 31.0f, Unit::Choice, modes_options},
      {"pitch", "Pitch", 0.0f, 144.0f, 69.0f, Unit::Semitones, {}, Curve::core(0.0f, 120.0f)},
      {"decay", "Decay", 0.001f, 60.0f, 1.0f, Unit::Seconds, {}, Curve::middle(1.0f)},
      {"damping", "Damping", 0.0f, 3.0f, 0.0f, Unit::Plain, {}, Curve::middle(0.8f)},
      {"tone", "Tone", -1.0f, 1.0f, 0.0f},
      {"stretch", "Stretch", -0.5f, 0.5f, 0.0f, Unit::Plain, {}, Curve::two_sided(0.05f)},
      {"position", "Position", 0.0f, 1.0f, 0.015f, Unit::Plain, {}, Curve::middle(0.2f)},
      {"width", "Width", 0.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::middle(0.75f)},
      {"b_ratio", "B Ratio", 0.25f, 4.0f, 1.0f, Unit::Plain, {}, Curve::logarithmic()},
      {"coupling", "Coupling", 0.0f, 10.0f, 0.0f, Unit::Plain, {}, Curve::middle(2.0f)}};
};

inline const modetable::Table& default_table() {
  static const modetable::Table table = [] {
    modetable::Table t;
    t.name = "Harmonic";
    t.shape = "sin";
    t.modes.resize(32);
    for (size_t i = 0; i < t.modes.size(); ++i) {
      t.modes[i].ratio = double(i + 1);
      t.modes[i].k = double(i + 1);
    }
    return t;
  }();
  return table;
}

inline bool empty_table_b(const Json& table) {
  if (table.is_null()) return true;
  if (table.is_array()) return table.empty();
  if (!table.is_object()) return false;
  if (table.empty()) return true;
  return !table.contains("formula") && table.contains("modes") && table["modes"].is_array() &&
         table["modes"].empty();
}

inline std::shared_ptr<const modetable::Table> load(const Json& data, const Setup&) {
  static std::atomic<uint64_t> revisions{0};
  const bool wrapped = data.is_object() && data.contains("table_a");
  auto table = std::make_shared<modetable::Table>(*modetable::parse(wrapped ? data.at("table_a") : data));
  if (data.is_object() && data.contains("table_b") && !empty_table_b(data.at("table_b"))) {
    table->table_b = modetable::parse(data.at("table_b"));
    if (wrapped) table->source["table_b"] = data.at("table_b");
  }
  table->revision = ++revisions;
  return table;
}

struct Settings {
  enum Index { kPitch, kDecay, kWidth, kBRatio, kDamping, kTone, kStretch, kPosition };
  alignas(16) std::array<float, 8> values{};

  float operator[](Index i) const { return values[size_t(i)]; }
  bool same_half(const Settings& other, size_t first) const {
    const m4 same = f4::load(&values[first]) == f4::load(&other.values[first]);
    return simde_mm_movemask_ps(same.v) == 0xF;
  }
  bool same_shape(const Settings& other) const { return same_half(other, kDamping); }
  bool operator==(const Settings& other) const { return same_half(other, kPitch) && same_shape(other); }
};

struct Tables {
  const modetable::Table* a = nullptr;
  const modetable::Table* b = nullptr;
  uint64_t revision = 0;
  int count_a = 0;
  int count_b = 0;

  bool same_tables(const Tables& other) const {
    return a == other.a && b == other.b && revision == other.revision;
  }
  bool operator==(const Tables& other) const {
    return same_tables(other) && count_a == other.count_a && count_b == other.count_b;
  }
};

struct Bank {
  void clear() {
    g.fill(0.0f);
    r.fill(0.0f);
    h.fill(0.0f);
    target_g.fill(0.0f);
    target_r.fill(0.0f);
    target_h.fill(0.0f);
    delta_g.fill(0.0f);
    delta_r.fill(0.0f);
    delta_h.fill(0.0f);
    left.fill(0.0f);
    right.fill(0.0f);
    target_left.fill(0.0f);
    target_right.fill(0.0f);
    delta_left.fill(0.0f);
    delta_right.fill(0.0f);
    contact.fill(0.0f);
    target_contact.fill(0.0f);
    delta_contact.fill(0.0f);
    state1.fill(0.0f);
    state2.fill(0.0f);
    free_hp.fill(0.0f);
    decay.fill(DecayConstants{});
    base_gain.fill(0.0f);
    stretched_ratio.fill(0.0f);
    decay_ratio.fill(0.0f);
    base_position.fill(0.0f);
    loudest = 0.0f;
    used = 0;
    span = 0;
  }

  void silence_targets_from(int count) {
    for (size_t m = size_t(count); m < size_t(span); ++m) {
      target_g[m] = 0.0f;
      target_r[m] = 0.0f;
      target_h[m] = 0.0f;
      target_left[m] = 0.0f;
      target_right[m] = 0.0f;
      target_contact[m] = 0.0f;
    }
    used = count;
    span = std::max(span, count);
  }

  void copy_targets() {
    for (size_t m = 0; m < size_t(span); ++m) {
      g[m] = target_g[m];
      r[m] = target_r[m];
      h[m] = target_h[m];
      left[m] = target_left[m];
      right[m] = target_right[m];
      contact[m] = target_contact[m];
    }
    span = used;
  }

  void set_deltas(float scale) {
    for (size_t m = 0; m < size_t(span); ++m) {
      delta_g[m] = (target_g[m] - g[m]) * scale;
      delta_r[m] = (target_r[m] - r[m]) * scale;
      delta_h[m] = (target_h[m] - h[m]) * scale;
      delta_left[m] = (target_left[m] - left[m]) * scale;
      delta_right[m] = (target_right[m] - right[m]) * scale;
      delta_contact[m] = (target_contact[m] - contact[m]) * scale;
    }
  }

  void advance(int steps_left) {
    if (steps_left <= 1) {
      copy_targets();
      return;
    }
    for (size_t m = 0; m < size_t(span); ++m) {
      g[m] += delta_g[m];
      r[m] += delta_r[m];
      h[m] += delta_h[m];
      left[m] += delta_left[m];
      right[m] += delta_right[m];
      contact[m] += delta_contact[m];
    }
  }

  alignas(16) std::array<float, 64> g{};
  alignas(16) std::array<float, 64> r{};
  alignas(16) std::array<float, 64> h{};
  alignas(16) std::array<float, 64> target_g{};
  alignas(16) std::array<float, 64> target_r{};
  alignas(16) std::array<float, 64> target_h{};
  alignas(16) std::array<float, 64> delta_g{};
  alignas(16) std::array<float, 64> delta_r{};
  alignas(16) std::array<float, 64> delta_h{};
  alignas(16) std::array<float, 64> left{};
  alignas(16) std::array<float, 64> right{};
  alignas(16) std::array<float, 64> target_left{};
  alignas(16) std::array<float, 64> target_right{};
  alignas(16) std::array<float, 64> delta_left{};
  alignas(16) std::array<float, 64> delta_right{};
  alignas(16) std::array<float, 64> contact{};
  alignas(16) std::array<float, 64> target_contact{};
  alignas(16) std::array<float, 64> delta_contact{};
  alignas(16) std::array<float, 64> state1{};
  alignas(16) std::array<float, 64> state2{};
  alignas(16) std::array<float, 64> free_hp{};
  std::array<DecayConstants, 64> decay{};
  std::array<float, 64> base_gain{};
  std::array<float, 64> stretched_ratio{};
  std::array<float, 64> decay_ratio{};
  std::array<float, 64> base_position{};
  float loudest = 0.0f;
  int used = 64;
  int span = 64;
};

template <bool Batched>
struct BasicModal : ModalInfo {
  static constexpr ModuleInfo info = {"modal", "Modal", inlets, outlets, params, "Physical modeling", "Resonating body from Mode Tables (bar, bell, membrane, glass, vowels...); Table A/B coupling."};

  static std::shared_ptr<const modetable::Table> load(const Json& data, const Setup& setup) {
    return pmo::modal::load(data, setup);
  }

  void prepare(const Setup& setup) {
    sample_rate_ = setup.sample_rate;
    default_table();
  }

  void reset() {
    a_.clear();
    b_.clear();
    coupling_x_ = 0.0f;
    coupling_d_ = 0.0f;
    phase_ = 0;
    ramp_left_ = 0;
    built_ = false;
    first_block_ = true;
  }

  void process(const LaneIo& io) {
    const Tables tables = tables_of(io);
    if (tables.b)
      render<true>(io, tables);
    else
      render<false>(io, tables);
    first_block_ = false;
  }

  const Bank& bank_a() const { return a_; }
  const Bank& bank_b() const { return b_; }

 private:
  static float power(float x, float p) { return math::exp2(math::log2(x) * p); }

  static Tables tables_of(const LaneIo& io) {
    Tables t;
    t.a = io.data<modetable::Table>();
    if (!t.a) t.a = &default_table();
    t.b = t.a->table_b.get();
    if (t.b && t.b->modes.empty()) t.b = nullptr;
    t.revision = t.a->revision;
    const int selected = int(io.value(ModalInfo::kModes)) + 1;
    t.count_a = std::min(selected, int(t.a->modes.size()));
    t.count_b = t.b ? std::min(selected, int(t.b->modes.size())) : 0;
    return t;
  }

  template <bool Coupled>
  static Settings settings_at(const LaneIo& io, int frame) {
    return {{io.param(ModalInfo::kPitch)[frame], io.param(ModalInfo::kDecay)[frame],
             io.param(ModalInfo::kWidth)[frame], Coupled ? io.param(ModalInfo::kBRatio)[frame] : 1.0f,
             io.param(ModalInfo::kDamping)[frame], io.param(ModalInfo::kTone)[frame],
             io.param(ModalInfo::kStretch)[frame], io.param(ModalInfo::kPosition)[frame]}};
  }

  template <bool Coupled>
  static bool steady(const LaneIo& io) {
    return io.steady(ModalInfo::kPitch) && io.steady(ModalInfo::kDecay) && io.steady(ModalInfo::kDamping) &&
           io.steady(ModalInfo::kTone) && io.steady(ModalInfo::kStretch) && io.steady(ModalInfo::kPosition) &&
           io.steady(ModalInfo::kWidth) &&
           (!Coupled || (io.steady(ModalInfo::kBRatio) && io.steady(ModalInfo::kCoupling)));
  }

  bool built_from(const Tables& tables, const Settings& settings) const {
    return built_ && built_tables_ == tables && built_settings_ == settings;
  }

  template <bool Coupled>
  void build(const Tables& tables, const Settings& settings) {
    const bool had_a = built_;
    const bool had_b = built_ && built_tables_.b != nullptr;
    const bool new_tables = !built_ || !built_tables_.same_tables(tables);
    const bool new_shape = !built_ || !(built_tables_ == tables) || !built_settings_.same_shape(settings);
    set_targets(a_, tables.a, tables.count_a, settings, 1.0f, new_shape);
    if (!had_a) a_.copy_targets();
    if constexpr (Coupled) {
      set_targets(b_, tables.b, tables.count_b, settings, settings[Settings::kBRatio], new_shape);
      if (!had_b) b_.copy_targets();
    } else if (had_b) {
      b_.clear();
      coupling_x_ = 0.0f;
      coupling_d_ = 0.0f;
    }
    built_ = true;
    built_tables_ = tables;
    built_settings_ = settings;
    if (!had_a) return;
    if (new_tables)
      ramp_left_ = 64;
    else if (ramp_left_ == 0)
      ramp_left_ = 4;
    const float scale = 1.0f / float(ramp_left_);
    a_.set_deltas(scale);
    if constexpr (Coupled) b_.set_deltas(scale);
  }

  void set_targets(Bank& bank, const modetable::Table* table, int count, const Settings& settings,
                   float pitch_ratio, bool new_shape) {
    const float decay = settings[Settings::kDecay];
    const float width = settings[Settings::kWidth];
    const float f0 = math::note_to_freq(settings[Settings::kPitch]) * pitch_ratio;
    if (new_shape) {
      const float damping = settings[Settings::kDamping];
      const float tone = settings[Settings::kTone];
      const float stretch = settings[Settings::kStretch];
      const float position = settings[Settings::kPosition];
      bank.loudest = 0.0f;
      for (int m = 0; m < count; ++m) {
        const modetable::Mode& source = table->modes[size_t(m)];
        const float ratio = float(source.ratio);
        const float angle = 3.14159265358979323846f * float(source.k) * position;
        const float position_gain = table->shape == "none" ? 1.0f :
            (table->shape == "cos" ? math::cos(angle) : math::sin(angle));
        const float tilt = power(ratio, -tone);
        const float gain = float(source.gain) * tilt * position_gain;
        bank.base_gain[size_t(m)] = gain;
        bank.base_position[size_t(m)] = position_gain;
        bank.loudest = std::max(bank.loudest, std::fabs(gain));
        bank.stretched_ratio[size_t(m)] = power(ratio, 1.0f + stretch);
        bank.decay_ratio[size_t(m)] = power(ratio, -damping);
      }
    }
    bank.silence_targets_from(count);
    float valid_frequencies[64];
    float valid_t60s[64];
    float valid_gains[64];
    float valid_spreads[64];
    float valid_contacts[64];
    size_t valid_modes[64];
    int valid_count = 0;
    for (int m = 0; m < count; ++m) {
      const size_t mode = size_t(m);
      const modetable::Mode& source = table->modes[mode];
      const float frequency = source.fixed ? float(source.hz) : f0 * bank.stretched_ratio[mode];
      const float t60 = source.fixed ? float(source.t60) : decay * float(source.t60) * bank.decay_ratio[mode];
      const float fixed_fade = std::clamp((20000.0f - frequency) / 100.0f, 0.0f, 1.0f);
      const float high_fade = std::min(nyquist_fade(frequency, sample_rate_), fixed_fade);
      const float quiet = std::fabs(bank.base_gain[mode]) < bank.loudest * 1.0e-4f ? 0.0f : 1.0f;
      const float gain = bank.base_gain[mode] * high_fade * quiet * 0.0625f;
      const float spread = count > 1 ? -1.0f + 2.0f * float(m) / float(count - 1) : 0.0f;
      if (frequency > 0.0f && high_fade > 0.0f && quiet != 0.0f) {
        valid_frequencies[valid_count] = frequency;
        valid_t60s[valid_count] = t60;
        valid_gains[valid_count] = gain;
        valid_spreads[valid_count] = spread;
        valid_contacts[valid_count] = bank.base_position[mode];
        valid_modes[valid_count] = mode;
        ++valid_count;
      } else {
        bank.target_g[mode] = 0.0f;
        bank.target_r[mode] = 0.0f;
        bank.target_h[mode] = 0.0f;
        const float drive = std::min(bank.target_r[mode], 1.99f);
        bank.target_left[mode] = gain * drive * (1.0f + width * spread);
        bank.target_right[mode] = gain * drive * (1.0f - width * spread);
        bank.target_contact[mode] = 0.0f;
      }
    }
    for (int base = 0; base < valid_count; base += 4) {
      const int lanes = std::min(4, valid_count - base);
      float frequencies[4] = {0.0f, 0.0f, 0.0f, 0.0f};
      for (int lane = 0; lane < lanes; ++lane) frequencies[lane] = valid_frequencies[base + lane];
      float g0s[4];
      const f4 g0 = math::tan_pi(f4::load(frequencies) / f4(sample_rate_));
      g0.store(g0s);
      for (int lane = 0; lane < lanes; ++lane) {
        const int index = base + lane;
        const size_t mode = valid_modes[index];
        DecayConstants& dec = bank.decay[mode];
        if (!(dec.t60 == valid_t60s[index])) dec = mode_decay(sample_rate_, valid_t60s[index]);
        const Coefficients c = mode_coefficients_from_g0(g0s[lane], valid_frequencies[index], dec);
        bank.target_g[mode] = c.g;
        bank.target_r[mode] = c.r;
        bank.target_h[mode] = c.h;
        const float drive = std::min(c.r, 1.99f);
        const float gain = valid_gains[index] * dec.gain;
        bank.target_left[mode] = gain * drive * (1.0f + width * valid_spreads[index]);
        bank.target_right[mode] = gain * drive * (1.0f - width * valid_spreads[index]);
        bank.target_contact[mode] = valid_contacts[index];
      }
    }
  }

  template <bool Coupled>
  void render(const LaneIo& io, const Tables& tables) {
    const float* in = io.in(ModalInfo::kIn);
    float* left = io.out(ModalInfo::kLeft);
    float* right = io.out(ModalInfo::kRight);
    if (phase_ == 0 && ramp_left_ == 0 && steady<Coupled>(io) &&
        built_from(tables, settings_at<Coupled>(io, io.frames - 1))) {
      const float spring = Coupled ? spring_at(io, io.frames - 1) : 0.0f;
      for (int i = 0; i < io.frames; ++i) render_frame<Coupled>(in[i], tables, left[i], right[i], spring);
      limit_outputs(left, right, io.frames);
      return;
    }
    for (int i = 0; i < io.frames; ++i) {
      if (phase_ == 0) {
        const Settings now = settings_at<Coupled>(io, i);
        if (first_block_ || !built_from(tables, now)) {
          build<Coupled>(tables, now);
          phase_ = 4;
        }
      }
      if (ramp_left_ > 0) {
        a_.advance(ramp_left_);
        if constexpr (Coupled) b_.advance(ramp_left_);
        --ramp_left_;
      }
      render_frame<Coupled>(in[i], tables, left[i], right[i], Coupled ? spring_at(io, i) : 0.0f);
      if (phase_ > 0) --phase_;
    }
    limit_outputs(left, right, io.frames);
  }

  float spring_at(const LaneIo& io, int frame) {
    const float pitch = io.param(ModalInfo::kPitch)[frame];
    if (!(pitch == spring_pitch_)) {
      spring_pitch_ = pitch;
      spring_f0_ = math::note_to_freq(pitch);
    }
    return io.param(ModalInfo::kCoupling)[frame] * kPi * spring_f0_ / sample_rate_;
  }

  template <bool Coupled>
  void render_frame(float input, const Tables& tables, float& left, float& right, float spring) {
    if constexpr (Coupled) {
      if constexpr (Batched)
        process_coupled_batched(input, tables.count_a, tables.count_b, left, right, spring);
      else
        process_coupled_scalar(input, tables.count_a, tables.count_b, left, right, spring);
    } else {
      if constexpr (Batched)
        process_batched(input, tables.count_a, left, right);
      else
        process_scalar(input, tables.count_a, left, right);
    }
  }

  void process_one(int m, float input, float& sum_left, float& sum_right) {
    const size_t mode = size_t(m);
    const float r = a_.r[mode];
    const float g = a_.g[mode];
    const float h = ramp_left_ > 0 ? 1.0f / (1.0f + r * g + g * g) : a_.h[mode];
    const float h_in = (input - (r + g) * a_.state1[mode] - a_.state2[mode]) * h;
    const float bp = g * h_in + a_.state1[mode];
    a_.state1[mode] = g * h_in + bp;
    const float lp = g * bp + a_.state2[mode];
    a_.state2[mode] = g * bp + lp;
    sum_left += a_.left[mode] * bp;
    sum_right += a_.right[mode] * bp;
  }

  void process_scalar(float input, int count, float& left, float& right) {
    float sum_left = 0.0f;
    float sum_right = 0.0f;
    for (int m = 0; m < count; ++m) process_one(m, input, sum_left, sum_right);
    left = sum_left;
    right = sum_right;
  }

  void process_batched(float input, int count, float& left, float& right) {
    float sum_left = 0.0f;
    float sum_right = 0.0f;
    int base = 0;
    const f4 x = f4(input);
    for (; base + 4 <= count; base += 4) {
      const size_t b = size_t(base);
      const f4 g = f4::load(&a_.g[b]);
      const f4 r = f4::load(&a_.r[b]);
      f4 h = f4::load(&a_.h[b]);
      if (ramp_left_ > 0) h = f4(1.0f) / (f4(1.0f) + r * g + g * g);
      f4 state1 = f4::load(&a_.state1[b]);
      f4 state2 = f4::load(&a_.state2[b]);
      const f4 hp = (x - (r + g) * state1 - state2) * h;
      const f4 bp = g * hp + state1;
      state1 = g * hp + bp;
      const f4 lp = g * bp + state2;
      state2 = g * bp + lp;
      state1.store(&a_.state1[b]);
      state2.store(&a_.state2[b]);
      const f4 out_left = f4::load(&a_.left[b]) * bp;
      const f4 out_right = f4::load(&a_.right[b]) * bp;
      float left_values[4];
      float right_values[4];
      out_left.store(left_values);
      out_right.store(right_values);
      sum_left += left_values[0];
      sum_left += left_values[1];
      sum_left += left_values[2];
      sum_left += left_values[3];
      sum_right += right_values[0];
      sum_right += right_values[1];
      sum_right += right_values[2];
      sum_right += right_values[3];
    }
    for (; base < count; ++base) process_one(base, input, sum_left, sum_right);
    left = sum_left;
    right = sum_right;
  }

  void coupled_pass1_scalar(Bank& bank, int count, float input, float& w, float& gsum) {
    for (int m = 0; m < count; ++m) {
      const size_t mode = size_t(m);
      const float r = bank.r[mode];
      const float g = bank.g[mode];
      const float h = ramp_left_ > 0 ? 1.0f / (1.0f + r * g + g * g) : bank.h[mode];
      const float s1 = bank.state1[mode];
      const float s2 = bank.state2[mode];
      const float hp = (input - (r + g) * s1 - s2) * h;
      const float bp = g * hp + s1;
      bank.free_hp[mode] = hp;
      const float c = bank.contact[mode];
      w += c * bp;
      gsum += (c * c) * (g * h);
    }
  }

  void coupled_pass1_batched(Bank& bank, int count, float input, float& w, float& gsum) {
    const f4 x = f4(input);
    int base = 0;
    for (; base + 4 <= count; base += 4) {
      const size_t b = size_t(base);
      const f4 g = f4::load(&bank.g[b]);
      const f4 r = f4::load(&bank.r[b]);
      f4 h = f4::load(&bank.h[b]);
      if (ramp_left_ > 0) h = f4(1.0f) / (f4(1.0f) + r * g + g * g);
      const f4 state1 = f4::load(&bank.state1[b]);
      const f4 state2 = f4::load(&bank.state2[b]);
      const f4 hp = (x - (r + g) * state1 - state2) * h;
      const f4 bp = g * hp + state1;
      hp.store(&bank.free_hp[b]);
      const f4 c = f4::load(&bank.contact[b]);
      const f4 wv = c * bp;
      const f4 gv = (c * c) * (g * h);
      float w_values[4];
      float g_values[4];
      wv.store(w_values);
      gv.store(g_values);
      w += w_values[0];
      w += w_values[1];
      w += w_values[2];
      w += w_values[3];
      gsum += g_values[0];
      gsum += g_values[1];
      gsum += g_values[2];
      gsum += g_values[3];
    }
    for (; base < count; ++base) {
      const size_t mode = size_t(base);
      const float r = bank.r[mode];
      const float g = bank.g[mode];
      const float h = ramp_left_ > 0 ? 1.0f / (1.0f + r * g + g * g) : bank.h[mode];
      const float s1 = bank.state1[mode];
      const float s2 = bank.state2[mode];
      const float hp = (input - (r + g) * s1 - s2) * h;
      const float bp = g * hp + s1;
      bank.free_hp[mode] = hp;
      const float c = bank.contact[mode];
      w += c * bp;
      gsum += (c * c) * (g * h);
    }
  }

  void coupled_pass2_scalar(Bank& bank, int count, float sign, float force,
                            float& sum_left, float& sum_right) {
    for (int m = 0; m < count; ++m) {
      const size_t mode = size_t(m);
      const float r = bank.r[mode];
      const float g = bank.g[mode];
      const float h = ramp_left_ > 0 ? 1.0f / (1.0f + r * g + g * g) : bank.h[mode];
      const float s1 = bank.state1[mode];
      const float s2 = bank.state2[mode];
      const float hp = bank.free_hp[mode] + sign * ((h * bank.contact[mode]) * force);
      const float bp = g * hp + s1;
      bank.state1[mode] = g * hp + bp;
      const float lp = g * bp + s2;
      bank.state2[mode] = g * bp + lp;
      sum_left += bank.left[mode] * bp;
      sum_right += bank.right[mode] * bp;
    }
  }

  void coupled_pass2_batched(Bank& bank, int count, float sign, float force,
                             float& sum_left, float& sum_right) {
    const f4 f = f4(sign * force);
    int base = 0;
    for (; base + 4 <= count; base += 4) {
      const size_t b = size_t(base);
      const f4 g = f4::load(&bank.g[b]);
      const f4 r = f4::load(&bank.r[b]);
      f4 h = f4::load(&bank.h[b]);
      if (ramp_left_ > 0) h = f4(1.0f) / (f4(1.0f) + r * g + g * g);
      const f4 s1 = f4::load(&bank.state1[b]);
      const f4 s2 = f4::load(&bank.state2[b]);
      const f4 c = f4::load(&bank.contact[b]);
      const f4 hp = f4::load(&bank.free_hp[b]) + (h * c) * f;
      const f4 bp = g * hp + s1;
      const f4 next_s1 = g * hp + bp;
      const f4 lp = g * bp + s2;
      const f4 next_s2 = g * bp + lp;
      next_s1.store(&bank.state1[b]);
      next_s2.store(&bank.state2[b]);
      const f4 out_left = f4::load(&bank.left[b]) * bp;
      const f4 out_right = f4::load(&bank.right[b]) * bp;
      float left_values[4];
      float right_values[4];
      out_left.store(left_values);
      out_right.store(right_values);
      sum_left += left_values[0];
      sum_left += left_values[1];
      sum_left += left_values[2];
      sum_left += left_values[3];
      sum_right += right_values[0];
      sum_right += right_values[1];
      sum_right += right_values[2];
      sum_right += right_values[3];
    }
    for (; base < count; ++base) {
      const size_t mode = size_t(base);
      const float r = bank.r[mode];
      const float g = bank.g[mode];
      const float h = ramp_left_ > 0 ? 1.0f / (1.0f + r * g + g * g) : bank.h[mode];
      const float s1 = bank.state1[mode];
      const float s2 = bank.state2[mode];
      const float hp = bank.free_hp[mode] + sign * ((h * bank.contact[mode]) * force);
      const float bp = g * hp + s1;
      bank.state1[mode] = g * hp + bp;
      const float lp = g * bp + s2;
      bank.state2[mode] = g * bp + lp;
      sum_left += bank.left[mode] * bp;
      sum_right += bank.right[mode] * bp;
    }
  }

  void process_coupled_scalar(float input, int count_a, int count_b, float& left, float& right,
                              float spring) {
    float w_a = 0.0f, g_a = 0.0f, w_b = 0.0f, g_b = 0.0f;
    coupled_pass1_scalar(a_, count_a, input, w_a, g_a);
    coupled_pass1_scalar(b_, count_b, input, w_b, g_b);
    const CouplingStep step = coupling_step(coupling_x_, coupling_d_, w_a, w_b, g_a, g_b, spring);
    coupling_x_ = std::clamp(step.stretch, -kCouplingStateLimit, kCouplingStateLimit);
    coupling_d_ = std::clamp(step.d, -kCouplingStateLimit, kCouplingStateLimit);
    const float force = std::clamp(step.force, -kCouplingForceLimit, kCouplingForceLimit);
    float sum_left = 0.0f;
    float sum_right = 0.0f;
    coupled_pass2_scalar(a_, count_a, -1.0f, force, sum_left, sum_right);
    coupled_pass2_scalar(b_, count_b, 1.0f, force, sum_left, sum_right);
    left = sum_left;
    right = sum_right;
  }

  void process_coupled_batched(float input, int count_a, int count_b, float& left, float& right,
                               float spring) {
    float w_a = 0.0f, g_a = 0.0f, w_b = 0.0f, g_b = 0.0f;
    coupled_pass1_batched(a_, count_a, input, w_a, g_a);
    coupled_pass1_batched(b_, count_b, input, w_b, g_b);
    const CouplingStep step = coupling_step(coupling_x_, coupling_d_, w_a, w_b, g_a, g_b, spring);
    coupling_x_ = std::clamp(step.stretch, -kCouplingStateLimit, kCouplingStateLimit);
    coupling_d_ = std::clamp(step.d, -kCouplingStateLimit, kCouplingStateLimit);
    const float force = std::clamp(step.force, -kCouplingForceLimit, kCouplingForceLimit);
    float sum_left = 0.0f;
    float sum_right = 0.0f;
    coupled_pass2_batched(a_, count_a, -1.0f, force, sum_left, sum_right);
    coupled_pass2_batched(b_, count_b, 1.0f, force, sum_left, sum_right);
    left = sum_left;
    right = sum_right;
  }

  float sample_rate_ = 48000.0f;
  Bank a_;
  Bank b_;
  float coupling_x_ = 0.0f;
  float coupling_d_ = 0.0f;
  float spring_pitch_ = std::numeric_limits<float>::quiet_NaN();
  float spring_f0_ = 0.0f;
  int phase_ = 0;
  int ramp_left_ = 0;
  bool built_ = false;
  bool first_block_ = true;
  Tables built_tables_;
  Settings built_settings_;
};

using Modal = BasicModal<true>;
using ModalScalar = BasicModal<false>;

}
