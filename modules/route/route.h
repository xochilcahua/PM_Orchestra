// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::route {

struct RouteInfo {
  enum In { kIn };
  enum Param { kSelect, kModel };
  enum Out { kOut1, kOut2, kOut3, kOut4, kOut5, kOut6, kOut7, kOut8 };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {
      {"out1", "1"}, {"out2", "2"}, {"out3", "3"}, {"out4", "4"},
      {"out5", "5"}, {"out6", "6"}, {"out7", "7"}, {"out8", "8"}};
  static constexpr const char* model_options[] = {"Step", "Blend"};
  static constexpr ParamInfo params[] = {
      {"select", "Route", 1.0f, 8.0f, 1.0f, Unit::Plain, {}, Curve::linear()},
      {"model", "Between", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options}};
};

template <class Io>
inline void process_route(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(RouteInfo::kModel);
  const Cond m_step = model == T(0.0f);
  const Cond m_blend = model == T(1.0f);
  const bool any_step = pmo::dsp::mask_any(m_step);
  const bool any_blend = pmo::dsp::mask_any(m_blend);
  const T* in_p = io.in(RouteInfo::kIn);
  const T* sel_p = io.param(RouteInfo::kSelect);
  T* outs[8];
  for (int k = 0; k < 8; ++k) outs[k] = io.out(k);
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T s = math::min(math::max(sel_p[i], T(1.0f)), T(8.0f));
    T step_idx = T(0.0f);
    if (any_step) step_idx = math::floor(s + T(0.5f));
    T lo = T(0.0f);
    T lo_val = T(0.0f);
    T hi_val = T(0.0f);
    if (any_blend) {
      lo = math::min(math::floor(s), T(7.0f));
      const T frac = s - lo;
      hi_val = x * frac;
      lo_val = x - hi_val;
    }
    for (int k = 0; k < 8; ++k) {
      T v = T(0.0f);
      if (any_step) {
        const T sv = math::select(step_idx == T(float(k + 1)), x, T(0.0f));
        v = math::select(m_step, sv, v);
      }
      if (any_blend) {
        const Cond is_lo = lo == T(float(k + 1));
        const Cond is_hi = lo == T(float(k));
        const T bv = math::select(is_lo, lo_val, math::select(is_hi, hi_val, T(0.0f)));
        v = math::select(m_blend, bv, v);
      }
      outs[k][i] = pmo::dsp::finite(v);
    }
  }
}

struct RouteScalar : RouteInfo {
  static constexpr ModuleInfo info = {
      "route", "Route", inlets, outlets, params, "Logic",
      "Routes one input to eight outputs. Step is for control signals; use Blend for sound."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_route(io); }
};

struct Route : RouteInfo {
  static constexpr ModuleInfo info = {
      "route", "Route", inlets, outlets, params, "Logic",
      "Routes one input to eight outputs. Step is for control signals; use Blend for sound."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_route(io); }
};

}
