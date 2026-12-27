// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/pulse.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <nlohmann/json.hpp>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>

namespace pmo::sequencer_block {

inline constexpr int kStepCount = 16;

struct SequencerStep {
  float value = 0.0f;
  bool gate = true;
  int length = 1;
};

struct SequencerData {
  std::array<SequencerStep, kStepCount> steps{};
  uint64_t revision = 0;
};

inline const SequencerData& default_sequencer_data() {
  static const SequencerData data{};
  return data;
}

inline std::shared_ptr<const SequencerData> load_sequencer_data(const Json& json) {
  static std::atomic<uint64_t> revisions{0};
  if (!json.is_object()) throw std::runtime_error("sequencer: data must be an object");
  if (!json.contains("steps")) throw std::runtime_error("sequencer: missing steps");
  auto out = std::make_shared<SequencerData>();
  const Json& arr = json.at("steps");
  if (!arr.is_array() || arr.size() != size_t(kStepCount)) {
    throw std::runtime_error("sequencer: steps must be an array of 16 entries");
  }
  for (size_t i = 0; i < size_t(kStepCount); ++i) {
    const Json& entry = arr[i];
    if (!entry.is_object()) throw std::runtime_error("sequencer: each step must be an object");
    if (!entry.contains("value") || !entry.contains("gate") || !entry.contains("length")) {
      throw std::runtime_error("sequencer: each step must have value, gate, and length");
    }
    const Json& jval = entry.at("value");
    const Json& jgate = entry.at("gate");
    const Json& jlen = entry.at("length");
    if (!jval.is_number()) throw std::runtime_error("sequencer: step value must be a number");
    const double val = jval.get<double>();
    if (!std::isfinite(val) || val < -100.0 || val > 100.0) {
      throw std::runtime_error("sequencer: step value must be finite in [-100, 100]");
    }
    if (!jgate.is_boolean()) throw std::runtime_error("sequencer: step gate must be a boolean");
    if (!jlen.is_number()) throw std::runtime_error("sequencer: step length must be a whole number");
    int len = 0;
    if (jlen.is_number_integer() || jlen.is_number_unsigned()) {
      const int64_t raw = jlen.get<int64_t>();
      if (raw < 1 || raw > 16) {
        throw std::runtime_error("sequencer: step length must be in 1..16");
      }
      len = int(raw);
    } else {
      const double raw = jlen.get<double>();
      if (!std::isfinite(raw) || raw < 1.0 || raw > 16.0 || double(int(raw)) != raw) {
        throw std::runtime_error("sequencer: step length must be a whole number in 1..16");
      }
      len = int(raw);
    }
    out->steps[i] = {float(val), jgate.get<bool>(), len};
  }
  out->revision = ++revisions;
  return out;
}

inline int64_t round_i64_nonneg(double x) {
  if (!(x > 0.0)) return 0;
  const int64_t whole = int64_t(x);
  return whole + ((x - double(whole)) >= 0.5 ? 1 : 0);
}

inline int round_step_count(float x) {
  const float f = pmo::math::floor(x);
  const float r = (x - f) >= 0.5f ? (f + 1.0f) : f;
  int n = int(r);
  if (n < 1) n = 1;
  if (n > kStepCount) n = kStepCount;
  return n;
}

struct SequencerInfo {
  enum In { kClock, kReset };
  enum Param { kModel, kSteps, kGateLength, kOffset };
  enum Out { kValue, kGate, kPulse, kPhase };
  static constexpr PortInfo inlets[] = {{"clock", "Clock"}, {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {
      {"value", "Value"}, {"gate", "Gate"}, {"pulse", "Pulse"}, {"phase", "Position"}};
  static constexpr const char* model_options[] = {"Forward", "Reverse", "Ping-Pong", "Random"};
  static constexpr ParamInfo params[] = {
      {"model", "Direction", 0.0f, 3.0f, 0.0f, Unit::Choice, model_options},
      {"steps", "Steps", 1.0f, 16.0f, 8.0f, Unit::Plain, {}, Curve::linear(), false, true},
      {"gate_length", "Gate Length", 0.0f, 1.0f, 0.5f, Unit::Plain, {}, Curve::linear()},
      {"offset", "Offset", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)}};

  static std::shared_ptr<const SequencerData> load(const Json& data, const Setup&) {
    return load_sequencer_data(data);
  }
};

struct SequencerFrame {
  float value = 0.0f;
  float gate = 0.0f;
  float pulse = 0.0f;
  float phase = 0.0f;
};

struct SequencerLane {
  float sample_rate = 48000.0f;
  int64_t default_period = 4800;
  GateReader clock_gate;
  GateReader reset_gate;
  pmo::dsp::Pulse<float> pulse;
  int step = 0;
  int tick = 0;
  int dir = 1;
  bool started = false;
  bool has_clock_rise = false;
  int64_t frames_since_rise = 0;
  int64_t last_period = 4800;
  int64_t gate_rem = 0;
  bool gate_tied = false;
  bool gate_use_pulse = false;

