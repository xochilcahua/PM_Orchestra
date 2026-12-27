// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <nlohmann/json.hpp>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <type_traits>

namespace pmo::curve_block {

inline constexpr int kMaxPoints = 16;
inline constexpr int kMaxSegments = kMaxPoints - 1;
inline constexpr double kMinPointGap = 1e-4;

struct CurveData {
  int count = 2;
  uint64_t revision = 0;
  float span = 2.0f;
  std::array<float, kMaxPoints> x{};
  std::array<float, kMaxPoints> y{};
  std::array<float, kMaxSegments> h{};
  std::array<float, kMaxSegments> dy{};
  std::array<float, kMaxSegments> d{};
  std::array<float, kMaxPoints> m{};
  std::array<float, kMaxSegments> hm0{};
  std::array<float, kMaxSegments> hm1{};
};

inline void compute_curve_segments(CurveData& data, const double* px, const double* py, int n) {
  data.count = n;
  data.span = float(px[n - 1] - px[0]);
  double d[kMaxSegments] = {};
  double m[kMaxPoints] = {};
  for (int i = 0; i < n; ++i) {
    data.x[size_t(i)] = float(px[i]);
    data.y[size_t(i)] = float(py[i]);
  }
  for (int i = 0; i < n - 1; ++i) {
    const double seg_h = px[i + 1] - px[i];
    const double seg_dy = py[i + 1] - py[i];
    d[i] = seg_dy / seg_h;
    data.h[size_t(i)] = float(seg_h);
    data.dy[size_t(i)] = float(seg_dy);
    data.d[size_t(i)] = float(d[i]);
  }
  m[0] = d[0];
  m[n - 1] = d[n - 2];
  for (int i = 1; i < n - 1; ++i) {
    if ((d[i - 1] > 0.0 && d[i] > 0.0) || (d[i - 1] < 0.0 && d[i] < 0.0)) {
      m[i] = 0.5 * (d[i - 1] + d[i]);
    } else {
      m[i] = 0.0;
    }
  }
  for (int i = 0; i < n - 1; ++i) {
    if (d[i] == 0.0) {
      m[i] = 0.0;
      m[i + 1] = 0.0;
    } else {
      const double a = m[i] / d[i];
      const double b = m[i + 1] / d[i];
      const double s2 = a * a + b * b;
      if (s2 > 9.0) {
        const double tau = 3.0 / std::sqrt(s2);
        m[i] = tau * a * d[i];
        m[i + 1] = tau * b * d[i];
      }
    }
  }
  for (int i = 0; i < n; ++i) data.m[size_t(i)] = float(m[i]);
  for (int i = 0; i < n - 1; ++i) {
    const double seg_h = px[i + 1] - px[i];
    data.hm0[size_t(i)] = float(seg_h * m[i]);
    data.hm1[size_t(i)] = float(seg_h * m[i + 1]);
  }
}

inline const CurveData& default_curve_data() {
  static const CurveData data = [] {
    CurveData d;
    const double px[2] = {-1.0, 1.0};
    const double py[2] = {-1.0, 1.0};
    compute_curve_segments(d, px, py, 2);
    return d;
  }();
  return data;
}

inline std::shared_ptr<const CurveData> load_curve_data(const Json& json) {
  static std::atomic<uint64_t> revisions{0};
  if (!json.is_object()) throw std::runtime_error("curve: data must be an object");
  if (!json.contains("points")) throw std::runtime_error("curve: missing points");
  auto out = std::make_shared<CurveData>();
  const Json& pts = json.at("points");
  if (!pts.is_array()) throw std::runtime_error("curve: points must be an array");
  const size_t n = pts.size();
  if (n < 2 || n > size_t(kMaxPoints)) {
    throw std::runtime_error("curve: points must have 2 to 16 entries");
  }
  double px[kMaxPoints] = {};
  double py[kMaxPoints] = {};
  for (size_t i = 0; i < n; ++i) {
    const Json& pt = pts[i];
    if (!pt.is_object()) throw std::runtime_error("curve: each point must be an object");
    if (!pt.contains("x") || !pt.contains("y")) {
      throw std::runtime_error("curve: each point must have x and y");
    }
    const Json& jx = pt.at("x");
    const Json& jy = pt.at("y");
    if (!jx.is_number() || !jy.is_number()) {
      throw std::runtime_error("curve: point coordinates must be numbers");
    }
    const double xv = jx.get<double>();
    const double yv = jy.get<double>();
    if (!std::isfinite(xv) || !std::isfinite(yv)) {
      throw std::runtime_error("curve: point coordinates must be finite");
    }
    if (xv < -1.0 || xv > 1.0) throw std::runtime_error("curve: x must be in [-1, 1]");
    if (yv < -1.0 || yv > 1.0) throw std::runtime_error("curve: y must be in [-1, 1]");
    if (i > 0 && (xv - px[i - 1]) < (kMinPointGap - 1e-12)) {
      throw std::runtime_error("curve: x must be strictly increasing by at least 1e-4");
    }
    px[i] = xv;
    py[i] = yv;
  }
  compute_curve_segments(*out, px, py, int(n));
  out->revision = ++revisions;
  return out;
}

inline int32_t round_fade_frames(float sample_rate) {
  const double sr = sample_rate > 0.0f ? double(sample_rate) : 48000.0;
  const double raw = 0.005 * sr;
  const int64_t whole = int64_t(raw);
  const int64_t rounded = whole + ((raw - double(whole)) >= 0.5 ? 1 : 0);
  return rounded > 1 ? int32_t(rounded) : 1;
}

struct CurveInfo {
  enum In { kIn };
  enum Param { kModel, kOutside };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Linear", "Smooth", "Step"};
  static constexpr const char* outside_options[] = {"Hold", "Line", "Wrap"};
  static constexpr ParamInfo params[] = {
      {"model", "Shape", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"outside", "Outside", 0.0f, 2.0f, 0.0f, Unit::Choice, outside_options}};

