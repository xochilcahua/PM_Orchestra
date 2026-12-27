// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::function_block {

inline constexpr float kTwoPi = 6.28318530717958647692f;
inline constexpr float kTwoOverPi = 0.63661977236758134308f;
inline constexpr float kRoundLimit = 8388608.0f;

struct FunctionInfo {
  enum In { kIn };
  enum Param { kModel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {
      "Absolute", "Square Root", "Exponential", "Logarithm", "Sine",
      "Cosine",   "Arctangent",  "Tanh",        "Round",     "Sign"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 9.0f, 0.0f, Unit::Choice, model_options}};
};

template <class Io>
inline void process_function(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(FunctionInfo::kModel);
  const Cond m_abs = model == T(0.0f);
  const Cond m_sqrt = model == T(1.0f);
  const Cond m_exp = model == T(2.0f);
  const Cond m_log = model == T(3.0f);
  const Cond m_sin = model == T(4.0f);
  const Cond m_cos = model == T(5.0f);
  const Cond m_atan = model == T(6.0f);
  const Cond m_tanh = model == T(7.0f);
  const Cond m_round = model == T(8.0f);
  const Cond m_sign = model == T(9.0f);
  const bool any_abs = pmo::dsp::mask_any(m_abs);
  const bool any_sqrt = pmo::dsp::mask_any(m_sqrt);
  const bool any_exp = pmo::dsp::mask_any(m_exp);
  const bool any_log = pmo::dsp::mask_any(m_log);
  const bool any_sin = pmo::dsp::mask_any(m_sin);
  const bool any_cos = pmo::dsp::mask_any(m_cos);
  const bool any_atan = pmo::dsp::mask_any(m_atan);
  const bool any_tanh = pmo::dsp::mask_any(m_tanh);
  const bool any_round = pmo::dsp::mask_any(m_round);
  const bool any_sign = pmo::dsp::mask_any(m_sign);
  const T* in_p = io.in(FunctionInfo::kIn);
  T* out = io.out(FunctionInfo::kOut);
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    T r = T(0.0f);
    if (any_abs) r = math::select(m_abs, math::abs(x), r);
    if (any_sqrt) {
      const T mag = math::sqrt(math::abs(x));
      r = math::select(m_sqrt, math::select(x < T(0.0f), -mag, mag), r);
    }
    if (any_exp) r = math::select(m_exp, math::exp2(x), r);
    if (any_log) {
      const T l = math::select(x > T(0.0f), math::log2(x), T(0.0f));
      r = math::select(m_log, l, r);
    }
    if (any_sin || any_cos) {
      const T turn = x - math::floor(x + T(0.5f));
      const T rad = turn * T(kTwoPi);
      if (any_sin) r = math::select(m_sin, math::sin(rad), r);
      if (any_cos) r = math::select(m_cos, math::cos(rad), r);
    }
    if (any_atan) {
      const T a = math::min(math::max(math::atan(x) * T(kTwoOverPi), T(-1.0f)), T(1.0f));
      r = math::select(m_atan, a, r);
    }
    if (any_tanh) r = math::select(m_tanh, math::tanh(x), r);
    if (any_round) {
      const T f = math::floor(x);
      const T rounded = math::select(x - f >= T(0.5f), f + T(1.0f), f);
      const T rnd = math::select(math::abs(x) >= T(kRoundLimit), x, rounded);
      r = math::select(m_round, rnd, r);
    }
    if (any_sign) {
      const T s = math::select(x > T(0.0f), T(1.0f), math::select(x < T(0.0f), T(-1.0f), T(0.0f)));
      r = math::select(m_sign, s, r);
    }
    out[i] = pmo::dsp::finite(r);
  }
}

struct FunctionScalar : FunctionInfo {
  static constexpr ModuleInfo info = {
      "function", "Function", inlets, outlets, params, "Math",
      "Applies a mathematical function to a signal."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_function(io); }
};

struct Function : FunctionInfo {
  static constexpr ModuleInfo info = {
      "function", "Function", inlets, outlets, params, "Math",
      "Applies a mathematical function to a signal."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_function(io); }
};

}
