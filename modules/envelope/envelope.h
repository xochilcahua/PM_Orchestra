// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::envelope {

using pmo::dsp::LaneMask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_or;

template <class T>
inline T curve_series(T z) {
  T p = T(1.0f / 5040.0f);
  p = p * z + T(1.0f / 720.0f);
  p = p * z + T(1.0f / 120.0f);
  p = p * z + T(1.0f / 24.0f);
  p = p * z + T(1.0f / 6.0f);
  p = p * z + T(0.5f);
  return p * z + T(1.0f);
}

template <class T>
inline T curve_shape(T frac, T curve) {
  const T b = curve * T(-3.0f);
  const T u = b * T(0.6931471805599453f);
  const T direct = (math::exp2(b * frac) - T(1.0f)) / (math::exp2(b) - T(1.0f));
  const T reach = frac * curve_series(u * frac) / curve_series(u);
  const T shaped = math::select(math::abs(b) < T(0.25f), reach, direct);
  return math::min(math::max(shaped, T(0.0f)), T(1.0f));
}

inline bool same_value(float a, float b) { return a == b; }
inline bool same_value(f4 a, f4 b) { return !mask_any(a != b); }

template <class T>
struct SteadyCurve {
  T b;
  T u;
  T direct_den;
  T small_den;
  pmo::dsp::LaneMask<T> use_small;
  void prepare(T curve) {
    b = curve * T(-3.0f);
    u = b * T(0.6931471805599453f);
    direct_den = math::exp2(b) - T(1.0f);
    small_den = curve_series(u);
    use_small = math::abs(b) < T(0.25f);
  }
  T eval(T frac) const {
    if (!pmo::dsp::mask_any(use_small)) {
      const T direct = (math::exp2(b * frac) - T(1.0f)) / direct_den;
      return math::min(math::max(direct, T(0.0f)), T(1.0f));
    }
    if (!pmo::dsp::mask_any(pmo::dsp::mask_not(use_small))) {
      const T small_val = frac * curve_series(u * frac) / small_den;
      return math::min(math::max(small_val, T(0.0f)), T(1.0f));
    }
    const T small_val = frac * curve_series(u * frac) / small_den;
    const T direct = (math::exp2(b * frac) - T(1.0f)) / direct_den;
    const T shaped = math::select(use_small, small_val, direct);
    return math::min(math::max(shaped, T(0.0f)), T(1.0f));
  }
};

template <class T>
struct EnvelopeState {
  using GateType = std::conditional_t<std::is_same_v<T, float>, pmo::GateReader, pmo::GateReader4>;
  GateType gate;
  T level{};
  T start{};
  T peak{};
  T phase{};
  T stage{};
  float sample_rate = 48000.0f;
  SteadyCurve<T> curve_attack;
  SteadyCurve<T> curve_decay;
  SteadyCurve<T> curve_release;
  T curve_attack_value{};
  T curve_decay_value{};
  T curve_release_value{};
  bool curve_attack_valid = false;
  bool curve_decay_valid = false;
  bool curve_release_valid = false;
  void reset() {
    gate.reset();
    level = T(0.0f);
    start = T(0.0f);
    peak = T(0.0f);
    phase = T(0.0f);
    stage = T(0.0f);
    curve_attack_valid = false;
    curve_decay_valid = false;
    curve_release_valid = false;
  }
  void reset(m4 lanes) {
    gate.reset(lanes);
    level = math::select(lanes, T(0.0f), level);
    start = math::select(lanes, T(0.0f), start);
    peak = math::select(lanes, T(0.0f), peak);
    phase = math::select(lanes, T(0.0f), phase);
    stage = math::select(lanes, T(0.0f), stage);
    curve_attack_valid = false;
    curve_decay_valid = false;
    curve_release_valid = false;
  }
};

struct EnvelopeInfo {
  enum In { kGate, kVelocity };
  enum Param { kDelay, kAttack, kDecay, kSustain, kRelease, kAttackCurve, kDecayCurve, kReleaseCurve,
               kVelocityAmount };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"gate", "Gate"}, {"velocity", "Velocity"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {
      {"delay", "Delay", 0.0f, 30.0f, 0.0f, Unit::Seconds, {}, Taper::Fine},
      {"attack", "Attack", 0.0f, 30.0f, 0.010f, Unit::Seconds, {}, Taper::Fine},
      {"decay", "Decay", 0.0f, 30.0f, 0.100f, Unit::Seconds, {}, Taper::Fine},
      {"sustain", "Sustain", 0.0f, 1.0f, 0.5f, Unit::Plain},
      {"release", "Release", 0.0f, 30.0f, 0.200f, Unit::Seconds, {}, Taper::Fine},
      {"attack_curve", "Attack Curve", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"decay_curve", "Decay Curve", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"release_curve", "Release Curve", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"velocity_amount", "Velocity Amount", 0.0f, 1.0f, 1.0f, Unit::Plain}};
};