  static std::shared_ptr<const CurveData> load(const Json& data, const Setup&) {
    return load_curve_data(data);
  }
};

template <class T>
struct CurveModes {
  using Cond = pmo::dsp::LaneMask<T>;
  Cond linear;
  Cond smooth;
  Cond step;
  Cond out_hold;
  Cond out_line;
  Cond out_wrap;
  bool any_linear = false;
  bool any_smooth = false;
  bool any_step = false;
  bool any_hold = false;
  bool any_line = false;
  bool any_wrap = false;
};

template <class T>
inline CurveModes<T> decode_modes(T model, T outside) {
  CurveModes<T> m;
  m.linear = model == T(0.0f);
  m.smooth = model == T(1.0f);
  m.step = model == T(2.0f);
  m.out_hold = outside == T(0.0f);
  m.out_line = outside == T(1.0f);
  m.out_wrap = outside == T(2.0f);
  m.any_linear = pmo::dsp::mask_any(m.linear);
  m.any_smooth = pmo::dsp::mask_any(m.smooth);
  m.any_step = pmo::dsp::mask_any(m.step);
  m.any_hold = pmo::dsp::mask_any(m.out_hold);
  m.any_line = pmo::dsp::mask_any(m.out_line);
  m.any_wrap = pmo::dsp::mask_any(m.out_wrap);
  return m;
}

template <class T>
inline T eval_curve_sample(T raw_x, const CurveData& d, const CurveModes<T>& m) {
  using Cond = pmo::dsp::LaneMask<T>;
  const int n = d.count;
  const int segs = n - 1;
  const T x_first(d.x[0]);
  const T x_last(d.x[size_t(segs)]);
  const T y_first(d.y[0]);
  const T y_last(d.y[size_t(segs)]);
  const Cond below = raw_x < x_first;
  const Cond above = raw_x > x_last;
  const Cond outside = pmo::dsp::mask_or(below, above);

  T x = pmo::math::min(pmo::math::max(raw_x, x_first), x_last);
  if (m.any_wrap) {
    const T span(d.span);
    const T u = raw_x - x_first;
    const T q = pmo::math::floor(u / span);
    T wx = x_first + (u - span * q);
    wx = pmo::math::select(wx >= x_last, x_first, wx);
    wx = pmo::math::select(wx < x_first, x_first, wx);
    x = pmo::math::select(pmo::dsp::mask_and(m.out_wrap, outside), wx, x);
  }

  T y_out = T(0.0f);
  if (m.any_linear || m.any_smooth) {
    T x0(d.x[0]);
    T h(d.h[0]);
    T y0(d.y[0]);
    T y1(d.y[1]);
    T dy(d.dy[0]);
    T hm0(d.hm0[0]);
    T hm1(d.hm1[0]);
    for (int k = 1; k < segs; ++k) {
      const Cond ge = x >= T(d.x[size_t(k)]);
      x0 = pmo::math::select(ge, T(d.x[size_t(k)]), x0);
      h = pmo::math::select(ge, T(d.h[size_t(k)]), h);
      y0 = pmo::math::select(ge, T(d.y[size_t(k)]), y0);
      if (m.any_linear) dy = pmo::math::select(ge, T(d.dy[size_t(k)]), dy);
      if (m.any_smooth) {
        y1 = pmo::math::select(ge, T(d.y[size_t(k + 1)]), y1);
        hm0 = pmo::math::select(ge, T(d.hm0[size_t(k)]), hm0);
        hm1 = pmo::math::select(ge, T(d.hm1[size_t(k)]), hm1);
      }
    }
    const T t = (x - x0) / h;
    if (m.any_linear) {
      const T y_lin = y0 + t * dy;
      y_out = pmo::math::select(m.linear, y_lin, y_out);
    }
    if (m.any_smooth) {
      const T t2 = t * t;
      const T t3 = t2 * t;
      const T h00 = (T(2.0f) * t3 - T(3.0f) * t2) + T(1.0f);
      const T h10 = (t3 - T(2.0f) * t2) + t;
      const T h01 = T(3.0f) * t2 - T(2.0f) * t3;
      const T h11 = t3 - t2;
      const T y_sm = ((h00 * y0 + h10 * hm0) + h01 * y1) + h11 * hm1;
      y_out = pmo::math::select(m.smooth, y_sm, y_out);
    }
  }
  if (m.any_step) {
    T y_step(d.y[0]);
    for (int k = 1; k < segs; ++k) {
      y_step = pmo::math::select(x >= T(d.x[size_t(k)]), T(d.y[size_t(k)]), y_step);
    }
    y_step = pmo::math::select(x >= x_last, y_last, y_step);
    y_out = pmo::math::select(m.step, y_step, y_out);
  }

  if (m.any_hold) {
    const T held = pmo::math::select(below, y_first, y_last);
    y_out = pmo::math::select(pmo::dsp::mask_and(m.out_hold, outside), held, y_out);
  }
  if (m.any_line) {
    T slope_l = T(0.0f);
    T slope_r = T(0.0f);
    if (m.any_linear) {
      slope_l = pmo::math::select(m.linear, T(d.d[0]), slope_l);
      slope_r = pmo::math::select(m.linear, T(d.d[size_t(segs - 1)]), slope_r);
    }
    if (m.any_smooth) {
      slope_l = pmo::math::select(m.smooth, T(d.m[0]), slope_l);
      slope_r = pmo::math::select(m.smooth, T(d.m[size_t(segs)]), slope_r);
    }
    const T ext_l = y_first + slope_l * (raw_x - x_first);
    const T ext_r = y_last + slope_r * (raw_x - x_last);
    const T ext = pmo::math::select(below, ext_l, ext_r);
    y_out = pmo::math::select(pmo::dsp::mask_and(m.out_line, outside), ext, y_out);
  }
  return y_out;
}

template <class T>
struct CurveState {
  using Cond = pmo::dsp::LaneMask<T>;
  static constexpr int kLaneCount = std::is_same_v<T, f4> ? pmo::kLanes : 1;

