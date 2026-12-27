// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <type_traits>

namespace pmo::gate_delay_block {

using pmo::dsp::LaneMask;

inline int64_t round_half_up_i64(double x) {
  const double f = std::floor(x);
  return static_cast<int64_t>(x - f >= 0.5 ? f + 1.0 : f);
}

struct GateDelayInfo {
  enum In { kIn };
  enum Param { kTime };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ParamInfo params[] = {
      {"time", "Time", 0.0f, 2.0f, 0.1f, Unit::Seconds, {}, Curve::middle(0.2f)}};
};

template <class T, class Mask>
inline bool mask_lane(Mask m, int lane) {
  if constexpr (std::is_same_v<T, float>) {
    return lane == 0 && m;
  } else {
    return m[lane];
  }
}

inline uint32_t mask_bits(bool m) { return m ? 1u : 0u; }
inline uint32_t mask_bits(m4 m) { return uint32_t(simde_mm_movemask_ps(m.v)); }

template <class T>
struct GateDelayState {
  using Cond = LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  static constexpr int kLanes = std::is_same_v<T, float> ? 1 : pmo::kLanes;
  static constexpr int kCapacity = 256;
  static constexpr int kMask = kCapacity - 1;
  static constexpr float kEmptyCountdown = 1.0e30f;

  Gate gate;
  uint64_t queue[kLanes][kCapacity] = {};
  int head[kLanes] = {};
  int count[kLanes] = {};
  int64_t active_delay[kLanes] = {};
  bool active_dropped[kLanes] = {};
  bool out_state[kLanes] = {};
  double sample_rate = 48000.0;
  int64_t frame = 0;
  T countdown = T(kEmptyCountdown);
  T out = T(0.0f);

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? double(sr) : 48000.0;
    reset_all();
  }

  void reset_all() {
    pmo::dsp::gate_reset_all(gate);
    frame = 0;
    countdown = T(kEmptyCountdown);
    out = T(0.0f);
    for (int l = 0; l < kLanes; ++l) {
      head[l] = 0;
      count[l] = 0;
      active_delay[l] = 0;
      active_dropped[l] = false;
      out_state[l] = false;
    }
  }

  void reset_lanes(Cond lanes) {
    pmo::dsp::gate_reset_lanes(gate, lanes);
    for (int l = 0; l < kLanes; ++l) {
      if (!mask_lane<T>(lanes, l)) continue;
      head[l] = 0;
      count[l] = 0;
      active_delay[l] = 0;
      active_dropped[l] = false;
      out_state[l] = false;
    }
    countdown = pmo::math::select(lanes, T(kEmptyCountdown), countdown);
    out = pmo::math::select(lanes, T(0.0f), out);
  }

  void drain(int l, int64_t at_frame) {
    while (count[l] > 0) {
      const uint64_t raw = queue[l][head[l]];
      if (int64_t(raw >> 1) > at_frame) break;
      out_state[l] = (raw & 1u) != 0;
      head[l] = (head[l] + 1) & kMask;
      --count[l];
    }
  }

  void push(int l, int64_t delay, bool high, int64_t at_frame) {
    int64_t due = at_frame + delay;
    if (count[l] > 0) {
      const uint64_t back = queue[l][(head[l] + count[l] - 1) & kMask];
      const int64_t back_due = int64_t(back >> 1);
      if (due < back_due) due = back_due;
    }
    queue[l][(head[l] + count[l]) & kMask] =
        (uint64_t(due) << 1) | (high ? uint64_t(1) : uint64_t(0));
    ++count[l];
  }

  int max_silent(int lane) const { return count[lane] > 0 ? pmo::kEventWaiting : 0; }
};

