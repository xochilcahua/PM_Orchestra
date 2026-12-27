// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::slew {

inline constexpr float kNegLog2Hundred = -6.643856189774724f;

inline bool mask_select(bool m, bool a, bool b) { return m ? a : b; }
inline m4 mask_select(m4 m, m4 a, m4 b) {
  return m4(simde_mm_or_ps(simde_mm_and_ps(m.v, a.v), simde_mm_andnot_ps(m.v, b.v)));
}

template <class T>
inline T one_minus_exp2(T u) {
  constexpr float kLn2 = 0.6931471805599453f;
  const T z = -u * T(kLn2);
  T p = T(-1.0f / 720.0f);
  p = p * z + T(1.0f / 120.0f);
  p = p * z + T(-1.0f / 24.0f);
  p = p * z + T(1.0f / 6.0f);
  p = p * z + T(-0.5f);
  p = p * z + T(1.0f);
  const T series = p * z;
  const T direct = T(1.0f) - math::exp2(u);
  return math::select(math::abs(u) < T(0.25f), series, direct);
}

template <class T>
inline T linear_step(T time, T sr, pmo::dsp::LaneMask<T>& inst) {
  const T frames = time * sr;
  inst = frames < T(1.0f);
  return T(1.0f) / math::max(frames, T(1.0f));
}

template <class T>
inline T smooth_coeff(T time, T sr, pmo::dsp::LaneMask<T>& inst) {
  const T frames = time * sr;
  inst = frames < T(1.0f);
  return one_minus_exp2(T(kNegLog2Hundred) / math::max(frames, T(1.0f)));
}

struct SlewInfo {
  enum In { kIn };
  enum Param { kModel, kRise, kFall };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Linear", "Smooth"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"rise", "Rise", 0.0f, 10.0f, 0.1f, Unit::Seconds, {}, Curve::middle(0.3f)},
      {"fall", "Fall", 0.0f, 10.0f, 0.1f, Unit::Seconds, {}, Curve::middle(0.3f)}};
};

template <class T>
struct SlewState {
  using Cond = pmo::dsp::LaneMask<T>;
  T y = T(0.0f);
  T comp = T(0.0f);
  Cond fresh = pmo::dsp::all_mask<T>();
  float sample_rate = 48000.0f;
  T lin_rise_time = T(-1.0f);
  T lin_fall_time = T(-1.0f);
  T lin_rise_step = T(0.0f);
  T lin_fall_step = T(0.0f);
  Cond lin_rise_inst = pmo::dsp::none_mask<T>();
  Cond lin_fall_inst = pmo::dsp::none_mask<T>();
  T sm_rise_time = T(-1.0f);
  T sm_fall_time = T(-1.0f);
  T sm_rise_coeff = T(0.0f);
  T sm_fall_coeff = T(0.0f);
  Cond sm_rise_inst = pmo::dsp::none_mask<T>();
  Cond sm_fall_inst = pmo::dsp::none_mask<T>();
  bool lin_rise_valid = false;
  bool lin_fall_valid = false;
  bool sm_rise_valid = false;
  bool sm_fall_valid = false;

  void invalidate_cache() {
    lin_rise_valid = false;
    lin_fall_valid = false;
    sm_rise_valid = false;
    sm_fall_valid = false;
  }
  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    reset_all();
  }
  void reset_all() {
    y = T(0.0f);
    comp = T(0.0f);
    fresh = pmo::dsp::all_mask<T>();
    invalidate_cache();
  }
  void reset_lanes(Cond lanes) {
    y = math::select(lanes, T(0.0f), y);
    comp = math::select(lanes, T(0.0f), comp);
    fresh = pmo::dsp::mask_or(fresh, lanes);
    invalidate_cache();
  }
};