  CurveData cur_data = default_curve_data();
  CurveData prev_data = default_curve_data();
  uint64_t cur_rev = 0;
  bool has_data = false;
  int32_t fade_len = 240;
  int32_t fade_pos[kLaneCount] = {};
  Cond fresh = pmo::dsp::all_mask<T>();
  Cond fade_from_last = pmo::dsp::none_mask<T>();
  T last_out = T(0.0f);
  T fade_start = T(0.0f);

  void prepare_state(float sr) {
    fade_len = round_fade_frames(sr);
    reset_all();
  }

  void reset_all() {
    fresh = pmo::dsp::all_mask<T>();
    fade_from_last = pmo::dsp::none_mask<T>();
    last_out = T(0.0f);
    fade_start = T(0.0f);
    for (int l = 0; l < kLaneCount; ++l) fade_pos[l] = fade_len;
  }

  void reset_lanes(Cond lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      fresh = pmo::dsp::mask_or(fresh, lanes);
      fade_from_last = pmo::dsp::mask_and(fade_from_last, pmo::dsp::mask_not(lanes));
      last_out = pmo::math::select(lanes, T(0.0f), last_out);
      fade_start = pmo::math::select(lanes, T(0.0f), fade_start);
      for (int l = 0; l < pmo::kLanes; ++l) {
        if (lanes[l]) fade_pos[l] = fade_len;
      }
    } else if (lanes) {
      reset_all();
    }
  }

