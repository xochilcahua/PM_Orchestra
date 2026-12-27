// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "block_checks.h"
#include "counter/counter.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::counter_block::Counter;
using pmo::counter_block::CounterScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int up = find_inlet<Counter>("up");
  int down = find_inlet<Counter>("down");
  int reset = find_inlet<Counter>("reset");
  int out = find_outlet<Counter>("out");
  int wrap = find_outlet<Counter>("wrap");
  int length = find_param<Counter>("length");
  int step = find_param<Counter>("step");
  int limit = find_param<Counter>("limit");
};

int pulse_len(float sr) {
  const int n = int(std::floor(double(sr) * 0.001 + 0.5));
  return n > 1 ? n : 1;
}

int round_reference(double x) { return int(std::floor(x + 0.5)); }

template <class M = Counter>
RigResult run_counter(const Ids& ids, const LaneSignals& up, const LaneSignals& down,
                      const LaneSignals& reset, const LaneSignals& length,
                      const LaneSignals& step, const LaneSignals& limit, int lanes,
                      int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 304});
  rig.set_inlet(ids.up, up);
  rig.set_inlet(ids.down, down);
  rig.set_inlet(ids.reset, reset);
  rig.set_param(ids.length, length);
  rig.set_param(ids.step, step);
  rig.set_param(ids.limit, limit);
  return rig.run(int(up[0].size()));
}

void ref_counter(const std::vector<float>& raw_up, const std::vector<float>& raw_down,
                 const std::vector<float>& raw_reset, const std::vector<float>& length_p,
                 const std::vector<float>& step_p, int limit, float sr,
                 std::vector<float>& exp_out, std::vector<float>& exp_wrap) {
  const size_t n = raw_up.size();
  exp_out.assign(n, 0.0f);
  exp_wrap.assign(n, 0.0f);
  const int plen = pulse_len(sr);
  int count = 0;
  int rem_wrap = 0;
  bool wu = false, wd = false, wr = false;
  for (size_t i = 0; i < n; ++i) {
    const bool hu = finite_ref_f(raw_up[i]) > 0.5f;
    const bool hd = finite_ref_f(raw_down[i]) > 0.5f;
    const bool hr = finite_ref_f(raw_reset[i]) > 0.5f;
    const bool ru = hu && !wu;
    const bool rd = hd && !wd;
    const bool rr = hr && !wr;
    wu = hu;
    wd = hd;
    wr = hr;

    int len = round_reference(double(length_p[i]));
    if (len < 1) len = 1;
    if (count >= len) count %= len;

    bool wrapped = false;
    if (rr) {
      count = 0;
    } else if (ru && !rd) {
      if (count + 1 >= len) {
        count = (limit == 0) ? 0 : (len - 1);
        wrapped = true;
      } else {
        ++count;
      }
    } else if (rd && !ru) {
      if (count - 1 < 0) {
        count = (limit == 0) ? (len - 1) : 0;
        wrapped = true;
      } else {
        --count;
      }
    }

    if (wrapped) rem_wrap = plen;
    exp_out[i] = finite_ref_f(float(double(count) * double(step_p[i])));
    exp_wrap[i] = rem_wrap > 0 ? 1.0f : 0.0f;
    if (rem_wrap > 0) --rem_wrap;
  }
}

}

