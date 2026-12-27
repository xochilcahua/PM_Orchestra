// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/envelope_curve.h>
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace pmo::segments_block {

inline constexpr int kMinPoints = 2;
inline constexpr int kMaxPoints = 8;
inline constexpr double kMaxSegmentSeconds = 30.0;
inline constexpr double kPhaseDoneThreshold = 1.0 - 1.0e-12;

struct SegmentPoint {
  double time = 0.0;
  float level = 0.0f;
  float shape = 0.0f;
  float b = 0.0f;
  float u = 0.0f;
  float direct_den = 1.0f;
  float small_den = 1.0f;
  bool use_small = true;
};

struct SegmentsData {
  std::array<SegmentPoint, kMaxPoints> points{};
  int count = 0;
  int sustain = 0;
  int loop_start = 0;
  int loop_end = 1;
  uint64_t revision = 0;
};

const SegmentsData& default_data();
std::shared_ptr<const SegmentsData> load_segments_data(const Json& data, const Setup& setup);

inline int fade_frames_for(float sample_rate) {
  const double sr = sample_rate > 0.0f ? double(sample_rate) : 48000.0;
  const double x = 0.005 * sr;
  const double f = double(int64_t(x));
  const int n = int((x - f >= 0.5) ? f + 1.0 : f);
  return n > 1 ? n : 1;
}

inline bool mask_lane(bool m, int) { return m; }
inline bool mask_lane(const m4& m, int l) { return m[l]; }

inline void store_val(float v, float* dst) { dst[0] = v; }
inline void store_val(f4 v, float* dst) { v.store(dst); }

inline float load_val(const float* src, float) { return src[0]; }
inline f4 load_val(const float* src, f4) { return f4::load(src); }

inline bool load_mask(const bool* src, bool) { return src[0]; }
inline m4 load_mask(const bool* src, m4) { return m4(src[0], src[1], src[2], src[3]); }

struct SegmentsInfo {
  enum In { kGate, kVelocity };
  enum Param { kModel, kRate, kVelocityAmount };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"gate", "Gate"}, {"velocity", "Velocity", -1, true}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"One-Shot", "Sustain", "Loop"};
  static constexpr ParamInfo params[] = {
      {"model", "Mode", 0.0f, 2.0f, 1.0f, Unit::Choice, model_options},
      {"rate", "Rate", 0.1f, 10.0f, 1.0f, Unit::Plain, {}, Curve::logarithmic()},
      {"velocity_amount", "Velocity", 0.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::linear()}};
};

template <class T>
struct SegmentsState {
  static constexpr int kWidth = std::is_same_v<T, f4> ? pmo::kLanes : 1;
  using Gate = pmo::dsp::GateFor<T>;
  using Cond = pmo::dsp::LaneMask<T>;

  Gate gate;
  double sample_rate = 48000.0;
  int fade_frames = 240;
  std::array<int, kWidth> stage{};
  std::array<double, kWidth> phase{};
  std::array<float, kWidth> start{};
  std::array<float, kWidth> level{};
  std::array<float, kWidth> vel_scale{};
  std::array<float, kWidth> fade_from{};
  std::array<int, kWidth> fade_pos{};
  std::array<bool, kWidth> fade_active{};
  std::array<const SegmentsData*, kWidth> seen_data{};
  std::array<uint64_t, kWidth> seen_rev{};
  std::array<bool, kWidth> has_seen{};

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? double(sr) : 48000.0;
    fade_frames = fade_frames_for(float(sample_rate));
    default_data();
    reset_all();
  }

  void reset_lane_index(int l) {
    stage[size_t(l)] = 0;
    phase[size_t(l)] = 0.0;
    start[size_t(l)] = 0.0f;
    level[size_t(l)] = 0.0f;
    vel_scale[size_t(l)] = 1.0f;
    fade_from[size_t(l)] = 0.0f;
    fade_pos[size_t(l)] = 0;
    fade_active[size_t(l)] = false;
    seen_data[size_t(l)] = nullptr;
    seen_rev[size_t(l)] = 0;
    has_seen[size_t(l)] = false;
  }

  void reset_all() {
    pmo::dsp::gate_reset_all(gate);
    for (int l = 0; l < kWidth; ++l) reset_lane_index(l);
  }

  void reset_lanes(Cond lanes) {
    pmo::dsp::gate_reset_lanes(gate, lanes);
    for (int l = 0; l < kWidth; ++l) {
      if (mask_lane(lanes, l)) reset_lane_index(l);
    }
  }

  int max_silent(int lane) const {
    const int st = stage[size_t(lane)];
    return st > 0 || st == -3 || st == -4 || fade_active[size_t(lane)] ? pmo::kEventWaiting : 0;
  }
};