  void prepare(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    const int64_t dp = round_i64_nonneg(0.1 * double(sample_rate));
    default_period = dp > 1 ? dp : 1;
    pulse.prepare(sample_rate);
    reset();
  }

  void reset() {
    clock_gate.reset();
    reset_gate.reset();
    pulse.reset_all();
    step = 0;
    tick = 0;
    dir = 1;
    started = false;
    has_clock_rise = false;
    frames_since_rise = 0;
    last_period = default_period;
    gate_rem = 0;
    gate_tied = false;
    gate_use_pulse = false;
  }

  int advance_step(int model, int n_steps, float u) {
    if (model == 0) {
      return (step + 1) % n_steps;
    }
    if (model == 1) {
      const int cur = step % n_steps;
      return (cur + n_steps - 1) % n_steps;
    }
    if (model == 2) {
      if (n_steps <= 1) {
        dir = 1;
        return 0;
      }
      const int cur = step >= n_steps ? (step % n_steps) : step;
      int next = cur + dir;
      if (next >= n_steps) {
        next = n_steps - 2;
        dir = -1;
      } else if (next < 0) {
        next = 1;
        dir = 1;
      }
      return next;
    }
    int r = int(pmo::math::floor(u * float(n_steps)));
    if (r < 0) r = 0;
    if (r >= n_steps) r = n_steps - 1;
    return r;
  }

  bool is_idle() const {
    return gate_rem == 0 && !gate_tied && !(pulse.remaining > 0.0f);
  }

