// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/divisions.h>
#include <pmo/dsp/finite.h>
#include <pmo/dsp/pulse.h>
#include <pmo/module.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pmo::clock_block {

inline constexpr float kMaxPhase = 0.99999994f;

inline float clamp_phase(double p) {
  const float f = float(p);
  if (f >= 1.0f) return kMaxPhase;
  if (f < 0.0f) return 0.0f;
  return f;
}

inline int64_t swung_step(double pos, double swing) {
  const double pair = std::floor(pos * 0.5);
  const double u = pos - 2.0 * pair;
  return static_cast<int64_t>(pair) * 2 + (u >= 1.0 + swing ? 1 : 0);
}

inline double swung_step_start(int64_t step, double swing) {
  return double(step) + ((step & 1) != 0 ? swing : 0.0);
}

inline float swung_phase(double pos, double swing) {
  const double pair = std::floor(pos * 0.5);
  const double u = pos - 2.0 * pair;
  const double split = 1.0 + swing;
  if (u < split) return clamp_phase(u / split);
  return clamp_phase((u - split) / (1.0 - swing));
}

struct ClockInfo {
  enum In { kReset };
  enum Param { kSync, kRate, kDivision, kSwing };
  enum Out { kOut, kPhase };
  static constexpr PortInfo inlets[] = {{"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Pulse"}, {"phase", "Phase"}};
  static constexpr const char* sync_options[] = {"Free", "Tempo"};
  static constexpr auto& division_options = pmo::dsp::kDivisionOptions;
  static constexpr ParamInfo params[] = {
      {"sync", "Sync", 0.0f, 1.0f, 1.0f, Unit::Choice, sync_options},
      {"rate", "Rate", 0.01f, 200.0f, 2.0f, Unit::Hertz, {}, Curve::logarithmic()},
      {"division", "Division", 0.0f, 19.0f, 7.0f, Unit::Choice, division_options},
      {"swing", "Swing", 0.0f, 0.75f, 0.0f, Unit::Plain, {}, Curve::linear()}};
};

inline constexpr double kLatePulseSeconds = 0.05;
inline constexpr double kJumpBeats = 0.01;

struct ClockLane {
  double sample_rate = 48000.0;
  double last_tempo = 120.0;
  double pos = 0.0;
  double next_beat = 0.0;
  double beats_since_pulse = 0.0;
  bool was_playing = false;
  bool fresh = true;
  bool in_second = false;
  bool wrapped_pair = false;
  GateReader reset_gate;
  pmo::dsp::Pulse<float> pulse;

  void prepare(float sr) {
    sample_rate = sr > 0.0f ? double(sr) : 48000.0;
    pulse.prepare(sr);
    reset();
  }

  void reset() {
    last_tempo = 120.0;
    pos = 0.0;
    next_beat = 0.0;
    beats_since_pulse = 0.0;
    was_playing = false;
    fresh = true;
    in_second = false;
    wrapped_pair = false;
    reset_gate.reset();
    pulse.reset_all();
  }

  void process_block(const float* reset_p, const float* rate_p, const float* swing_p,
                     float* out_p, float* phase_p, int frames, int sync, double div_beats,
                     const pmo::Transport& tr) {
    const bool is_tempo = sync == 1;
    if (std::isfinite(tr.tempo) && tr.tempo > 0.0) last_tempo = tr.tempo;
    if (is_tempo && tr.playing) {
      const double active_tempo =
          (std::isfinite(tr.tempo) && tr.tempo > 0.0) ? tr.tempo : last_tempo;
      const double beat_step = active_tempo / (60.0 * sample_rate);
      const double pos_step = beat_step / div_beats;
      const double eps = std::min(pos_step * 0.25, 1e-6);
      const double late_limit = std::min(kLatePulseSeconds * active_tempo / 60.0, 0.25 * div_beats);
      for (int i = 0; i < frames; ++i) {
        reset_gate.step(pmo::dsp::finite(reset_p[i]));
        double swing = double(swing_p[i]);
        if (swing < 0.0) swing = 0.0;
        if (swing > 0.75) swing = 0.75;
        const double beat_now = tr.beat + double(i) * beat_step;
        const double pos_now = beat_now / div_beats;
        const double pos_prev = (beat_now - beat_step) / div_beats;
        const int64_t step_now = swung_step(pos_now + eps, swing);
        const int64_t step_prev = swung_step(pos_prev + eps, swing);
        const bool jumped = !fresh && (!was_playing || std::fabs(beat_now - next_beat) > kJumpBeats);
        const double beats_into_step = (pos_now - swung_step_start(step_now, swing)) * div_beats;
        const bool late_pulse = jumped && beats_into_step < late_limit && beats_since_pulse >= late_limit;
        const bool trig = late_pulse || step_now != step_prev;
        beats_since_pulse = trig ? beat_step : beats_since_pulse + beat_step;
        const int64_t raw_step = swung_step(pos_now, swing);
        const float ph = raw_step != step_now ? 0.0f : swung_phase(pos_now, swing);
        out_p[i] = pmo::dsp::finite(pulse.step(trig));
        phase_p[i] = pmo::dsp::finite(ph);
        const double next_pos = (beat_now + beat_step) / div_beats;
        const double next_shifted = next_pos + eps;
        const double next_pair = std::floor(next_shifted * 0.5);
        double handoff_pos = next_pos - 2.0 * next_pair;
        if (handoff_pos < 0.0) handoff_pos = 0.0;
        pos = handoff_pos;
        in_second = (step_now & 1) != 0;
        const int64_t next_step = swung_step(next_shifted, swing);
        wrapped_pair = (next_step >> 1) != (step_now >> 1);
        next_beat = beat_now + beat_step;
        was_playing = true;
        fresh = false;
      }
      return;
    }
    was_playing = false;
    const double tempo_inc = (last_tempo / (60.0 * sample_rate)) / div_beats;
    for (int i = 0; i < frames; ++i) {
      const bool rise = reset_gate.step(pmo::dsp::finite(reset_p[i])) == Edge::Rise;
      double swing = double(swing_p[i]);
      if (swing < 0.0) swing = 0.0;
      if (swing > 0.75) swing = 0.75;
      const double split = 1.0 + swing;
      const bool do_reset = fresh || (!is_tempo && rise);
      bool trig = false;
      if (do_reset) {
        pos = 0.0;
        in_second = false;
        wrapped_pair = false;
        fresh = false;
        trig = true;
      } else if (wrapped_pair) {
        in_second = false;
        wrapped_pair = false;
        trig = true;
      } else if (!in_second && pos + 1e-12 >= split) {
        in_second = true;
        trig = true;
      }
      float ph = 0.0f;
      if (in_second) {
        ph = pos < split ? 0.0f : clamp_phase((pos - split) / (1.0 - swing));
      } else {
        ph = clamp_phase(pos / split);
      }
      out_p[i] = pmo::dsp::finite(pulse.step(trig));
      phase_p[i] = pmo::dsp::finite(ph);
      const double inc = is_tempo ? tempo_inc : (double(rate_p[i]) / sample_rate);
      beats_since_pulse = (trig ? 0.0 : beats_since_pulse) + inc * div_beats;
      pos += inc;
      if (pos + 1e-12 >= 2.0) {
        pos -= 2.0 * std::floor((pos + 1e-12) * 0.5);
        if (pos < 0.0) pos = 0.0;
        wrapped_pair = true;
      } else {
        wrapped_pair = false;
      }
    }
  }
};

