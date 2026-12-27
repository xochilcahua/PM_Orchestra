// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::mid_side_block {

struct MidSideInfo {
  enum In { kA, kB };
  enum Param { kModel, kWidth };
  enum Out { kOutA, kOutB };
  static constexpr PortInfo inlets[] = {{"a", "Left / Mid"}, {"b", "Right / Side"}};
  static constexpr PortInfo outlets[] = {{"out_a", "Mid / Left"}, {"out_b", "Side / Right"}};
  static constexpr const char* model_options[] = {"To Mid/Side", "To Left/Right"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"width", "Width", 0.0f, 2.0f, 1.0f, Unit::Plain, {}, Curve::linear()}};
};

template <class Io>
inline void process_mid_side(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(MidSideInfo::kModel);
  const Cond m_to_ms = model == T(0.0f);
  const Cond m_to_lr = model == T(1.0f);
  const bool any_to_ms = pmo::dsp::mask_any(m_to_ms);
  const bool any_to_lr = pmo::dsp::mask_any(m_to_lr);
  const T* a_p = io.in(MidSideInfo::kA);
  const T* b_p = io.in(MidSideInfo::kB);
  const T* width_p = io.param(MidSideInfo::kWidth);
  T* out_a = io.out(MidSideInfo::kOutA);
  T* out_b = io.out(MidSideInfo::kOutB);
  for (int i = 0; i < io.frames; ++i) {
    const T a = pmo::dsp::finite(a_p[i]);
    const T b = pmo::dsp::finite(b_p[i]);
    const T w = width_p[i];
    T oa = T(0.0f);
    T ob = T(0.0f);
    if (any_to_ms) {
      const T mid = (a + b) * T(0.5f);
      const T side = (a - b) * T(0.5f) * w;
      oa = math::select(m_to_ms, mid, oa);
      ob = math::select(m_to_ms, side, ob);
    }
    if (any_to_lr) {
      const T sw = b * w;
      const T left = a + sw;
      const T right = a - sw;
      oa = math::select(m_to_lr, left, oa);
      ob = math::select(m_to_lr, right, ob);
    }
    out_a[i] = pmo::dsp::finite(oa);
    out_b[i] = pmo::dsp::finite(ob);
  }
}

struct MidSideScalar : MidSideInfo {
  static constexpr ModuleInfo info = {
      "mid_side", "Mid/Side", inlets, outlets, params, "Voices and I/O",
      "Converts between Left/Right and Mid/Side with adjustable width."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_mid_side(io); }
};

struct MidSide : MidSideInfo {
  static constexpr ModuleInfo info = {
      "mid_side", "Mid/Side", inlets, outlets, params, "Voices and I/O",
      "Converts between Left/Right and Mid/Side with adjustable width."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_mid_side(io); }
};

}
