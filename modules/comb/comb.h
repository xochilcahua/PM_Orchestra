// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/delay_line.h>
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::comb {

struct CombInfo {
  enum In { kIn };
  enum Param { kModel, kPitch, kFeedback };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Delay", "Comb", "Allpass"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 1.0f, Unit::Choice, model_options},
      {"pitch", "Pitch", 0.0f, 127.0f, 69.0f, Unit::Semitones, {}, Curve::linear()},
      {"feedback", "Feedback", -0.995f, 0.995f, 0.9f, Unit::Plain, {}, Curve::two_sided(0.8f)}};
};

template <class T>
struct CombState {
  using Cond = pmo::dsp::LaneMask<T>;
  pmo::dsp::DelayLine<T> buf;
  T cur_delay = T(0.0f);
  T active_model = T(1.0f);
  T target_model = T(1.0f);
  T out_gain = T(1.0f);
  T out_step = T(0.0f);
  T in_gain = T(1.0f);
  T in_step = T(0.0f);
  Cond fresh = pmo::dsp::all_mask<T>();
  T cached_pitch = T(-1.0f);
  T cached_delay = T(2.0f);
  T cached_fb = T(-2.0f);
  T cached_comb_scale = T(1.0f);
  bool pitch_valid = false;
  bool fb_valid = false;
  float sample_rate = 48000.0f;
  float max_delay = 5872.0f;
  float fade_inc = 1.0f / 240.0f;

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    const float max_d = sample_rate / math::note_to_freq(0.0f);
    const int iv = int(max_d);
    const int ceil_d = max_d > float(iv) ? iv + 1 : iv;
    max_delay = float(ceil_d > 2 ? ceil_d : 2);
    const int fl = int(sample_rate * 0.005f + 0.5f);
    fade_inc = 1.0f / float(fl > 1 ? fl : 1);
    buf.prepare(int(max_delay) + 2);
    reset_all();
  }
  void reset_all() {
    buf.reset();
    cur_delay = T(0.0f);
    active_model = T(1.0f);
    target_model = T(1.0f);
    out_gain = T(1.0f);
    out_step = T(0.0f);
    in_gain = T(1.0f);
    in_step = T(0.0f);
    fresh = pmo::dsp::all_mask<T>();
    pitch_valid = false;
    fb_valid = false;
  }
  void reset_lanes(Cond lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      buf.reset(lanes);
      cur_delay = math::select(lanes, T(0.0f), cur_delay);
      active_model = math::select(lanes, T(1.0f), active_model);
      target_model = math::select(lanes, T(1.0f), target_model);
      out_gain = math::select(lanes, T(1.0f), out_gain);
      out_step = math::select(lanes, T(0.0f), out_step);
      in_gain = math::select(lanes, T(1.0f), in_gain);
      in_step = math::select(lanes, T(0.0f), in_step);
      fresh = pmo::dsp::mask_or(fresh, lanes);
      pitch_valid = false;
      fb_valid = false;
    } else if (lanes) {
      reset_all();
    }
  }
  int max_silent() const {
    if constexpr (std::is_same_v<T, f4>) {
      int m = 0;
      for (int l = 0; l < pmo::kLanes; ++l) {
        const float v = cur_delay[l];
        const int iv = int(v);
        const int c = v > float(iv) ? iv + 1 : iv;
        m = c > m ? c : m;
      }
      return m > 0 ? m + 2 : 0;
    } else {
      const float v = cur_delay;
      const int iv = int(v);
      const int c = v > float(iv) ? iv + 1 : iv;
      return c > 0 ? c + 2 : 0;
    }
  }
};

