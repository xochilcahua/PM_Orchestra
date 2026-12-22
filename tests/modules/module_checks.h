// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/math.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "support/bits.h"

namespace pmot::module_checks {

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigResult;

inline LaneSignals const_lanes(int lanes, int frames, float v) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), v));
}

inline LaneSignals const_per_lane(const std::vector<float>& per_lane, int frames) {
  LaneSignals s(per_lane.size());
  for (size_t l = 0; l < per_lane.size(); ++l) s[l].assign(size_t(frames), per_lane[l]);
  return s;
}

inline LaneSignals sine_lanes(int lanes, int frames, double freq, double sample_rate, double amp = 1.0) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    const double phase = 0.37 * l;
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] = float(amp * std::sin(phase + 2.0 * 3.141592653589793 * freq * i / sample_rate));
  }
  return s;
}

inline LaneSignals sweep_lanes(int lanes, int frames, float lo, float hi) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  const double mid = 0.5 * (double(lo) + double(hi)), half = 0.5 * (double(hi) - double(lo));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] = float(mid + half * std::sin(2.0 * 3.141592653589793 * 3.0 * i / frames + 0.37 * l));
  return s;
}

inline LaneSignals full_scale_lanes(int lanes, int frames, uint64_t seed) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    XorShift r(seed + 1000003ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i) s[l][size_t(i)] = (r.next() & 1) ? 1.0f : -1.0f;
  }
  return s;
}

inline double peak_abs(const LaneSignals& s) {
  double p = 0.0;
  for (const auto& lane : s)
    for (float x : lane) p = std::max(p, double(std::fabs(x)));
  return p;
}

inline void require_clean(const std::vector<float>& x) {
  const pmo::analyze::ScanResult sc = pmo::analyze::scan_non_finite(x);
  CHECK(sc.nan_count == 0);
  CHECK(sc.pos_inf_count == 0);
  CHECK(sc.neg_inf_count == 0);
  CHECK(sc.denormal_count == 0);
}

inline double require_stable(const RigResult& r, double peak_bound) {
  double peak = 0.0;
  for (const LaneSignals& outlet : r.outlets) {
    for (const std::vector<float>& lane : outlet) require_clean(lane);
    peak = std::max(peak, peak_abs(outlet));
  }
  CHECK(peak <= peak_bound);
  return peak;
}

inline void require_bit_exact(const LaneSignals& a, const LaneSignals& b) {
  REQUIRE(a.size() == b.size());
  for (size_t l = 0; l < a.size(); ++l) {
    REQUIRE(a[l].size() == b[l].size());
    for (size_t i = 0; i < a[l].size(); ++i) {
      CAPTURE(l);
      CAPTURE(i);
      REQUIRE(pmot::same(a[l][i], b[l][i]));
    }
  }
}

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_MODULE_CHECKS_SANITIZED 1
#endif
#endif
#ifdef __SANITIZE_ADDRESS__
#define PMO_MODULE_CHECKS_SANITIZED 1
#endif

inline double percent_of_one_core(double ns) { return ns / 1.0e9 * 100.0; }