  void sync_data(const CurveData* incoming) {
    if (!incoming) incoming = &default_curve_data();
    if (!has_data) {
      cur_data = *incoming;
      prev_data = cur_data;
      cur_rev = incoming->revision;
      has_data = true;
    } else if (incoming->revision != cur_rev) {
      prev_data = cur_data;
      cur_data = *incoming;
      cur_rev = incoming->revision;
      if constexpr (std::is_same_v<T, f4>) {
        bool chained[pmo::kLanes];
        for (int l = 0; l < pmo::kLanes; ++l) {
          if (!fresh[l]) {
            chained[l] = fade_pos[l] < fade_len;
            fade_pos[l] = 0;
          } else {
            chained[l] = false;
          }
        }
        const m4 chain_mask(chained[0], chained[1], chained[2], chained[3]);
        fade_start = pmo::math::select(chain_mask, last_out, fade_start);
        fade_from_last = chain_mask;
      } else {
        if (!fresh) {
          const bool chained = fade_pos[0] < fade_len;
          fade_pos[0] = 0;
          if (chained) fade_start = last_out;
          fade_from_last = chained;
        } else {
          fade_from_last = false;
        }
      }
    }
    fresh = pmo::dsp::none_mask<T>();
  }

  bool any_fading() const {
    for (int l = 0; l < kLaneCount; ++l) {
      if (fade_pos[l] < fade_len) return true;
    }
    return false;
  }

  void advance_fade(Cond& fading, T& alpha) {
    const float inv_len = 1.0f / float(fade_len);
    if constexpr (std::is_same_v<T, f4>) {
      bool f[pmo::kLanes];
      float a[pmo::kLanes];
      for (int l = 0; l < pmo::kLanes; ++l) {
        if (fade_pos[l] < fade_len) {
          f[l] = true;
          ++fade_pos[l];
          a[l] = fade_pos[l] >= fade_len ? 1.0f : float(fade_pos[l]) * inv_len;
        } else {
          f[l] = false;
          a[l] = 1.0f;
        }
      }
      fading = m4(f[0], f[1], f[2], f[3]);
      alpha = f4(a[0], a[1], a[2], a[3]);
    } else {
      if (fade_pos[0] < fade_len) {
        fading = true;
        ++fade_pos[0];
        alpha = fade_pos[0] >= fade_len ? 1.0f : float(fade_pos[0]) * inv_len;
      } else {
        fading = false;
        alpha = 1.0f;
      }
    }
  }
};

template <class Io>
inline void process_curve(const Io& io,
                          CurveState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  state.sync_data(io.template data<CurveData>());
  const CurveModes<T> modes =
      decode_modes(io.value(CurveInfo::kModel), io.value(CurveInfo::kOutside));
  const T* in_p = io.in(CurveInfo::kIn);
  T* out_p = io.out(CurveInfo::kOut);
  if (!state.any_fading()) {
    for (int i = 0; i < io.frames; ++i) {
      const T x = pmo::dsp::finite(in_p[i]);
      out_p[i] = pmo::dsp::finite(eval_curve_sample(x, state.cur_data, modes));
    }
    state.last_out = out_p[io.frames - 1];
    return;
  }
  const Cond from_last = state.fade_from_last;
  const T fade_start = state.fade_start;
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T new_y = eval_curve_sample(x, state.cur_data, modes);
    Cond fading{};
    T alpha{};
    state.advance_fade(fading, alpha);
    if (pmo::dsp::mask_any(fading)) {
      const Cond need_prev = pmo::dsp::mask_and(fading, pmo::dsp::mask_not(from_last));
      const T old_y =
          pmo::dsp::mask_any(need_prev) ? eval_curve_sample(x, state.prev_data, modes) : T(0.0f);
      const T src_y = pmo::math::select(from_last, fade_start, old_y);
      const T blended = src_y * (T(1.0f) - alpha) + new_y * alpha;
      out_p[i] = pmo::dsp::finite(pmo::math::select(fading, blended, new_y));
    } else {
      out_p[i] = pmo::dsp::finite(new_y);
    }
  }
  state.last_out = out_p[io.frames - 1];
}

struct CurveScalar : CurveInfo {
  static constexpr ModuleInfo info = {
      "curve", "Curve", inlets, outlets, params, "Math",
      "Bends a signal through a user-drawn curve of 2 to 16 points."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_curve(io, state_); }

 private:
  CurveState<float> state_;
};

struct Curve : CurveInfo {
  static constexpr ModuleInfo info = {
      "curve", "Curve", inlets, outlets, params, "Math",
      "Bends a signal through a user-drawn curve of 2 to 16 points."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_curve(io, state_); }

 private:
  CurveState<f4> state_;
};

}
