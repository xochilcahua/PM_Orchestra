// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::hold {

struct HoldInfo {
  enum In { kIn, kTrigger };
  enum Param { kModel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}, {"trigger", "Trigger"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Sample", "Track"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options}};
};

template <class T>
struct HoldState {
  using Cond = pmo::dsp::LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  T held = T(0.0f);
  Gate gate;

  void reset_all() {
    held = T(0.0f);
    pmo::dsp::gate_reset_all(gate);
  }
  void reset_lanes(Cond lanes) {
    held = math::select(lanes, T(0.0f), held);
    pmo::dsp::gate_reset_lanes(gate, lanes);
  }
};

template <class Io>
inline void process_hold(const Io& io,
                         HoldState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(HoldInfo::kModel);
  const Cond m_sample = model == T(0.0f);
  const Cond m_track = model == T(1.0f);
  const T* in_p = io.in(HoldInfo::kIn);
  const T* trig_p = io.in(HoldInfo::kTrigger);
  T* out = io.out(HoldInfo::kOut);
  T held = state.held;
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T trig = pmo::dsp::finite(trig_p[i]);
    const Cond rise = pmo::dsp::gate_rise(state.gate, trig);
    const Cond high = state.gate.high();
    const Cond take = pmo::dsp::mask_or(pmo::dsp::mask_and(m_sample, rise),
                                        pmo::dsp::mask_and(m_track, high));
    held = math::select(take, x, held);
    out[i] = pmo::dsp::finite(held);
  }
  state.held = held;
}

struct HoldScalar : HoldInfo {
  static constexpr ModuleInfo info = {
      "hold", "Hold", inlets, outlets, params, "Modulation",
      "Sample and hold or track and hold, clocked by a trigger."};
  void prepare(const pmo::Setup&) { state_.reset_all(); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_hold(io, state_); }

 private:
  HoldState<float> state_;
};

struct Hold : HoldInfo {
  static constexpr ModuleInfo info = {
      "hold", "Hold", inlets, outlets, params, "Modulation",
      "Sample and hold or track and hold, clocked by a trigger."};
  void prepare(const pmo::Setup&) { state_.reset_all(); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_hold(io, state_); }

 private:
  HoldState<f4> state_;
};

}
