// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "block_checks.h"
#include "gate_length/gate_length.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::gate_length_block::GateLength;
using pmo::gate_length_block::GateLengthScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<GateLength>("in");
  int out = find_outlet<GateLength>("out");
  int end = find_outlet<GateLength>("end");
  int model = find_param<GateLength>("model");
  int length = find_param<GateLength>("length");
};

int pulse_len(float sr) {
  const int n = int(std::floor(double(sr) * 0.001 + 0.5));
  return n > 1 ? n : 1;
}

int round_half_up(double x) { return int(std::floor(x + 0.5)); }

void check_binary_all(const RigResult& r) {
  for (size_t o = 0; o < r.outlets.size(); ++o) {
    for (size_t l = 0; l < r.outlets[o].size(); ++l) {
      require_clean(r.outlets[o][l]);
      for (size_t i = 0; i < r.outlets[o][l].size(); ++i) {
        const float v = r.outlets[o][l][i];
        const bool ok = pmot::bits(v) == pmot::bits(0.0f) || pmot::bits(v) == pmot::bits(1.0f);
        CAPTURE(o);
        CAPTURE(l);
        CAPTURE(i);
        CHECK(ok);
      }
    }
  }
}

template <class M = GateLength>
RigResult run_gate_length(const Ids& ids, const LaneSignals& in, const LaneSignals& model,
                          const LaneSignals& length, int lanes, int block = kBlock,
                          float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 307});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  rig.set_param(ids.length, length);
  return rig.run(int(in[0].size()));
}

void ref_gate_length(int model, const std::vector<float>& raw_in, const std::vector<float>& len_p,
                     float sr, std::vector<float>& exp_out, std::vector<float>& exp_end) {
  const size_t n = raw_in.size();
  exp_out.assign(n, 0.0f);
  exp_end.assign(n, 0.0f);
  const int plen = pulse_len(sr);
  bool was_in = false;
  bool was_out = false;
  bool active = false;
  int elapsed = 0;
  int rem_end = 0;

  for (size_t i = 0; i < n; ++i) {
    const bool high = finite_ref_f(raw_in[i]) > 0.5f;
    const bool rise = high && !was_in;
    const bool fall = !high && was_in;
    was_in = high;

    const int target = round_half_up(double(len_p[i]) * double(sr));
    bool out_high = false;
    if (model == 0) {
      if (rise) {
        active = true;
        elapsed = 0;
      }
      if (active) {
        if (elapsed < target) {
          out_high = true;
          ++elapsed;
        } else {
          active = false;
        }
      }
    } else if (model == 1) {
      if (high) {
        active = false;
        elapsed = 0;
        out_high = true;
      } else {
        if (fall) {
          active = true;
          elapsed = 0;
        }
        if (active) {
          if (elapsed < target) {
            out_high = true;
            ++elapsed;
          } else {
            active = false;
          }
        }
      }
    } else {
      if (rise) {
        active = true;
        elapsed = 0;
      }
      if (!high) {
        active = false;
      } else if (active) {
        if (elapsed < target) {
          out_high = true;
          ++elapsed;
        } else {
          active = false;
        }
      }
    }

    const bool out_fall = !out_high && was_out;
    was_out = out_high;
    if (out_fall) rem_end = plen;
    exp_out[i] = out_high ? 1.0f : 0.0f;
    exp_end[i] = rem_end > 0 ? 1.0f : 0.0f;
    if (rem_end > 0) --rem_end;
  }
}

}

