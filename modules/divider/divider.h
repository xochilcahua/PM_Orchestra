// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/pulse.h>
#include <pmo/dsp/rounding.h>
#include <pmo/dsp/u4.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <cstdint>
#include <type_traits>

namespace pmo::divider_block {

using pmo::dsp::LaneMask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;
using pmo::dsp::mask_select;
using pmo::dsp::u4;

struct DividerInfo {
  enum In { kClock, kReset };
  enum Param { kModel, kAmount, kOffset };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"clock", "Clock"}, {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Divide", "Multiply"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"amount", "By", 1.0f, 64.0f, 2.0f, Unit::Plain, {}, Curve::linear()},
      {"offset", "Offset", 0.0f, 63.0f, 0.0f, Unit::Plain, {}, Curve::linear()}};
};

template <class T>
struct DividerCounter;
template <>
struct DividerCounter<float> {
  using Type = uint32_t;
};
template <>
struct DividerCounter<f4> {
  using Type = pmo::dsp::u4;
};

template <class T>
using DividerCount = typename DividerCounter<T>::Type;

inline uint32_t amount_value(float x) {
  const float clamped = pmo::math::min(pmo::math::max(x, 1.0f), 64.0f);
  return uint32_t(pmo::dsp::round_half_up(clamped));
}

inline u4 amount_value(f4 x) {
  const f4 clamped = pmo::math::min(pmo::math::max(x, f4(1.0f)), f4(64.0f));
  return u4(simde_mm_cvttps_epi32(pmo::dsp::round_half_up(clamped).v));
}

inline uint32_t offset_value(float x) {
  const float clamped = pmo::math::min(pmo::math::max(x, 0.0f), 63.0f);
  return uint32_t(pmo::dsp::round_half_up(clamped));
}

inline u4 offset_value(f4 x) {
  const f4 clamped = pmo::math::min(pmo::math::max(x, f4(0.0f)), f4(63.0f));
  return u4(simde_mm_cvttps_epi32(pmo::dsp::round_half_up(clamped).v));
}

template <class T>
inline T divide_remainder(T hi, T lo, T amount, T offset) {
  const T hi_q = pmo::math::floor(hi / amount);
  const T hi_rem = hi - hi_q * amount;
  const T split = hi_rem * T(65536.0f) + lo;
  const T shifted = split + amount * T(64.0f) - offset;
  const T q = pmo::math::floor(shifted / amount);
  return shifted - q * amount;
}

inline bool divide_fires(uint32_t rise_count, uint32_t amount, uint32_t offset) {
  const uint32_t hi = rise_count >> 16;
  const uint32_t lo = rise_count & 0xFFFFu;
  return divide_remainder(pmo::dsp::to_float(hi), pmo::dsp::to_float(lo),
                          pmo::dsp::to_float(amount), pmo::dsp::to_float(offset)) == 0.0f;
}

inline m4 divide_fires(u4 rise_count, u4 amount, u4 offset) {
  const u4 hi = pmo::dsp::shift_right_logical<16>(rise_count);
  const u4 lo = rise_count & u4(0xFFFFu);
  return divide_remainder(pmo::dsp::to_float(hi), pmo::dsp::to_float(lo),
                          pmo::dsp::to_float(amount),
                          pmo::dsp::to_float(offset)) == f4(0.0f);
}

constexpr uint32_t kMultiplyFastPeriodLimit = 65536u;

inline uint32_t amount_half(uint32_t amount) { return amount / 2u; }
inline u4 amount_half(u4 amount) { return pmo::dsp::shift_right_logical<1>(amount); }

inline float counter_to_float(uint32_t x) { return static_cast<float>(x); }
inline f4 counter_to_float(u4 x) { return pmo::dsp::to_f4(x); }

inline uint32_t counter_from_float(float x) { return static_cast<uint32_t>(x); }
inline u4 counter_from_float(f4 x) { return u4(simde_mm_cvttps_epi32(x.v)); }

template <class Counter>
inline Counter multiply_due_fast(Counter k, Counter period, Counter amount) {
  const auto kf = counter_to_float(k);
  const auto pf = counter_to_float(period);
  const auto af = counter_to_float(amount);
  const auto half_f = counter_to_float(amount_half(amount));
  return counter_from_float(pmo::math::floor((kf * pf + half_f) / af));
}

inline uint32_t multiply_due_exact(uint32_t k, uint32_t period, uint32_t amount) {
  const uint64_t numerator = uint64_t(k) * uint64_t(period) + uint64_t(amount / 2u);
  return uint32_t(numerator / uint64_t(amount));
}

