// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::select_block {

struct SelectInfo {
  enum In { kIn1, kIn2, kIn3, kIn4, kIn5, kIn6, kIn7, kIn8 };
  enum Param { kSelect, kModel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {
      {"in1", "1"}, {"in2", "2"}, {"in3", "3"}, {"in4", "4"},
      {"in5", "5"}, {"in6", "6"}, {"in7", "7"}, {"in8", "8"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Step", "Blend"};
  static constexpr ParamInfo params[] = {
      {"select", "Select", 1.0f, 8.0f, 1.0f, Unit::Plain, {}, Curve::linear()},
      {"model", "Between", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options}};
};

template <class Io>
inline void process_select(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(SelectInfo::kModel);
  const Cond m_step = model == T(0.0f);
  const Cond m_blend = model == T(1.0f);
  const bool any_step = pmo::dsp::mask_any(m_step);
  const bool any_blend = pmo::dsp::mask_any(m_blend);
  const T* ins[8];
  for (int k = 0; k < 8; ++k) ins[k] = io.in(k);
  const T* sel_p = io.param(SelectInfo::kSelect);
  T* out = io.out(SelectInfo::kOut);
  for (int i = 0; i < io.frames; ++i) {
    const T s = math::min(math::max(sel_p[i], T(1.0f)), T(8.0f));
    T y = T(0.0f);
    if (any_step) {
      const T idx = math::floor(s + T(0.5f));
      T picked = ins[0][i];
      for (int k = 1; k < 8; ++k) {
        picked = math::select(idx == T(float(k + 1)), ins[k][i], picked);
      }
      y = math::select(m_step, pmo::dsp::finite(picked), y);
    }
    if (any_blend) {
      const T lo = math::min(math::floor(s), T(7.0f));
      const T frac = s - lo;
      T a = ins[0][i];
      T b = ins[1][i];
      for (int k = 1; k < 7; ++k) {
        const Cond match = lo == T(float(k + 1));
        a = math::select(match, ins[k][i], a);
        b = math::select(match, ins[k + 1][i], b);
      }
      const T ca = pmo::dsp::finite(a);
      const T cb = pmo::dsp::finite(b);
      const T blended = ca * (T(1.0f) - frac) + cb * frac;
      y = math::select(m_blend, blended, y);
    }
    out[i] = pmo::dsp::finite(y);
  }
}

struct SelectScalar : SelectInfo {
  static constexpr ModuleInfo info = {
      "select", "Select", inlets, outlets, params, "Logic",
      "Picks or blends among eight inputs. Step is for control signals; use Blend for sound."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_select(io); }
};

struct Select : SelectInfo {
  static constexpr ModuleInfo info = {
      "select", "Select", inlets, outlets, params, "Logic",
      "Picks or blends among eight inputs. Step is for control signals; use Blend for sound."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_select(io); }
};

}