template <class M>
inline std::vector<LaneSignals> run_group_with_optional_lane_reset(bool reset_lane_1) {
  constexpr int kBlock = 16;
  constexpr int kBlocks = 64;
  constexpr int kResetBlock = 32;
  const auto entry = pmo::entry_of<M>();
  const pmo::ModuleInfo& info = *entry.info;
  const int n_in = int(info.inlets.size());
  const int n_param = int(info.params.size());
  const int n_out = int(info.outlets.size());
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{48000.0f, kBlock});
  std::vector<std::vector<pmo::f4>> in_bufs;
  std::vector<std::vector<pmo::f4>> param_bufs;
  std::vector<std::vector<pmo::f4>> out_bufs;
  in_bufs.assign(size_t(n_in), std::vector<pmo::f4>(size_t(kBlock)));
  param_bufs.assign(size_t(n_param), std::vector<pmo::f4>(size_t(kBlock)));
  out_bufs.assign(size_t(n_out), std::vector<pmo::f4>(size_t(kBlock)));
  std::vector<std::vector<float>> param_lane(size_t(n_param), std::vector<float>(4, 0.0f));
  for (int p = 0; p < n_param; ++p) {
    const pmo::ParamInfo& pi = info.params[size_t(p)];
    for (int l = 0; l < 4; ++l) {
      float v = 0.0f;
      if (pi.unit == pmo::Unit::Choice) {
        v = float((l + p) % (int(pi.max) + 1));
      } else if (pi.unit == pmo::Unit::Seconds) {
        v = pi.def > pi.min ? pi.def * (0.5f + 0.25f * float(l))
                             : pi.min + (pi.max - pi.min) * 0.01f * float(l + 1);
      } else if (pi.unit == pmo::Unit::Decibels) {
        v = pi.def + (float(l) - 1.5f) * 2.0f;
      } else if (pi.unit == pmo::Unit::Semitones) {
        v = pi.min + (pi.max - pi.min) * (0.30f + 0.10f * float(l));
      } else {
        v = pi.min + (pi.max - pi.min) * (0.20f + 0.15f * float((l * 3 + p) % 4));
      }
      param_lane[size_t(p)][size_t(l)] = std::min(pi.max, std::max(pi.min, v));
    }
  }
  std::vector<const pmo::f4*> in_ptrs;
  std::vector<const pmo::f4*> param_ptrs;
  std::vector<pmo::f4*> out_ptrs;
  for (int k = 0; k < n_in; ++k) in_ptrs.push_back(in_bufs[size_t(k)].data());
  for (int k = 0; k < n_param; ++k) param_ptrs.push_back(param_bufs[size_t(k)].data());
  for (int k = 0; k < n_out; ++k) out_ptrs.push_back(out_bufs[size_t(k)].data());
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) connected[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(size_t(n_param), 0);
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport{120.0, 0.0, true};
  pmo::GroupSignals signals;
  signals.frames = kBlock;
  signals.inlets = in_ptrs.data();
  signals.connected = connected.get();
  signals.params = param_ptrs.data();
  signals.steady = steady.data();
  signals.outlets = out_ptrs.data();
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  std::vector<LaneSignals> result(size_t(n_out),
                                  LaneSignals(4, std::vector<float>(size_t(kBlocks * kBlock))));
  for (int blk = 0; blk < kBlocks; ++blk) {
    for (int k = 0; k < n_in; ++k) {
      for (int i = 0; i < kBlock; ++i) {
        float vals[4];
        for (int l = 0; l < 4; ++l) {
          const int gf = blk * kBlock + i + l * 13 + k * 7;
          const int period = 61 + l * 47 + k * 29;
          vals[l] = ((gf / period) % 2 == 0) ? 1.0f : -1.0f;
        }
        in_bufs[size_t(k)][size_t(i)] = pmo::f4(vals[0], vals[1], vals[2], vals[3]);
      }
    }
    for (int p = 0; p < n_param; ++p) {
      const auto& v = param_lane[size_t(p)];
      for (int i = 0; i < kBlock; ++i)
        param_bufs[size_t(p)][size_t(i)] = pmo::f4(v[0], v[1], v[2], v[3]);
    }
    transport.beat = double(blk * kBlock) * 2.0 / 48000.0;
    if (reset_lane_1 && blk == kResetBlock) inst->reset(0, pmo::LaneBits(0b0010));
    inst->process(0, pmo::kAllLanes, signals);
    for (int o = 0; o < n_out; ++o)
      for (int i = 0; i < kBlock; ++i)
        for (int l = 0; l < 4; ++l)
          result[size_t(o)][size_t(l)][size_t(blk * kBlock + i)] = out_bufs[size_t(o)][size_t(i)][l];
  }
  return result;
}

template <class M>
inline void check_reset_one_lane_leaves_others_bit_identical() {
  const std::vector<LaneSignals> plain = run_group_with_optional_lane_reset<M>(false);
  const std::vector<LaneSignals> reset = run_group_with_optional_lane_reset<M>(true);
  REQUIRE(plain.size() == reset.size());
  REQUIRE(!plain.empty());
  for (size_t o = 0; o < plain.size(); ++o) {
    CAPTURE(o);
    for (int lane : {0, 2, 3}) {
      CAPTURE(lane);
      require_bit_exact(LaneSignals{plain[o][size_t(lane)]}, LaneSignals{reset[o][size_t(lane)]});
    }
  }
}

inline void check_bench_budget(ModuleRig& rig, double seconds, const char* name) {
  const double ns = rig.bench(seconds);
  std::printf("BENCH %s ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", name, ns,
              percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 1.0e6);
#endif
}

}