inline uint32_t multiply_due(uint32_t k, uint32_t period, uint32_t amount) {
  return multiply_due_exact(k, period, amount);
}

inline u4 multiply_due(u4 k, u4 period, u4 amount) {
  const u4 fast = multiply_due_fast(k, period, amount);
  const m4 slow = period >= u4(kMultiplyFastPeriodLimit);
  if (!pmo::dsp::mask_any(slow)) return fast;
  alignas(16) uint32_t ks[4];
  alignas(16) uint32_t ps[4];
  alignas(16) uint32_t amounts[4];
  alignas(16) uint32_t dues[4];
  k.store(ks);
  period.store(ps);
  amount.store(amounts);
  fast.store(dues);
  const uint32_t slow_lanes = uint32_t(simde_mm_movemask_ps(slow.v));
  for (int lane = 0; lane < 4; ++lane) {
    if ((slow_lanes & (1u << lane)) == 0u) continue;
    dues[lane] = multiply_due_exact(ks[lane], ps[lane], amounts[lane]);
  }
  return u4::load(dues);
}

inline void refresh_due(uint32_t& due, uint32_t& cached_amount, uint32_t k, uint32_t period,
                        uint32_t amount, bool lanes) {
  if (!lanes) return;
  due = multiply_due(k, period, amount);
  cached_amount = amount;
}

inline void refresh_due(u4& due, u4& cached_amount, u4 k, u4 period, u4 amount, m4 lanes) {
  if (!mask_any(lanes)) return;
  due = pmo::dsp::select(lanes, multiply_due(k, period, amount), due);
  cached_amount = pmo::dsp::select(lanes, amount, cached_amount);
}

template <class Counter>
inline Counter multiply_next_k_fast(Counter limit, Counter period, Counter amount) {
  const auto one_f = counter_to_float(Counter(1u));
  const auto limit_f = counter_to_float(limit);
  const auto period_f = counter_to_float(period);
  const auto amount_f = counter_to_float(amount);
  const auto half_f = counter_to_float(amount_half(amount));
  const auto threshold = amount_f * (limit_f + one_f) - one_f - half_f;
  const auto safe_period = pmo::math::select(period == Counter(0u), one_f, period_f);
  const Counter reached =
      counter_from_float(pmo::math::floor(threshold / safe_period)) + Counter(1u);
  const Counter capped = pmo::dsp::select(reached < amount, reached, amount);
  const Counter no_reach = pmo::dsp::select(threshold < period_f, Counter(0u), capped);
  return pmo::dsp::select(period == Counter(0u), amount, no_reach);
}

inline uint32_t multiply_next_k(uint32_t limit, uint32_t period, uint32_t amount) {
  if (period == 0u) return amount;
  const uint64_t half = uint64_t(amount / 2u);
  const uint64_t threshold = uint64_t(amount) * (uint64_t(limit) + 1u) - 1u - half;
  if (threshold < uint64_t(period)) return 0u;
  const uint64_t reached = threshold / uint64_t(period) + 1u;
  return uint32_t(reached < uint64_t(amount) ? reached : uint64_t(amount));
}

inline u4 multiply_next_k(u4 limit, u4 period, u4 amount) {
  const u4 fast = multiply_next_k_fast(limit, period, amount);
  const m4 slow = period >= u4(kMultiplyFastPeriodLimit);
  if (!pmo::dsp::mask_any(slow)) return fast;
  alignas(16) uint32_t ls[4];
  alignas(16) uint32_t ps[4];
  alignas(16) uint32_t amounts[4];
  alignas(16) uint32_t reacheds[4];
  limit.store(ls);
  period.store(ps);
  amount.store(amounts);
  fast.store(reacheds);
  const uint32_t slow_lanes = uint32_t(simde_mm_movemask_ps(slow.v));
  for (int lane = 0; lane < 4; ++lane) {
    if ((slow_lanes & (1u << lane)) == 0u) continue;
    reacheds[lane] = multiply_next_k(ls[lane], ps[lane], amounts[lane]);
  }
  return u4::load(reacheds);
}

template <class T>
struct DividerState {
  using Cond = LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  using Counter = DividerCount<T>;
  Gate clock_gate;
  Gate reset_gate;
  pmo::dsp::Pulse<T> pulse;
  Counter rise_count = Counter(0u);
  Counter frames_since_rise = Counter(0u);
  Counter last_period = Counter(0u);
  Counter next_k = Counter(1u);
  Counter due = Counter(0u);
  Counter cached_amount = Counter(0u);
  Cond have_first_rise = pmo::dsp::none_mask<T>();
  Cond has_period = pmo::dsp::none_mask<T>();
  Cond waiting = pmo::dsp::none_mask<T>();

