// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::range {

struct RangeInfo {
  enum In { kIn };
  enum Param { kModel, kInLow, kInHigh, kOutLow, kOutHigh };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Pass", "Clip", "Wrap", "Fold"};
  static constexpr ParamInfo params[] = {
      {"model", "Outside", 0.0f, 3.0f, 1.0f, Unit::Choice, model_options},
      {"in_low", "In Low", -100.0f, 100.0f, -1.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"in_high", "In High", -100.0f, 100.0f, 1.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"out_low", "Out Low", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"out_high", "Out High", -100.0f, 100.0f, 1.0f, Unit::Plain, {}, Curve::two_sided(1.0f)}};
};

template <class Io>
inline void process_range(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(RangeInfo::kModel);
  const Cond m_clip = model == T(1.0f);
  const Cond m_wrap = model == T(2.0f);
  const Cond m_fold = model == T(3.0f);
  const bool any_clip = pmo::dsp::mask_any(m_clip);
  const bool any_wrap = pmo::dsp::mask_any(m_wrap);
  const bool any_fold = pmo::dsp::mask_any(m_fold);
  const T* in_p = io.in(RangeInfo::kIn);
  const T* in_low_p = io.param(RangeInfo::kInLow);
  const T* in_high_p = io.param(RangeInfo::kInHigh);
  const T* out_low_p = io.param(RangeInfo::kOutLow);
  const T* out_high_p = io.param(RangeInfo::kOutHigh);
  T* out = io.out(RangeInfo::kOut);
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T in_low = in_low_p[i];
    const T in_high = in_high_p[i];
    const T out_low = out_low_p[i];
    const T out_high = out_high_p[i];
    const T span = in_high - in_low;
    const Cond same = span == T(0.0f);
    const T safe_span = math::select(same, T(1.0f), span);
    const T t = math::select(same, T(0.0f), (x - in_low) / safe_span);
    T mapped = t;
    if (any_clip) {
      const T clipped = math::min(math::max(t, T(0.0f)), T(1.0f));
      mapped = math::select(m_clip, clipped, mapped);
    }
    if (any_wrap) {
      const T wrapped = t - math::floor(t);
      mapped = math::select(m_wrap, wrapped, mapped);
    }
    if (any_fold) {
      const T u = t - T(2.0f) * math::floor(t * T(0.5f));
      const T folded = math::select(u > T(1.0f), T(2.0f) - u, u);
      mapped = math::select(m_fold, folded, mapped);
    }
    T y = out_low + mapped * (out_high - out_low);
    if (any_clip) {
      const T exact_clip = math::select(t <= T(0.0f), out_low,
                                        math::select(t >= T(1.0f), out_high, y));
      y = math::select(m_clip, exact_clip, y);
    }
    out[i] = pmo::dsp::finite(y);
  }
}

struct RangeScalar : RangeInfo {
  static constexpr ModuleInfo info = {
      "range", "Range", inlets, outlets, params, "Math",
      "Remaps an input range to an output range with pass, clip, wrap, or fold."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_range(io); }
};

struct Range : RangeInfo {
  static constexpr ModuleInfo info = {
      "range", "Range", inlets, outlets, params, "Math",
      "Remaps an input range to an output range with pass, clip, wrap, or fold."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_range(io); }
};

}
