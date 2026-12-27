// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/pan.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::pan_block {

struct PanInfo {
  enum In { kIn };
  enum Param { kPan, kModel };
  enum Out { kLeft, kRight };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr const char* model_options[] = {"Equal Power", "Linear"};
  static constexpr ParamInfo params[] = {
      {"pan", "Pan", -1.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::linear()},
      {"model", "Law", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options}};
};

template <class Io>
inline void process_pan(const Io& io) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(PanInfo::kModel);
  const Cond m_ep = model == T(0.0f);
  const Cond m_lin = model == T(1.0f);
  const bool any_ep = pmo::dsp::mask_any(m_ep);
  const bool any_lin = pmo::dsp::mask_any(m_lin);
  const T* in_p = io.in(PanInfo::kIn);
  const T* pan_p = io.param(PanInfo::kPan);
  T* out_l = io.out(PanInfo::kLeft);
  T* out_r = io.out(PanInfo::kRight);
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T p = pan_p[i];
    T gl = T(0.0f);
    T gr = T(0.0f);
    if (any_ep) {
      T epl = T(0.0f);
      T epr = T(0.0f);
      pmo::dsp::equal_power_pan(p, epl, epr);
      gl = math::select(m_ep, epl, gl);
      gr = math::select(m_ep, epr, gr);
    }
    if (any_lin) {
      const T ll = (T(1.0f) - p) * T(0.5f);
      const T lr = (T(1.0f) + p) * T(0.5f);
      gl = math::select(m_lin, ll, gl);
      gr = math::select(m_lin, lr, gr);
    }
    out_l[i] = pmo::dsp::finite(x * gl);
    out_r[i] = pmo::dsp::finite(x * gr);
  }
}

struct PanScalar : PanInfo {
  static constexpr ModuleInfo info = {
      "pan", "Pan", inlets, outlets, params, "Voices and I/O",
      "Places a mono signal in the stereo field; equal power or linear."};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) { process_pan(io); }
};

struct Pan : PanInfo {
  static constexpr ModuleInfo info = {
      "pan", "Pan", inlets, outlets, params, "Voices and I/O",
      "Places a mono signal in the stereo field; equal power or linear."};
  void prepare(const pmo::Setup&) {}
  void reset(m4) {}
  void process(const pmo::GroupIo& io) { process_pan(io); }
};

}
