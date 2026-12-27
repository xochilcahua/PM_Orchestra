// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from eurorack plaits/dsp/noise/clocked_noise.h and plaits/dsp/noise/dust.h at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT), with stmlib::Random replaced by per-Lane generators and the held clocked value taken from the chosen colour; the original header follows.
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
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/pink_noise4.h>
#include <pmo/dsp/rng4.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include "../../third_party/sst-basic-blocks/include/sst/basic-blocks/dsp/PinkNoise.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace pmo::noise {

inline constexpr float kRateMin = 0.0f;
inline constexpr float kBrownPole48 = 0.9987f;
inline constexpr float kBrownGain48 = 0.0265f;
inline constexpr float kBrownAnchorSr = 48000.0f;

inline constexpr float kNoiseGain = 0.75f;
inline constexpr float kBedDensity = 6.0f;
inline constexpr float kGrainSeconds = 0.03f;
inline constexpr float kGrainAttackSeconds = 0.0001f;
inline constexpr float kQuietestGrain = 0.5f;
inline constexpr float kTypicalGrain = 0.736f;
inline constexpr float kMostGrainGain = 2.5f;

using pmo::dsp::LaneMask;
template <class T>
using GateOf = std::conditional_t<std::is_same_v<T, f4>, GateReader4, GateReader>;
template <class T>
inline constexpr int kUsedLanes = std::is_same_v<T, f4> ? 4 : 1;

using pmo::dsp::all_mask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;
using pmo::dsp::none_mask;
inline float pick(bool m, float a, float b) { return m ? a : b; }
inline f4 pick(m4 m, f4 a, f4 b) { return pmo::select(m, a, b); }
inline float lane_of(float v, int) { return v; }
inline float lane_of(f4 v, int lane) { return v[lane]; }

inline float sqrt_t(float x) { return std::sqrt(x); }
inline f4 sqrt_t(f4 x) { return f4(simde_mm_sqrt_ps(x.v)); }

template <class T>
inline T round_peak(T x, T loudness) {
  const T cut = math::min(math::max(x, T(-1.0f)), T(1.0f));
  const T size = math::abs(x);
  const T over = math::max(size - T(kNoiseGain), T(0.0f));
  const T room = T(1.0f - kNoiseGain);
  const T held = size - over + room * math::tanh(over * T(1.0f / (1.0f - kNoiseGain)));
  return math::select(loudness > T(kNoiseGain), math::select(x < T(0.0f), -held, held), cut);
}

template <class T>
struct GrainConsts {
  T probability{};
  T scale{};
  T decay{};
  T bed = T(1.0f);
  T grain{};
};

template <class T>
inline GrainConsts<T> make_grain_consts(T density, float sample_rate) {
  const T probability = density * T(1.0f / sample_rate);
  const T bed = T(kBedDensity) / (density + T(kBedDensity));
  const T grain = T(1.0f) - bed;
  const T root = sqrt_t(math::max(density, T(1e-9f)));
  const T overlap = root * T(kGrainSeconds);
  const T mean = T(kTypicalGrain) * overlap / (overlap + T(1.0f));
  const T power = T(kTypicalGrain * kTypicalGrain) * overlap / (overlap + T(2.0f));
  const T level = bed * bed + T(2.0f) * bed * grain * mean + grain * grain * power;
  const T gain = math::min(T(1.0f) / sqrt_t(level), T(kMostGrainGain));
  return {probability, T(1.0f - kQuietestGrain) / math::max(probability, T(1e-9f)),
          math::exp2(root * T(-1.4426950408889634f / (kGrainSeconds * sample_rate))), bed * gain, grain * gain};
}

template <class T>
struct NoiseState {
  T prev_white{};
  T brown{};
  T phase{};
  T clock_sample{};
  T clock_next{};
  T envelope{};
  T swell{};
  T cached_seed{};
  LaneMask<T> clocked_prev{};
  GateOf<T> gate;
  Rng white_rng[4];
  Rng dust_rng[4];
  pmo::dsp::Xoshiro128StarStar4 white_rng4;
  pmo::dsp::Xoshiro128StarStar4 dust_rng4;
  pmo::dsp::PinkNoise4 pink4;
  sst::basic_blocks::dsp::PinkNoise pink[4];
  float pink_buf[4][16] = {};
  int pink_pos[4] = {16, 16, 16, 16};
  bool valid[4] = {};
  float init_u[4] = {};
  bool drawn[4] = {};
  float sample_rate = 48000.0f;
  float brown_leak = kBrownPole48;
  float brown_gain = kBrownGain48;
  float grain_attack = 1.0f;

