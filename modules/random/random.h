// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/smooth_shape.h>
#include <pmo/module.h>
#include <pmo/rng.h>

#include <cmath>
#include <cstdint>
#include <cstring>

namespace pmo::random_block {

struct RandomInfo {
  enum In { kClock, kReset };
  enum Param { kModel, kRate, kAmount, kLength, kChange };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"clock", "Clock"}, {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Stepped", "Smooth", "Walk", "Pattern"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 3.0f, 0.0f, Unit::Choice, model_options},
      {"rate", "Rate", 0.01f, 200.0f, 2.0f, Unit::Hertz, {}, Curve::logarithmic()},
      {"amount", "Amount", 0.0f, 1.0f, 1.0f, Unit::Plain, {}, Curve::linear()},
      {"length", "Length", 1.0f, 32.0f, 8.0f, Unit::Plain, {}, Curve::linear()},
      {"change", "Change", 0.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::linear()}};
};

struct RandomLane {
  float sample_rate = 48000.0f;
  GateReader clock_gate;
  GateReader reset_gate;
  bool fresh = true;
  double clock_phase = 0.0;
  uint64_t frames_since_rise = 0;
  uint64_t last_period = 0;
  bool has_rise = false;
  float stepped_val = 0.0f;
  float smooth_from = 0.0f;
  float smooth_to = 0.0f;
  float smooth_cur = 0.0f;
  double smooth_phase = 1.0;
  double smooth_inc = 0.0;
  float walk_val = 0.0f;
  float pattern[32] = {};
  int pat_next = 0;
  float pat_val = 0.0f;

  void prepare(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    reset();
  }

  void reset() {
    clock_gate.reset();
    reset_gate.reset();
    fresh = true;
    clock_phase = 0.0;
    frames_since_rise = 0;
    last_period = 0;
    has_rise = false;
    stepped_val = 0.0f;
    smooth_from = 0.0f;
    smooth_to = 0.0f;
    smooth_cur = 0.0f;
    smooth_phase = 1.0;
    smooth_inc = 0.0;
    walk_val = 0.0f;
    pat_next = 0;
    pat_val = 0.0f;
  }

  void init_pattern(float ua, float ub) {
    uint32_t ba = 0;
    uint32_t bb = 0;
    std::memcpy(&ba, &ua, sizeof(ba));
    std::memcpy(&bb, &ub, sizeof(bb));
    const uint64_t seed = (uint64_t(ba) << 32) | uint64_t(bb);
    pmo::Rng r(seed, 0x52414E44u, 0u);
    for (int k = 0; k < 32; ++k) pattern[k] = 2.0f * r.uniform() - 1.0f;
    pat_next = 0;
    pat_val = pattern[0];
  }

  float step_frame(float clk, float rst, float rate, float amount, float length_f, float change,
                   float ua, float ub, bool clk_connected, int model) {
    if (fresh) init_pattern(ua, ub);
    const bool clk_rise = clock_gate.step(clk) == Edge::Rise;
    const bool rst_rise = reset_gate.step(rst) == Edge::Rise;
    bool step = false;
    if (clk_connected) {
      step = clk_rise;
      if (clk_rise) {
        if (has_rise) last_period = frames_since_rise > 0 ? frames_since_rise : 1;
        has_rise = true;
        frames_since_rise = 0;
      }
    } else {
      if (fresh) {
        step = true;
        clock_phase = 0.0;
      } else {
        clock_phase += double(rate) / double(sample_rate);
        if (clock_phase >= 1.0) {
          step = true;
          clock_phase -= std::floor(clock_phase);
        }
      }
    }
    const float rval = 2.0f * ub - 1.0f;
    float val = 0.0f;
    if (model == 0) {
      if (step) stepped_val = rval;
      val = stepped_val;
    } else if (model == 1) {
      if (step) {
        smooth_from = smooth_cur;
        smooth_to = rval;
        smooth_phase = 0.0;
        if (clk_connected) {
          const double glide_frames =
              last_period > 0 ? double(last_period) : (0.1 * double(sample_rate));
          smooth_inc = 1.0 / (glide_frames > 1.0 ? glide_frames : 1.0);
        }
      }
      smooth_cur = pmo::dsp::smooth_lerp(smooth_from, smooth_to, float(smooth_phase));
      val = smooth_cur;
      const double inc = clk_connected ? smooth_inc : (double(rate) / double(sample_rate));
      smooth_phase += inc;
      if (smooth_phase > 1.0) smooth_phase = 1.0;
    } else if (model == 2) {
      if (step) {
        float w = walk_val + rval * 0.25f;
        if (w > 1.0f) w = 2.0f - w;
        if (w < -1.0f) w = -2.0f - w;
        walk_val = w;
      }
      val = walk_val;
    } else {
      int len = int(std::floor(double(length_f) + 0.5));
      if (len < 1) len = 1;
      if (len > 32) len = 32;
      if (rst_rise) {
        pat_next = 0;
        pat_val = pattern[0];
      }
      if (step) {
        const int idx = pat_next % len;
        if (ua < change) pattern[idx] = rval;
        pat_val = pattern[idx];
        pat_next = (idx + 1) % len;
      }
      val = pat_val;
    }
    if (clk_connected && has_rise) ++frames_since_rise;
    fresh = false;
    return pmo::dsp::finite(val * amount);
  }
};