TEST_CASE("gate_length: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(GateLength::info.type) == "gate_length");
  CHECK(std::string(GateLength::info.group) == "Clock");
  CHECK(GateLength::info.inlets.size() == 1);
  CHECK(GateLength::info.outlets.size() == 2);
  CHECK(GateLength::info.params.size() == 2);
  CHECK(std::string(GateLength::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(GateLength::info.outlets[size_t(ids.out)].label) == "Out");
  CHECK(std::string(GateLength::info.outlets[size_t(ids.end)].label) == "End");

  const auto& model = GateLength::info.params[size_t(ids.model)];
  check_choice_options(model, {"Fixed", "Extend", "Limit"});
  CHECK(model.def == 0.0f);

  const auto& len = GateLength::info.params[size_t(ids.length)];
  CHECK(std::string(len.label) == "Length");
  CHECK(len.min == doctest::Approx(0.001));
  CHECK(len.max == 10.0f);
  CHECK(len.def == doctest::Approx(0.1));
  CHECK(len.unit == pmo::Unit::Seconds);
  CHECK(len.curve == pmo::Curve::logarithmic());
}

TEST_CASE("gate_length: Fixed, Extend and Limit match exact frame counts and end pulse") {
  const Ids ids;
  constexpr float kTestSr = 1000.0f;
  constexpr int kFrames = 128;

  SUBCASE("Fixed ignores fall, retriggers without gap, pulses End when falling") {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    in[0][10] = 1.0f;
    in[0][15] = 1.0f;
    in[0][50] = 1.0f;
    in[0][51] = 1.0f;
    const RigResult r = run_gate_length(ids, in, const_lanes(1, kFrames, 0.0f),
                                        const_lanes(1, kFrames, 0.01f), 1, kBlock, kTestSr);
    check_binary_all(r);
    std::vector<float> eo, ee;
    ref_gate_length(0, in[0], const_lanes(1, kFrames, 0.01f)[0], kTestSr, eo, ee);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(eo[size_t(i)]));
      CHECK(pmot::bits(r.outlets[size_t(ids.end)][0][size_t(i)]) == pmot::bits(ee[size_t(i)]));
    }
  }

  SUBCASE("Extend holds while In is high and for Length after fall") {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 10; i < 25; ++i) in[0][size_t(i)] = 1.0f;
    for (int i = 30; i < 35; ++i) in[0][size_t(i)] = 1.0f;
    const RigResult r = run_gate_length(ids, in, const_lanes(1, kFrames, 1.0f),
                                        const_lanes(1, kFrames, 0.01f), 1, kBlock, kTestSr);
    check_binary_all(r);
    std::vector<float> eo, ee;
    ref_gate_length(1, in[0], const_lanes(1, kFrames, 0.01f)[0], kTestSr, eo, ee);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(eo[size_t(i)]));
      CHECK(pmot::bits(r.outlets[size_t(ids.end)][0][size_t(i)]) == pmot::bits(ee[size_t(i)]));
    }
  }

  SUBCASE("Limit cuts long gates short and passes shorter gates unchanged") {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 10; i < 50; ++i) in[0][size_t(i)] = 1.0f;
    for (int i = 70; i < 75; ++i) in[0][size_t(i)] = 1.0f;
    const RigResult r = run_gate_length(ids, in, const_lanes(1, kFrames, 2.0f),
                                        const_lanes(1, kFrames, 0.01f), 1, kBlock, kTestSr);
    check_binary_all(r);
    std::vector<float> eo, ee;
    ref_gate_length(2, in[0], const_lanes(1, kFrames, 0.01f)[0], kTestSr, eo, ee);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(eo[size_t(i)]));
      CHECK(pmot::bits(r.outlets[size_t(ids.end)][0][size_t(i)]) == pmot::bits(ee[size_t(i)]));
    }
  }

  SUBCASE("end pulse at 48 kHz lasts 1 ms") {
    const int plen = pulse_len(kSr);
    LaneSignals in = const_lanes(1, 512, 0.0f);
    in[0][10] = 1.0f;
    const RigResult r = run_gate_length(ids, in, const_lanes(1, 512, 0.0f),
                                        const_lanes(1, 512, 0.001f), 1, kBlock, kSr);
    const auto& out = r.outlets[size_t(ids.out)][0];
    const auto& end = r.outlets[size_t(ids.end)][0];
    CHECK(out[10] == 1.0f);
    CHECK(out[57] == 1.0f);
    CHECK(out[58] == 0.0f);
    CHECK(end[57] == 0.0f);
    CHECK(end[58] == 1.0f);
    CHECK(end[size_t(58 + plen - 1)] == 1.0f);
    CHECK(end[size_t(58 + plen)] == 0.0f);
  }
}