struct ClockScalar : ClockInfo {
  static constexpr ModuleInfo info = {
      "clock", "Clock", inlets, outlets, params, "Clock",
      "Generates clock pulses and step phase, free-running or tempo-synced with swing.", true};
  void prepare(const pmo::Setup& setup) { lane_.prepare(setup.sample_rate); }
  void reset() { lane_.reset(); }
  void process(const pmo::LaneIo& io) {
    if (io.frames <= 0) return;
    const int sync = int(io.value(kSync));
    const double div_beats = pmo::dsp::division_beats_d(double(io.value(kDivision)));
    lane_.process_block(io.in(kReset), io.param(kRate), io.param(kSwing), io.out(kOut),
                        io.out(kPhase), io.frames, sync, div_beats, io.transport());
  }

 private:
  ClockLane lane_;
};

struct Clock : ClockInfo {
  static constexpr ModuleInfo info = {
      "clock", "Clock", inlets, outlets, params, "Clock",
      "Generates clock pulses and step phase, free-running or tempo-synced with swing.", true};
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
    alignas(16) float sync_v[pmo::kLanes];
    alignas(16) float div_v[pmo::kLanes];
    io.value(kSync).store(sync_v);
    io.value(kDivision).store(div_v);
    int sync[pmo::kLanes];
    double div_beats[pmo::kLanes];
    for (int l = 0; l < pmo::kLanes; ++l) {
      sync[l] = int(sync_v[l]);
      div_beats[l] = pmo::dsp::division_beats_d(double(div_v[l]));
    }
    const pmo::Transport& tr = io.transport();
    const f4* reset_p = io.in(kReset);
    const f4* rate_p = io.param(kRate);
    const f4* swing_p = io.param(kSwing);
    f4* out_p = io.out(kOut);
    f4* phase_p = io.out(kPhase);
    int offset = 0;
    while (offset < io.frames) {
      const int chunk = (io.frames - offset) < pmo::kMaxFrames ? (io.frames - offset)
                                                               : pmo::kMaxFrames;
      float r_lane[pmo::kLanes][pmo::kMaxFrames];
      float rt_lane[pmo::kLanes][pmo::kMaxFrames];
      float sw_lane[pmo::kLanes][pmo::kMaxFrames];
      float o_lane[pmo::kLanes][pmo::kMaxFrames];
      float ph_lane[pmo::kLanes][pmo::kMaxFrames];
      for (int i = 0; i < chunk; ++i) {
        alignas(16) float rv[pmo::kLanes];
        alignas(16) float rtv[pmo::kLanes];
        alignas(16) float swv[pmo::kLanes];
        reset_p[offset + i].store(rv);
        rate_p[offset + i].store(rtv);
        swing_p[offset + i].store(swv);
        for (int l = 0; l < pmo::kLanes; ++l) {
          r_lane[l][i] = rv[l];
          rt_lane[l][i] = rtv[l];
          sw_lane[l][i] = swv[l];
        }
      }
      pmo::Transport chunk_tr = tr;
      if (tr.playing && offset > 0) {
        const double sr = lanes_[0].sample_rate;
        chunk_tr.beat = tr.beat + double(offset) * (tr.tempo / (60.0 * sr));
      }
      for (int l = 0; l < pmo::kLanes; ++l) {
        lanes_[l].process_block(r_lane[l], rt_lane[l], sw_lane[l], o_lane[l], ph_lane[l], chunk,
                                sync[l], div_beats[l], chunk_tr);
      }
      for (int i = 0; i < chunk; ++i) {
        out_p[offset + i] = f4(o_lane[0][i], o_lane[1][i], o_lane[2][i], o_lane[3][i]);
        phase_p[offset + i] = f4(ph_lane[0][i], ph_lane[1][i], ph_lane[2][i], ph_lane[3][i]);
      }
      offset += chunk;
    }
  }

 private:
  ClockLane lanes_[pmo::kLanes];
};

}