  void prepare_state(float sr) {
    pulse.prepare(sr);
    reset_all();
  }

  void reset_all() {
    pmo::dsp::gate_reset_all(clock_gate);
    pmo::dsp::gate_reset_all(reset_gate);
    pulse.reset_all();
    rise_count = Counter(0u);
    frames_since_rise = Counter(0u);
    last_period = Counter(0u);
    next_k = Counter(1u);
    due = Counter(0u);
    cached_amount = Counter(0u);
    have_first_rise = pmo::dsp::none_mask<T>();
    has_period = pmo::dsp::none_mask<T>();
    waiting = pmo::dsp::none_mask<T>();
  }

  void reset_lanes(Cond lanes) {
    pmo::dsp::gate_reset_lanes(clock_gate, lanes);
    pmo::dsp::gate_reset_lanes(reset_gate, lanes);
    pulse.reset_lanes(lanes);
    rise_count = pmo::dsp::select(lanes, Counter(0u), rise_count);
    frames_since_rise = pmo::dsp::select(lanes, Counter(0u), frames_since_rise);
    last_period = pmo::dsp::select(lanes, Counter(0u), last_period);
    next_k = pmo::dsp::select(lanes, Counter(1u), next_k);
    due = pmo::dsp::select(lanes, Counter(0u), due);
    cached_amount = pmo::dsp::select(lanes, Counter(0u), cached_amount);
    have_first_rise = mask_and(have_first_rise, mask_not(lanes));
    has_period = mask_and(has_period, mask_not(lanes));
    waiting = mask_and(waiting, mask_not(lanes));
  }

  int max_silent(int lane) const { return pmo::dsp::lane_of(waiting, lane) ? pmo::kEventWaiting : 0; }
};

