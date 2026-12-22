// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/svf.h>
#include <pmo/lanes.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::eq {

inline constexpr float kShelfQ = 0.70710678118654752440f;

template <class T>
struct Chain {
  pmo::dsp::Svf<T> low;
  pmo::dsp::Svf<T> bell1;
  pmo::dsp::Svf<T> bell2;
  pmo::dsp::Svf<T> high;

  void prepare(float sr) {
    low.prepare(sr);
    bell1.prepare(sr);
    bell2.prepare(sr);
    high.prepare(sr);
  }
  void reset_all() {
    low.reset();
    bell1.reset();
    bell2.reset();
    high.reset();
  }
  void reset_lanes(pmo::dsp::LaneMask<T> lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      low.reset(lanes);
      bell1.reset(lanes);
      bell2.reset(lanes);
      high.reset(lanes);
    } else {
      reset_all();
    }
  }
};

template <class T>
struct EqState {
  Chain<T> left;
  Chain<T> right;
  bool right_active = false;

  void prepare_state(float sr) {
    left.prepare(sr);
    right.prepare(sr);
  }
  void reset_all() {
    left.reset_all();
    right.reset_all();
  }
  void reset_lanes(pmo::dsp::LaneMask<T> lanes) {
    left.reset_lanes(lanes);
    right.reset_lanes(lanes);
  }
};

struct EqInfo {
  enum In { kLeftIn, kRightIn };
  enum Param {
    kLowFreq,
    kLowGain,
    kBell1Freq,
    kBell1Gain,
    kBell1Q,
    kBell2Freq,
    kBell2Gain,
    kBell2Q,
    kHighFreq,
    kHighGain
  };
  enum Out { kLeftOut, kRightOut };
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", 0}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr ParamInfo params[] = {
      {"low_freq", "Low Freq", 0.0f, 127.0f, 43.35f, Unit::Semitones, {}, Taper::Fine},
      {"low_gain", "Low Gain", -12.0f, 12.0f, 0.0f, Unit::Decibels},
      {"bell1_freq", "Bell 1 Freq", 0.0f, 127.0f, 62.90f, Unit::Semitones, {}, Taper::Fine},
      {"bell1_gain", "Bell 1 Gain", -12.0f, 12.0f, 0.0f, Unit::Decibels},
      {"bell1_q", "Bell 1 Q", 0.5f, 10.0f, 1.0f, Unit::Plain, {}, Taper::Fine},
      {"bell2_freq", "Bell 2 Freq", 0.0f, 127.0f, 102.20f, Unit::Semitones, {}, Taper::Fine},
      {"bell2_gain", "Bell 2 Gain", -12.0f, 12.0f, 0.0f, Unit::Decibels},
      {"bell2_q", "Bell 2 Q", 0.5f, 10.0f, 1.0f, Unit::Plain, {}, Taper::Fine},
      {"high_freq", "High Freq", 0.0f, 127.0f, 119.20f, Unit::Semitones, {}, Taper::Fine},
      {"high_gain", "High Gain", -12.0f, 12.0f, 0.0f, Unit::Decibels}};
};

template <class T>
inline void set_chain(Chain<T>& chain, T low_freq, T low_gain, T bell1_freq, T bell1_gain,
                      T bell1_q, T bell2_freq, T bell2_gain, T bell2_q, T high_freq,
                      T high_gain) {
  chain.low.set(pmo::dsp::SvfMode::LowShelf, math::note_to_freq(low_freq), T(kShelfQ), low_gain);
  chain.bell1.set(pmo::dsp::SvfMode::Bell, math::note_to_freq(bell1_freq), bell1_q, bell1_gain);
  chain.bell2.set(pmo::dsp::SvfMode::Bell, math::note_to_freq(bell2_freq), bell2_q, bell2_gain);
  chain.high.set(pmo::dsp::SvfMode::HighShelf, math::note_to_freq(high_freq), T(kShelfQ), high_gain);
}

template <class T>
inline T process_chain(Chain<T>& chain, T x) {
  T y = chain.low.process(x);
  y = chain.bell1.process(y);
  y = chain.bell2.process(y);
  y = chain.high.process(y);
  return y;
}

