// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/pulse.h>
#include <pmo/module.h>

#include <cmath>

namespace pmo::quantizer_block {

struct ScaleDef {
  int count;
  int notes[13];
};

inline constexpr ScaleDef kScales[12] = {
    {13, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}},
    {8, {0, 2, 4, 5, 7, 9, 11, 12}},
    {8, {0, 2, 3, 5, 7, 8, 10, 12}},
    {8, {0, 2, 3, 5, 7, 8, 11, 12}},
    {8, {0, 2, 3, 5, 7, 9, 10, 12}},
    {8, {0, 1, 3, 5, 7, 8, 10, 12}},
    {8, {0, 2, 4, 6, 7, 9, 11, 12}},
    {8, {0, 2, 4, 5, 7, 9, 10, 12}},
    {6, {0, 2, 4, 7, 9, 12}},
    {6, {0, 3, 5, 7, 10, 12}},
    {7, {0, 3, 5, 6, 7, 10, 12}},
    {7, {0, 2, 4, 6, 8, 10, 12}},
};

inline double nearest_scale_note(double note, int scale_idx, int root_idx) {
  const int si = scale_idx < 0 ? 0 : (scale_idx > 11 ? 11 : scale_idx);
  const int ri = root_idx < 0 ? 0 : (root_idx > 11 ? 11 : root_idx);
  const ScaleDef& sc = kScales[si];
  const double rel = note - double(ri);
  double oct = std::floor(rel / 12.0);
  double pos = rel - oct * 12.0;
  if (pos < 0.0) pos = 0.0;
  if (pos >= 12.0) {
    oct += 1.0;
    pos = 0.0;
  }
  int best_n = sc.notes[0];
  double best_d = std::fabs(pos - double(best_n));
  for (int j = 1; j < sc.count; ++j) {
    const double d = std::fabs(pos - double(sc.notes[j]));
    if (d < best_d) {
      best_d = d;
      best_n = sc.notes[j];
    }
  }
  return oct * 12.0 + double(best_n) + double(ri);
}

struct QuantizerInfo {
  enum In { kIn, kTrigger };
  enum Param { kScale, kRoot, kTranspose };
  enum Out { kOut, kChange };
  static constexpr PortInfo inlets[] = {{"in", "In"}, {"trigger", "Trigger"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"change", "Change"}};
  static constexpr const char* scale_options[] = {
      "Chromatic",   "Major",           "Minor",           "Harmonic Minor",
      "Dorian",      "Phrygian",        "Lydian",          "Mixolydian",
      "Major Pentatonic", "Minor Pentatonic", "Blues",     "Whole Tone"};
  static constexpr const char* root_options[] = {
      "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  static constexpr ParamInfo params[] = {
      {"scale", "Scale", 0.0f, 11.0f, 1.0f, Unit::Choice, scale_options},
      {"root", "Root", 0.0f, 11.0f, 0.0f, Unit::Choice, root_options},
      {"transpose", "Transpose", -48.0f, 48.0f, 0.0f, Unit::Plain, {}, Curve::linear()}};
};

struct QuantizerLane {
  GateReader trig_gate;
  pmo::dsp::Pulse<float> change_pulse;
  double cur_note = 0.0;
  double last_out = 0.0;
  int last_scale = -1;
  int last_root = -1;
  bool fresh = true;

  void prepare(float sr) {
    change_pulse.prepare(sr);
    reset();
  }

  void reset() {
    trig_gate.reset();
    change_pulse.reset_all();
    cur_note = 0.0;
    last_out = 0.0;
    last_scale = -1;
    last_root = -1;
    fresh = true;
  }

