// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/module.h>

#include <cmath>
#include <cstddef>
#include <memory>

namespace pmo::table_block {

struct TableInfo {
  enum In { kIn, kWrite, kPosition };
  enum Param { kModel, kLength, kPositionOffset, kRead };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}, {"write", "Write"}, {"position", "Position"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Loop", "One Shot"};
  static constexpr const char* read_options[] = {"Smooth", "Step"};
  static constexpr ParamInfo params[] = {
      {"model", "Record", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"length", "Length", 0.01f, 10.0f, 1.0f, Unit::Seconds, {}, Curve::logarithmic()},
      {"position_offset", "Position", 0.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::linear()},
      {"read", "Read", 0.0f, 1.0f, 0.0f, Unit::Choice, read_options}};
};

struct TableLane {
  std::unique_ptr<float[]> buf;
  float sample_rate = 48000.0f;
  int cap = 0;
  int active_len = 0;
  int written = 0;
  int write_pos = 0;
  bool recording = false;
  GateReader write_gate;

  void prepare(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    int new_cap = int(std::floor(double(sample_rate) * 10.0 + 0.5));
    if (new_cap < 4) new_cap = 4;
    if (new_cap != cap || !buf) {
      buf.reset(new float[size_t(new_cap)]);
      cap = new_cap;
    }
    reset();
  }

  void reset() {
    active_len = 0;
    written = 0;
    write_pos = 0;
    recording = false;
    write_gate.reset();
  }

  float tap(int idx) const { return idx < written ? buf[size_t(idx)] : 0.0f; }

  float read_sample(double pos, int read_mode) const {
    if (written <= 0 || active_len <= 0) return 0.0f;
    double frac_pos = pos - std::floor(pos);
    if (frac_pos < 0.0 || frac_pos >= 1.0) frac_pos = 0.0;
    const double idx_d = frac_pos * double(active_len);
    int base = int(std::floor(idx_d));
    if (base < 0) base = 0;
    if (base >= active_len) base = active_len - 1;
    if (read_mode != 0) return tap(base);
    const float f = float(idx_d - double(base));
    const float fm1 = f - 1.0f;
    const float fm2 = f - 2.0f;
    const float fp1 = f + 1.0f;
    const float w0 = -(f * fm1 * fm2) * (1.0f / 6.0f);
    const float w1 = (fp1 * fm1 * fm2) * 0.5f;
    const float w2 = -(fp1 * f * fm2) * 0.5f;
    const float w3 = (fp1 * f * fm1) * (1.0f / 6.0f);
    const int i0 = base > 0 ? base - 1 : active_len - 1;
    const int i1 = base;
    const int i2 = base + 1 < active_len ? base + 1 : base + 1 - active_len;
    const int i3 = base + 2 < active_len ? base + 2 : base + 2 - active_len;
    return ((tap(i0) * w0 + tap(i1) * w1) + tap(i2) * w2) + tap(i3) * w3;
  }

  void process_block(const float* in_p, const float* write_p, const float* pos_p,
                     const float* len_p, const float* off_p, float* out_p, int frames,
                     int record_mode, int read_mode) {
    for (int i = 0; i < frames; ++i) {
      const float x = pmo::dsp::finite(in_p[i]);
      const float w = pmo::dsp::finite(write_p[i]);
      const float p = pmo::dsp::finite(pos_p[i]);
      const float out_v = read_sample(double(p) + double(off_p[i]), read_mode);
      const bool rise = write_gate.step(w) == Edge::Rise;
      const bool high = write_gate.high();
      if (rise) {
        int n = int(std::floor(double(len_p[i]) * double(sample_rate) + 0.5));
        if (n < 4) n = 4;
        if (n > cap) n = cap;
        active_len = n;
        write_pos = 0;
        recording = true;
      }
      if (high && recording && active_len > 0) {
        buf[size_t(write_pos)] = x;
        if (write_pos + 1 > written) written = write_pos + 1;
        ++write_pos;
        if (write_pos >= active_len) {
          if (record_mode == 0) {
            write_pos = 0;
          } else {
            recording = false;
          }
        }
      }
      out_p[i] = pmo::dsp::finite(out_v);
    }
  }
};

struct TableScalar : TableInfo {
  static constexpr ModuleInfo info = {
      "table", "Table", inlets, outlets, params, "Modulation",
      "Records and plays back up to 10 s of audio or control signal (2 MB per Voice at 48 kHz)."};
  void prepare(const pmo::Setup& setup) { lane_.prepare(setup.sample_rate); }
  void reset() { lane_.reset(); }
  void process(const pmo::LaneIo& io) {
    if (io.frames <= 0) return;
    lane_.process_block(io.in(kIn), io.in(kWrite), io.in(kPosition), io.param(kLength),
                        io.param(kPositionOffset), io.out(kOut), io.frames, int(io.value(kModel)),
                        int(io.value(kRead)));
  }

