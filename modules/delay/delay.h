// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from vital src/synthesis/effects/delay.h, src/synthesis/effects/delay.cpp and src/synthesis/lookups/memory.h at 636ca0ef517a4db087a6a08a6a8a5e704e21f836 (GPL-3.0-or-later), out of Vital's framework, with the lookup-based interpolation replaced by the DSP kit's Lagrange-3 read; the original header follows.
/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */
#pragma once
#include <pmo/dsp/delay_line.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/svf.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <cmath>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace pmo::delay {

inline constexpr float kCutMin = -36.0f;
inline constexpr float kCutMax = 144.0f;
inline constexpr float kLimit = 3.0f;
inline constexpr float kQ = 0.70710678f;
inline constexpr float kMaxSlew = 0.5f;
inline constexpr float kMaxDelaySeconds = 2.0f;
inline constexpr float kMaxSyncSeconds = 16.0f;
inline constexpr float kSaturationLow = 10.0f;
inline constexpr float kSaturationHigh = 9.0f;
inline constexpr float kSaturationLevel = 0.15f;
inline constexpr int kUpTaps = 6;
inline constexpr int kDownTaps = 13;
inline constexpr float kUp[kUpTaps] = {0.63162682f, -0.19120872f, 0.09393522f, -0.04862917f, 0.02334070f, -0.00906485f};
inline constexpr float kDown[kDownTaps] = {0.49410758f,  0.13670636f,  -0.12314658f, -0.06850470f, 0.05639994f,
                                           0.03850962f,  -0.02854880f, -0.02132194f, 0.01386885f,  0.01074221f,
                                           -0.00575678f, -0.00441971f, 0.00136395f};
inline constexpr int kSaturationLag = (2 * kUpTaps - 1 + kDownTaps) / 2;
inline constexpr float kLoudestFall = 0.95f;
inline constexpr float kShortestRead = float(kSaturationLag + 2);
inline constexpr double kDivisionBeats[] = {1.0 / 12.0, 0.125, 1.0 / 6.0, 0.1875, 0.25,
                                             1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75,
                                             1.0, 4.0 / 3.0, 1.5, 2.0, 8.0 / 3.0,
                                             3.0, 4.0, 6.0, 8.0, 16.0};

using pmo::dsp::all_mask;
using pmo::dsp::mask_any;
using pmo::dsp::mask_or;
using pmo::dsp::none_mask;

template <class T>
using LaneCond = pmo::dsp::LaneMask<T>;

template <class T>
inline T pick(LaneCond<T> m, T a, T b) {
  return math::select(m, a, b);
}

template <class T>
inline T flush_tiny(T x) {
  return pick(math::abs(x) < T(1e-15f), T(0.0f), x);
}

template <class T>
inline T clamp_t(T x, T lo, T hi) {
  return math::min(math::max(x, lo), hi);
}

inline float sqrt_t(float x) { return std::sqrt(x); }
inline f4 sqrt_t(f4 x) { return f4(simde_mm_sqrt_ps(x.v)); }

template <class T>
struct SaturationConsts {
  T gain{};
  T makeup = T(1.0f);
};

template <class T>
inline SaturationConsts<T> make_saturation(T drive) {
  const T gain = drive * (T(kSaturationLow) + T(kSaturationHigh) * drive);
  const T at_level = gain * T(kSaturationLevel);
  const T makeup = sqrt_t(T(1.0f) + at_level * at_level);
  return {gain / makeup, makeup};
}

template <class T, int kSize>
struct Recent {
  T values[2 * kSize] = {};
  int newest = 0;

  void reset() {
    for (T& v : values) v = T();
  }
  void reset(LaneCond<T> lanes) {
    for (T& v : values) v = pick(lanes, T(), v);
  }
  void push(T x) {
    newest = (newest + 1) & (kSize - 1);
    values[newest] = values[newest + kSize] = x;
  }
  const T* back(int count) const { return values + newest + kSize - count; }
};

template <class T>
struct Saturator {
  Recent<T, 32> sound;
  Recent<T, 32> mean;
  Recent<T, 32> curved;
  T last{};
  T loudest{};
  bool idle = true;

