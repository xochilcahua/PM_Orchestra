// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/module.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace pmo::statistics {

struct StatisticsInfo {
  enum In { kIn };
  enum Param { kModel, kWindow };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Average", "Lowest", "Highest"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"window", "Window", 0.001f, 1.0f, 0.1f, Unit::Seconds, {}, Curve::logarithmic()}};
};

struct QueueEntry {
  uint32_t idx;
  float val;
};

union Slot {
  uint64_t sum;
  QueueEntry q;
};

static_assert(sizeof(Slot) == 8);

struct StatsLane {
  static constexpr double kScale = 16777216.0;
  static constexpr double kInvScale = 1.0 / 16777216.0;

  std::vector<Slot> ring;
  float sample_rate = 48000.0f;
  int cap = 48000;
  uint32_t ring_mask = 65535;
  int active_model = -1;
  uint32_t t = 0;
  int total = 0;
  uint64_t cur_sum = 0;
  uint32_t head = 0;
  uint32_t tail = 0;
  uint32_t cursor = 0;

  void prepare(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    const int c = int(sample_rate + 0.5f);
    cap = c > 1 ? c : 1;
    uint32_t s = 1;
    while (s < uint32_t(cap)) s <<= 1;
    ring_mask = s - 1;
    ring.resize(std::size_t(s));
    reset();
  }

  void reset() {
    active_model = -1;
    t = 0;
    total = 0;
    cur_sum = 0;
    head = 0;
    tail = 0;
    cursor = 0;
  }

  void reset_for_model(int model) {
    active_model = model;
    t = 0;
    total = 0;
    cur_sum = 0;
    head = 0;
    tail = 0;
    cursor = 0;
    if (model == 0 && !ring.empty()) ring[0].sum = 0;
  }

  void process_average(const float* in_p, const float* win_p, float* out_p, int frames) {
    Slot* r = ring.data();
    const uint32_t mask = ring_mask;
    const float sr = sample_rate;
    const int c = cap;
    uint32_t cur_t = t;
    int cur_total = total;
    uint64_t sum = cur_sum;
    for (int i = 0; i < frames; ++i) {
      const float x = pmo::dsp::finite(in_p[i]);
      const double scaled = double(x) * kScale;
      const int64_t q = static_cast<int64_t>(scaled + (x >= 0.0f ? 0.5 : -0.5));
      sum += static_cast<uint64_t>(q);
      const uint32_t next_t = cur_t + 1;
      if (cur_total < c) ++cur_total;
      int n = int(win_p[i] * sr + 0.5f);
      if (n < 1) n = 1;
      if (n > cur_total) n = cur_total;
      const uint64_t prev_sum = r[(next_t - uint32_t(n)) & mask].sum;
      r[next_t & mask].sum = sum;
      cur_t = next_t;
      const int64_t diff = static_cast<int64_t>(sum - prev_sum);
      out_p[i] = pmo::dsp::finite(float((double(diff) * kInvScale) / double(n)));
    }
    t = cur_t;
    total = cur_total;
    cur_sum = sum;
  }