  SequencerFrame step_frame(float clk, float rst, float steps_p, float gate_len, float offset,
                            float u, int model, const SequencerData& data) {
    const bool rst_rise = reset_gate.step(rst) == Edge::Rise;
    const bool clk_rise = clock_gate.step(clk) == Edge::Rise;
    const int n_steps = round_step_count(steps_p);
    if (clk_rise) {
      if (has_clock_rise) {
        last_period = frames_since_rise > 0 ? frames_since_rise : 1;
      }
      has_clock_rise = true;
      frames_since_rise = 0;
    }
    if (rst_rise) {
      step = model == 1 ? (n_steps - 1) : 0;
      dir = 1;
      tick = 0;
      started = false;
      gate_rem = 0;
      gate_tied = false;
      gate_use_pulse = false;
      pulse.reset_all();
    } else if (!started) {
      step = model == 1 ? (n_steps - 1) : 0;
    }
    bool entered = false;
    if (clk_rise) {
      if (!started) {
        started = true;
        step = model == 1 ? (n_steps - 1) : 0;
        dir = 1;
        tick = 0;
        entered = true;
      } else {
        ++tick;
        const int cur_len = data.steps[size_t(step)].length;
        if (tick >= cur_len) {
          tick = 0;
          step = advance_step(model, n_steps, u);
          entered = true;
        }
      }
    }
    const SequencerStep& cur = data.steps[size_t(step)];
    bool pulse_trig = false;
    if (entered) {
      if (cur.gate) {
        pulse_trig = true;
        if (gate_len <= 0.0f) {
          gate_use_pulse = true;
          gate_tied = false;
          gate_rem = 0;
        } else if (gate_len >= 1.0f) {
          gate_use_pulse = false;
          gate_tied = true;
          gate_rem = 0;
        } else {
          gate_use_pulse = false;
          gate_tied = false;
          const double raw = double(cur.length) * double(last_period) * double(gate_len);
          const int64_t g = round_i64_nonneg(raw);
          gate_rem = g > 1 ? g : 1;
        }
      } else {
        gate_use_pulse = false;
        gate_tied = false;
        gate_rem = 0;
        pulse.reset_all();
      }
    }
    float pulse_out = pulse.step(pulse_trig);
    const bool gate_counting = gate_rem > 0;
    if (gate_counting) --gate_rem;
    float gate_out = 0.0f;
    if (!started || !cur.gate) {
      pulse_out = 0.0f;
      gate_out = 0.0f;
    } else if (gate_use_pulse) {
      gate_out = pulse_out;
    } else if (gate_tied) {
      gate_out = 1.0f;
    } else if (gate_counting) {
      gate_out = 1.0f;
    }
    if (has_clock_rise) ++frames_since_rise;
    const int phase_step = step < n_steps ? step : (n_steps - 1);
    SequencerFrame out;
    out.value = cur.value + offset;
    out.gate = gate_out;
    out.pulse = pulse_out;
    out.phase = started ? float(phase_step) / float(n_steps) : 0.0f;
    return out;
  }
};

struct SequencerScalar : SequencerInfo {
  static constexpr ModuleInfo info = {
      "sequencer", "Sequencer", inlets, outlets, params, "Clock",
      "16-step value and Gate sequencer with per-step length and direction."};
  void prepare(const pmo::Setup& setup) {
    lane_.prepare(setup.sample_rate);
    has_rev_ = false;
  }
  void reset() { lane_.reset(); }
  void process(const pmo::LaneIo& io) {
    if (io.frames <= 0) return;
    const SequencerData* data = io.data<SequencerData>();
    if (!data) data = &default_sequencer_data();
    const bool same_data = has_rev_ && data->revision == last_rev_;
    last_rev_ = data->revision;
    has_rev_ = true;
    const int model = int(io.value(kModel));
    const float* clk_p = io.in(kClock);
    const float* rst_p = io.in(kReset);
    const float* steps_p = io.param(kSteps);
    const float* glen_p = io.param(kGateLength);
    const float* off_p = io.param(kOffset);
    float* val_out = io.out(kValue);
    float* gate_out = io.out(kGate);
    float* pulse_out = io.out(kPulse);
    float* phase_out = io.out(kPhase);
    if (same_data && lane_.is_idle() && io.steady(kModel) && io.steady(kSteps) &&
        io.steady(kGateLength) && io.steady(kOffset)) {
      bool clk_high = lane_.clock_gate.high();
      bool rst_high = lane_.reset_gate.high();
      bool any_rise = false;
      for (int i = 0; i < io.frames; ++i) {
        const bool c_now = pmo::dsp::finite(clk_p[i]) > 0.5f;
        const bool r_now = pmo::dsp::finite(rst_p[i]) > 0.5f;
        if ((!clk_high && c_now) || (!rst_high && r_now)) {
          any_rise = true;
          break;
        }
        clk_high = c_now;
        rst_high = r_now;
      }
      if (!any_rise) {
        lane_.clock_gate.set_high(clk_high);
        lane_.reset_gate.set_high(rst_high);
        const int n_steps = round_step_count(io.value(kSteps));
        if (!lane_.started) lane_.step = model == 1 ? (n_steps - 1) : 0;
        if (lane_.has_clock_rise) lane_.frames_since_rise += io.frames;
        const float v_const =
            pmo::dsp::finite(data->steps[size_t(lane_.step)].value + io.value(kOffset));
        const int phase_step = lane_.step < n_steps ? lane_.step : (n_steps - 1);
        const float ph_const =
            pmo::dsp::finite(lane_.started ? float(phase_step) / float(n_steps) : 0.0f);
        for (int i = 0; i < io.frames; ++i) {
          io.rng().uniform();
          val_out[i] = v_const;
          gate_out[i] = 0.0f;
          pulse_out[i] = 0.0f;
          phase_out[i] = ph_const;
        }
        return;
      }
    }
    for (int i = 0; i < io.frames; ++i) {
      const float u = io.rng().uniform();
      const SequencerFrame f =
          lane_.step_frame(pmo::dsp::finite(clk_p[i]), pmo::dsp::finite(rst_p[i]), steps_p[i],
                           glen_p[i], off_p[i], u, model, *data);
      val_out[i] = pmo::dsp::finite(f.value);
      gate_out[i] = pmo::dsp::finite(f.gate);
      pulse_out[i] = pmo::dsp::finite(f.pulse);
      phase_out[i] = pmo::dsp::finite(f.phase);
    }
  }