  void reset() {
    sound.reset();
    mean.reset();
    curved.reset();
    last = T();
    loudest = T();
  }
  void reset(LaneCond<T> lanes) {
    sound.reset(lanes);
    mean.reset(lanes);
    curved.reset(lanes);
    last = pick(lanes, T(), last);
    loudest = pick(lanes, T(), loudest);
  }
  void bend(T x, T gain) {
    const T a = gain * x;
    const T b = gain * last;
    const T sum = x + last;
    last = x;
    mean.push(sum * T(0.5f));
    curved.push(sum / (sqrt_t(T(1.0f) + a * a) + sqrt_t(T(1.0f) + b * b)));
  }
  static T between(const T* x) {
    T y{};
    for (int k = 0; k < kUpTaps; ++k) y += T(kUp[k]) * (x[k - kUpTaps + 1] + x[-k - kUpTaps]);
    return y;
  }
  void catch_up() {
    last = *sound.back(kDownTaps + kUpTaps);
    for (int ago = kDownTaps; ago > 0; --ago) {
      const T* x = sound.back(ago);
      bend(between(x), T());
      bend(x[1 - kUpTaps], T());
    }
  }
  T step(T x, const SaturationConsts<T>& c, bool active) {
    if (active && idle) catch_up();
    idle = !active;
    sound.push(x);
    loudest = math::max(math::abs(x), loudest * T(kLoudestFall));
    const T* now = sound.back(0);
    const T plain = now[-kSaturationLag];
    if (!active) return plain;
    bend(between(now), c.gain);
    const T reach = c.gain * loudest;
    const T linear = T(1.0f) / (T(1.0f) + reach * reach);
    const T* m = mean.back(kDownTaps);
    const T* b = curved.back(kDownTaps);
    T y = linear * plain;
    for (int k = 0; k < kDownTaps; ++k)
      y += T(kDown[k]) * ((b[k + 1] - linear * m[k + 1]) + (b[-k] - linear * m[-k]));
    bend(now[1 - kUpTaps], c.gain);
    return y;
  }
};

template <class T>
class DelayBuffer {
 public:
  void prepare(int max_delay) {
    size_t n = 8;
    while (n < size_t(max_delay) + 4 + kSaturationLag) n <<= 1;
    buf_.assign(n, T());
    mask_ = n - 1;
    total_ = 0;
    for (int l = 0; l < pmo::kLanes; ++l) start_[l] = 0;
  }
  void reset() { reset(all_mask<T>()); }
  void reset(LaneCond<T> lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      for (int l = 0; l < pmo::kLanes; ++l)
        if (lanes[l]) start_[l] = total_;
    } else if (lanes) {
      start_[0] = total_;
    }
  }
  void push_late(T x) {
    ++total_;
    buf_[size_t(total_ - kSaturationLag) & mask_] = x;
  }
  T read_lagrange3(T delay) const {
    const T fl = math::floor(delay);
    const T f = delay - fl;
    const T one = T(1.0f), two = T(2.0f);
    const T fm1 = f - one, fm2 = f - two, fp1 = f + one;
    const T w0 = -(f * fm1 * fm2) * T(1.0f / 6.0f);
    const T w1 = (fp1 * fm1 * fm2) * T(0.5f);
    const T w2 = -(fp1 * f * fm2) * T(0.5f);
    const T w3 = (fp1 * f * fm1) * T(1.0f / 6.0f);
    return ((tap(fl, -1) * w0 + tap(fl, 0) * w1) + tap(fl, 1) * w2) + tap(fl, 2) * w3;
  }

 private:
  T tap(T fl, int off) const {
    if constexpr (std::is_same_v<T, float>) {
      const int64_t pos = total_ - int64_t(int(fl) + off);
      if (pos <= start_[0]) return T();
      return buf_[size_t(pos) & mask_];
    } else {
      alignas(16) float idx[4];
      fl.store(idx);
      alignas(16) float out[4];
      for (int l = 0; l < 4; ++l) {
        const int64_t pos = total_ - int64_t(int(idx[l]) + off);
        out[l] = pos <= start_[l] ? 0.0f : buf_[size_t(pos) & mask_][l];
      }
      return T::load(out);
    }
  }

  std::vector<T> buf_;
  size_t mask_ = 0;
  int64_t total_ = 0;
  int64_t start_[4] = {};
};