 private:
  TableLane lane_;
};

struct Table : TableInfo {
  static constexpr ModuleInfo info = {
      "table", "Table", inlets, outlets, params, "Modulation",
      "Records and plays back up to 10 s of audio or control signal (2 MB per Voice at 48 kHz)."};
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
    alignas(16) float rv[pmo::kLanes];
    io.value(kModel).store(mv);
    io.value(kRead).store(rv);
    int rec_mode[pmo::kLanes];
    int read_mode[pmo::kLanes];
    for (int l = 0; l < pmo::kLanes; ++l) {
      rec_mode[l] = int(mv[l]);
      read_mode[l] = int(rv[l]);
    }
    const f4* in_p = io.in(kIn);
    const f4* w_p = io.in(kWrite);
    const f4* pos_p = io.in(kPosition);
    const f4* len_p = io.param(kLength);
    const f4* off_p = io.param(kPositionOffset);
    f4* out = io.out(kOut);
    int offset = 0;
    while (offset < io.frames) {
      const int chunk = (io.frames - offset) < pmo::kMaxFrames ? (io.frames - offset)
                                                               : pmo::kMaxFrames;
      float in_lane[pmo::kLanes][pmo::kMaxFrames];
      float w_lane[pmo::kLanes][pmo::kMaxFrames];
      float pos_lane[pmo::kLanes][pmo::kMaxFrames];
      float len_lane[pmo::kLanes][pmo::kMaxFrames];
      float off_lane[pmo::kLanes][pmo::kMaxFrames];
      float out_lane[pmo::kLanes][pmo::kMaxFrames];
      for (int i = 0; i < chunk; ++i) {
        alignas(16) float iv[pmo::kLanes];
        alignas(16) float wv[pmo::kLanes];
        alignas(16) float pv[pmo::kLanes];
        alignas(16) float lv[pmo::kLanes];
        alignas(16) float ov[pmo::kLanes];
        in_p[offset + i].store(iv);
        w_p[offset + i].store(wv);
        pos_p[offset + i].store(pv);
        len_p[offset + i].store(lv);
        off_p[offset + i].store(ov);
        for (int l = 0; l < pmo::kLanes; ++l) {
          in_lane[l][i] = iv[l];
          w_lane[l][i] = wv[l];
          pos_lane[l][i] = pv[l];
          len_lane[l][i] = lv[l];
          off_lane[l][i] = ov[l];
        }
      }
      for (int l = 0; l < pmo::kLanes; ++l) {
        lanes_[l].process_block(in_lane[l], w_lane[l], pos_lane[l], len_lane[l], off_lane[l],
                                out_lane[l], chunk, rec_mode[l], read_mode[l]);
      }
      for (int i = 0; i < chunk; ++i) {
        out[offset + i] = f4(out_lane[0][i], out_lane[1][i], out_lane[2][i], out_lane[3][i]);
      }
      offset += chunk;
    }
  }

 private:
  TableLane lanes_[pmo::kLanes];
};

}