template <class Gate>
inline void step_gate(Gate& g, float x, bool& rise, bool& fall) {
  const pmo::Edge e = g.step(x);
  rise = e == pmo::Edge::Rise;
  fall = e == pmo::Edge::Fall;
}

template <class Gate>
inline void step_gate(Gate& g, f4 x, m4& rise, m4& fall) {
  const pmo::GateReader4::Edges e = g.step(x);
  rise = e.rise;
  fall = e.fall;
}

template <class Io>
inline void process_segments(const Io& io,
                             SegmentsState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  constexpr int kWidth = SegmentsState<T>::kWidth;

  const SegmentsData* raw_data = io.template data<SegmentsData>();
  const SegmentsData& data = raw_data ? *raw_data : default_data();
  const SegmentsData* data_ptr = &data;
  const uint64_t rev = data.revision;
  const int count = data.count;
  const int sustain_idx = data.sustain;
  const int loop_start = data.loop_start;
  const int loop_end = data.loop_end;

  bool any_fade = false;
  for (int l = 0; l < kWidth; ++l) {
    const size_t idx = size_t(l);
    if (!state.has_seen[idx]) {
      state.seen_data[idx] = data_ptr;
      state.seen_rev[idx] = rev;
      state.has_seen[idx] = true;
    } else if (state.seen_data[idx] != data_ptr || state.seen_rev[idx] != rev) {
      state.fade_from[idx] = state.level[idx];
      state.fade_pos[idx] = 0;
      state.fade_active[idx] = true;
      state.seen_data[idx] = data_ptr;
      state.seen_rev[idx] = rev;
      if (state.stage[idx] >= count) state.stage[idx] = count - 1;
    }
    if (state.fade_active[idx]) any_fade = true;
  }

  alignas(16) float model_arr[kWidth];
  store_val(io.value(SegmentsInfo::kModel), model_arr);
  std::array<int, kWidth> model{};
  for (int l = 0; l < kWidth; ++l) model[size_t(l)] = int(model_arr[l]);

  const T* gate_p = io.in(SegmentsInfo::kGate);
  const T* vel_p = io.in(SegmentsInfo::kVelocity);
  const T* rate_p = io.param(SegmentsInfo::kRate);
  const T* amt_p = io.param(SegmentsInfo::kVelocityAmount);
  T* out_p = io.out(SegmentsInfo::kOut);
  const bool vel_connected = io.connected(SegmentsInfo::kVelocity);
  const double sr = state.sample_rate;
  const double inv_fade = 1.0 / double(state.fade_frames);
  const float inv_fade_f = 1.0f / float(state.fade_frames);

  for (int i = 0; i < io.frames; ++i) {
    const T g_in = pmo::dsp::finite(gate_p[i]);
    Cond rise_mask{};
    Cond fall_mask{};
    step_gate(state.gate, g_in, rise_mask, fall_mask);
    const Cond gate_high_mask = state.gate.high();

    const T vel_raw = vel_connected ? math::min(math::max(pmo::dsp::finite(vel_p[i]), T(0.0f)), T(1.0f))
                                    : T(1.0f);
    const T amt = math::min(math::max(amt_p[i], T(0.0f)), T(1.0f));
    const T new_scale = (T(1.0f) - amt) + amt * vel_raw;

    alignas(16) float rate_arr[kWidth];
    alignas(16) float scale_arr[kWidth];
    store_val(rate_p[i], rate_arr);
    store_val(new_scale, scale_arr);

    alignas(16) float frac_arr[kWidth]{};
    alignas(16) float b_arr[kWidth]{};
    alignas(16) float u_arr[kWidth]{};
    alignas(16) float dden_arr[kWidth];
    alignas(16) float sden_arr[kWidth];
    bool use_small_arr[kWidth]{};
    alignas(16) float seg_start_arr[kWidth]{};
    alignas(16) float seg_target_arr[kWidth]{};
    alignas(16) float plain_out_arr[kWidth]{};
    bool seg_active_arr[kWidth]{};
    bool any_seg = false;
    bool any_small = false;
    bool any_direct = false;

    for (int l = 0; l < kWidth; ++l) {
      const size_t idx = size_t(l);
      const bool rise = mask_lane(rise_mask, l);
      const bool fall = mask_lane(fall_mask, l);
      const bool gate_high = mask_lane(gate_high_mask, l);
      const int m = model[idx];
      int st = state.stage[idx];
      double ph = state.phase[idx];
      float start_v = state.start[idx];
      float lv = state.level[idx];
      float vs = state.vel_scale[idx];

      if (rise) {
        vs = scale_arr[l];
        start_v = math::max(lv, data.points[0].level * vs);
        ph = 0.0;
        st = (m == 1 && sustain_idx == 0) ? -1 : 1;
      } else {
        if (fall) {
          if (m == 1 && (st == -1 || (st >= 1 && st <= sustain_idx))) {
            start_v = lv;
            ph = 0.0;
            st = (sustain_idx + 1 < count) ? (sustain_idx + 1) : (st == -1 ? -2 : -4);
          } else if (m == 2 && (st == -1 || (st >= 1 && st <= loop_end))) {
            start_v = lv;
            ph = 0.0;
            st = (loop_end + 1 < count) ? (loop_end + 1) : -3;
          }
        }
        if (st == -1 && m == 0) {
          start_v = lv;
          ph = 0.0;
          st = (sustain_idx + 1 < count) ? (sustain_idx + 1) : -2;
        }
      }

      dden_arr[l] = 1.0f;
      sden_arr[l] = 1.0f;

      if (st >= 1 && st < count) {
        const SegmentPoint& pt = data.points[size_t(st)];
        const double rate = double(rate_arr[l]);
        const double du = pt.time > 0.0 ? (rate / (pt.time * sr)) : 1.0;
        ph += du;
        const bool done = ph >= kPhaseDoneThreshold;
        const float u_eval = done ? 1.0f : (ph <= 0.0 ? 0.0f : float(ph));
        const float target = pt.level * vs;
        frac_arr[l] = u_eval;
        b_arr[l] = pt.b;
        u_arr[l] = pt.u;
        dden_arr[l] = pt.direct_den;
        sden_arr[l] = pt.small_den;
        use_small_arr[l] = pt.use_small;
        seg_start_arr[l] = start_v;
        seg_target_arr[l] = target;
        seg_active_arr[l] = true;
        any_seg = true;
        if (pt.use_small)
          any_small = true;
        else
          any_direct = true;
        if (done) {
          ph = 0.0;
          start_v = target;
          if (m == 0) {
            st = (st + 1 < count) ? (st + 1) : -2;
          } else if (m == 1) {
            if (st < sustain_idx) {
              st = st + 1;
            } else if (st == sustain_idx && gate_high) {
              st = -1;
            } else {
              st = (st + 1 < count) ? (st + 1) : -2;
            }
          } else {
            if (st < loop_end) {
              st = st + 1;
            } else if (st == loop_end && gate_high) {
              st = loop_start + 1;
            } else {
              st = (st + 1 < count) ? (st + 1) : -2;
            }
          }
        }
      } else if (st == -1) {
        plain_out_arr[l] = data.points[size_t(sustain_idx)].level * vs;
      } else if (st == -2) {
        plain_out_arr[l] = data.points[size_t(count - 1)].level * vs;
      } else if (st == -3) {
        ph += inv_fade;
        const bool done = ph >= kPhaseDoneThreshold;
        const float u_eval = done ? 1.0f : (ph <= 0.0 ? 0.0f : float(ph));
        plain_out_arr[l] = start_v * (1.0f - u_eval);
        if (done) {
          ph = 0.0;
          start_v = 0.0f;
          st = 0;
        }
      } else if (st == -4) {
        ph += inv_fade;
        const bool done = ph >= kPhaseDoneThreshold;
        const float u_eval = done ? 1.0f : (ph <= 0.0 ? 0.0f : float(ph));
        const float target = data.points[size_t(count - 1)].level * vs;
        plain_out_arr[l] = start_v + (target - start_v) * u_eval;
        if (done) {
          ph = 0.0;
          start_v = target;
          st = -2;
        }
      } else {
        plain_out_arr[l] = 0.0f;
      }

      state.stage[idx] = st;
      state.phase[idx] = ph;
      state.start[idx] = start_v;
      state.vel_scale[idx] = vs;
    }

    if (any_seg) {
      if (!any_direct) {
        for (int l = 0; l < kWidth; ++l) use_small_arr[l] = true;
      } else if (!any_small) {
        for (int l = 0; l < kWidth; ++l) use_small_arr[l] = false;
      }
      pmo::dsp::SteadyCurve<T> curve;
      curve.b = load_val(b_arr, T{});
      curve.u = load_val(u_arr, T{});
      curve.direct_den = load_val(dden_arr, T{});
      curve.small_den = load_val(sden_arr, T{});
      curve.use_small = load_mask(use_small_arr, Cond{});
      const T frac = load_val(frac_arr, T{});
      const T shaped = curve.eval(frac);
      const T seg_start = load_val(seg_start_arr, T{});
      const T seg_target = load_val(seg_target_arr, T{});
      const T seg_out = seg_start + (seg_target - seg_start) * shaped;
      alignas(16) float seg_out_arr[kWidth];
      store_val(seg_out, seg_out_arr);
      for (int l = 0; l < kWidth; ++l) {
        if (seg_active_arr[l]) plain_out_arr[l] = seg_out_arr[l];
      }
    }

    if (any_fade) {
      any_fade = false;
      for (int l = 0; l < kWidth; ++l) {
        const size_t idx = size_t(l);
        if (state.fade_active[idx]) {
          const int pos = state.fade_pos[idx] + 1;
          const float t = pos >= state.fade_frames ? 1.0f : float(pos) * inv_fade_f;
          plain_out_arr[l] = state.fade_from[idx] + (plain_out_arr[l] - state.fade_from[idx]) * t;
          state.fade_pos[idx] = pos;
          if (pos >= state.fade_frames)
            state.fade_active[idx] = false;
          else
            any_fade = true;
        }
      }
    }

    const T clamped = math::min(math::max(load_val(plain_out_arr, T{}), T(0.0f)), T(1.0f));
    const T clean = pmo::dsp::finite(clamped);
    alignas(16) float clean_arr[kWidth];
    store_val(clean, clean_arr);
    for (int l = 0; l < kWidth; ++l) state.level[size_t(l)] = clean_arr[l];
    out_p[i] = clean;
  }
}

struct SegmentsScalar : SegmentsInfo {
  static constexpr ModuleInfo info = {
      "segments", "Segments", inlets, outlets, params, "Modulation",
      "Multi-stage envelope with 2 to 8 points of time, level and shape."};
  static std::shared_ptr<const SegmentsData> load(const Json& data, const Setup& setup) {
    return load_segments_data(data, setup);
  }
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_segments(io, state_); }
  int max_silent_frames() const { return state_.max_silent(0); }

 private:
  SegmentsState<float> state_;
};

struct Segments : SegmentsInfo {
  static constexpr ModuleInfo info = {
      "segments", "Segments", inlets, outlets, params, "Modulation",
      "Multi-stage envelope with 2 to 8 points of time, level and shape."};
  static std::shared_ptr<const SegmentsData> load(const Json& data, const Setup& setup) {
    return load_segments_data(data, setup);
  }
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_segments(io, state_); }
  int max_silent_frames(int lane) const { return state_.max_silent(lane); }

 private:
  SegmentsState<f4> state_;
};

}