 private:
  SequencerLane lane_;
  uint64_t last_rev_ = 0;
  bool has_rev_ = false;
};

struct Sequencer : SequencerInfo {
  static constexpr ModuleInfo info = {
      "sequencer", "Sequencer", inlets, outlets, params, "Clock",
      "16-step value and Gate sequencer with per-step length and direction."};
  void prepare(const pmo::Setup& setup) {
    for (int l = 0; l < pmo::kLanes; ++l) lanes_[l].prepare(setup.sample_rate);
    has_rev_ = false;
  }
  void reset(m4 lanes) {
    for (int l = 0; l < pmo::kLanes; ++l) {
      if (lanes[l]) lanes_[l].reset();
    }
  }
  void process(const pmo::GroupIo& io) {
    if (io.frames <= 0) return;
    const SequencerData* data = io.data<SequencerData>();
    if (!data) data = &default_sequencer_data();
    const bool same_data = has_rev_ && data->revision == last_rev_;
    last_rev_ = data->revision;
    has_rev_ = true;
    alignas(16) float mv[pmo::kLanes];
    io.value(kModel).store(mv);
    int model[pmo::kLanes];
    for (int l = 0; l < pmo::kLanes; ++l) model[l] = int(mv[l]);
    const f4* clk_p = io.in(kClock);
    const f4* rst_p = io.in(kReset);
    const f4* steps_p = io.param(kSteps);
    const f4* glen_p = io.param(kGateLength);
    const f4* off_p = io.param(kOffset);
    f4* val_out = io.out(kValue);
    f4* gate_out = io.out(kGate);
    f4* pulse_out = io.out(kPulse);
    f4* phase_out = io.out(kPhase);
    GroupRng rng = io.rng();
    const bool all_idle = same_data && lanes_[0].is_idle() && lanes_[1].is_idle() &&
                          lanes_[2].is_idle() && lanes_[3].is_idle() && io.steady(kModel) &&
                          io.steady(kSteps) && io.steady(kGateLength) && io.steady(kOffset);
    if (all_idle) {
      m4 clk_high(lanes_[0].clock_gate.high(), lanes_[1].clock_gate.high(),
                  lanes_[2].clock_gate.high(), lanes_[3].clock_gate.high());
      m4 rst_high(lanes_[0].reset_gate.high(), lanes_[1].reset_gate.high(),
                  lanes_[2].reset_gate.high(), lanes_[3].reset_gate.high());
      m4 any_rise;
      for (int i = 0; i < io.frames; ++i) {
        const m4 c_now = pmo::dsp::finite(clk_p[i]) > f4(0.5f);
        const m4 r_now = pmo::dsp::finite(rst_p[i]) > f4(0.5f);
        any_rise = any_rise | m4(simde_mm_andnot_ps(clk_high.v, c_now.v)) |
                   m4(simde_mm_andnot_ps(rst_high.v, r_now.v));
        clk_high = c_now;
        rst_high = r_now;
      }
      if (!any(any_rise)) {
        alignas(16) float sv[pmo::kLanes];
        alignas(16) float ov[pmo::kLanes];
        io.value(kSteps).store(sv);
        io.value(kOffset).store(ov);
        float out_v[pmo::kLanes];
        float out_ph[pmo::kLanes];
        for (int l = 0; l < pmo::kLanes; ++l) {
          lanes_[l].clock_gate.set_high(clk_high[l]);
          lanes_[l].reset_gate.set_high(rst_high[l]);
          const int n_steps = round_step_count(sv[l]);
          if (!lanes_[l].started) lanes_[l].step = model[l] == 1 ? (n_steps - 1) : 0;
          if (lanes_[l].has_clock_rise) lanes_[l].frames_since_rise += io.frames;
          out_v[l] = data->steps[size_t(lanes_[l].step)].value + ov[l];
          const int phase_step = lanes_[l].step < n_steps ? lanes_[l].step : (n_steps - 1);
          out_ph[l] = lanes_[l].started ? float(phase_step) / float(n_steps) : 0.0f;
        }
        const f4 v_const = pmo::dsp::finite(f4(out_v[0], out_v[1], out_v[2], out_v[3]));
        const f4 ph_const = pmo::dsp::finite(f4(out_ph[0], out_ph[1], out_ph[2], out_ph[3]));
        const f4 zero(0.0f);
        for (int i = 0; i < io.frames; ++i) {
          rng.uniform();
          val_out[i] = v_const;
          gate_out[i] = zero;
          pulse_out[i] = zero;
          phase_out[i] = ph_const;
        }
        return;
      }
    }
    for (int i = 0; i < io.frames; ++i) {
      alignas(16) float cv[pmo::kLanes];
      alignas(16) float rv[pmo::kLanes];
      alignas(16) float sv[pmo::kLanes];
      alignas(16) float gv[pmo::kLanes];
      alignas(16) float ov[pmo::kLanes];
      alignas(16) float uv[pmo::kLanes];
      pmo::dsp::finite(clk_p[i]).store(cv);
      pmo::dsp::finite(rst_p[i]).store(rv);
      steps_p[i].store(sv);
      glen_p[i].store(gv);
      off_p[i].store(ov);
      rng.uniform().store(uv);
      float out_v[pmo::kLanes];
      float out_g[pmo::kLanes];
      float out_p[pmo::kLanes];
      float out_ph[pmo::kLanes];
      for (int l = 0; l < pmo::kLanes; ++l) {
        const SequencerFrame f =
            lanes_[l].step_frame(cv[l], rv[l], sv[l], gv[l], ov[l], uv[l], model[l], *data);
        out_v[l] = f.value;
        out_g[l] = f.gate;
        out_p[l] = f.pulse;
        out_ph[l] = f.phase;
      }
      val_out[i] = pmo::dsp::finite(f4(out_v[0], out_v[1], out_v[2], out_v[3]));
      gate_out[i] = pmo::dsp::finite(f4(out_g[0], out_g[1], out_g[2], out_g[3]));
      pulse_out[i] = pmo::dsp::finite(f4(out_p[0], out_p[1], out_p[2], out_p[3]));
      phase_out[i] = pmo::dsp::finite(f4(out_ph[0], out_ph[1], out_ph[2], out_ph[3]));
    }
  }

 private:
  SequencerLane lanes_[pmo::kLanes];
  uint64_t last_rev_ = 0;
  bool has_rev_ = false;
};

}
