// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/u4.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <cstdint>
#include <type_traits>

namespace pmo::timer_block {

using pmo::dsp::LaneMask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;

struct TimerInfo {
  enum In { kStart, kStop };
  enum Out { kOut, kRate, kRunning };
  static constexpr PortInfo inlets[] = {{"start", "Start"}, {"stop", "Stop"}};
  static constexpr PortInfo outlets[] = {
      {"out", "Time"}, {"rate", "Rate"}, {"running", "Elapsed"}};
};

template <class T>
struct TimerCounter;
template <>
struct TimerCounter<float> {
  using Type = uint32_t;
};
template <>
struct TimerCounter<f4> {
  using Type = pmo::dsp::u4;
};

template <class T>
using TimerCount = typename TimerCounter<T>::Type;

template <class T>
inline T timer_time_seconds(T frames, T sample_rate) {
  return frames / sample_rate;
}

template <class T>
inline T timer_rate(T frames, T sample_rate) {
  return pmo::math::select(frames > T(0.0f), sample_rate / pmo::math::max(frames, T(1.0f)),
                           T(0.0f));
}

template <class T>
inline T timer_elapsed_seconds(T frames, T sample_rate) {
  const T seconds = frames / sample_rate;
  return pmo::math::select(seconds > T(1000.0f), T(1000.0f), seconds);
}

template <class T>
struct TimerState {
  using Cond = LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  using Counter = TimerCount<T>;
  Gate start_gate;
  Gate stop_gate;
  float sample_rate = 48000.0f;
  Counter elapsed_frames = Counter(0u);
  Counter measured_frames = Counter(0u);
  Cond started = pmo::dsp::none_mask<T>();
  Cond measuring = pmo::dsp::none_mask<T>();
  Cond has_measured = pmo::dsp::none_mask<T>();

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    reset_all();
  }

  void reset_all() {
    pmo::dsp::gate_reset_all(start_gate);
    pmo::dsp::gate_reset_all(stop_gate);
    elapsed_frames = Counter(0u);
    measured_frames = Counter(0u);
    started = pmo::dsp::none_mask<T>();
    measuring = pmo::dsp::none_mask<T>();
    has_measured = pmo::dsp::none_mask<T>();
  }

  void reset_lanes(Cond lanes) {
    pmo::dsp::gate_reset_lanes(start_gate, lanes);
    pmo::dsp::gate_reset_lanes(stop_gate, lanes);
    elapsed_frames = pmo::dsp::select(lanes, Counter(0u), elapsed_frames);
    measured_frames = pmo::dsp::select(lanes, Counter(0u), measured_frames);
    started = mask_and(started, mask_not(lanes));
    measuring = mask_and(measuring, mask_not(lanes));
    has_measured = mask_and(has_measured, mask_not(lanes));
  }
};

template <class Io>
inline void process_timer(
    const Io& io, TimerState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = LaneMask<T>;
  using Counter = TimerCount<T>;
  const bool stop_connected = io.connected(TimerInfo::kStop);
  const T* start_p = io.in(TimerInfo::kStart);
  const T* stop_p = io.in(TimerInfo::kStop);
  T* out_p = io.out(TimerInfo::kOut);
  T* rate_p = io.out(TimerInfo::kRate);
  T* running_p = io.out(TimerInfo::kRunning);
  Counter elapsed = state.elapsed_frames;
  Counter measured = state.measured_frames;
  Cond started = state.started;
  Cond measuring = state.measuring;
  Cond has_measured = state.has_measured;
  const T sr = T(state.sample_rate);
  for (int i = 0; i < io.frames; ++i) {
    const Cond start_rise =
        pmo::dsp::gate_rise(state.start_gate, pmo::dsp::finite(start_p[i]));
    const Cond stop_rise =
        pmo::dsp::gate_rise(state.stop_gate, pmo::dsp::finite(stop_p[i]));
    if (stop_connected) {
      const Cond stop_meas = mask_and(stop_rise, measuring);
      measured = pmo::dsp::select(stop_meas, elapsed, measured);
      has_measured = mask_or(has_measured, stop_meas);
      measuring = mask_and(measuring, mask_not(stop_meas));
      started = mask_or(started, start_rise);
      measuring = mask_or(measuring, start_rise);
      elapsed = pmo::dsp::select(start_rise, Counter(0u), elapsed);
    } else {
      const Cond start_meas = mask_and(start_rise, started);
      measured = pmo::dsp::select(start_meas, elapsed, measured);
      has_measured = mask_or(has_measured, start_meas);
      started = mask_or(started, start_rise);
      elapsed = pmo::dsp::select(start_rise, Counter(0u), elapsed);
    }
    const T measured_t = pmo::dsp::to_float(measured);
    const T elapsed_t = pmo::dsp::to_float(elapsed);
    const Cond has_value = mask_and(has_measured, measured_t > T(0.0f));
    out_p[i] = pmo::dsp::finite(
        pmo::math::select(has_value, timer_time_seconds(measured_t, sr), T(0.0f)));
    rate_p[i] = pmo::dsp::finite(
        pmo::math::select(has_value, timer_rate(measured_t, sr), T(0.0f)));
    running_p[i] = pmo::dsp::finite(pmo::math::select(
        started, timer_elapsed_seconds(elapsed_t, sr), T(0.0f)));
    elapsed = pmo::dsp::select(started, pmo::dsp::add_one_saturating(elapsed), elapsed);
  }
  state.elapsed_frames = elapsed;
  state.measured_frames = measured;
  state.started = started;
  state.measuring = measuring;
  state.has_measured = has_measured;
}

struct TimerScalar : TimerInfo {
  static constexpr ModuleInfo info = {
      "timer", "Timer", inlets, outlets, {}, "Clock",
      "Measures time and rate between triggers, plus elapsed time since Start."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_timer(io, state_); }

 private:
  TimerState<float> state_;
};

struct Timer : TimerInfo {
  static constexpr ModuleInfo info = {
      "timer", "Timer", inlets, outlets, {}, "Clock",
      "Measures time and rate between triggers, plus elapsed time since Start."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const GroupIo& io) { process_timer(io, state_); }

 private:
  TimerState<f4> state_;
};

}