template <class T>
inline T division_beats(T idx) {
  T b = T(float(kDivisionBeats[19]));
  for (int i = 18; i >= 0; --i)
    b = pick(idx == T(float(i)), T(float(kDivisionBeats[size_t(i)])), b);
  return b;
}

template <class T>
struct DelayState {
  DelayBuffer<T> left_buf;
  DelayBuffer<T> right_buf;
  pmo::dsp::Svf<T> hp_left;
  pmo::dsp::Svf<T> lp_left;
  pmo::dsp::Svf<T> hp_right;
  pmo::dsp::Svf<T> lp_right;
  T cur_delay{};
  T max_delay{};
  Saturator<T> saturator_left;
  Saturator<T> saturator_right;
  LaneCond<T> fresh = all_mask<T>();
  float sample_rate = 48000.0f;
  int alloc_delay = 0;
  double last_tempo = 120.0;

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    alloc_delay = int(double(kMaxSyncSeconds) * double(sample_rate)) + 8;
    left_buf.prepare(alloc_delay);
    right_buf.prepare(alloc_delay);
    hp_left.prepare(sample_rate);
    lp_left.prepare(sample_rate);
    hp_right.prepare(sample_rate);
    lp_right.prepare(sample_rate);
    reset_all();
  }

  void reset_all() {
    left_buf.reset();
    right_buf.reset();
    hp_left.reset();
    lp_left.reset();
    hp_right.reset();
    lp_right.reset();
    cur_delay = T();
    max_delay = T();
    saturator_left.reset();
    saturator_right.reset();
    fresh = all_mask<T>();
    last_tempo = 120.0;
  }

  void reset_lanes(LaneCond<T> lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      left_buf.reset(lanes);
      right_buf.reset(lanes);
      hp_left.reset(lanes);
      lp_left.reset(lanes);
      hp_right.reset(lanes);
      lp_right.reset(lanes);
      cur_delay = pick(lanes, T{}, cur_delay);
      max_delay = pick(lanes, T{}, max_delay);
      saturator_left.reset(lanes);
      saturator_right.reset(lanes);
    } else if (lanes) {
      left_buf.reset();
      right_buf.reset();
      hp_left.reset();
      lp_left.reset();
      hp_right.reset();
      lp_right.reset();
      cur_delay = T();
      max_delay = T();
      saturator_left.reset();
      saturator_right.reset();
    } else {
      return;
    }
    fresh = mask_or(fresh, lanes);
  }

  int max_silent() const {
    if constexpr (std::is_same_v<T, f4>) {
      int m = 0;
      for (int l = 0; l < pmo::kLanes; ++l) {
        const float v = max_delay[l];
        const int iv = int(v);
        const int c = v > float(iv) ? iv + 1 : iv;
        m = c > m ? c : m;
      }
      return m;
    } else {
      const float v = max_delay;
      const int iv = int(v);
      return v > float(iv) ? iv + 1 : (iv > 0 ? iv : 0);
    }
  }
};

struct DelayInfo {
  enum In { kLeft, kRight };
  enum Param { kModel, kTime, kSync, kDivision, kFeedback, kLowCut, kHighCut, kDrive, kMix };
  enum Out { kOutLeft = kLeft, kOutRight = kRight };
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", 0}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr const char* model_options[] = {"Stereo", "Ping-pong"};
  static constexpr const char* sync_options[] = {"Free", "Tempo"};
  static constexpr const char* division_options[] = {
      "1/32t", "1/32", "1/16t", "1/32.", "1/16", "1/8t", "1/16.", "1/8", "1/4t", "1/8.",
      "1/4", "1/2t", "1/4.", "1/2", "1t", "1/2.", "1", "1.", "2 bars", "4 bars"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"time", "Time", 0.001f, kMaxDelaySeconds, 0.25f, Unit::Seconds, {}, Curve::middle(0.12f)},
      {"sync", "Sync", 0.0f, 1.0f, 0.0f, Unit::Choice, sync_options},
      {"division", "Division", 0.0f, 19.0f, 7.0f, Unit::Choice, division_options},
      {"feedback", "Feedback", 0.0f, 1.1f, 0.0f, Unit::Plain},
      {"low_cut", "Low Cut", kCutMin, kCutMax, kCutMin, Unit::Semitones, {}, Curve::core(16.0f, 136.0f)},
      {"high_cut", "High Cut", kCutMin, kCutMax, kCutMax, Unit::Semitones, {}, Curve::core(16.0f, 136.0f)},
      {"drive", "Drive", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"mix", "Mix", 0.0f, 1.0f, 0.5f, Unit::Plain}};
};

