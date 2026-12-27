// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::math_block {

struct MathInfo {
  enum In { kA, kB };
  enum Param { kModel, kValue };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"a", "A"}, {"b", "B"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {
      "Subtract", "Multiply", "Divide", "Minimum", "Maximum", "Power", "Remainder"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 6.0f, 1.0f, Unit::Choice, model_options},
      {"value", "Value", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)}};
};

template <class Io>
inline void process_math(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(MathInfo::kModel);
  const Cond m_sub = model == T(0.0f);
  const Cond m_mul = model == T(1.0f);
  const Cond m_div = model == T(2.0f);
  const Cond m_min = model == T(3.0f);
  const Cond m_max = model == T(4.0f);
  const Cond m_pow = model == T(5.0f);
  const Cond m_rem = model == T(6.0f);
  const bool any_sub = pmo::dsp::mask_any(m_sub);
  const bool any_mul = pmo::dsp::mask_any(m_mul);
  const bool any_div = pmo::dsp::mask_any(m_div);
  const bool any_min = pmo::dsp::mask_any(m_min);
  const bool any_max = pmo::dsp::mask_any(m_max);
  const bool any_pow = pmo::dsp::mask_any(m_pow);
  const bool any_rem = pmo::dsp::mask_any(m_rem);
  const T* in_a = io.in(MathInfo::kA);
  const T* in_b = io.in(MathInfo::kB);
  const T* val_p = io.param(MathInfo::kValue);
  T* out = io.out(MathInfo::kOut);
  for (int i = 0; i < io.frames; ++i) {
    const T a = pmo::dsp::finite(in_a[i]);
    const T b = pmo::dsp::finite(pmo::dsp::finite(in_b[i]) + val_p[i]);
    T r = T(0.0f);
    if (any_sub) r = pmo::math::select(m_sub, a - b, r);
    if (any_mul) r = pmo::math::select(m_mul, a * b, r);
    if (any_div) {
      const Cond b_zero = b == T(0.0f);
      const T safe_b = pmo::math::select(b_zero, T(1.0f), b);
      const T q = pmo::math::select(b_zero, T(0.0f), a / safe_b);
      r = pmo::math::select(m_div, q, r);
    }
    if (any_min) r = pmo::math::select(m_min, pmo::math::min(a, b), r);
    if (any_max) r = pmo::math::select(m_max, pmo::math::max(a, b), r);
    if (any_pow) {
      const Cond b_zero = b == T(0.0f);
      const Cond a_zero = a == T(0.0f);
      const T mag = pmo::math::exp2(b * pmo::math::log2(pmo::math::abs(a)));
      const T signed_mag = pmo::math::select(a < T(0.0f), -mag, mag);
      const T p = pmo::math::select(b_zero, T(1.0f), pmo::math::select(a_zero, T(0.0f), signed_mag));
      r = pmo::math::select(m_pow, p, r);
    }
    if (any_rem) {
      const Cond b_zero = b == T(0.0f);
      const T safe_b = pmo::math::select(b_zero, T(1.0f), b);
      const T rem = a - safe_b * pmo::math::floor(a / safe_b);
      const Cond ok_pos = pmo::dsp::mask_and(b > T(0.0f), pmo::dsp::mask_and(rem >= T(0.0f), rem < b));
      const Cond ok_neg = pmo::dsp::mask_and(b < T(0.0f), pmo::dsp::mask_and(rem <= T(0.0f), rem > b));
      const T rem_out = pmo::math::select(pmo::dsp::mask_or(ok_pos, ok_neg), rem, T(0.0f));
      r = pmo::math::select(m_rem, rem_out, r);
    }
    out[i] = pmo::dsp::finite(r);
  }
}

struct MathScalar : MathInfo {
  static constexpr ModuleInfo info = {
      "math", "Math", inlets, outlets, params, "Math",
      "Arithmetic on two signals: subtract, multiply, divide, min, max, power, remainder."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_math(io); }
};

struct Math : MathInfo {
  static constexpr ModuleInfo info = {
      "math", "Math", inlets, outlets, params, "Math",
      "Arithmetic on two signals: subtract, multiply, divide, min, max, power, remainder."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_math(io); }
};

}
