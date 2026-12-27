// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::compare {

struct CompareInfo {
  enum In { kA, kB };
  enum Param { kModel, kValue, kWidth };
  enum Out { kOut, kNot };
  static constexpr PortInfo inlets[] = {{"a", "A"}, {"b", "B"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"not", "Not"}};
  static constexpr const char* model_options[] = {"Greater", "Less", "Inside"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"value", "Value", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"width", "Width", 0.0f, 10.0f, 0.0f, Unit::Plain, {}, Curve::middle(0.5f)}};
};

template <class T>
struct CompareState {
  using Cond = pmo::dsp::LaneMask<T>;
  Cond high = pmo::dsp::none_mask<T>();

  void reset_all() { high = pmo::dsp::none_mask<T>(); }
  void reset_lanes(Cond lanes) { high = pmo::dsp::mask_and(high, pmo::dsp::mask_not(lanes)); }
};

template <class Io>
inline void process_compare(const Io& io,
                            CompareState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(CompareInfo::kModel);
  const Cond m_greater = model == T(0.0f);
  const Cond m_less = model == T(1.0f);
  const Cond m_inside = model == T(2.0f);
  const bool any_greater = pmo::dsp::mask_any(m_greater);
  const bool any_less = pmo::dsp::mask_any(m_less);
  const bool any_inside = pmo::dsp::mask_any(m_inside);
  const T* in_a = io.in(CompareInfo::kA);
  const T* in_b = io.in(CompareInfo::kB);
  const T* val_p = io.param(CompareInfo::kValue);
  const T* width_p = io.param(CompareInfo::kWidth);
  T* out = io.out(CompareInfo::kOut);
  T* out_not = io.out(CompareInfo::kNot);
  Cond high = state.high;
  for (int i = 0; i < io.frames; ++i) {
    const T a = pmo::dsp::finite(in_a[i]);
    const T b = pmo::dsp::finite(pmo::dsp::finite(in_b[i]) + val_p[i]);
    const T w = width_p[i];
    Cond next = pmo::dsp::none_mask<T>();
    if (any_greater) {
      const Cond g = pmo::dsp::mask_or(a > b, pmo::dsp::mask_and(high, a > b - w));
      next = pmo::dsp::mask_or(next, pmo::dsp::mask_and(m_greater, g));
    }
    if (any_less) {
      const Cond l = pmo::dsp::mask_or(a < b, pmo::dsp::mask_and(high, a < b + w));
      next = pmo::dsp::mask_or(next, pmo::dsp::mask_and(m_less, l));
    }
    if (any_inside) {
      const Cond ins = math::abs(a - b) <= w;
      next = pmo::dsp::mask_or(next, pmo::dsp::mask_and(m_inside, ins));
    }
    high = next;
    out[i] = pmo::dsp::finite(math::select(high, T(1.0f), T(0.0f)));
    out_not[i] = pmo::dsp::finite(math::select(high, T(0.0f), T(1.0f)));
  }
  state.high = high;
}

struct CompareScalar : CompareInfo {
  static constexpr ModuleInfo info = {
      "compare", "Compare", inlets, outlets, params, "Logic",
      "Compares two signals with hysteresis or window; outputs gate and its inverse."};
  void prepare(const pmo::Setup&) { state_.reset_all(); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_compare(io, state_); }

 private:
  CompareState<float> state_;
};

struct Compare : CompareInfo {
  static constexpr ModuleInfo info = {
      "compare", "Compare", inlets, outlets, params, "Logic",
      "Compares two signals with hysteresis or window; outputs gate and its inverse."};
  void prepare(const pmo::Setup&) { state_.reset_all(); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_compare(io, state_); }

 private:
  CompareState<f4> state_;
};

}