  void prepare_state(float sr) {
    sample_rate = sr;
    brown_leak = math::exp2((kBrownAnchorSr / sr) * math::log2(kBrownPole48));
    const float num = 1.0f - brown_leak * brown_leak;
    const float den = 1.0f - kBrownPole48 * kBrownPole48;
    brown_gain = kBrownGain48 * math::exp2(0.5f * math::log2(num / den));
    grain_attack = 1.0f - math::exp2(-1.4426950408889634f / (kGrainAttackSeconds * sr));
    cached_seed = T{};
    for (int l = 0; l < 4; ++l) {
      valid[l] = false;
      drawn[l] = false;
      pink_pos[l] = 16;
    }
    reset_lanes(all_mask<T>());
  }

  void reset_lanes(LaneMask<T> lanes) {
    prev_white = pick(lanes, T{}, prev_white);
    brown = pick(lanes, T{}, brown);
    phase = pick(lanes, T{}, phase);
    clock_sample = pick(lanes, T{}, clock_sample);
    clock_next = pick(lanes, T{}, clock_next);
    envelope = pick(lanes, T{}, envelope);
    swell = pick(lanes, T{}, swell);
    clocked_prev = mask_and(clocked_prev, mask_not(lanes));
    if constexpr (std::is_same_v<T, f4>) {
      gate.reset(lanes);
    } else if (lanes) {
      gate.reset();
    }
  }
};

template <class T>
inline T draw_white(NoiseState<T>& state, pmo::dsp::Xoshiro128StarStar4& white4);
template <>
inline float draw_white<float>(NoiseState<float>& state, pmo::dsp::Xoshiro128StarStar4&) {
  return state.white_rng[0].uniform_signed();
}
template <>
inline f4 draw_white<f4>(NoiseState<f4>&, pmo::dsp::Xoshiro128StarStar4& white4) {
  return white4.uniform_signed();
}

template <class T>
inline T draw_dust(NoiseState<T>& state, pmo::dsp::Xoshiro128StarStar4& dust4);
template <>
inline float draw_dust<float>(NoiseState<float>& state, pmo::dsp::Xoshiro128StarStar4&) {
  return state.dust_rng[0].uniform();
}
template <>
inline f4 draw_dust<f4>(NoiseState<f4>&, pmo::dsp::Xoshiro128StarStar4& dust4) {
  return dust4.uniform();
}

template <class T>
inline T pink_next(NoiseState<T>& state, pmo::dsp::PinkNoise4& pink4);
template <>
inline float pink_next<float>(NoiseState<float>& state, pmo::dsp::PinkNoise4&) {
  if (state.pink_pos[0] >= 16) {
    state.pink[0].generate16(state.pink_buf[0]);
    state.pink_pos[0] = 0;
  }
  return state.pink_buf[0][state.pink_pos[0]++];
}
template <>
inline f4 pink_next<f4>(NoiseState<f4>&, pmo::dsp::PinkNoise4& pink4) {
  return pink4.next();
}