struct RandomScalar : RandomInfo {
  static constexpr ModuleInfo info = {
      "random", "Random", inlets, outlets, params, "Modulation",
      "Stepped, smooth, walk, or repeating pattern random modulation.", true};
  void prepare(const pmo::Setup& setup) { lane_.prepare(setup.sample_rate); }
  void reset() { lane_.reset(); }
  void process(const pmo::LaneIo& io) {
    if (io.frames <= 0) return;
    const int model = int(io.value(kModel));
    const bool clk_connected = io.connected(kClock);
    const float* clk_p = io.in(kClock);
    const float* rst_p = io.in(kReset);
    const float* rate_p = io.param(kRate);
    const float* amt_p = io.param(kAmount);
    const float* len_p = io.param(kLength);
    const float* chg_p = io.param(kChange);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) {
      float ua = 0.0f;
      float ub = 0.0f;
      io.rng().uniform2(ua, ub);
      out[i] = lane_.step_frame(pmo::dsp::finite(clk_p[i]), pmo::dsp::finite(rst_p[i]), rate_p[i],
                                amt_p[i], len_p[i], chg_p[i], ua, ub, clk_connected, model);
    }
  }

 private:
  RandomLane lane_;
};

struct Random : RandomInfo {
  static constexpr ModuleInfo info = {
      "random", "Random", inlets, outlets, params, "Modulation",
      "Stepped, smooth, walk, or repeating pattern random modulation.", true};
  void prepare(const pmo::Setup& setup) {
    for (int l = 0; l < pmo::kLanes; ++l) lanes_[l].prepare(setup.sample_rate);
  }
  void reset(m4 lanes) {
    for (int l = 0; l < pmo::kLanes; ++l) {
      if (lanes[l]) lanes_[l].reset();
    }
  }
  void process(const pmo::GroupIo& io) {
    if (io.frames <= 0) return;
    alignas(16) float mv[pmo::kLanes];
    io.value(kModel).store(mv);
    int model[pmo::kLanes];
    for (int l = 0; l < pmo::kLanes; ++l) model[l] = int(mv[l]);
    const bool clk_connected = io.connected(kClock);
    const f4* clk_p = io.in(kClock);
    const f4* rst_p = io.in(kReset);
    const f4* rate_p = io.param(kRate);
    const f4* amt_p = io.param(kAmount);
    const f4* len_p = io.param(kLength);
    const f4* chg_p = io.param(kChange);
    f4* out = io.out(kOut);
    GroupRng rng = io.rng();
    for (int i = 0; i < io.frames; ++i) {
      f4 ua4;
      f4 ub4;
      rng.uniform2(ua4, ub4);
      alignas(16) float cv[pmo::kLanes];
      alignas(16) float rv[pmo::kLanes];
      alignas(16) float rtv[pmo::kLanes];
      alignas(16) float av[pmo::kLanes];
      alignas(16) float lv[pmo::kLanes];
      alignas(16) float chv[pmo::kLanes];
      alignas(16) float uav[pmo::kLanes];
      alignas(16) float ubv[pmo::kLanes];
      pmo::dsp::finite(clk_p[i]).store(cv);
      pmo::dsp::finite(rst_p[i]).store(rv);
      rate_p[i].store(rtv);
      amt_p[i].store(av);
      len_p[i].store(lv);
      chg_p[i].store(chv);
      ua4.store(uav);
      ub4.store(ubv);
      float ov[pmo::kLanes];
      for (int l = 0; l < pmo::kLanes; ++l) {
        ov[l] = lanes_[l].step_frame(cv[l], rv[l], rtv[l], av[l], lv[l], chv[l], uav[l], ubv[l],
                                     clk_connected, model[l]);
      }
      out[i] = f4(ov[0], ov[1], ov[2], ov[3]);
    }
  }

 private:
  RandomLane lanes_[pmo::kLanes];
};

}