template <class Io>
inline void process_envelope(const Io& io, EnvelopeState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const T* gate = io.in(EnvelopeInfo::kGate);
  const T* velocity = io.in(EnvelopeInfo::kVelocity);
  const T* delay = io.param(EnvelopeInfo::kDelay);
  const T* attack = io.param(EnvelopeInfo::kAttack);
  const T* decay = io.param(EnvelopeInfo::kDecay);
  const T* sustain = io.param(EnvelopeInfo::kSustain);
  const T* release = io.param(EnvelopeInfo::kRelease);
  const T* attack_curve = io.param(EnvelopeInfo::kAttackCurve);
  const T* decay_curve = io.param(EnvelopeInfo::kDecayCurve);
  const T* release_curve = io.param(EnvelopeInfo::kReleaseCurve);
  const T* amount = io.param(EnvelopeInfo::kVelocityAmount);
  T* out = io.out(EnvelopeInfo::kOut);
  const bool velocity_connected = io.connected(EnvelopeInfo::kVelocity);
  const T fs(state.sample_rate);
  T level = state.level;
  T start = state.start;
  T peak = state.peak;
  T phase = state.phase;
  T stage = state.stage;
  const bool steady_delay = io.steady(EnvelopeInfo::kDelay);
  const bool steady_attack = io.steady(EnvelopeInfo::kAttack);
  const bool steady_decay = io.steady(EnvelopeInfo::kDecay);
  const bool steady_sustain = io.steady(EnvelopeInfo::kSustain);
  const bool steady_release = io.steady(EnvelopeInfo::kRelease);
  const bool steady_attack_curve = io.steady(EnvelopeInfo::kAttackCurve);
  const bool steady_decay_curve = io.steady(EnvelopeInfo::kDecayCurve);
  const bool steady_release_curve = io.steady(EnvelopeInfo::kReleaseCurve);
  const bool steady_amount = io.steady(EnvelopeInfo::kVelocityAmount);
  const T dur_delay_block =
      steady_delay ? math::floor(io.value(EnvelopeInfo::kDelay) * fs + T(0.5f)) : T(0.0f);
  const T dur_attack_block =
      steady_attack ? math::floor(io.value(EnvelopeInfo::kAttack) * fs + T(0.5f)) : T(0.0f);
  const T dur_decay_block =
      steady_decay ? math::floor(io.value(EnvelopeInfo::kDecay) * fs + T(0.5f)) : T(0.0f);
  const T dur_release_block =
      steady_release ? math::floor(io.value(EnvelopeInfo::kRelease) * fs + T(0.5f)) : T(0.0f);
  const T sustain_block =
      steady_sustain ? math::min(math::max(io.value(EnvelopeInfo::kSustain), T(0.0f)), T(1.0f))
                     : T(0.0f);
  const T amount_block =
      steady_amount ? math::min(math::max(io.value(EnvelopeInfo::kVelocityAmount), T(0.0f)), T(1.0f))
                    : T(0.0f);
  const T one_minus_amount_block = T(1.0f) - amount_block;
  T new_peak_block{};
  if (steady_amount && !velocity_connected) {
    new_peak_block = math::min(math::max(one_minus_amount_block + amount_block * T(1.0f), T(0.0f)), T(1.0f));
  }
  for (int i = 0; i < io.frames; ++i) {
    LaneMask<T> rise{};
    LaneMask<T> fall_edge{};
    if constexpr (std::is_same_v<T, float>) {
      const pmo::Edge edge = state.gate.step(gate[i]);
      rise = edge == pmo::Edge::Rise;
      fall_edge = edge == pmo::Edge::Fall;
    } else {
      const pmo::GateReader4::Edges edges = state.gate.step(gate[i]);
      rise = edges.rise;
      fall_edge = edges.fall;
    }
    const T vel_sample = velocity_connected ? math::min(math::max(velocity[i], T(0.0f)), T(1.0f)) : T(1.0f);
    const T amt = steady_amount ? amount_block : math::min(math::max(amount[i], T(0.0f)), T(1.0f));
    const T new_peak =
        (steady_amount && !velocity_connected)
            ? new_peak_block
            : math::min(math::max((steady_amount ? one_minus_amount_block : T(1.0f) - amt) +
                                      amt * vel_sample,
                                  T(0.0f)),
                        T(1.0f));
    start = math::select(rise, level, start);
    peak = math::select(rise, new_peak, peak);
    stage = math::select(rise, T(1.0f), stage);
    phase = math::select(rise, T(0.0f), phase);
    const LaneMask<T> fall =
        mask_and(fall_edge, mask_or(stage == T(1.0f), mask_or(stage == T(2.0f), stage == T(3.0f))));
    start = math::select(fall, level, start);
    stage = math::select(fall, T(4.0f), stage);
    phase = math::select(fall, T(0.0f), phase);
    const LaneMask<T> advancing =
        mask_or(stage == T(1.0f), mask_or(stage == T(2.0f), stage == T(4.0f)));
    phase = math::select(advancing, phase + T(1.0f), phase);
    const auto frac_of = [](T dur, T ph) {
      const T raw = ph / dur;
      const T clamped = math::min(math::max(raw, T(0.0f)), T(1.0f));
      return math::select(dur > T(0.0f), clamped, T(1.0f));
    };
    const T sustain_level =
        peak * (steady_sustain ? sustain_block : math::min(math::max(sustain[i], T(0.0f)), T(1.0f)));
    LaneMask<T> done_attack{};
    LaneMask<T> done_decay{};
    LaneMask<T> done_release{};
    T attack_level{};
    T decay_level{};
    T release_level{};
    if (mask_any(stage == T(1.0f))) {
      const T dur_delay = steady_delay ? dur_delay_block : math::floor(delay[i] * fs + T(0.5f));
      const T dur_attack = steady_attack ? dur_attack_block : math::floor(attack[i] * fs + T(0.5f));
      if (steady_attack_curve) {
        const T cv = io.value(EnvelopeInfo::kAttackCurve);
        if (!state.curve_attack_valid || !same_value(state.curve_attack_value, cv)) {
          state.curve_attack.prepare(cv);
          state.curve_attack_value = cv;
          state.curve_attack_valid = true;
        }
      }
      const T elapsed = phase - dur_delay;
      const T frac = math::select(elapsed > T(0.0f), frac_of(dur_attack, elapsed), T(0.0f));
      const T shaped =
          steady_attack_curve ? state.curve_attack.eval(frac) : curve_shape(frac, attack_curve[i]);
      attack_level = start + (peak - start) * shaped;
      const T span = dur_delay + math::max(dur_attack, T(1.0f));
      done_attack = mask_and(stage == T(1.0f), phase >= span);
    }
    if (mask_any(stage == T(2.0f))) {
      const T dur_decay = steady_decay ? dur_decay_block : math::floor(decay[i] * fs + T(0.5f));
      if (steady_decay_curve) {
        const T cv = io.value(EnvelopeInfo::kDecayCurve);
        if (!state.curve_decay_valid || !same_value(state.curve_decay_value, cv)) {
          state.curve_decay.prepare(-cv);
          state.curve_decay_value = cv;
          state.curve_decay_valid = true;
        }
      }
      const T frac = frac_of(dur_decay, phase);
      const T shaped =
          steady_decay_curve ? state.curve_decay.eval(frac) : curve_shape(frac, -decay_curve[i]);
      decay_level = start + (sustain_level - start) * shaped;
      done_decay = mask_and(stage == T(2.0f), phase >= dur_decay);
    }
    if (mask_any(stage == T(4.0f))) {
      const T dur_release = steady_release ? dur_release_block : math::floor(release[i] * fs + T(0.5f));
      if (steady_release_curve) {
        const T cv = io.value(EnvelopeInfo::kReleaseCurve);
        if (!state.curve_release_valid || !same_value(state.curve_release_value, cv)) {
          state.curve_release.prepare(-cv);
          state.curve_release_value = cv;
          state.curve_release_valid = true;
        }
      }
      const T frac = frac_of(dur_release, phase);
      const T shaped =
          steady_release_curve ? state.curve_release.eval(frac) : curve_shape(frac, -release_curve[i]);
      release_level = start + (T(0.0f) - start) * shaped;
      done_release = mask_and(stage == T(4.0f), phase >= dur_release);
    }
    T next_level = math::select(stage == T(1.0f), attack_level,
                                math::select(stage == T(2.0f), decay_level,
                                             math::select(stage == T(4.0f), release_level,
                                                          math::select(stage == T(3.0f), sustain_level, T(0.0f)))));
    next_level = math::min(math::max(next_level, T(0.0f)), T(1.0f));
    start = math::select(done_attack, peak,
                         math::select(done_decay, sustain_level, math::select(done_release, T(0.0f), start)));
    stage = math::select(done_attack, T(2.0f),
                         math::select(done_decay, T(3.0f), math::select(done_release, T(0.0f), stage)));
    phase = math::select(mask_or(done_attack, mask_or(done_decay, done_release)), T(0.0f), phase);
    level = next_level;
    out[i] = level;
  }
  state.level = level;
  state.start = start;
  state.peak = peak;
  state.phase = phase;
  state.stage = stage;
}

struct EnvelopeScalar : EnvelopeInfo {
  static constexpr ModuleInfo info = {"envelope", "Envelope", inlets, outlets, params, "Modulation", "ADSR with curve and velocity."};
  void prepare(const pmo::Setup& setup) {
    state_.sample_rate = setup.sample_rate;
    reset();
  }
  void reset() { state_.reset(); }
  void process(const pmo::LaneIo& io) { process_envelope(io, state_); }

 private:
  EnvelopeState<float> state_;
};

struct Envelope : EnvelopeInfo {
  static constexpr ModuleInfo info = {"envelope", "Envelope", inlets, outlets, params, "Modulation", "ADSR with curve and velocity."};
  void prepare(const pmo::Setup& setup) {
    state_.sample_rate = setup.sample_rate;
    reset(m4::all());
  }
  void reset(m4 lanes) { state_.reset(lanes); }
  void process(const pmo::GroupIo& io) { process_envelope(io, state_); }

 private:
  EnvelopeState<f4> state_;
};

}