template <class Io>
inline void process_eq(const Io& io, EqState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const bool right_connected = io.connected(EqInfo::kRightIn);
  if (right_connected && !state.right_active) {
    if constexpr (std::is_same_v<T, f4>) {
      state.right.reset_lanes(pmo::m4::all());
    } else {
      state.right.reset_all();
    }
    state.right_active = true;
  }
  const bool steady_all =
      io.steady(EqInfo::kLowFreq) && io.steady(EqInfo::kLowGain) &&
      io.steady(EqInfo::kBell1Freq) && io.steady(EqInfo::kBell1Gain) &&
      io.steady(EqInfo::kBell1Q) && io.steady(EqInfo::kBell2Freq) &&
      io.steady(EqInfo::kBell2Gain) && io.steady(EqInfo::kBell2Q) &&
      io.steady(EqInfo::kHighFreq) && io.steady(EqInfo::kHighGain);
  if (steady_all) {
    set_chain<T>(state.left, io.value(EqInfo::kLowFreq), io.value(EqInfo::kLowGain),
                 io.value(EqInfo::kBell1Freq), io.value(EqInfo::kBell1Gain),
                 io.value(EqInfo::kBell1Q), io.value(EqInfo::kBell2Freq),
                 io.value(EqInfo::kBell2Gain), io.value(EqInfo::kBell2Q),
                 io.value(EqInfo::kHighFreq), io.value(EqInfo::kHighGain));
    if (right_connected) {
      set_chain<T>(state.right, io.value(EqInfo::kLowFreq), io.value(EqInfo::kLowGain),
                   io.value(EqInfo::kBell1Freq), io.value(EqInfo::kBell1Gain),
                   io.value(EqInfo::kBell1Q), io.value(EqInfo::kBell2Freq),
                   io.value(EqInfo::kBell2Gain), io.value(EqInfo::kBell2Q),
                   io.value(EqInfo::kHighFreq), io.value(EqInfo::kHighGain));
    }
  }
  const T* left_in = io.in(EqInfo::kLeftIn);
  const T* right_in = io.in(EqInfo::kRightIn);
  const T* low_freq = io.param(EqInfo::kLowFreq);
  const T* low_gain = io.param(EqInfo::kLowGain);
  const T* bell1_freq = io.param(EqInfo::kBell1Freq);
  const T* bell1_gain = io.param(EqInfo::kBell1Gain);
  const T* bell1_q = io.param(EqInfo::kBell1Q);
  const T* bell2_freq = io.param(EqInfo::kBell2Freq);
  const T* bell2_gain = io.param(EqInfo::kBell2Gain);
  const T* bell2_q = io.param(EqInfo::kBell2Q);
  const T* high_freq = io.param(EqInfo::kHighFreq);
  const T* high_gain = io.param(EqInfo::kHighGain);
  T* left_out = io.out(EqInfo::kLeftOut);
  T* right_out = io.out(EqInfo::kRightOut);
  for (int i = 0; i < io.frames; ++i) {
    if (!steady_all) {
      set_chain<T>(state.left, low_freq[i], low_gain[i], bell1_freq[i], bell1_gain[i], bell1_q[i],
                   bell2_freq[i], bell2_gain[i], bell2_q[i], high_freq[i], high_gain[i]);
      if (right_connected) {
        set_chain<T>(state.right, low_freq[i], low_gain[i], bell1_freq[i], bell1_gain[i],
                     bell1_q[i], bell2_freq[i], bell2_gain[i], bell2_q[i], high_freq[i],
                     high_gain[i]);
      }
    }
    const T y = process_chain<T>(state.left, left_in[i]);
    left_out[i] = y;
    right_out[i] = right_connected ? process_chain<T>(state.right, right_in[i]) : y;
  }
  state.right_active = right_connected;
}

struct EqScalar : EqInfo {
  static constexpr ModuleInfo info = {"eq", "EQ", inlets, outlets, params, "Filters", "Low shelf, two bells, high shelf."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_eq(io, state_); }

 private:
  EqState<float> state_;
};

struct Eq : EqInfo {
  static constexpr ModuleInfo info = {"eq", "EQ", inlets, outlets, params, "Filters", "Low shelf, two bells, high shelf."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_eq(io, state_); }

 private:
  EqState<f4> state_;
};

}