inline uint64_t mix64(uint64_t z) {
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

inline uint32_t seed_bits(float v) {
  const float q = math::floor(math::min(math::max(v, 0.0f), 16777215.0f) + 0.5f);
  return uint32_t(q);
}

inline uint32_t float_bits(float v) {
  uint32_t u;
  std::memcpy(&u, &v, sizeof(u));
  return u;
}

template <class T>
inline void seed_lane(NoiseState<T>& state, int lane, float seed_value, float init_u) {
  const uint64_t base = mix64(uint64_t(seed_bits(seed_value)) + 0x9E3779B97F4A7C15ull +
                              uint64_t(float_bits(init_u)));
  if constexpr (std::is_same_v<T, f4>) {
    Rng white;
    white.seed(mix64(base + 0xA0761D6478BD642Full), 101, 0);
    state.white_rng4.seed_lane(lane, white);
    Rng dust;
    dust.seed(mix64(base + 0xE7037ED1A0B428DBull), 102, 0);
    state.dust_rng4.seed_lane(lane, dust);
    state.pink4.seed_lane(lane, uint32_t(mix64(base + 0x8EBC6AF09C88C6E3ull)) | 1u);
  } else {
    state.white_rng[lane].seed(mix64(base + 0xA0761D6478BD642Full), 101, 0);
    state.dust_rng[lane].seed(mix64(base + 0xE7037ED1A0B428DBull), 102, 0);
    state.pink[lane].reset(uint32_t(mix64(base + 0x8EBC6AF09C88C6E3ull)) | 1u);
  }
  state.pink_pos[lane] = 16;
}

template <class T>
inline void set_cached_seed_lane(NoiseState<T>& state, int lane, float value) {
  if constexpr (std::is_same_v<T, f4>) {
    alignas(16) float c[4];
    state.cached_seed.store(c);
    c[lane] = value;
    state.cached_seed = f4::load(c);
  } else {
    state.cached_seed = value;
  }
}

template <class T>
inline T colour_hat(T colour, T centre) {
  return math::min(math::max(T(1.0f) - math::abs(colour - centre), T(0.0f)), T(1.0f));
}

struct NoiseInfo {
  enum In { kClock };
  enum Param { kColor, kDensity, kRate, kSeed };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"clock", "Clock"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {
      {"color", "Color", 0.0f, 3.0f, 1.0f, Unit::Plain},
      {"density", "Density", 0.0f, 10000.0f, 0.0f, Unit::Plain, {}, Curve::middle(100.0f)},
      {"rate", "Rate", kRateMin, 127.0f, kRateMin, Unit::Semitones},
      {"seed", "Seed", 0.0f, 16777215.0f, 0.0f, Unit::Plain, {}, Curve::linear(), false, true}};
};

template <class Io>
inline void process_noise(const Io& io, NoiseState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const T seed_now = io.value(NoiseInfo::kSeed);
  bool need_draw = false;
  for (int l = 0; l < kUsedLanes<T>; ++l) need_draw = need_draw || !state.drawn[l];
  if (need_draw) {
    const auto drawn_u = io.rng().uniform();
    for (int l = 0; l < kUsedLanes<T>; ++l) {
      if (!state.drawn[l]) {
        state.init_u[l] = lane_of(drawn_u, l);
        state.drawn[l] = true;
      }
    }
  }
  const bool seed_steady = io.frames > 0 && io.steady(NoiseInfo::kSeed);
  if (seed_steady) {
    bool changed[4] = {};
    bool any_changed = false;
    for (int l = 0; l < kUsedLanes<T>; ++l) {
      changed[l] = !state.valid[l] || lane_of(seed_now, l) != lane_of(state.cached_seed, l);
      any_changed = any_changed || changed[l];
    }
    if (any_changed) {
      for (int l = 0; l < kUsedLanes<T>; ++l) {
        if (changed[l]) {
          seed_lane(state, l, lane_of(seed_now, l), state.init_u[l]);
          state.valid[l] = true;
          set_cached_seed_lane(state, l, lane_of(seed_now, l));
        }
      }
    }
  }
  const bool clock_connected = io.connected(NoiseInfo::kClock);
  const LaneMask<T> connected_mask = clock_connected ? all_mask<T>() : none_mask<T>();
  const T inv_sr = T(1.0f / state.sample_rate);
  const T* clock_in = io.in(NoiseInfo::kClock);
  const T* colour_param = io.param(NoiseInfo::kColor);
  const T* density_param = io.param(NoiseInfo::kDensity);
  const T* rate_param = io.param(NoiseInfo::kRate);
  const T* seed_param = io.param(NoiseInfo::kSeed);
  T* out = io.out(NoiseInfo::kOut);
  const bool colour_steady = io.frames > 0 && io.steady(NoiseInfo::kColor);
  const bool density_steady = io.frames > 0 && io.steady(NoiseInfo::kDensity);
  const bool rate_steady = io.frames > 0 && io.steady(NoiseInfo::kRate);
  T hat0 = T(0.0f), hat1 = T(0.0f), hat2 = T(0.0f), hat3 = T(0.0f);
  bool brown_needed = true;
  bool hat0_needed = true, hat1_needed = true, hat2_needed = true;
  if (colour_steady) {
    const T v = io.value(NoiseInfo::kColor);
    hat0 = colour_hat(v, T(0.0f));
    hat1 = colour_hat(v, T(1.0f));
    hat2 = colour_hat(v, T(2.0f));
    hat3 = colour_hat(v, T(3.0f));
    brown_needed = mask_any(hat3 != T(0.0f));
    hat0_needed = mask_any(hat0 != T(0.0f));
    hat1_needed = mask_any(hat1 != T(0.0f));
    hat2_needed = mask_any(hat2 != T(0.0f));
  }
  GrainConsts<T> grains;
  const T density_block = density_steady ? io.value(NoiseInfo::kDensity) : T(0.0f);
  const LaneMask<T> grain_mask_block = density_steady ? (density_block != T(0.0f)) : none_mask<T>();
  const bool grainy = !density_steady || mask_any(grain_mask_block);
  if (density_steady && grainy) grains = make_grain_consts(density_block, state.sample_rate);
  LaneMask<T> rate_mask_block = none_mask<T>();
  T rate_inc_block = T(0.0f);
  if (rate_steady) {
    rate_mask_block = io.value(NoiseInfo::kRate) > T(kRateMin);
    if (mask_any(rate_mask_block))
      rate_inc_block = pick(rate_mask_block, math::note_to_freq(io.value(NoiseInfo::kRate)) * inv_sr, T(0.0f));
  }
  const bool active_all_block =
      clock_connected || (rate_steady && !mask_any(mask_not(rate_mask_block)));
  const bool inc_is_denom_block =
      rate_steady && !mask_any(mask_and(rate_mask_block, rate_inc_block < T(1e-12f)));
  if (!clock_connected && io.frames > 0) {
    if constexpr (std::is_same_v<T, f4>) {
      state.gate.reset(m4::all());
    } else {
      state.gate.reset();
    }
  }
  pmo::dsp::Xoshiro128StarStar4 white4_l = state.white_rng4;
  pmo::dsp::Xoshiro128StarStar4 dust4_l = state.dust_rng4;
  pmo::dsp::PinkNoise4 pink4_l = state.pink4;
  T prev_white_l = state.prev_white;
  T brown_l = state.brown;
  T phase_l = state.phase;
  T clock_sample_l = state.clock_sample;
  T clock_next_l = state.clock_next;
  T envelope_l = state.envelope;
  T swell_l = state.swell;
  LaneMask<T> clocked_prev_l = state.clocked_prev;
  for (int i = 0; i < io.frames; ++i) {
    if (!seed_steady) {
      const T sv = seed_param[i];
      for (int l = 0; l < kUsedLanes<T>; ++l) {
        const float value = lane_of(sv, l);
        if (!state.valid[l] || value != lane_of(state.cached_seed, l)) {
          if constexpr (std::is_same_v<T, f4>) {
            state.white_rng4 = white4_l;
            state.dust_rng4 = dust4_l;
            state.pink4 = pink4_l;
          }
          seed_lane(state, l, value, state.init_u[l]);
          state.valid[l] = true;
          set_cached_seed_lane(state, l, value);
          if constexpr (std::is_same_v<T, f4>) {
            white4_l = state.white_rng4;
            dust4_l = state.dust_rng4;
            pink4_l = state.pink4;
          }
        }
      }
    }
    T h0 = hat0, h1 = hat1, h2 = hat2, h3 = hat3;
    bool need_brown = brown_needed;
    if (!colour_steady) {
      const T colour_value = colour_param[i];
      h0 = colour_hat(colour_value, T(0.0f));
      h1 = colour_hat(colour_value, T(1.0f));
      h2 = colour_hat(colour_value, T(2.0f));
      h3 = colour_hat(colour_value, T(3.0f));
      need_brown = mask_any(h3 != T(0.0f));
    }
    const T w = draw_white<T>(state, white4_l);
    T violet = T(0.0f);
    if (!colour_steady || hat0_needed) violet = (w - prev_white_l) * T(0.5f);
    prev_white_l = w;
    brown_l = brown_l * T(state.brown_leak) + w * T(state.brown_gain);
    T brown = brown_l;
    if (need_brown) brown = math::tanh(brown_l * T(2.0f));
    const T pink = pink_next<T>(state, pink4_l);
    T colour = T(0.0f);
    if (colour_steady) {
      bool started = false;
      if (hat0_needed) {
        colour = violet * hat0;
        started = true;
      }
      if (hat1_needed) {
        if (started) colour += w * hat1;
        else colour = w * hat1;
        started = true;
      }
      if (hat2_needed) {
        if (started) colour += pink * hat2;
        else colour = pink * hat2;
        started = true;
      }
      if (brown_needed) {
        if (started) colour += brown * hat3;
        else colour = brown * hat3;
      }
    } else {
      colour = violet * h0 + w * h1 + pink * h2 + brown * h3;
    }
    const T du = draw_dust<T>(state, dust4_l);
    T loudness = T(kNoiseGain);
    if (grainy) {
      const LaneMask<T> lane_grainy = density_steady ? grain_mask_block : (density_param[i] != T(0.0f));
      if (!density_steady) grains = make_grain_consts(density_param[i], state.sample_rate);
      const T hit = pick(du < grains.probability, T(kQuietestGrain) + du * grains.scale, T(0.0f));
      envelope_l = pick(lane_grainy, math::max(envelope_l * grains.decay, hit), T(0.0f));
      swell_l = pick(lane_grainy, swell_l + (envelope_l - swell_l) * T(state.grain_attack), T(0.0f));
      loudness = T(kNoiseGain) * (grains.bed + grains.grain * swell_l);
    }
    LaneMask<T> rise = none_mask<T>();
    if (clock_connected) {
      if constexpr (std::is_same_v<T, f4>) {
        rise = state.gate.step(clock_in[i]).rise;
      } else {
        rise = state.gate.step(clock_in[i]) == Edge::Rise;
      }
    }
    const LaneMask<T> rate_mask = rate_steady ? rate_mask_block : rate_param[i] > T(kRateMin);
    const LaneMask<T> active = mask_or(rate_mask, connected_mask);
    if (!(active_all_block || mask_any(active))) {
      clocked_prev_l = active;
      out[i] = grainy ? round_peak(colour * loudness, loudness) : math::min(math::max(colour * loudness, T(-1.0f)), T(1.0f));
      continue;
    }
    const LaneMask<T> transition = mask_and(active, mask_not(clocked_prev_l));
    if (mask_any(transition)) {
      clock_sample_l = pick(transition, colour, clock_sample_l);
      clock_next_l = pick(transition, colour, clock_next_l);
      phase_l = pick(transition, T(0.0f), phase_l);
    }
    T inc = T(0.0f);
    if (rate_steady) {
      inc = rate_inc_block;
    } else if (mask_any(rate_mask)) {
      inc = pick(rate_mask, math::note_to_freq(rate_param[i]) * inv_sr, T(0.0f));
    }
    phase_l += inc;
    const LaneMask<T> wrap = mask_and(phase_l >= T(1.0f), rate_mask);
    const T phase_wrapped = pick(wrap, phase_l - T(1.0f), phase_l);
    T this_clock = clock_next_l;
    if (mask_any(wrap)) {
      const T t = math::min(
          math::max(phase_wrapped / (inc_is_denom_block ? inc : math::max(inc, T(1e-12f))), T(0.0f)), T(1.0f));
      const T smooth = t * t * (T(3.0f) - T(2.0f) * t);
      const T discontinuity = colour - clock_sample_l;
      this_clock = pick(wrap, this_clock + discontinuity * (T(0.5f) + T(0.5f) * smooth), this_clock);
      T next_clock = pick(wrap, discontinuity * (T(0.5f) * (T(1.0f) - smooth)), T(0.0f)) +
                     pick(wrap, colour, clock_sample_l);
      clock_sample_l = pick(wrap, colour, clock_sample_l);
      clock_next_l = next_clock;
    } else {
      clock_next_l = T(0.0f) + clock_sample_l;
    }
    phase_l = phase_wrapped;
    const LaneMask<T> external = mask_and(rise, connected_mask);
    if (clock_connected && mask_any(external)) {
      this_clock = pick(external, colour, this_clock);
      clock_sample_l = pick(external, colour, clock_sample_l);
      clock_next_l = pick(external, colour, clock_next_l);
      phase_l = pick(external, T(0.0f), phase_l);
    }
    clocked_prev_l = active;
    const T base = active_all_block ? this_clock : pick(active, this_clock, colour);
    out[i] = grainy ? round_peak(base * loudness, loudness) : math::min(math::max(base * loudness, T(-1.0f)), T(1.0f));
  }
  state.white_rng4 = white4_l;
  state.dust_rng4 = dust4_l;
  state.pink4 = pink4_l;
  state.prev_white = prev_white_l;
  state.brown = brown_l;
  state.phase = phase_l;
  state.clock_sample = clock_sample_l;
  state.clock_next = clock_next_l;
  state.envelope = grainy ? envelope_l : T(0.0f);
  state.swell = grainy ? swell_l : T(0.0f);
  state.clocked_prev = clocked_prev_l;
}

struct NoiseScalar : NoiseInfo {
  static constexpr ModuleInfo info = {"noise", "Noise", inlets, outlets, params, "Oscillators", "White, pink, brown, violet, dust, clocked.", true};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_lanes(true); }
  void process(const pmo::LaneIo& io) { process_noise(io, state_); }

 private:
  NoiseState<float> state_;
};

struct Noise : NoiseInfo {
  static constexpr ModuleInfo info = {"noise", "Noise", inlets, outlets, params, "Oscillators", "White, pink, brown, violet, dust, clocked.", true};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_noise(io, state_); }

 private:
  NoiseState<f4> state_;
};

}
