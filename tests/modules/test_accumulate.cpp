// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <memory>
#include <vector>

#include "accumulate/accumulate.h"
#include "block_checks.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::accumulate::Accumulate;
using pmo::accumulate::AccumulateScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Accumulate>("in");
  int reset = find_inlet<Accumulate>("reset");
  int out = find_outlet<Accumulate>("out");
  int model = find_param<Accumulate>("model");
  int limit = find_param<Accumulate>("limit");
  int low = find_param<Accumulate>("low");
  int high = find_param<Accumulate>("high");
};

template <class M = Accumulate>
RigResult run_accumulate(const Ids& ids, const LaneSignals& in, const LaneSignals& reset,
                         const LaneSignals& model, const LaneSignals& limit,
                         const LaneSignals& low, const LaneSignals& high, int lanes,
                         int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 104});
  rig.set_inlet(ids.in, in);
  rig.set_inlet(ids.reset, reset);
  rig.set_param(ids.model, model);
  rig.set_param(ids.limit, limit);
  rig.set_param(ids.low, low);
  rig.set_param(ids.high, high);
  return rig.run(int(in[0].size()));
}

double wrap_double(double x, double lo, double hi) {
  const double span = hi - lo;
  if (span <= 0.0) return lo;
  double y = x - span * std::floor((x - lo) / span);
  if (y < lo || y >= hi) y = lo;
  return y;
}

std::vector<double> ref_accumulate(int model, int limit, const std::vector<float>& raw_in,
                                   const std::vector<float>& raw_reset,
                                   const std::vector<float>& low, const std::vector<float>& high,
                                   double sr) {
  std::vector<double> out(raw_in.size(), 0.0);
  double acc = 0.0;
  double prev = 0.0;
  bool first = true;
  bool was_high = false;
  for (size_t i = 0; i < raw_in.size(); ++i) {
    const double x = double(finite_ref_f(raw_in[i]));
    const bool high_gate = double(finite_ref_f(raw_reset[i])) > 0.5;
    const bool rise = high_gate && !was_high;
    was_high = high_gate;
    const double lo = double(low[i]);
    const double hi = double(high[i]);
    if (model == 0) {
      if (first || rise) acc = lo;
      if (hi <= lo) {
        acc = lo;
      } else {
        acc += x / sr;
        if (limit == 0) {
          if (acc < lo) acc = lo;
          if (acc > hi) acc = hi;
        } else {
          acc = wrap_double(acc, lo, hi);
        }
      }
      out[i] = finite_ref(acc);
    } else {
      out[i] = first ? 0.0 : finite_ref((x - prev) * sr);
      prev = x;
    }
    first = false;
  }
  return out;
}

