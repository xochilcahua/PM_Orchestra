// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/pan.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::crossfade_block {

struct CrossfadeInfo {
  enum In { kLeftA, kRightA, kLeftB, kRightB };
  enum Param { kMix, kModel };
  enum Out { kLeft, kRight };
  static constexpr PortInfo inlets[] = {{"left_a", "Left A"},
                                        {"right_a", "Right A", kLeftA},
                                        {"left_b", "Left B"},
                                        {"right_b", "Right B", kLeftB}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr const char* model_options[] = {"Equal Power", "Linear"};
  static constexpr ParamInfo params[] = {
      {"mix", "Mix", 0.0f, 1.0f, 0.5f, Unit::Plain, {}, Curve::linear()},
      {"model", "Curve", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options}};
};

template <class Io>
inline void process_crossfade(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(CrossfadeInfo::kModel);
  const Cond m_ep = model == T(0.0f);
  const Cond m_lin = model == T(1.0f);
  const bool any_ep = pmo::dsp::mask_any(m_ep);
  const bool any_lin = pmo::dsp::mask_any(m_lin);
  const T* la_p = io.in(CrossfadeInfo::kLeftA);
  const T* ra_p = io.in(CrossfadeInfo::kRightA);
  const T* lb_p = io.in(CrossfadeInfo::kLeftB);
  const T* rb_p = io.in(CrossfadeInfo::kRightB);
  const T* mix_p = io.param(CrossfadeInfo::kMix);
  T* out_l = io.out(CrossfadeInfo::kLeft);
  T* out_r = io.out(CrossfadeInfo::kRight);
  for (int i = 0; i < io.frames; ++i) {
    const T la = pmo::dsp::finite(la_p[i]);
    const T ra = pmo::dsp::finite(ra_p[i]);
    const T lb = pmo::dsp::finite(lb_p[i]);
    const T rb = pmo::dsp::finite(rb_p[i]);
    const T mix = mix_p[i];
    T ga = T(0.0f);
    T gb = T(0.0f);
    if (any_ep) {
      T epa = T(0.0f);
      T epb = T(0.0f);
      pmo::dsp::equal_power_pan(mix * T(2.0f) - T(1.0f), epa, epb);
      ga = math::select(m_ep, epa, ga);
      gb = math::select(m_ep, epb, gb);
    }
    if (any_lin) {
      ga = math::select(m_lin, T(1.0f) - mix, ga);
      gb = math::select(m_lin, mix, gb);
    }
    out_l[i] = pmo::dsp::finite(la * ga + lb * gb);
    out_r[i] = pmo::dsp::finite(ra * ga + rb * gb);
  }
}

struct CrossfadeScalar : CrossfadeInfo {
  static constexpr ModuleInfo info = {
      "crossfade", "Crossfade", inlets, outlets, params, "Voices and I/O",
      "Crossfades between two stereo signals; equal power or linear."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_crossfade(io); }
};

struct Crossfade : CrossfadeInfo {
  static constexpr ModuleInfo info = {
      "crossfade", "Crossfade", inlets, outlets, params, "Voices and I/O",
      "Crossfades between two stereo signals; equal power or linear."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_crossfade(io); }
};

}