template <class Io>
inline void process_delay(const Io& io, DelayState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = LaneCond<T>;
  const Transport& tr = io.transport();
  if (tr.playing && tr.tempo > 0.0) state.last_tempo = tr.tempo;
  const float sr = state.sample_rate;
  const T sr_t(sr);
  const T max_samples(float(state.alloc_delay - 2));
  const T free_samples(T(kMaxDelaySeconds) * sr_t);
  const T max_read(float(state.alloc_delay - 2));
  const Cond pingpong = io.value(DelayInfo::kModel) == T(1.0f);
  const Cond sync_tempo = io.value(DelayInfo::kSync) == T(1.0f);
  const T beats = division_beats(io.value(DelayInfo::kDivision));
  const T synced = clamp_t(beats * T(float(60.0 / state.last_tempo)) * sr_t, T(4.0f), max_samples);
  const bool low_steady = io.frames > 0 && io.steady(DelayInfo::kLowCut);
  const bool high_steady = io.frames > 0 && io.steady(DelayInfo::kHighCut);
  const bool mix_steady = io.frames > 0 && io.steady(DelayInfo::kMix);
  const T* in_left = io.in(DelayInfo::kLeft);
  const T* in_right = io.in(DelayInfo::kRight);
  const T* time_p = io.param(DelayInfo::kTime);
  const T* feedback_p = io.param(DelayInfo::kFeedback);
  const T* low_p = io.param(DelayInfo::kLowCut);
  const T* high_p = io.param(DelayInfo::kHighCut);
  const T* drive_p = io.param(DelayInfo::kDrive);
  const T* mix_p = io.param(DelayInfo::kMix);
  T* out_left = io.out(DelayInfo::kLeft);
  T* out_right = io.out(DelayInfo::kRight);
  Cond low_bypass_block = none_mask<T>();
  Cond high_bypass_block = none_mask<T>();
  if (low_steady) {
    low_bypass_block = io.value(DelayInfo::kLowCut) <= T(kCutMin);
    const T freq = math::note_to_freq(io.value(DelayInfo::kLowCut));
    state.hp_left.set(pmo::dsp::SvfMode::Highpass, freq, T(kQ));
    state.hp_right.set(pmo::dsp::SvfMode::Highpass, freq, T(kQ));
  }
  if (high_steady) {
    high_bypass_block = io.value(DelayInfo::kHighCut) >= T(kCutMax);
    const T freq = math::note_to_freq(io.value(DelayInfo::kHighCut));
    state.lp_left.set(pmo::dsp::SvfMode::Lowpass, freq, T(kQ));
    state.lp_right.set(pmo::dsp::SvfMode::Lowpass, freq, T(kQ));
  }
  T wet_block = T(1.0f);
  T dry_block = T(0.0f);
  if (mix_steady) {
    const T angle = io.value(DelayInfo::kMix) * T(1.5707963267948966f);
    wet_block = math::sin(angle);
    dry_block = math::cos(angle);
  }
  const bool drive_steady = io.frames > 0 && io.steady(DelayInfo::kDrive);
  const bool driven = !drive_steady || mask_any(io.value(DelayInfo::kDrive) != T(0.0f));
  const T lim(kLimit);
  SaturationConsts<T> saturation;
  if (drive_steady) saturation = make_saturation(io.value(DelayInfo::kDrive));
  T cur = state.cur_delay;
  T max_seen = state.max_delay;
  Cond fresh = state.fresh;
  for (int i = 0; i < io.frames; ++i) {
    const T free_target = clamp_t(time_p[i] * sr_t, T(4.0f), free_samples);
    const T target = pick(sync_tempo, synced, free_target);
    const T delta = clamp_t(target - cur, T(-kMaxSlew), T(kMaxSlew));
    cur = pick(fresh, target, cur + delta);
    max_seen = math::max(max_seen, math::max(cur, target));
    if (!drive_steady) saturation = make_saturation(drive_p[i]);
    const T read_delay = clamp_t(cur - T(1.0f), T(kShortestRead), max_read);
    const T read_left = state.left_buf.read_lagrange3(read_delay);
    const T read_right = state.right_buf.read_lagrange3(read_delay);
    const T fb = feedback_p[i];
    const T in_l = in_left[i];
    const T in_r = in_right[i];
    const T sent_l = in_l * saturation.makeup;
    const T sent_r = in_r * saturation.makeup;
    T raw_left = sent_l + fb * read_left;
    T raw_right = sent_r + fb * read_right;
    const T cross_left = sent_r + fb * read_right;
    const T cross_right = sent_l + fb * read_left;
    raw_left = pick(pingpong, cross_left, raw_left);
    raw_right = pick(pingpong, cross_right, raw_right);
    raw_left = state.saturator_left.step(raw_left, saturation, driven);
    raw_right = state.saturator_right.step(raw_right, saturation, driven);
    T write_left = flush_tiny(clamp_t(raw_left, -lim, lim));
    T write_right = flush_tiny(clamp_t(raw_right, -lim, lim));
    Cond low_bypass = low_bypass_block;
    Cond high_bypass = high_bypass_block;
    if (!low_steady) {
      low_bypass = low_p[i] <= T(kCutMin);
      const T freq = math::note_to_freq(low_p[i]);
      state.hp_left.set(pmo::dsp::SvfMode::Highpass, freq, T(kQ));
      state.hp_right.set(pmo::dsp::SvfMode::Highpass, freq, T(kQ));
    }
    if (!high_steady) {
      high_bypass = high_p[i] >= T(kCutMax);
      const T freq = math::note_to_freq(high_p[i]);
      state.lp_left.set(pmo::dsp::SvfMode::Lowpass, freq, T(kQ));
      state.lp_right.set(pmo::dsp::SvfMode::Lowpass, freq, T(kQ));
    }
    const T low_left = state.hp_left.process(write_left);
    const T low_right = state.hp_right.process(write_right);
    write_left = pick(low_bypass, write_left, low_left);
    write_right = pick(low_bypass, write_right, low_right);
    const T high_left = state.lp_left.process(write_left);
    const T high_right = state.lp_right.process(write_right);
    write_left = pick(high_bypass, write_left, high_left);
    write_right = pick(high_bypass, write_right, high_right);
    write_left = clamp_t(write_left, -lim, lim);
    write_right = clamp_t(write_right, -lim, lim);
    state.left_buf.push_late(flush_tiny(write_left));
    state.right_buf.push_late(flush_tiny(write_right));
    T wet = wet_block;
    T dry = dry_block;
    if (!mix_steady) {
      const T angle = mix_p[i] * T(1.5707963267948966f);
      wet = math::sin(angle);
      dry = math::cos(angle);
    }
    out_left[i] = flush_tiny(dry * in_l + wet * read_left);
    out_right[i] = flush_tiny(dry * in_r + wet * read_right);
    fresh = none_mask<T>();
  }
  state.cur_delay = cur;
  state.max_delay = max_seen;
  if (io.frames > 0) state.fresh = none_mask<T>();
}

struct DelayScalar : DelayInfo {
  static constexpr ModuleInfo info = {"delay", "Delay", inlets, outlets, params, "Effects", "Stereo or ping-pong, tempo sync."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_delay(io, state_); }
  int max_silent_frames() const { return state_.max_silent(); }

 private:
  DelayState<float> state_;
};

struct Delay : DelayInfo {
  static constexpr ModuleInfo info = {"delay", "Delay", inlets, outlets, params, "Effects", "Stereo or ping-pong, tempo sync."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_delay(io, state_); }
  int max_silent_frames() const { return state_.max_silent(); }

 private:
  DelayState<f4> state_;
};

}