TEST_CASE("counter: ports, group, Parameter ranges, defaults and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Counter::info.type) == "counter");
  CHECK(std::string(Counter::info.group) == "Clock");
  CHECK(Counter::info.inlets.size() == 3);
  CHECK(Counter::info.outlets.size() == 2);
  CHECK(Counter::info.params.size() == 3);
  CHECK(std::string(Counter::info.inlets[size_t(ids.up)].label) == "Up");
  CHECK(std::string(Counter::info.inlets[size_t(ids.down)].label) == "Down");
  CHECK(std::string(Counter::info.inlets[size_t(ids.reset)].label) == "Reset");
  CHECK(std::string(Counter::info.outlets[size_t(ids.out)].label) == "Count");
  CHECK(std::string(Counter::info.outlets[size_t(ids.wrap)].label) == "Wrap");

  const auto& length = Counter::info.params[size_t(ids.length)];
  CHECK(std::string(length.label) == "Length");
  CHECK(length.min == 1.0f);
  CHECK(length.max == 128.0f);
  CHECK(length.def == 8.0f);

  const auto& step = Counter::info.params[size_t(ids.step)];
  CHECK(std::string(step.label) == "Step");
  CHECK(step.min == -24.0f);
  CHECK(step.max == 24.0f);
  CHECK(step.def == 1.0f);

  const auto& limit = Counter::info.params[size_t(ids.limit)];
  check_choice_options(limit, {"Wrap", "Stop"});
  CHECK(std::string(limit.label) == "At the End");
  CHECK(limit.def == 0.0f);
}

TEST_CASE("counter: Wrap and Stop in both directions, cancel, Reset wins and shrink modulo") {
  const Ids ids;
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 64;

  SUBCASE("Wrap mode wraps both ways, cancels simultaneous up+down and Reset wins") {
    LaneSignals up = const_lanes(1, kFrames, 0.0f);
    LaneSignals dn = const_lanes(1, kFrames, 0.0f);
    LaneSignals rs = const_lanes(1, kFrames, 0.0f);
    dn[0][2] = 1.0f;
    up[0][4] = 1.0f;
    up[0][6] = 1.0f;
    dn[0][6] = 1.0f;
    up[0][8] = 1.0f;
    rs[0][8] = 1.0f;
    dn[0][10] = 1.0f;
    up[0][12] = 1.0f;
    up[0][14] = 1.0f;
    up[0][16] = 1.0f;
    up[0][18] = 1.0f;
    const RigResult r = run_counter(ids, up, dn, rs, const_lanes(1, kFrames, 4.0f),
                                    const_lanes(1, kFrames, -2.5f), const_lanes(1, kFrames, 0.0f),
                                    1, kBlock, kTestSr);
    std::vector<float> eo, ew;
    ref_counter(up[0], dn[0], rs[0], const_lanes(1, kFrames, 4.0f)[0],
                const_lanes(1, kFrames, -2.5f)[0], 0, kTestSr, eo, ew);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(eo[size_t(i)]));
      CHECK(pmot::bits(r.outlets[size_t(ids.wrap)][0][size_t(i)]) == pmot::bits(ew[size_t(i)]));
    }
  }

  SUBCASE("Stop mode clamps and pulses Wrap at every Rise that would leave range") {
    LaneSignals up = const_lanes(1, kFrames, 0.0f);
    LaneSignals dn = const_lanes(1, kFrames, 0.0f);
    LaneSignals rs = const_lanes(1, kFrames, 0.0f);
    dn[0][2] = 1.0f;
    up[0][4] = 1.0f;
    up[0][6] = 1.0f;
    up[0][8] = 1.0f;
    up[0][10] = 1.0f;
    up[0][12] = 1.0f;
    const RigResult r = run_counter(ids, up, dn, rs, const_lanes(1, kFrames, 3.0f),
                                    const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 1.0f),
                                    1, kBlock, kTestSr);
    std::vector<float> eo, ew;
    ref_counter(up[0], dn[0], rs[0], const_lanes(1, kFrames, 3.0f)[0],
                const_lanes(1, kFrames, 1.0f)[0], 1, kTestSr, eo, ew);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(eo[size_t(i)]));
      CHECK(pmot::bits(r.outlets[size_t(ids.wrap)][0][size_t(i)]) == pmot::bits(ew[size_t(i)]));
    }
  }

  SUBCASE("shrinking Length applies count mod length without Wrap pulse") {
    LaneSignals up = const_lanes(1, kFrames, 0.0f);
    for (int k = 0; k < 5; ++k) up[0][size_t(k * 2)] = 1.0f;
    LaneSignals len = const_lanes(1, kFrames, 8.0f);
    for (int i = 20; i < kFrames; ++i) len[0][size_t(i)] = 3.0f;
    const RigResult r = run_counter(ids, up, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 0.0f), len,
                                    const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 0.0f),
                                    1, kBlock, kTestSr);
    CHECK(r.outlets[size_t(ids.out)][0][19] == 5.0f);
    CHECK(r.outlets[size_t(ids.out)][0][20] == 2.0f);
    CHECK(r.outlets[size_t(ids.wrap)][0][20] == 0.0f);
  }

  SUBCASE("Length 1 stays 0 and pulses Wrap on Up or Down, not on cancel") {
    LaneSignals up = const_lanes(1, kFrames, 0.0f);
    LaneSignals dn = const_lanes(1, kFrames, 0.0f);
    up[0][2] = 1.0f;
    dn[0][6] = 1.0f;
    up[0][10] = 1.0f;
    dn[0][10] = 1.0f;
    for (int lim : {0, 1}) {
      const RigResult r = run_counter(ids, up, dn, const_lanes(1, kFrames, 0.0f),
                                      const_lanes(1, kFrames, 1.0f),
                                      const_lanes(1, kFrames, 7.0f),
                                      const_lanes(1, kFrames, float(lim)), 1, kBlock, kTestSr);
      CHECK(r.outlets[size_t(ids.out)][0][2] == 0.0f);
      CHECK(r.outlets[size_t(ids.wrap)][0][2] == 1.0f);
      CHECK(r.outlets[size_t(ids.wrap)][0][6] == 1.0f);
      CHECK(r.outlets[size_t(ids.wrap)][0][10] == 0.0f);
    }
  }
}