template <class Io>
inline void process_divider(
    const Io& io, DividerState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Counter = DividerCount<T>;
  using Cond = LaneMask<T>;
  const T model = io.value(DividerInfo::kModel);
  const Cond divide_mode = model == T(0.0f);
  const Cond multiply_mode = mask_not(divide_mode);
  const bool any_divide = mask_any(divide_mode);
  const bool any_multiply = mask_any(multiply_mode);
  const T* clock_p = io.in(DividerInfo::kClock);
  const T* reset_p = io.in(DividerInfo::kReset);
  const T* amount_p = io.param(DividerInfo::kAmount);
  const T* offset_p = io.param(DividerInfo::kOffset);
  T* out_p = io.out(DividerInfo::kOut);
  const Counter zero = Counter(0u);
  const Counter one = Counter(1u);
  Counter rise_count = state.rise_count;
  Counter frames_since_rise = state.frames_since_rise;
  Counter last_period = state.last_period;
  Counter next_k = state.next_k;
  Counter due = state.due;
  Counter cached_amount = state.cached_amount;
  Cond have_first_rise = state.have_first_rise;
  Cond has_period = state.has_period;
  for (int i = 0; i < io.frames; ++i) {
    const Cond reset_rise =
        pmo::dsp::gate_rise(state.reset_gate, pmo::dsp::finite(reset_p[i]));
    const Cond clock_rise =
        pmo::dsp::gate_rise(state.clock_gate, pmo::dsp::finite(clock_p[i]));
    const Counter amount = amount_value(amount_p[i]);
    Cond div_trig = pmo::dsp::none_mask<T>();
    Cond mul_trig = pmo::dsp::none_mask<T>();
    rise_count = pmo::dsp::select(reset_rise, zero, rise_count);
    if (any_divide) {
      const Cond clock_div = mask_and(clock_rise, divide_mode);
      const Counter offset = offset_value(offset_p[i]);
      const Cond fires = divide_fires(rise_count, amount, offset);
      div_trig = mask_and(clock_div, fires);
      rise_count = pmo::dsp::select(clock_div, rise_count + one, rise_count);
    }
    if (any_multiply) {
      const Cond reset_mul = mask_and(reset_rise, multiply_mode);
      const Cond clock_mul = mask_and(clock_rise, multiply_mode);
      frames_since_rise = pmo::dsp::select(reset_mul, zero, frames_since_rise);
      last_period = pmo::dsp::select(reset_mul, zero, last_period);
      next_k = pmo::dsp::select(reset_mul, one, next_k);
      have_first_rise = mask_and(have_first_rise, mask_not(reset_mul));
      has_period = mask_and(has_period, mask_not(reset_mul));
      const Cond first_before = have_first_rise;
      const Cond set_period = mask_and(clock_mul, first_before);
      last_period = pmo::dsp::select(set_period, frames_since_rise, last_period);
      const Cond clock_period =
          mask_and(clock_mul, mask_and(first_before, frames_since_rise > zero));
      has_period = mask_select(clock_mul, clock_period, has_period);
      have_first_rise = mask_or(have_first_rise, clock_mul);
      frames_since_rise = pmo::dsp::select(clock_mul, zero, frames_since_rise);
      next_k = pmo::dsp::select(clock_mul, one, next_k);
      mul_trig = clock_mul;
      const Cond eligible = mask_and(
          multiply_mode,
          mask_and(mask_not(clock_mul),
                   mask_and(has_period,
                            mask_and(next_k < amount, frames_since_rise < last_period))));
      const Cond slow = mask_and(
          multiply_mode, mask_and(has_period, last_period >= Counter(kMultiplyFastPeriodLimit)));
      if (mask_any(slow)) {
        const Cond skip_candidates =
            mask_and(clock_mul, mask_and(has_period, next_k < amount));
        if (mask_any(skip_candidates)) {
          const Counter next_zero = multiply_next_k(zero, last_period, amount);
          const Cond skip_zero = mask_and(skip_candidates, next_zero > next_k);
          next_k = pmo::dsp::select(skip_zero, next_zero, next_k);
        }
        const Cond clock_due = mask_and(clock_mul, has_period);
        refresh_due(due, cached_amount, next_k, last_period, amount, clock_due);
        const Cond amount_changed =
            mask_and(multiply_mode, mask_and(has_period, amount != cached_amount));
        refresh_due(due, cached_amount, next_k, last_period, amount, amount_changed);
        const Cond due_now = mask_and(eligible, frames_since_rise >= due);
        if (mask_any(due_now)) {
          const Counter next_after = multiply_next_k(frames_since_rise, last_period, amount);
          mul_trig = mask_or(clock_mul, due_now);
          next_k = pmo::dsp::select(due_now, next_after, next_k);
          const Counter next_cached =
              pmo::dsp::select(next_after < amount, zero, amount);
          cached_amount = pmo::dsp::select(due_now, next_cached, cached_amount);
        }
      } else {
        const Cond skip_candidates =
            mask_and(clock_mul, mask_and(has_period, next_k < amount));
        const Counter next_after = multiply_next_k(frames_since_rise, last_period, amount);
        const Cond advance =
            mask_and(mask_or(skip_candidates, eligible), next_after > next_k);
        const Cond due_now = mask_and(eligible, advance);
        mul_trig = mask_or(clock_mul, due_now);
        next_k = pmo::dsp::select(advance, next_after, next_k);
        cached_amount = Counter(0x80000000u);
      }
      frames_since_rise = pmo::dsp::select(mask_and(have_first_rise, multiply_mode),
                                           pmo::dsp::add_one_saturating(frames_since_rise),
                                           frames_since_rise);
    }
    const Cond trig = mask_select(divide_mode, div_trig, mul_trig);
    out_p[i] = pmo::dsp::finite(state.pulse.step(trig));
  }
  state.rise_count = rise_count;
  state.frames_since_rise = frames_since_rise;
  state.last_period = last_period;
  state.next_k = next_k;
  state.due = due;
  state.cached_amount = cached_amount;
  state.have_first_rise = have_first_rise;
  state.has_period = has_period;
  const Counter last_amount = amount_value(amount_p[io.frames - 1]);
  const Cond mul_waiting = mask_and(
      multiply_mode,
      mask_and(has_period, mask_and(next_k < last_amount, frames_since_rise < last_period)));
  state.waiting = mask_or(mul_waiting, state.pulse.remaining > T(0.0f));
}

struct DividerScalar : DividerInfo {
  static constexpr ModuleInfo info = {
      "divider", "Divider", inlets, outlets, params, "Clock",
      "Divides or multiplies an incoming clock by a whole number."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_divider(io, state_); }
  int max_silent_frames() const { return state_.max_silent(0); }

 private:
  DividerState<float> state_;
};

struct Divider : DividerInfo {
  static constexpr ModuleInfo info = {
      "divider", "Divider", inlets, outlets, params, "Clock",
      "Divides or multiplies an incoming clock by a whole number."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const GroupIo& io) { process_divider(io, state_); }
  int max_silent_frames(int lane) const { return state_.max_silent(lane); }

 private:
  DividerState<f4> state_;
};

}