  template <bool IsMin>
  void process_extremum(const float* in_p, const float* win_p, float* out_p, int frames) {
    Slot* r = ring.data();
    const uint32_t mask = ring_mask;
    const float sr = sample_rate;
    const int c = cap;
    const uint32_t ucap = uint32_t(c);
    uint32_t cur_t = t;
    int cur_total = total;
    uint32_t h = head;
    uint32_t tl = tail;
    uint32_t cur = cursor;
    for (int i = 0; i < frames; ++i) {
      const float x = pmo::dsp::finite(in_p[i]);
      const uint32_t idx = cur_t;
      while (h != tl && (idx - r[h & mask].q.idx) >= ucap) ++h;
      if (static_cast<int32_t>(cur - h) < 0) cur = h;
      if constexpr (IsMin) {
        while (h != tl && r[(tl - 1) & mask].q.val >= x) --tl;
      } else {
        while (h != tl && r[(tl - 1) & mask].q.val <= x) --tl;
      }
      r[tl & mask].q = {idx, x};
      ++tl;
      const uint32_t last = tl - 1;
      if (static_cast<int32_t>(cur - last) > 0) cur = last;
      if (cur_total < c) ++cur_total;
      ++cur_t;
      int n = int(win_p[i] * sr + 0.5f);
      if (n < 1) n = 1;
      if (n > cur_total) n = cur_total;
      const uint32_t oldest = idx - uint32_t(n - 1);
      if (static_cast<int32_t>(r[cur & mask].q.idx - oldest) < 0) {
        int steps = 0;
        while (cur != last && steps < 8 &&
               static_cast<int32_t>(r[cur & mask].q.idx - oldest) < 0) {
          ++cur;
          ++steps;
        }
        if (static_cast<int32_t>(r[cur & mask].q.idx - oldest) < 0) {
          uint32_t lo = cur - h;
          uint32_t hi = last - h;
          while (lo < hi) {
            const uint32_t mid = lo + ((hi - lo) >> 1);
            if (static_cast<int32_t>(r[(h + mid) & mask].q.idx - oldest) >= 0) {
              hi = mid;
            } else {
              lo = mid + 1;
            }
          }
          cur = h + lo;
        }
      } else if (cur != h && static_cast<int32_t>(r[(cur - 1) & mask].q.idx - oldest) >= 0) {
        int steps = 0;
        while (cur != h && steps < 8 &&
               static_cast<int32_t>(r[(cur - 1) & mask].q.idx - oldest) >= 0) {
          --cur;
          ++steps;
        }
        if (cur != h && static_cast<int32_t>(r[(cur - 1) & mask].q.idx - oldest) >= 0) {
          uint32_t lo = 0;
          uint32_t hi = cur - h;
          while (lo < hi) {
            const uint32_t mid = lo + ((hi - lo) >> 1);
            if (static_cast<int32_t>(r[(h + mid) & mask].q.idx - oldest) >= 0) {
              hi = mid;
            } else {
              lo = mid + 1;
            }
          }
          cur = h + lo;
        }
      }
      out_p[i] = pmo::dsp::finite(r[cur & mask].q.val);
    }
    t = cur_t;
    total = cur_total;
    head = h;
    tail = tl;
    cursor = cur;
  }

  void process_block(const float* in_p, const float* win_p, float* out_p, int frames, int model) {
    if (active_model != model) reset_for_model(model);
    if (model == 0) {
      process_average(in_p, win_p, out_p, frames);
    } else if (model == 1) {
      process_extremum<true>(in_p, win_p, out_p, frames);
    } else {
      process_extremum<false>(in_p, win_p, out_p, frames);
    }
  }
};

struct StatisticsScalar : StatisticsInfo {
  static constexpr ModuleInfo info = {
      "statistics", "Statistics", inlets, outlets, params, "Math",
      "Computes the moving average, minimum, or maximum over a window."};
  void prepare(const pmo::Setup& setup) { lane_.prepare(setup.sample_rate); }
  void reset() { lane_.reset(); }
  void process(const pmo::LaneIo& io) {
    if (io.frames <= 0) return;
    lane_.process_block(io.in(kIn), io.param(kWindow), io.out(kOut), io.frames,
                        int(io.value(kModel)));
  }

 private:
  StatsLane lane_;
};

struct Statistics : StatisticsInfo {
  static constexpr ModuleInfo info = {
      "statistics", "Statistics", inlets, outlets, params, "Math",
      "Computes the moving average, minimum, or maximum over a window."};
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
    const f4* in_p = io.in(kIn);
    const f4* win_p = io.param(kWindow);
    f4* out = io.out(kOut);
    int offset = 0;
    while (offset < io.frames) {
      const int chunk = (io.frames - offset) < pmo::kMaxFrames ? (io.frames - offset)
                                                               : pmo::kMaxFrames;
      float x_lane[pmo::kLanes][pmo::kMaxFrames];
      float w_lane[pmo::kLanes][pmo::kMaxFrames];
      float o_lane[pmo::kLanes][pmo::kMaxFrames];
      for (int i = 0; i < chunk; ++i) {
        alignas(16) float xv[pmo::kLanes];
        alignas(16) float wv[pmo::kLanes];
        in_p[offset + i].store(xv);
        win_p[offset + i].store(wv);
        for (int l = 0; l < pmo::kLanes; ++l) {
          x_lane[l][i] = xv[l];
          w_lane[l][i] = wv[l];
        }
      }
      for (int l = 0; l < pmo::kLanes; ++l) {
        lanes_[l].process_block(x_lane[l], w_lane[l], o_lane[l], chunk, model[l]);
      }
      for (int i = 0; i < chunk; ++i) {
        out[offset + i] = f4(o_lane[0][i], o_lane[1][i], o_lane[2][i], o_lane[3][i]);
      }
      offset += chunk;
    }
  }

 private:
  StatsLane lanes_[pmo::kLanes];
};

}