  void process_block(const float* in_p, const float* trig_p, const float* trans_p, float* out_p,
                     float* chg_p, int frames, int scale, int root, bool trig_connected) {
    const bool choice_changed = !fresh && (scale != last_scale || root != last_root);
    for (int i = 0; i < frames; ++i) {
      const float x = pmo::dsp::finite(in_p[i]);
      const float trig = pmo::dsp::finite(trig_p[i]);
      const bool rise = trig_gate.step(trig) == Edge::Rise;
      const double cand = nearest_scale_note(double(x), scale, root);
      double out_note = last_out;
      if (trig_connected) {
        if (fresh || rise) {
          cur_note = cand;
          out_note = cur_note + std::floor(double(trans_p[i]) + 0.5);
        }
      } else {
        if (fresh || (i == 0 && choice_changed)) {
          cur_note = cand;
        } else {
          const double d_cur = std::fabs(double(x) - cur_note);
          const double d_cand = std::fabs(double(x) - cand);
          if (d_cur - d_cand > 0.1) cur_note = cand;
        }
        out_note = cur_note + std::floor(double(trans_p[i]) + 0.5);
      }
      const bool changed = !fresh && (out_note != last_out);
      last_out = out_note;
      fresh = false;
      out_p[i] = pmo::dsp::finite(float(out_note));
      chg_p[i] = pmo::dsp::finite(change_pulse.step(changed));
    }
    last_scale = scale;
    last_root = root;
  }
};

struct QuantizerScalar : QuantizerInfo {
  static constexpr ModuleInfo info = {
      "quantizer", "Quantizer", inlets, outlets, params, "Modulation",
      "Quantizes note numbers to a musical scale with hysteresis or trigger."};
  void prepare(const pmo::Setup& setup) { lane_.prepare(setup.sample_rate); }
  void reset() { lane_.reset(); }
  void process(const pmo::LaneIo& io) {
    if (io.frames <= 0) return;
    lane_.process_block(io.in(kIn), io.in(kTrigger), io.param(kTranspose), io.out(kOut),
                        io.out(kChange), io.frames, int(io.value(kScale)), int(io.value(kRoot)),
                        io.connected(kTrigger));
  }

 private:
  QuantizerLane lane_;
};

struct Quantizer : QuantizerInfo {
  static constexpr ModuleInfo info = {
      "quantizer", "Quantizer", inlets, outlets, params, "Modulation",
      "Quantizes note numbers to a musical scale with hysteresis or trigger."};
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
    alignas(16) float sv[pmo::kLanes];
    alignas(16) float rv[pmo::kLanes];
    io.value(kScale).store(sv);
    io.value(kRoot).store(rv);
    int scale[pmo::kLanes];
    int root[pmo::kLanes];
    for (int l = 0; l < pmo::kLanes; ++l) {
      scale[l] = int(sv[l]);
      root[l] = int(rv[l]);
    }
    const bool trig_connected = io.connected(kTrigger);
    const f4* in_p = io.in(kIn);
    const f4* trig_p = io.in(kTrigger);
    const f4* trans_p = io.param(kTranspose);
    f4* out = io.out(kOut);
    f4* chg = io.out(kChange);
    int offset = 0;
    while (offset < io.frames) {
      const int chunk = (io.frames - offset) < pmo::kMaxFrames ? (io.frames - offset)
                                                               : pmo::kMaxFrames;
      float in_lane[pmo::kLanes][pmo::kMaxFrames];
      float trig_lane[pmo::kLanes][pmo::kMaxFrames];
      float trans_lane[pmo::kLanes][pmo::kMaxFrames];
      float out_lane[pmo::kLanes][pmo::kMaxFrames];
      float chg_lane[pmo::kLanes][pmo::kMaxFrames];
      for (int i = 0; i < chunk; ++i) {
        alignas(16) float iv[pmo::kLanes];
        alignas(16) float tv[pmo::kLanes];
        alignas(16) float trv[pmo::kLanes];
        in_p[offset + i].store(iv);
        trig_p[offset + i].store(tv);
        trans_p[offset + i].store(trv);
        for (int l = 0; l < pmo::kLanes; ++l) {
          in_lane[l][i] = iv[l];
          trig_lane[l][i] = tv[l];
          trans_lane[l][i] = trv[l];
        }
      }
      for (int l = 0; l < pmo::kLanes; ++l) {
        lanes_[l].process_block(in_lane[l], trig_lane[l], trans_lane[l], out_lane[l], chg_lane[l],
                                chunk, scale[l], root[l], trig_connected);
      }
      for (int i = 0; i < chunk; ++i) {
        out[offset + i] = f4(out_lane[0][i], out_lane[1][i], out_lane[2][i], out_lane[3][i]);
        chg[offset + i] = f4(chg_lane[0][i], chg_lane[1][i], chg_lane[2][i], chg_lane[3][i]);
      }
      offset += chunk;
    }
  }

 private:
  QuantizerLane lanes_[pmo::kLanes];
};

}