template <class Io>
inline void process_comb(const Io& io,
                         CombState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(CombInfo::kModel);
  const Cond is_fresh = state.fresh;
  if (pmo::dsp::mask_any(is_fresh)) {
    state.active_model = math::select(is_fresh, model, state.active_model);
    state.target_model = math::select(is_fresh, model, state.target_model);
    state.out_gain = math::select(is_fresh, T(1.0f), state.out_gain);
    state.out_step = math::select(is_fresh, T(0.0f), state.out_step);
    state.in_gain = math::select(is_fresh, T(1.0f), state.in_gain);
    state.in_step = math::select(is_fresh, T(0.0f), state.in_step);
    state.fresh = pmo::dsp::none_mask<T>();
  }
  state.target_model = model;
  const Cond want_switch = model != state.active_model;
  const Cond need_out_up =
      pmo::dsp::mask_and(pmo::dsp::mask_not(want_switch), state.out_gain < T(1.0f));
  const T fi(state.fade_inc);
  state.out_step = math::select(want_switch, -fi, math::select(need_out_up, fi, T(0.0f)));
  const bool any_fading =
      pmo::dsp::mask_any(state.out_step != T(0.0f)) || pmo::dsp::mask_any(state.in_step != T(0.0f));
  const Cond m_delay = model == T(0.0f);
  const Cond m_comb = model == T(1.0f);
  const Cond m_allpass = model == T(2.0f);
  const bool any_delay =
      pmo::dsp::mask_any(m_delay) || (any_fading && pmo::dsp::mask_any(state.active_model == T(0.0f)));
  const bool any_comb =
      pmo::dsp::mask_any(m_comb) || (any_fading && pmo::dsp::mask_any(state.active_model == T(1.0f)));
  const bool any_allpass = pmo::dsp::mask_any(m_allpass) ||
                           (any_fading && pmo::dsp::mask_any(state.active_model == T(2.0f)));
  const T sr(state.sample_rate);
  const T max_d(state.max_delay);
  const bool pitch_steady = io.steady(CombInfo::kPitch);
  const bool fb_steady = io.steady(CombInfo::kFeedback);
  if (pitch_steady) {
    const T v = io.value(CombInfo::kPitch);
    if (!state.pitch_valid || pmo::dsp::mask_any(v != state.cached_pitch)) {
      state.cached_delay = math::min(math::max(sr / math::note_to_freq(v), T(2.0f)), max_d);
      state.cached_pitch = v;
      state.pitch_valid = true;
    }
  }
  if (any_comb && fb_steady) {
    const T g = io.value(CombInfo::kFeedback);
    if (!state.fb_valid || pmo::dsp::mask_any(g != state.cached_fb)) {
      state.cached_comb_scale = math::sqrt(T(1.0f) - g * g);
      state.cached_fb = g;
      state.fb_valid = true;
    }
  }
  const T* in_p = io.in(CombInfo::kIn);
  const T* pitch_p = io.param(CombInfo::kPitch);
  const T* fb_p = io.param(CombInfo::kFeedback);
  T* out = io.out(CombInfo::kOut);
  T cur_delay = state.cur_delay;
  if (!any_fading) {
    for (int i = 0; i < io.frames; ++i) {
      const T x = pmo::dsp::finite(in_p[i]);
      const T d = pitch_steady
                      ? state.cached_delay
                      : math::min(math::max(sr / math::note_to_freq(pitch_p[i]), T(2.0f)), max_d);
      const T g = fb_p[i];
      const T delayed = state.buf.read_lagrange3(d - T(1.0f));
      T write_val = T(0.0f);
      T out_val = T(0.0f);
      if (any_delay) {
        write_val = math::select(m_delay, x, write_val);
        out_val = math::select(m_delay, delayed, out_val);
      }
      if (any_comb) {
        const T s = fb_steady ? state.cached_comb_scale : math::sqrt(T(1.0f) - g * g);
        const T y = s * x + g * delayed;
        write_val = math::select(m_comb, y, write_val);
        out_val = math::select(m_comb, y, out_val);
      }
      if (any_allpass) {
        const T v = x + g * delayed;
        const T ap = delayed - g * v;
        write_val = math::select(m_allpass, v, write_val);
        out_val = math::select(m_allpass, ap, out_val);
      }
      state.buf.push(pmo::dsp::finite(write_val));
      out[i] = pmo::dsp::finite(out_val);
      cur_delay = d;
    }
    state.cur_delay = cur_delay;
    return;
  }
  T active_model = state.active_model;
  const T target_model = state.target_model;
  T out_gain = state.out_gain;
  T out_step = state.out_step;
  T in_gain = state.in_gain;
  T in_step = state.in_step;
  const T lo_snap(0.5f * state.fade_inc);
  const T hi_snap(1.0f - 0.5f * state.fade_inc);
  for (int i = 0; i < io.frames; ++i) {
    in_gain = in_gain + in_step;
    const Cond in_done = pmo::dsp::mask_and(in_step > T(0.0f), in_gain >= hi_snap);
    in_gain = math::select(in_done, T(1.0f), in_gain);
    in_step = math::select(in_done, T(0.0f), in_step);
    const T x = pmo::dsp::finite(in_p[i]) * in_gain;
    const T d = pitch_steady
                    ? state.cached_delay
                    : math::min(math::max(sr / math::note_to_freq(pitch_p[i]), T(2.0f)), max_d);
    const T g = fb_p[i];
    const T delayed = state.buf.read_lagrange3(d - T(1.0f));
    const Cond cur_delay_m = active_model == T(0.0f);
    const Cond cur_comb_m = active_model == T(1.0f);
    const Cond cur_ap_m = active_model == T(2.0f);
    T write_val = T(0.0f);
    T out_val = T(0.0f);
    if (any_delay) {
      write_val = math::select(cur_delay_m, x, write_val);
      out_val = math::select(cur_delay_m, delayed, out_val);
    }
    if (any_comb) {
      const T s = fb_steady ? state.cached_comb_scale : math::sqrt(T(1.0f) - g * g);
      const T y = s * x + g * delayed;
      write_val = math::select(cur_comb_m, y, write_val);
      out_val = math::select(cur_comb_m, y, out_val);
    }
    if (any_allpass) {
      const T v = x + g * delayed;
      const T ap = delayed - g * v;
      write_val = math::select(cur_ap_m, v, write_val);
      out_val = math::select(cur_ap_m, ap, out_val);
    }
    state.buf.push(pmo::dsp::finite(write_val));
    out_gain = out_gain + out_step;
    const Cond hit_zero = pmo::dsp::mask_and(out_step < T(0.0f), out_gain <= lo_snap);
    const Cond hit_one = pmo::dsp::mask_and(out_step > T(0.0f), out_gain >= hi_snap);
    out_gain = math::select(hit_zero, T(0.0f), math::select(hit_one, T(1.0f), out_gain));
    out_step = math::select(hit_one, T(0.0f), out_step);
    out[i] = pmo::dsp::finite(out_val * out_gain);
    if (pmo::dsp::mask_any(hit_zero)) {
      if constexpr (std::is_same_v<T, f4>) {
        state.buf.reset(hit_zero);
      } else {
        state.buf.reset();
      }
      active_model = math::select(hit_zero, target_model, active_model);
      out_gain = math::select(hit_zero, T(1.0f), out_gain);
      out_step = math::select(hit_zero, T(0.0f), out_step);
      in_gain = math::select(hit_zero, T(0.0f), in_gain);
      in_step = math::select(hit_zero, fi, in_step);
    }
    cur_delay = d;
  }
  state.active_model = active_model;
  state.out_gain = out_gain;
  state.out_step = out_step;
  state.in_gain = in_gain;
  state.in_step = in_step;
  state.cur_delay = cur_delay;
}

struct CombScalar : CombInfo {
  static constexpr ModuleInfo info = {
      "comb", "Comb", inlets, outlets, params, "Effects",
      "Pitch-tuned short delay, comb filter, and allpass filter."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_comb(io, state_); }
  int max_silent_frames() const { return state_.max_silent(); }

 private:
  CombState<float> state_;
};

struct Comb : CombInfo {
  static constexpr ModuleInfo info = {
      "comb", "Comb", inlets, outlets, params, "Effects",
      "Pitch-tuned short delay, comb filter, and allpass filter."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_comb(io, state_); }
  int max_silent_frames() const { return state_.max_silent(); }

 private:
  CombState<f4> state_;
};

}