TEST_CASE("gate_length: Length just below a half frame gives zero frames with shared rounding") {
  const Ids ids;
  constexpr float kTestSr = 256.0f;
  constexpr int kFrames = 64;
  const float length = std::nextafter(1.0f / 512.0f, 0.0f);
  LaneSignals in = const_lanes(1, kFrames, 0.0f);
  for (int i = 4; i < 20; ++i) in[0][size_t(i)] = 1.0f;
  const LaneSignals len = const_lanes(1, kFrames, length);
  const LaneSignals model = const_lanes(1, kFrames, 0.0f);
  const RigResult rs = run_gate_length<GateLengthScalar>(ids, in, model, len, 1, kBlock, kTestSr);
  const RigResult rv = run_gate_length(ids, in, model, len, 1, kBlock, kTestSr);
  require_bit_exact_all(rs, rv);
  for (int i = 0; i < kFrames; ++i) {
    CAPTURE(i);
    CHECK(pmot::bits(rs.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(0.0f));
    CHECK(pmot::bits(rs.outlets[size_t(ids.end)][0][size_t(i)]) == pmot::bits(0.0f));
  }
}

TEST_CASE("gate_length: audio-rate movement of Length cuts and extends active gates") {
  const Ids ids;
  constexpr int kFrames = 512;
  LaneSignals in = const_lanes(1, kFrames, 0.0f);
  for (int i = 10; i < 40; ++i) in[0][size_t(i)] = 1.0f;
  for (int i = 200; i < 450; ++i) in[0][size_t(i)] = 1.0f;
  const LaneSignals len = sweep_lanes(1, kFrames, 0.001f, 0.004f);
  for (int m = 0; m < 3; ++m) {
    const RigResult r = run_gate_length(ids, in, const_lanes(1, kFrames, float(m)), len, 1);
    check_binary_all(r);
    std::vector<float> eo, ee;
    ref_gate_length(m, in[0], len[0], kSr, eo, ee);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(eo[size_t(i)]));
      CHECK(pmot::bits(r.outlets[size_t(ids.end)][0][size_t(i)]) == pmot::bits(ee[size_t(i)]));
    }
  }
}

TEST_CASE("gate_length: bad samples on Inlet stay binary within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 512;
  for (int m = 0; m < 3; ++m) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      for (int i = 200; i < 220; ++i) in[0][size_t(i)] = 1.0f;
      const RigResult r = run_gate_length(ids, in, const_lanes(1, kFrames, float(m)),
                                          const_lanes(1, kFrames, 0.001f), 1);
      require_finite_bounded(r, 1.0);
      check_binary_all(r);
      CHECK(r.outlets[size_t(ids.out)][0][199] == 0.0f);
      CHECK(r.outlets[size_t(ids.out)][0][200] == 1.0f);
    }
  }
}

TEST_CASE("gate_length: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes across block sizes") {
  const Ids ids;
  constexpr int kFrames = 512;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 6101);
    const LaneSignals len = random_lane_signals(lanes, kFrames, 0.001f, 0.05f, 6102);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 3);
    for (int block : {1, 2, 4, 8, 16, 32, 64}) {
      CAPTURE(lanes);
      CAPTURE(block);
      const RigResult rs = run_gate_length<GateLengthScalar>(
          ids, in, const_per_lane(models, kFrames), len, lanes, block);
      const RigResult rv =
          run_gate_length<GateLength>(ids, in, const_per_lane(models, kFrames), len, lanes, block);
      require_bit_exact_all(rs, rv);
    }
  }
}

TEST_CASE("gate_length: every block size from 1 to 64 gives bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(3, kFrames, 0.0f, 1.0f, 6201);
  const LaneSignals len = random_lane_signals(3, kFrames, 0.001f, 0.05f, 6202);
  const LaneSignals model = const_per_lane({0, 1, 2}, kFrames);
  const RigResult r64 = run_gate_length(ids, in, model, len, 3, 64);
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const RigResult r = run_gate_length(ids, in, model, len, 3, block);
    require_bit_exact_all(r64, r);
  }
}

TEST_CASE("gate_length: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<GateLength>();
}

TEST_CASE("gate_length: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<GateLength>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 50.0, kSr, 1.0));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.length, const_lanes(16, kFrames, 0.01f));
  check_bench_budget(rig, 1.0, "gate_length");
}