TEST_CASE("counter: audio-rate movement of Length and Step matches reference") {
  const Ids ids;
  constexpr int kFrames = 256;
  LaneSignals up(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals dn(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals rs(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; i += 8) up[0][size_t(i)] = 1.0f;
  for (int i = 4; i < kFrames; i += 16) dn[0][size_t(i)] = 1.0f;
  rs[0][128] = 1.0f;
  const LaneSignals len = sweep_lanes(1, kFrames, 1.5f, 16.0f);
  const LaneSignals step = sweep_lanes(1, kFrames, -12.0f, 12.0f);
  for (int lim : {0, 1}) {
    const RigResult r = run_counter(ids, up, dn, rs, len, step,
                                    const_lanes(1, kFrames, float(lim)), 1);
    std::vector<float> eo, ew;
    ref_counter(up[0], dn[0], rs[0], len[0], step[0], lim, kSr, eo, ew);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(lim);
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], eo[size_t(i)], 1e-4);
      CHECK(pmot::bits(r.outlets[size_t(ids.wrap)][0][size_t(i)]) == pmot::bits(ew[size_t(i)]));
    }
  }
}

TEST_CASE("counter: bad samples on all three Inlets stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (int which = 0; which < 3; ++which) {
    for (float bad : bad_inlet_values()) {
      LaneSignals up = const_lanes(1, kFrames, 0.0f);
      LaneSignals dn = const_lanes(1, kFrames, 0.0f);
      LaneSignals rs = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) {
        if (which == 0) up[0][size_t(i)] = bad;
        else if (which == 1) dn[0][size_t(i)] = bad;
        else rs[0][size_t(i)] = bad;
      }
      rs[0][100] = 1.0f;
      up[0][102] = 1.0f;
      up[0][104] = 1.0f;
      const RigResult r = run_counter(ids, up, dn, rs, const_lanes(1, kFrames, 8.0f),
                                      const_lanes(1, kFrames, 2.0f), const_lanes(1, kFrames, 0.0f),
                                      1);
      require_finite_bounded(r, 1.0e6);
      CHECK(r.outlets[size_t(ids.out)][0][100] == 0.0f);
      CHECK(r.outlets[size_t(ids.out)][0][102] == 2.0f);
      CHECK(r.outlets[size_t(ids.out)][0][104] == 4.0f);
    }
  }
}

