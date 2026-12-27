// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::follower_block {

template <class T>
inline T follower_coeff(T time, T sr) {
  const T z = T(1.0f) / math::max(time * sr, T(1e-6f));
  T p = T(-1.0f / 720.0f);
  p = p * z + T(1.0f / 120.0f);
  p = p * z + T(-1.0f / 24.0f);
  p = p * z + T(1.0f / 6.0f);
  p = p * z + T(-0.5f);
  p = p * z + T(1.0f);
  const T series = p * z;
  const T direct = T(1.0f) - math::exp2(z * T(-1.4426950408889634f));
  const T k = math::select(z < T(0.17f), series, direct);
  return math::min(math::max(k, T(0.0f)), T(1.0f));
}

struct FollowerInfo {
  enum In { kIn };
  enum Param { kModel, kAttack, kRelease, kGain };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Peak", "RMS"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"attack", "Attack", 0.0001f, 1.0f, 0.005f, Unit::Seconds, {}, Curve::logarithmic()},
      {"release", "Release", 0.001f, 5.0f, 0.1f, Unit::Seconds, {}, Curve::logarithmic()},
      {"gain", "Gain", 0.0f, 10.0f, 1.0f, Unit::Plain, {}, Curve::middle(1.0f)}};
};

template <class T>
struct FollowerState {
  using Cond = pmo::dsp::LaneMask<T>;
  T y = T(0.0f);
  T comp = T(0.0f);
  float sample_rate = 48000.0f;
  T cached_atk = T(-1.0f);
  T cached_rel = T(-1.0f);
  T cached_ka = T(0.0f);
  T cached_kr = T(0.0f);
  bool ka_valid = false;
  bool kr_valid = false;

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    ka_valid = false;
    kr_valid = false;
    cached_atk = T(-1.0f);
    cached_rel = T(-1.0f);
    reset_all();
  }
  void reset_all() {
    y = T(0.0f);
    comp = T(0.0f);
  }
  void reset_lanes(Cond lanes) {
    y = math::select(lanes, T(0.0f), y);
    comp = math::select(lanes, T(0.0f), comp);
  }
};

template <class Io>
inline void process_follower(const Io& io,
                             FollowerState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(FollowerInfo::kModel);
  const Cond m_peak = model == T(0.0f);
  const Cond m_rms = model == T(1.0f);
  const bool any_peak = pmo::dsp::mask_any(m_peak);
  const bool any_rms = pmo::dsp::mask_any(m_rms);
  const T sr(state.sample_rate);
  const bool atk_steady = io.steady(FollowerInfo::kAttack);
  const bool rel_steady = io.steady(FollowerInfo::kRelease);
  if (atk_steady) {
    const T v = io.value(FollowerInfo::kAttack);
    if (!state.ka_valid || pmo::dsp::mask_any(v != state.cached_atk)) {
      state.cached_ka = follower_coeff(v, sr);
      state.cached_atk = v;
      state.ka_valid = true;
    }
  }
  if (rel_steady) {
    const T v = io.value(FollowerInfo::kRelease);
    if (!state.kr_valid || pmo::dsp::mask_any(v != state.cached_rel)) {
      state.cached_kr = follower_coeff(v, sr);
      state.cached_rel = v;
      state.kr_valid = true;
    }
  }
  const T* in_p = io.in(FollowerInfo::kIn);
  const T* atk_p = io.param(FollowerInfo::kAttack);
  const T* rel_p = io.param(FollowerInfo::kRelease);
  const T* gain_p = io.param(FollowerInfo::kGain);
  T* out = io.out(FollowerInfo::kOut);
  T y = state.y;
  T comp = state.comp;
  for (int i = 0; i < io.frames; ++i) {
    const T in = pmo::dsp::finite(in_p[i]);
    T x = T(0.0f);
    if (any_peak && any_rms) {
      x = math::select(m_rms, in * in, math::abs(in));
    } else if (any_rms) {
      x = in * in;
    } else {
      x = math::abs(in);
    }
    const T ka = atk_steady ? state.cached_ka : follower_coeff(atk_p[i], sr);
    const T kr = rel_steady ? state.cached_kr : follower_coeff(rel_p[i], sr);
    const T diff = (x - y) + comp;
    const T k = math::select(diff > T(0.0f), ka, kr);
    const T delta = diff * k;
    const T adj = delta - comp;
    const T t = y + adj;
    comp = (t - y) - adj;
    y = t;
    const T y_pos = math::max(y, T(0.0f));
    T env = y_pos;
    if (any_rms) {
      const T rms = math::sqrt(y_pos);
      env = any_peak ? math::select(m_rms, rms, y_pos) : rms;
    }
    out[i] = pmo::dsp::finite(math::max(env * gain_p[i], T(0.0f)));
  }
  state.y = y;
  state.comp = comp;
}

struct FollowerScalar : FollowerInfo {
  static constexpr ModuleInfo info = {
      "follower", "Follower", inlets, outlets, params, "Modulation",
      "Envelope follower with Peak and RMS detection, attack, release, and gain."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_follower(io, state_); }

 private:
  FollowerState<float> state_;
};

struct Follower : FollowerInfo {
  static constexpr ModuleInfo info = {
      "follower", "Follower", inlets, outlets, params, "Modulation",
      "Envelope follower with Peak and RMS detection, attack, release, and gain."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_follower(io, state_); }

 private:
  FollowerState<f4> state_;
};

}