float run_10min_sum(const Ids& ids, float in_val, float start_low, float run_low, float high_val) {
  constexpr int kBlk = 64;
  constexpr int64_t kTotalFrames = 600ll * 48000ll;
  const auto entry = pmo::entry_of<Accumulate>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kSr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> in_buf(kBlk, pmo::f4(in_val));
  std::vector<pmo::f4> reset_buf(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> model_buf(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> limit_buf(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> low_buf(kBlk, pmo::f4(run_low));
  std::vector<pmo::f4> high_buf(kBlk, pmo::f4(high_val));
  std::vector<pmo::f4> out_buf(kBlk, pmo::f4(0.0f));

  const int n_in = int(Accumulate::info.inlets.size());
  const int n_param = int(Accumulate::info.params.size());
  const int n_out = int(Accumulate::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(size_t(n_in), nullptr);
  in_ptrs[size_t(ids.in)] = in_buf.data();
  in_ptrs[size_t(ids.reset)] = reset_buf.data();
  std::vector<const pmo::f4*> param_ptrs(size_t(n_param), nullptr);
  param_ptrs[size_t(ids.model)] = model_buf.data();
  param_ptrs[size_t(ids.limit)] = limit_buf.data();
  param_ptrs[size_t(ids.low)] = low_buf.data();
  param_ptrs[size_t(ids.high)] = high_buf.data();
  std::vector<pmo::f4*> out_ptrs(size_t(n_out), out_buf.data());
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) connected[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(size_t(n_param), 0);
  pmo::Rng rngs[4];
  pmo::Transport transport;
  pmo::GroupSignals sig;
  sig.frames = kBlk;
  sig.inlets = in_ptrs.data();
  sig.connected = connected.get();
  sig.params = param_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &transport;
  sig.data = nullptr;

  const pmo::DenormalGuard guard;
  for (int64_t f = 0; f < kTotalFrames; f += kBlk) {
    if (f == 0) {
      low_buf[0] = pmo::f4(start_low);
      for (int p = 0; p < n_param; ++p) steady[size_t(p)] = 0;
    } else if (f == kBlk) {
      low_buf[0] = pmo::f4(run_low);
      for (int p = 0; p < n_param; ++p) steady[size_t(p)] = pmo::kAllLanes;
      steady[size_t(ids.low)] = 0;
    } else if (f == 2 * kBlk) {
      steady[size_t(ids.low)] = pmo::kAllLanes;
    }
    inst->process(0, 1, sig);
  }
  return out_buf[kBlk - 1][0];
}

}

TEST_CASE("accumulate: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Accumulate::info.type) == "accumulate");
  CHECK(std::string(Accumulate::info.group) == "Math");
  CHECK(Accumulate::info.inlets.size() == 2);
  CHECK(Accumulate::info.outlets.size() == 1);
  CHECK(Accumulate::info.params.size() == 4);
  CHECK(std::string(Accumulate::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Accumulate::info.inlets[size_t(ids.reset)].label) == "Reset");
  CHECK(std::string(Accumulate::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Accumulate::info.params[size_t(ids.model)];
  check_choice_options(model, {"Sum", "Rate"});
  CHECK(model.def == 0.0f);

  const auto& limit = Accumulate::info.params[size_t(ids.limit)];
  check_choice_options(limit, {"Stop", "Wrap"});
  CHECK(std::string(limit.label) == "At the Limit");
  CHECK(limit.def == 0.0f);

  const auto& low = Accumulate::info.params[size_t(ids.low)];
  CHECK(low.min == -100.0f);
  CHECK(low.max == 100.0f);
  CHECK(low.def == 0.0f);
  CHECK(low.curve == pmo::Curve::two_sided(1.0f));

  const auto& high = Accumulate::info.params[size_t(ids.high)];
  CHECK(high.min == -100.0f);
  CHECK(high.max == 100.0f);
  CHECK(high.def == 1.0f);
  CHECK(high.curve == pmo::Curve::two_sided(1.0f));
}

TEST_CASE("accumulate: Sum starts at low, adds in/sr per frame, and Reset takes effect before addition") {
  const Ids ids;
  constexpr int kFrames = 64;
  constexpr float sr = 100.0f;
  LaneSignals in = const_lanes(1, kFrames, 25.0f);
  LaneSignals reset = const_lanes(1, kFrames, 0.0f);
  reset[0][10] = 1.0f;
  reset[0][11] = 1.0f;
  reset[0][20] = 1.0f;
  in[0][20] = 50.0f;
  const RigResult r = run_accumulate(ids, in, reset, const_lanes(1, kFrames, 0.0f),
                                     const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 2.0f),
                                     const_lanes(1, kFrames, 10.0f), 1, kBlock, sr);
  const auto& out = r.outlets[size_t(ids.out)][0];
  require_close_abs(out[0], 2.25, 1e-5);
  require_close_abs(out[1], 2.50, 1e-5);
  require_close_abs(out[9], 4.50, 1e-5);
  require_close_abs(out[10], 2.25, 1e-5);
  require_close_abs(out[11], 2.50, 1e-5);
  require_close_abs(out[20], 2.50, 1e-5);
}

TEST_CASE("accumulate: Stop, Wrap, multi-range Wrap and high <= low edge cases") {
  const Ids ids;
  constexpr int kFrames = 32;
  constexpr float sr = 16.0f;

  SUBCASE("Stop clamps inside low .. high") {
    LaneSignals in = const_lanes(1, kFrames, 8.0f);
    for (int i = 10; i < kFrames; ++i) in[0][size_t(i)] = -16.0f;
    const RigResult r = run_accumulate(ids, in, const_lanes(1, kFrames, 0.0f),
                                       const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 0.0f),
                                       const_lanes(1, kFrames, -1.0f), const_lanes(1, kFrames, 2.0f),
                                       1, kBlock, sr);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[0], -0.5, 1e-5);
    require_close_abs(out[6], 2.0, 1e-5);
    require_close_abs(out[9], 2.0, 1e-5);
    require_close_abs(out[10], 1.0, 1e-5);
    require_close_abs(out[12], -1.0, 1e-5);
    require_close_abs(out[31], -1.0, 1e-5);
  }

  SUBCASE("Wrap moves by whole ranges into low <= x < high") {
    std::vector<float> in(size_t(kFrames), 4.0f);
    in[4] = 16.0f;
    in[5] = 56.0f;
    in[6] = -36.8f;
    const RigResult r = run_accumulate(ids, {in}, const_lanes(1, kFrames, 0.0f),
                                       const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                       1, kBlock, sr);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[0], 0.25, 1e-5);
    require_close_abs(out[3], 0.0, 1e-5);
    require_close_abs(out[4], 0.0, 1e-5);
    require_close_abs(out[5], 0.5, 1e-5);
    require_close_abs(out[6], 0.2, 1e-4);
    for (int i = 0; i < kFrames; ++i) {
      CHECK(out[size_t(i)] >= 0.0f);
      CHECK(out[size_t(i)] < 1.0f);
    }
  }

  SUBCASE("high <= low outputs low for both Stop and Wrap") {
    const LaneSignals in = sine_lanes(1, kFrames, 2.0, sr, 50.0);
    for (int lim : {0, 1}) {
      for (float hi : {3.5f, 1.0f, -5.0f}) {
        const RigResult r = run_accumulate(ids, in, const_lanes(1, kFrames, 0.0f),
                                           const_lanes(1, kFrames, 0.0f),
                                           const_lanes(1, kFrames, float(lim)),
                                           const_lanes(1, kFrames, 3.5f),
                                           const_lanes(1, kFrames, hi), 1, kBlock, sr);
        for (int i = 0; i < kFrames; ++i) {
          CAPTURE(lim);
          CAPTURE(hi);
          CAPTURE(i);
          CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(3.5f));
        }
      }
    }
  }
}