template <class Io>
inline void process_slew(const Io& io,
                         SlewState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(SlewInfo::kModel);
  const Cond m_linear = model == T(0.0f);
  const Cond m_smooth = model == T(1.0f);
  const bool any_linear = pmo::dsp::mask_any(m_linear);
  const bool any_smooth = pmo::dsp::mask_any(m_smooth);
  const T sr(state.sample_rate);
  const bool rise_steady = io.steady(SlewInfo::kRise);
  const bool fall_steady = io.steady(SlewInfo::kFall);
  if (any_linear) {
    if (rise_steady) {
      const T v = io.value(SlewInfo::kRise);
      if (!state.lin_rise_valid || pmo::dsp::mask_any(v != state.lin_rise_time)) {
        state.lin_rise_step = linear_step(v, sr, state.lin_rise_inst);
        state.lin_rise_time = v;
        state.lin_rise_valid = true;
      }
    }
    if (fall_steady) {
      const T v = io.value(SlewInfo::kFall);
      if (!state.lin_fall_valid || pmo::dsp::mask_any(v != state.lin_fall_time)) {
        state.lin_fall_step = linear_step(v, sr, state.lin_fall_inst);
        state.lin_fall_time = v;
        state.lin_fall_valid = true;
      }
    }
  }
  if (any_smooth) {
    if (rise_steady) {
      const T v = io.value(SlewInfo::kRise);
      if (!state.sm_rise_valid || pmo::dsp::mask_any(v != state.sm_rise_time)) {
        state.sm_rise_coeff = smooth_coeff(v, sr, state.sm_rise_inst);
        state.sm_rise_time = v;
        state.sm_rise_valid = true;
      }
    }
    if (fall_steady) {
      const T v = io.value(SlewInfo::kFall);
      if (!state.sm_fall_valid || pmo::dsp::mask_any(v != state.sm_fall_time)) {
        state.sm_fall_coeff = smooth_coeff(v, sr, state.sm_fall_inst);
        state.sm_fall_time = v;
        state.sm_fall_valid = true;
      }
    }
  }
  const T* in_p = io.in(SlewInfo::kIn);
  const T* rise_p = io.param(SlewInfo::kRise);
  const T* fall_p = io.param(SlewInfo::kFall);
  T* out = io.out(SlewInfo::kOut);
  T y = state.y;
  T comp = state.comp;
  Cond fresh = state.fresh;
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T diff = (x - y) + comp;
    const Cond rising = diff > T(0.0f);
    T next_y = y;
    T next_comp = comp;
    Cond inst_time = pmo::dsp::none_mask<T>();
    if (any_linear) {
      T step = T(0.0f);
      Cond lin_inst = pmo::dsp::none_mask<T>();
      if (rise_steady && fall_steady) {
        step = math::select(rising, state.lin_rise_step, state.lin_fall_step);
        lin_inst = mask_select(rising, state.lin_rise_inst, state.lin_fall_inst);
      } else if (!rise_steady && !fall_steady) {
        step = linear_step(math::select(rising, rise_p[i], fall_p[i]), sr, lin_inst);
      } else if (rise_steady) {
        Cond f_inst = pmo::dsp::none_mask<T>();
        const T f_step = linear_step(fall_p[i], sr, f_inst);
        step = math::select(rising, state.lin_rise_step, f_step);
        lin_inst = mask_select(rising, state.lin_rise_inst, f_inst);
      } else {
        Cond r_inst = pmo::dsp::none_mask<T>();
        const T r_step = linear_step(rise_p[i], sr, r_inst);
        step = math::select(rising, r_step, state.lin_fall_step);
        lin_inst = mask_select(rising, r_inst, state.lin_fall_inst);
      }
      const Cond landed = math::abs(diff) <= step;
      const T delta = math::select(diff > T(0.0f), step, -step);
      const T adj = delta - comp;
      const T t = y + adj;
      const T c = (t - y) - adj;
      next_y = math::select(m_linear, math::select(landed, x, t), next_y);
      next_comp = math::select(m_linear, math::select(landed, T(0.0f), c), next_comp);
      inst_time = mask_select(m_linear, lin_inst, inst_time);
    }
    if (any_smooth) {
      T coeff = T(0.0f);
      Cond sm_inst = pmo::dsp::none_mask<T>();
      if (rise_steady && fall_steady) {
        coeff = math::select(rising, state.sm_rise_coeff, state.sm_fall_coeff);
        sm_inst = mask_select(rising, state.sm_rise_inst, state.sm_fall_inst);
      } else if (!rise_steady && !fall_steady) {
        coeff = smooth_coeff(math::select(rising, rise_p[i], fall_p[i]), sr, sm_inst);
      } else if (rise_steady) {
        Cond f_inst = pmo::dsp::none_mask<T>();
        const T f_coeff = smooth_coeff(fall_p[i], sr, f_inst);
        coeff = math::select(rising, state.sm_rise_coeff, f_coeff);
        sm_inst = mask_select(rising, state.sm_rise_inst, f_inst);
      } else {
        Cond r_inst = pmo::dsp::none_mask<T>();
        const T r_coeff = smooth_coeff(rise_p[i], sr, r_inst);
        coeff = math::select(rising, r_coeff, state.sm_fall_coeff);
        sm_inst = mask_select(rising, r_inst, state.sm_fall_inst);
      }
      const T delta = coeff * diff;
      const T adj = delta - comp;
      const T t = y + adj;
      const T c = (t - y) - adj;
      next_y = math::select(m_smooth, t, next_y);
      next_comp = math::select(m_smooth, c, next_comp);
      inst_time = mask_select(m_smooth, sm_inst, inst_time);
    }
    const Cond instant = pmo::dsp::mask_or(fresh, inst_time);
    y = math::select(instant, x, next_y);
    comp = math::select(instant, T(0.0f), next_comp);
    fresh = pmo::dsp::none_mask<T>();
    out[i] = pmo::dsp::finite(y);
  }
  state.y = y;
  state.comp = comp;
  state.fresh = fresh;
}

struct SlewScalar : SlewInfo {
  static constexpr ModuleInfo info = {
      "slew", "Slew", inlets, outlets, params, "Modulation",
      "Limits rate of change with independent rise and fall times; linear or smooth."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_slew(io, state_); }

 private:
  SlewState<float> state_;
};

struct Slew : SlewInfo {
  static constexpr ModuleInfo info = {
      "slew", "Slew", inlets, outlets, params, "Modulation",
      "Limits rate of change with independent rise and fall times; linear or smooth."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_slew(io, state_); }

 private:
  SlewState<f4> state_;
};

}