template <class Io>
inline void process_gate_delay(
    const Io& io, GateDelayState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  constexpr int kCapacity = GateDelayState<T>::kCapacity;
  const T* in_p = io.in(GateDelayInfo::kIn);
  const T* time_p = io.param(GateDelayInfo::kTime);
  T* out_p = io.out(GateDelayInfo::kOut);
  const int block_bytes = io.frames * int(sizeof(T));
  for (int off = 0; off < block_bytes; off += 64) {
    simde_mm_prefetch(reinterpret_cast<const char*>(in_p) + off, SIMDE_MM_HINT_T0);
    simde_mm_prefetch(reinterpret_cast<const char*>(time_p) + off, SIMDE_MM_HINT_T0);
  }
  T countdown = state.countdown;
  T out = state.out;
  int64_t frame = state.frame;
  uint8_t rise_local[pmo::kMaxFrames];
  uint8_t fall_local[pmo::kMaxFrames];
  alignas(16) T time_local[pmo::kMaxFrames];
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    time_local[i] = time_p[i];
    if constexpr (std::is_same_v<T, float>) {
      const Edge edge = state.gate.step(x);
      rise_local[i] = edge == Edge::Rise ? uint8_t(1) : uint8_t(0);
      fall_local[i] = edge == Edge::Fall ? uint8_t(1) : uint8_t(0);
    } else {
      const typename pmo::dsp::GateFor<T>::Edges edges = state.gate.step(x);
      rise_local[i] = uint8_t(mask_bits(edges.rise));
      fall_local[i] = uint8_t(mask_bits(edges.fall));
    }
  }
  for (int i = 0; i < io.frames; ++i) {
    const uint32_t rise_bits = rise_local[i];
    const uint32_t fall_bits = fall_local[i];
    const uint32_t due_bits = mask_bits(countdown <= T(0.0f));
    uint32_t active = due_bits | rise_bits | fall_bits;
    if (active != 0) {
      alignas(16) float cd_l[4] = {};
      alignas(16) float out_l[4] = {};
      alignas(16) float time_l[4] = {};
      if constexpr (std::is_same_v<T, float>) {
        cd_l[0] = countdown;
        out_l[0] = out;
        time_l[0] = time_local[i];
      } else {
        countdown.store(cd_l);
        out.store(out_l);
        time_local[i].store(time_l);
      }
      while (active != 0) {
        const int l = std::countr_zero(active);
        active &= active - 1;
        const bool lane_rise = (rise_bits & (1u << l)) != 0;
        const bool lane_fall = (fall_bits & (1u << l)) != 0;
        state.drain(l, frame);
        if (lane_rise) {
          const float clamped_time =
              pmo::math::min(pmo::math::max(time_l[l], 0.0f), 2.0f);
          int64_t delay = round_half_up_i64(double(clamped_time) * state.sample_rate);
          if (delay < 0) delay = 0;
          state.active_delay[l] = delay;
          if (state.count[l] == 0 && delay == 0) {
            state.active_dropped[l] = false;
            state.out_state[l] = true;
          } else if (state.count[l] + 2 <= kCapacity) {
            state.active_dropped[l] = false;
            state.push(l, delay, true, frame);
          } else {
            state.active_dropped[l] = true;
          }
        } else if (lane_fall) {
          if (!state.active_dropped[l]) {
            if (state.count[l] == 0 && state.active_delay[l] == 0) {
              state.out_state[l] = false;
            } else if (state.count[l] < kCapacity) {
              state.push(l, state.active_delay[l], false, frame);
            }
          }
          state.active_dropped[l] = false;
        }
        state.drain(l, frame);
        if (state.count[l] > 0) {
          const uint64_t raw = state.queue[l][state.head[l]];
          cd_l[l] = float(int64_t(raw >> 1) - frame);
        } else {
          cd_l[l] = GateDelayState<T>::kEmptyCountdown;
        }
        out_l[l] = state.out_state[l] ? 1.0f : 0.0f;
      }
      if constexpr (std::is_same_v<T, float>) {
        countdown = cd_l[0];
        out = out_l[0];
      } else {
        countdown = f4::load(cd_l);
        out = f4::load(out_l);
      }
    }
    out_p[i] = out;
    countdown = countdown - T(1.0f);
    ++frame;
  }
  state.countdown = countdown;
  state.out = out;
  state.frame = frame;
}

struct GateDelayScalar : GateDelayInfo {
  static constexpr ModuleInfo info = {
      "gate_delay", "Gate Delay", inlets, outlets, params, "Clock",
      "Delays incoming gates while preserving each gate's duration and edge order."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_gate_delay(io, state_); }
  int max_silent_frames() const { return state_.max_silent(0); }

 private:
  GateDelayState<float> state_;
};

struct GateDelay : GateDelayInfo {
  static constexpr ModuleInfo info = {
      "gate_delay", "Gate Delay", inlets, outlets, params, "Clock",
      "Delays incoming gates while preserving each gate's duration and edge order."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const GroupIo& io) { process_gate_delay(io, state_); }
  int max_silent_frames(int lane) const { return state_.max_silent(lane); }

 private:
  GateDelayState<f4> state_;
};

}