TEST_CASE("accumulate: 10 minutes at 48 kHz with input 0.01 drifts less than 0.1 percent") {
  const Ids ids;
  const float pos = run_10min_sum(ids, 0.01f, 0.0f, 0.0f, 100.0f);
  require_close_rel(pos, 6.0, 0.001, 0.0);

  const float neg = run_10min_sum(ids, -0.01f, 10.0f, -100.0f, 100.0f);
  require_close_abs(neg, 4.0, 0.006);
}

TEST_CASE("accumulate: Rate computes (in[n] - in[n-1]) * rate, 0 on first frame, ignores limits and Reset") {
  const Ids ids;
  constexpr int kFrames = 64;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i) in[0][size_t(i)] = float(i) * 0.001f;
  in[0][20] = 0.0f;
  in[0][21] = 0.0f;
  in[0][40] = 100.0f;
  LaneSignals reset = const_lanes(1, kFrames, 0.0f);
  reset[0][10] = 1.0f;
  reset[0][30] = 1.0f;
  const RigResult ra = run_accumulate(ids, in, reset, const_lanes(1, kFrames, 1.0f),
                                      const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, -2.0f),
                                      const_lanes(1, kFrames, 2.0f), 1);
  const RigResult rb = run_accumulate(ids, in, const_lanes(1, kFrames, 0.0f),
                                      const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 1.0f),
                                      const_lanes(1, kFrames, 50.0f), const_lanes(1, kFrames, 10.0f), 1);
  require_bit_exact_all(ra, rb);
  const auto& out = ra.outlets[size_t(ids.out)][0];
  CHECK(out[0] == 0.0f);
  require_close_abs(out[1], 48.0, 1e-2);
  require_close_abs(out[10], 48.0, 1e-2);
  CHECK(out[21] == 0.0f);
  CHECK(out[40] == 1.0e6f);
}