TEST_CASE("counter: Length rounds half upward in scalar and SIMD") {
  const Ids ids;
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 64;
  LaneSignals up = const_lanes(1, kFrames, 0.0f);
  for (int i = 2; i < 20; i += 2) up[0][size_t(i)] = 1.0f;
  const LaneSignals down = const_lanes(1, kFrames, 0.0f);
  const LaneSignals reset = const_lanes(1, kFrames, 0.0f);
  const LaneSignals step = const_lanes(1, kFrames, 1.0f);
  const LaneSignals limit = const_lanes(1, kFrames, 0.0f);
  for (float raw : {3.49f, 3.5f, 4.5f}) {
    CAPTURE(raw);
    const int length = int(pmo::dsp::round_half_up(raw));
    const RigResult scalar = run_counter<CounterScalar>(
        ids, up, down, reset, const_lanes(1, kFrames, raw), step, limit, 1, kBlock, kTestSr);
    const RigResult simd = run_counter<Counter>(
        ids, up, down, reset, const_lanes(1, kFrames, raw), step, limit, 1, kBlock, kTestSr);
    require_bit_exact_all(scalar, simd);
    for (int r = 0; r < 8; ++r) {
      const size_t frame = size_t(2 + r * 2);
      CAPTURE(frame);
      CHECK(scalar.outlets[size_t(ids.out)][0][frame] == float((r + 1) % length));
      CHECK(scalar.outlets[size_t(ids.wrap)][0][frame] == ((r + 1) % length == 0 ? 1.0f : 0.0f));
    }
  }
}

TEST_CASE("counter: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals up = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5501);
    const LaneSignals dn = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5502);
    const LaneSignals rs = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5503);
    const LaneSignals len = random_lane_signals(lanes, kFrames, 1.0f, 32.0f, 5504);
    const LaneSignals step = random_lane_signals(lanes, kFrames, -24.0f, 24.0f, 5505);
    std::vector<float> lims(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) lims[size_t(l)] = float(l % 2);
    const RigResult rs_out = run_counter<CounterScalar>(ids, up, dn, rs, len, step,
                                                        const_per_lane(lims, kFrames), lanes);
    const RigResult rv_out = run_counter<Counter>(ids, up, dn, rs, len, step,
                                                  const_per_lane(lims, kFrames), lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs_out, rv_out);
  }
}

TEST_CASE("counter: block sizes 1 to 64 give bit-identical scalar and SIMD output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals up = random_lane_signals(4, kFrames, 0.0f, 1.0f, 5601);
  const LaneSignals dn = random_lane_signals(4, kFrames, 0.0f, 1.0f, 5602);
  const LaneSignals rs = random_lane_signals(4, kFrames, 0.0f, 1.0f, 5603);
  const LaneSignals len = random_lane_signals(4, kFrames, 1.0f, 16.0f, 5604);
  const LaneSignals step = random_lane_signals(4, kFrames, -12.0f, 12.0f, 5605);
  const LaneSignals lim = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult ref_scalar =
      run_counter<CounterScalar>(ids, up, dn, rs, len, step, lim, 4, 64);
  const RigResult ref_simd = run_counter<Counter>(ids, up, dn, rs, len, step, lim, 4, 64);
  require_bit_exact_all(ref_scalar, ref_simd);
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const RigResult scalar = run_counter<CounterScalar>(ids, up, dn, rs, len, step, lim, 4, block);
    const RigResult simd = run_counter<Counter>(ids, up, dn, rs, len, step, lim, 4, block);
    require_bit_exact_all(ref_scalar, scalar);
    require_bit_exact_all(ref_simd, simd);
  }
}

TEST_CASE("counter: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Counter>();
}

TEST_CASE("counter: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  LaneSignals up(16, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 16; ++l)
    for (int i = 0; i < kFrames; i += 480) up[size_t(l)][size_t(i)] = 1.0f;
  ModuleRig rig = ModuleRig::of<Counter>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.up, up);
  rig.set_inlet(ids.down, const_lanes(16, kFrames, 0.0f));
  rig.set_inlet(ids.reset, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.length, const_lanes(16, kFrames, 8.0f));
  rig.set_param(ids.step, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.limit, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "counter");
}
