// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <cmath>
#include <type_traits>

namespace pmo::lfo {

inline constexpr float kTwoPi = 6.283185307179586f;
inline constexpr float kPi = 3.141592653589793f;
inline constexpr double kDivisionBeats[] = {1.0 / 12.0, 0.125, 1.0 / 6.0, 0.1875, 0.25,
                                            1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75,
                                            1.0, 4.0 / 3.0, 1.5, 2.0, 8.0 / 3.0,
                                            3.0, 4.0, 6.0, 8.0, 16.0};

using pmo::dsp::all_mask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;
using pmo::dsp::none_mask;

inline bool gate_rise(GateReader& g, float x) { return g.step(x) == Edge::Rise; }
inline m4 gate_rise(GateReader4& g, f4 x) { return g.step(x).rise; }
inline void gate_reset_all(GateReader& g) { g.reset(); }
inline void gate_reset_all(GateReader4& g) { g.reset(m4::all()); }
inline void gate_reset_mask(GateReader& g, bool) { g.reset(); }
inline void gate_reset_mask(GateReader4& g, m4 lanes) { g.reset(lanes); }

template <class T>
struct LfoState {
  using Cond = pmo::dsp::LaneMask<T>;
  using Gate = std::conditional_t<std::is_same_v<T, float>, GateReader, GateReader4>;
  T phase = T(0.0f);
  T prev_phase = T(0.0f);
  T comp = T(0.0f);
  T rand_cur = T(0.0f);
  T rand_prev = T(0.0f);
  T rand_next = T(0.0f);
  Gate gate;
  Cond fresh = all_mask<T>();
  Cond pending = none_mask<T>();
  Cond prev_tempo = none_mask<T>();
  Cond shifted = none_mask<T>();
  bool was_playing = false;
  float sample_rate = 48000.0f;
  float inv_sr = 1.0f / 48000.0f;
  double last_tempo = 120.0;
  void reset_all() {
    phase = T(0.0f);
    prev_phase = T(0.0f);
    comp = T(0.0f);
    rand_cur = T(0.0f);
    rand_prev = T(0.0f);
    rand_next = T(0.0f);
    gate_reset_all(gate);
    fresh = all_mask<T>();
    pending = none_mask<T>();
    prev_tempo = none_mask<T>();
    shifted = none_mask<T>();
    was_playing = false;
    last_tempo = 120.0;
  }
  void reset_mask(Cond lanes) {
    phase = math::select(lanes, T(0.0f), phase);
    prev_phase = math::select(lanes, T(0.0f), prev_phase);
    comp = math::select(lanes, T(0.0f), comp);
    fresh = mask_or(fresh, lanes);
    pending = mask_and(pending, mask_not(lanes));
    prev_tempo = mask_and(prev_tempo, mask_not(lanes));
    shifted = mask_and(shifted, mask_not(lanes));
    gate_reset_mask(gate, lanes);
  }
};

inline double division_beats_d(double idx) {
  if (!(idx >= 0.0 && idx <= 19.0)) return kDivisionBeats[19];
  const int i = int(idx);
  if (double(i) != idx) return kDivisionBeats[19];
  return kDivisionBeats[size_t(i)];
}

template <class T>
inline T division_beats(T idx) {
  if constexpr (std::is_same_v<T, float>) {
    return T(float(division_beats_d(double(idx))));
  } else {
    alignas(16) float v[4];
    idx.store(v);
    alignas(16) float out[4];
    for (int l = 0; l < 4; ++l) out[l] = float(division_beats_d(double(v[l])));
    return T::load(out);
  }
}

struct LfoInfo {
  enum In { kReset };
  enum Param { kShape, kRate, kSync, kDivision, kPhaseOffset };
  enum Out { kOut, kPhase };
  static constexpr PortInfo inlets[] = {{"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"phase", "Phase"}};
  static constexpr const char* shape_options[] = {"Sine", "Triangle", "Saw",
                                                  "Square", "Sample and Hold", "Smooth Random"};
  static constexpr const char* sync_options[] = {"Free", "Tempo"};
  static constexpr const char* division_options[] = {
      "1/32t", "1/32", "1/16t", "1/32.", "1/16", "1/8t", "1/16.", "1/8", "1/4t", "1/8.",
      "1/4", "1/2t", "1/4.", "1/2", "1t", "1/2.", "1", "1.", "2 bars", "4 bars"};
  static constexpr ParamInfo params[] = {
      {"shape", "Shape", 0.0f, 5.0f, 0.0f, Unit::Choice, shape_options},
      {"rate", "Rate", 0.01f, 100.0f, 1.0f, Unit::Hertz, {}, Taper::Fine},
      {"sync", "Sync", 0.0f, 1.0f, 0.0f, Unit::Choice, sync_options},
      {"division", "Division", 0.0f, 19.0f, 10.0f, Unit::Choice, division_options},
      {"phase_offset", "Phase Offset", 0.0f, 1.0f, 0.0f, Unit::Plain}};
};

template <class Io>
inline void process_lfo(const Io& io, LfoState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const Transport& tr = io.transport();
  if (tr.playing && tr.tempo > 0.0) state.last_tempo = tr.tempo;
  const double sr = double(state.sample_rate);
  const bool play_start = tr.playing && !state.was_playing;
  const T div_beats = division_beats(io.value(LfoInfo::kDivision));
  const T tempo_factor = T(float((state.last_tempo / 60.0) / sr));
  const T tempo_inc = tempo_factor / div_beats;
  const double tempo_step = (tr.playing ? tr.tempo : state.last_tempo) / (60.0 * sr);
  double inv_div[4] = {};
  if constexpr (std::is_same_v<T, float>) {
    inv_div[0] = 1.0 / division_beats_d(double(io.value(LfoInfo::kDivision)));
  } else {
    const T idx_value = io.value(LfoInfo::kDivision);
    for (int l = 0; l < 4; ++l) inv_div[l] = 1.0 / division_beats_d(double(idx_value[l]));
  }
  const T* reset = io.in(LfoInfo::kReset);
  const T* shape_p = io.param(LfoInfo::kShape);
  const T* rate_p = io.param(LfoInfo::kRate);
  const T* sync_p = io.param(LfoInfo::kSync);
  const T* offset_p = io.param(LfoInfo::kPhaseOffset);
  T* out = io.out(LfoInfo::kOut);
  T* phase_out = io.out(LfoInfo::kPhase);
  for (int i = 0; i < io.frames; ++i) {
    const Cond rise = gate_rise(state.gate, reset[i]);
    const T shape_i = shape_p[i];
    const Cond is_tempo = sync_p[i] == T(1.0f);
    const Cond tempo_playing = tr.playing ? is_tempo : none_mask<T>();
    const Cond entering = mask_and(tempo_playing, mask_not(state.prev_tempo));
    const Cond fresh = state.fresh;
    const Cond restart = mask_or(mask_or(fresh, rise), entering);
    const T offset_raw = offset_p[i];
    const T offset = math::select(offset_raw >= T(1.0f), T(0.0f), offset_raw);
    Cond shifted = mask_and(state.shifted, mask_not(entering));
    if (play_start && i == 0) shifted = none_mask<T>();
    shifted = mask_or(shifted, mask_and(rise, tempo_playing));
    state.shifted = shifted;
    const Cond use_grid = mask_and(tempo_playing, mask_not(shifted));
    T derived{};
    if (mask_any(use_grid)) {
      if constexpr (std::is_same_v<T, float>) {
        const double raw = (tr.beat + double(i) * tempo_step) * inv_div[0] + double(offset_p[i]);
        derived = T(float(raw - std::floor(raw)));
      } else {
        const f4 off = offset_p[i];
        float vals[4];
        for (int l = 0; l < 4; ++l) {
          const double raw = (tr.beat + double(i) * tempo_step) * inv_div[l] + double(off[l]);
          vals[l] = float(raw - std::floor(raw));
        }
        derived = f4(vals[0], vals[1], vals[2], vals[3]);
      }
    }
    const Cond tempo_wrap = derived < state.prev_phase;
    const T free_phase = math::select(restart, offset, state.phase);
    T phase = math::select(use_grid, derived, free_phase);
    phase = math::select(rise, offset, phase);
    Cond wrap_ev = mask_or(state.pending, mask_and(tempo_wrap, use_grid));
    wrap_ev = mask_and(wrap_ev, mask_not(restart));
    T ua;
    T ub;
    if constexpr (std::is_same_v<T, float>) {
      io.rng().uniform2(ua, ub);
    } else {
      GroupRng rng = io.rng();
      rng.uniform2(ua, ub);
    }
    const T da = T(2.0f) * ua - T(1.0f);
    const T db = T(2.0f) * ub - T(1.0f);
    const T old_next = state.rand_next;
    state.rand_cur = math::select(restart, da, math::select(wrap_ev, da, state.rand_cur));
    state.rand_prev = math::select(restart, da, math::select(wrap_ev, old_next, state.rand_prev));
    state.rand_next = math::select(restart, db, math::select(wrap_ev, da, state.rand_next));
    state.pending = none_mask<T>();
    state.fresh = none_mask<T>();
    const Cond m_sine = shape_i == T(0.0f);
    const Cond m_tri = shape_i == T(1.0f);
    const Cond m_saw = shape_i == T(2.0f);
    const Cond m_square = shape_i == T(3.0f);
    const Cond m_sh = shape_i == T(4.0f);
    const Cond m_smooth = shape_i == T(5.0f);
    T value = T(0.0f);
    if (mask_any(m_sine)) value = math::select(m_sine, math::sin(T(kTwoPi) * phase), value);
    if (mask_any(m_tri))
      value = math::select(m_tri,
                           math::select(phase < T(0.5f), T(-1.0f) + T(4.0f) * phase,
                                        T(3.0f) - T(4.0f) * phase),
                           value);
    if (mask_any(m_saw)) value = math::select(m_saw, T(2.0f) * phase - T(1.0f), value);
    if (mask_any(m_square))
      value = math::select(m_square, math::select(phase < T(0.5f), T(1.0f), T(-1.0f)), value);
    if (mask_any(m_sh)) value = math::select(m_sh, state.rand_cur, value);
    if (mask_any(m_smooth)) {
      const T s = T(0.5f) - T(0.5f) * math::cos(T(kPi) * phase);
      value = math::select(m_smooth, state.rand_prev + (state.rand_next - state.rand_prev) * s, value);
    }
    out[i] = value;
    phase_out[i] = phase;
    const Cond hard = mask_or(restart, use_grid);
    state.comp = math::select(hard, T(0.0f), state.comp);
    const T inc = math::select(is_tempo, tempo_inc, rate_p[i] * T(state.inv_sr));
    const T y = inc - state.comp;
    const T t = phase + y;
    state.comp = (t - phase) - y;
    Cond wrapped = t >= T(1.0f);
    T next_phase = math::select(wrapped, t - T(1.0f), t);
    const Cond wrapped2 = next_phase >= T(1.0f);
    next_phase = math::select(wrapped2, next_phase - T(1.0f), next_phase);
    wrapped = mask_or(wrapped, wrapped2);
    state.phase = next_phase;
    state.pending = wrapped;
    state.prev_phase = phase;
    state.prev_tempo = tempo_playing;
  }
  state.was_playing = tr.playing;
}

struct LfoScalar : LfoInfo {
  static constexpr ModuleInfo info = {"lfo", "LFO", inlets, outlets, params, "Modulation", "Sine, triangle, saw, square, sample-and-hold, smooth random; Hz or tempo-synced."};
  void prepare(const pmo::Setup& setup) {
    state_.sample_rate = setup.sample_rate > 0.0f ? setup.sample_rate : 48000.0f;
    state_.inv_sr = 1.0f / state_.sample_rate;
    state_.reset_all();
  }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_lfo(io, state_); }

 private:
  LfoState<float> state_;
};

struct Lfo : LfoInfo {
  static constexpr ModuleInfo info = {"lfo", "LFO", inlets, outlets, params, "Modulation", "Sine, triangle, saw, square, sample-and-hold, smooth random; Hz or tempo-synced."};
  void prepare(const pmo::Setup& setup) {
    state_.sample_rate = setup.sample_rate > 0.0f ? setup.sample_rate : 48000.0f;
    state_.inv_sr = 1.0f / state_.sample_rate;
    state_.reset_all();
  }
  void reset(m4 lanes) { state_.reset_mask(lanes); }
  void process(const pmo::GroupIo& io) { process_lfo(io, state_); }

 private:
  LfoState<f4> state_;
};

}