TEST_CASE("accumulate: audio-rate movement of low and high matches reference") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = sine_lanes(1, kFrames, 440.0, kSr, 200.0);
  const LaneSignals reset = const_lanes(1, kFrames, 0.0f);
  const LaneSignals low = sweep_lanes(1, kFrames, -4.0f, 1.0f);
  const LaneSignals high = sweep_lanes(1, kFrames, 0.0f, 5.0f);
  for (int lim : {0, 1}) {
    const RigResult r = run_accumulate(ids, in, reset, const_lanes(1, kFrames, 0.0f),
                                       const_lanes(1, kFrames, float(lim)), low, high, 1);
    const std::vector<double> exp = ref_accumulate(0, lim, in[0], reset[0], low[0], high[0], kSr);
    require_finite_bounded(r, 10.0);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(lim);
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], exp[size_t(i)], 1e-3);
    }
  }
}

TEST_CASE("accumulate: bad samples on both Inlets stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m : {0, 1}) {
    for (int which = 0; which < 2; ++which) {
      for (float bad : bad_inlet_values()) {
        LaneSignals in = const_lanes(1, kFrames, 2.0f);
        LaneSignals reset = const_lanes(1, kFrames, 0.0f);
        for (int i = 0; i < 16; ++i) {
          if (which == 0)
            in[0][size_t(i)] = bad;
          else
            reset[0][size_t(i)] = bad;
        }
        reset[0][32] = 1.0f;
        const RigResult r = run_accumulate(ids, in, reset, const_lanes(1, kFrames, float(m)),
                                           const_lanes(1, kFrames, 0.0f),
                                           const_lanes(1, kFrames, 0.0f),
                                           const_lanes(1, kFrames, 10.0f), 1);
        require_finite_bounded(r);
        const auto& out = r.outlets[size_t(ids.out)][0];
        if (m == 0) {
          require_close_abs(out[32], 2.0 / double(kSr), 1e-6);
          require_close_abs(out[48], 17.0 * 2.0 / double(kSr), 1e-5);
        } else {
          CHECK(out[20] == 0.0f);
          CHECK(out[48] == 0.0f);
        }
      }
    }
  }
}

TEST_CASE("accumulate: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -200.0f, 200.0f, 7101);
    const LaneSignals reset = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 7102);
    const LaneSignals low = random_lane_signals(lanes, kFrames, -10.0f, 2.0f, 7103);
    const LaneSignals high = random_lane_signals(lanes, kFrames, -2.0f, 10.0f, 7104);
    std::vector<float> models(size_t(lanes), 0.0f);
    std::vector<float> limits(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) {
      models[size_t(l)] = float(l % 2);
      limits[size_t(l)] = float((l / 2) % 2);
    }
    const RigResult rs = run_accumulate<AccumulateScalar>(
        ids, in, reset, const_per_lane(models, kFrames), const_per_lane(limits, kFrames), low, high,
        lanes);
    const RigResult rv = run_accumulate<Accumulate>(
        ids, in, reset, const_per_lane(models, kFrames), const_per_lane(limits, kFrames), low, high,
        lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("accumulate: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -100.0f, 100.0f, 7201);
  const LaneSignals reset = random_lane_signals(4, kFrames, 0.0f, 1.0f, 7202);
  const LaneSignals low = random_lane_signals(4, kFrames, -5.0f, 1.0f, 7203);
  const LaneSignals high = random_lane_signals(4, kFrames, -1.0f, 5.0f, 7204);
  const LaneSignals model = const_per_lane({0, 0, 1, 1}, kFrames);
  const LaneSignals limit = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_accumulate(ids, in, reset, model, limit, low, high, 4, 1);
  const RigResult r64 = run_accumulate(ids, in, reset, model, limit, low, high, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("accumulate: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Accumulate>();
}

TEST_CASE("accumulate: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Accumulate>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 120.0, kSr, 2.0));
  rig.set_inlet(ids.reset, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.limit, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.low, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.high, const_lanes(16, kFrames, 1.0f));
  check_bench_budget(rig, 1.0, "accumulate");
}
