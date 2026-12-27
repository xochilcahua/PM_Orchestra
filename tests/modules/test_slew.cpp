// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <memory>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "slew/slew.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::slew::Slew;
using pmo::slew::SlewScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Slew>("in");
  int out = find_outlet<Slew>("out");
  int model = find_param<Slew>("model");
  int rise = find_param<Slew>("rise");
  int fall = find_param<Slew>("fall");
};

template <class M = Slew>
RigResult run_slew(const Ids& ids, const LaneSignals& in, const LaneSignals& model,
                   const LaneSignals& rise, const LaneSignals& fall, int lanes,
                   int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 55});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  rig.set_param(ids.rise, rise);
  rig.set_param(ids.fall, fall);
  return rig.run(int(in[0].size()));
}

struct LongRunResult {
  int64_t first_exact_frame = -1;
  float value_at_10s = 0.0f;
  float value_at_30s = 0.0f;
  float final_value = 0.0f;
};

LongRunResult run_192k_step(const Ids& ids, int model, float start_val, float target_val,
                            int64_t total_frames) {
  constexpr float kHighSr = 192000.0f;
  constexpr int kBlk = 64;
  constexpr float kTime = 10.0f;
  const auto entry = pmo::entry_of<Slew>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kHighSr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> in_buf(kBlk, pmo::f4(target_val));
  std::vector<pmo::f4> model_buf(kBlk, pmo::f4(float(model)));
  std::vector<pmo::f4> rise_buf(kBlk, pmo::f4(kTime));
  std::vector<pmo::f4> fall_buf(kBlk, pmo::f4(kTime));
  std::vector<pmo::f4> out_buf(kBlk, pmo::f4(0.0f));

  const int n_in = int(Slew::info.inlets.size());
  const int n_param = int(Slew::info.params.size());
  const int n_out = int(Slew::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(size_t(n_in), in_buf.data());
  std::vector<const pmo::f4*> param_ptrs(size_t(n_param), nullptr);
  param_ptrs[size_t(ids.model)] = model_buf.data();
  param_ptrs[size_t(ids.rise)] = rise_buf.data();
  param_ptrs[size_t(ids.fall)] = fall_buf.data();
  std::vector<pmo::f4*> out_ptrs(size_t(n_out), out_buf.data());
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) connected[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(size_t(n_param), pmo::kAllLanes);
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

  in_buf[0] = pmo::f4(start_val);
  steady[size_t(ids.model)] = 0;
  steady[size_t(ids.rise)] = 0;
  steady[size_t(ids.fall)] = 0;
  inst->process(0, 1, sig);
  REQUIRE(out_buf[0][0] == start_val);
  in_buf[0] = pmo::f4(target_val);
  steady[size_t(ids.model)] = pmo::kAllLanes;
  steady[size_t(ids.rise)] = pmo::kAllLanes;
  steady[size_t(ids.fall)] = pmo::kAllLanes;

  LongRunResult res;
  int64_t frame = kBlk;
  while (frame <= total_frames) {
    inst->process(0, 1, sig);
    for (int i = 0; i < kBlk; ++i) {
      const float v = out_buf[size_t(i)][0];
      const int64_t gf = frame + i;
      if (res.first_exact_frame < 0 && v == target_val) res.first_exact_frame = gf;
      if (gf == 1920000) res.value_at_10s = v;
      if (gf == 5760000) res.value_at_30s = v;
      res.final_value = v;
    }
    frame += kBlk;
  }
  return res;
}

}

TEST_CASE("slew: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Slew::info.type) == "slew");
  CHECK(std::string(Slew::info.group) == "Modulation");
  CHECK(Slew::info.inlets.size() == 1);
  CHECK(Slew::info.outlets.size() == 1);
  CHECK(Slew::info.params.size() == 3);
  CHECK(std::string(Slew::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Slew::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Slew::info.params[size_t(ids.model)];
  check_choice_options(model, {"Linear", "Smooth"});
  CHECK(model.def == 0.0f);

  for (int p : {ids.rise, ids.fall}) {
    const auto& pi = Slew::info.params[size_t(p)];
    CHECK(pi.min == 0.0f);
    CHECK(pi.max == 10.0f);
    CHECK(pi.def == 0.1f);
    CHECK(pi.unit == pmo::Unit::Seconds);
    CHECK(pi.curve == pmo::Curve::middle(0.3f));
  }
}

TEST_CASE("slew: first frame after reset jumps to input without gliding") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m : {0, 1}) {
    for (float start : {-42.5f, 0.0f, 90.0f}) {
      const LaneSignals in = const_lanes(1, kFrames, start);
      const RigResult r = run_slew(ids, in, const_lanes(1, kFrames, float(m)),
                                   const_lanes(1, kFrames, 10.0f), const_lanes(1, kFrames, 10.0f), 1);
      for (int i = 0; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(start);
        CAPTURE(i);
        CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == start);
      }
    }
  }
}

TEST_CASE("slew: Time 0 or below one frame passes input immediately") {
  const Ids ids;
  constexpr int kFrames = 64;
  const LaneSignals in = sine_lanes(1, kFrames, 1000.0, kSr, 7.0);
  for (int m : {0, 1}) {
    for (float t : {0.0f, 0.5f / kSr}) {
      const RigResult r = run_slew(ids, in, const_lanes(1, kFrames, float(m)),
                                   const_lanes(1, kFrames, t), const_lanes(1, kFrames, t), 1);
      for (int i = 0; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(t);
        CAPTURE(i);
        CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(in[0][size_t(i)]));
      }
    }
  }
}

TEST_CASE("slew: Linear moves at 1 per Time regardless of distance and lands exactly on input") {
  const Ids ids;
  constexpr int kFrames = 4096;
  LaneSignals in = const_lanes(1, kFrames, 0.0f);
  for (int i = 1; i < kFrames; ++i) in[0][size_t(i)] = 4.0f;
  const float rise = 0.01f;
  const RigResult r = run_slew(ids, in, const_lanes(1, kFrames, 0.0f),
                               const_lanes(1, kFrames, rise), const_lanes(1, kFrames, 0.1f), 1);
  const auto& out = r.outlets[size_t(ids.out)][0];
  CHECK(out[0] == 0.0f);
  require_close_abs(out[480], 1.0, 2e-3);
  require_close_abs(out[960], 2.0, 2e-3);
  int hit = -1;
  for (int i = 1; i < kFrames; ++i) {
    if (out[size_t(i)] == 4.0f && hit < 0) hit = i;
  }
  REQUIRE(hit > 0);
  CHECK(std::fabs(double(hit) - 1920.0) <= 2.0);
  CHECK(out[size_t(kFrames - 1)] == 4.0f);
}

TEST_CASE("slew: asymmetric rise and fall times work for Linear and Smooth") {
  const Ids ids;
  constexpr int kFrames = 6400;
  LaneSignals in = const_lanes(1, kFrames, 0.0f);
  for (int i = 1; i < 3200; ++i) in[0][size_t(i)] = 1.0f;
  const RigResult rl = run_slew(ids, in, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.01f), const_lanes(1, kFrames, 0.05f), 1);
  const auto& ol = rl.outlets[size_t(ids.out)][0];
  CHECK(ol[481] == 1.0f);
  CHECK(ol[3200] > 0.99f);
  CHECK(ol[3200 + 1200] < 0.55f);
  CHECK(ol[3200 + 1200] > 0.45f);
  CHECK(ol[3200 + 2402] == 0.0f);

  const RigResult r_zero_fall = run_slew(ids, in, const_lanes(1, kFrames, 0.0f),
                                         const_lanes(1, kFrames, 0.05f), const_lanes(1, kFrames, 0.0f), 1);
  CHECK(r_zero_fall.outlets[size_t(ids.out)][0][100] < 0.1f);
  CHECK(r_zero_fall.outlets[size_t(ids.out)][0][3200] == 0.0f);

  const RigResult r_zero_rise = run_slew(ids, in, const_lanes(1, kFrames, 1.0f),
                                         const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 0.05f), 1);
  CHECK(r_zero_rise.outlets[size_t(ids.out)][0][1] == 1.0f);
  CHECK(r_zero_rise.outlets[size_t(ids.out)][0][3200] > 0.99f);
}

TEST_CASE("slew: Smooth covers 99 percent in Time and matches exp2 formula") {
  const Ids ids;
  constexpr int kFrames = 10240;
  LaneSignals in = const_lanes(1, kFrames, 0.0f);
  for (int i = 1; i < kFrames; ++i) in[0][size_t(i)] = 1.0f;
  const float rise = 0.05f;
  const int n_time = 2400;
  const RigResult r = run_slew(ids, in, const_lanes(1, kFrames, 1.0f),
                               const_lanes(1, kFrames, rise), const_lanes(1, kFrames, rise), 1);
  const auto& out = r.outlets[size_t(ids.out)][0];
  require_close_abs(out[size_t(n_time)], 0.99, 1e-4);
  require_close_abs(out[size_t(3 * n_time)], 1.0, 0.001);
}

TEST_CASE("slew: at 192 kHz, 10 s and step 90 to 100 do not stall and satisfy timing and end value") {
  const Ids ids;

  SUBCASE("Linear rising 90 to 100") {
    const LongRunResult r = run_192k_step(ids, 0, 90.0f, 100.0f, 19238400);
    require_close_abs(r.value_at_10s, 91.0, 0.005);
    REQUIRE(r.first_exact_frame > 0);
    CHECK(std::fabs(double(r.first_exact_frame) - 19200000.0) <= 19200.0);
    CHECK(r.final_value == 100.0f);
  }

  SUBCASE("Linear falling 100 to 90 moves without stalling") {
    const LongRunResult r = run_192k_step(ids, 0, 100.0f, 90.0f, 1920064);
    require_close_abs(r.value_at_10s, 99.0, 0.005);
  }

  SUBCASE("Smooth rising 90 to 100") {
    const LongRunResult r = run_192k_step(ids, 1, 90.0f, 100.0f, 5760064);
    require_close_abs(r.value_at_10s, 99.9, 0.01);
    require_close_abs(r.value_at_30s, 100.0, 0.001);
    require_close_abs(r.final_value, 100.0, 0.001);
  }

  SUBCASE("Smooth falling 100 to 90") {
    const LongRunResult r = run_192k_step(ids, 1, 100.0f, 90.0f, 5760064);
    require_close_abs(r.value_at_10s, 90.1, 0.01);
    require_close_abs(r.value_at_30s, 90.0, 0.001);
    require_close_abs(r.final_value, 90.0, 0.001);
  }
}

TEST_CASE("slew: audio-rate movement of Rise and Fall stays finite and bounded") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = sine_lanes(1, kFrames, 200.0, kSr, 2.0);
  const LaneSignals rise = sweep_lanes(1, kFrames, 0.0f, 0.05f);
  const LaneSignals fall = sweep_lanes(1, kFrames, 0.05f, 0.0f);
  for (int m : {0, 1}) {
    const RigResult r = run_slew(ids, in, const_lanes(1, kFrames, float(m)), rise, fall, 1);
    require_finite_bounded(r, 2.01);
  }
}

TEST_CASE("slew: bad samples on Inlet stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 128;
  for (int m : {0, 1}) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 3.0f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_slew(ids, in, const_lanes(1, kFrames, float(m)),
                                   const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 0.0f), 1);
      require_finite_bounded(r);
      for (int i = 16; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == 3.0f);
      }

      LaneSignals in2 = const_lanes(1, kFrames, 1.0f);
      in2[0][20] = bad;
      const RigResult r2 = run_slew(ids, in2, const_lanes(1, kFrames, float(m)),
                                    const_lanes(1, kFrames, 0.0001f), const_lanes(1, kFrames, 0.0001f), 1);
      require_finite_bounded(r2);
      require_close_abs(r2.outlets[size_t(ids.out)][0][size_t(kFrames - 1)], 1.0, 0.01);
    }
  }
}

TEST_CASE("slew: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -20.0f, 20.0f, 4101);
    const LaneSignals rise = random_lane_signals(lanes, kFrames, 0.0f, 0.1f, 4102);
    const LaneSignals fall = random_lane_signals(lanes, kFrames, 0.0f, 0.1f, 4103);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_slew<SlewScalar>(ids, in, model, rise, fall, lanes);
    const RigResult rv = run_slew<Slew>(ids, in, model, rise, fall, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("slew: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -10.0f, 10.0f, 4201);
  const LaneSignals rise = random_lane_signals(4, kFrames, 0.0f, 0.05f, 4202);
  const LaneSignals fall = random_lane_signals(4, kFrames, 0.0f, 0.05f, 4203);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_slew(ids, in, model, rise, fall, 4, 1);
  const RigResult r64 = run_slew(ids, in, model, rise, fall, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("slew: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Slew>();
}

TEST_CASE("slew: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Slew>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 20.0, kSr, 5.0));
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.rise, const_lanes(16, kFrames, 0.05f));
  rig.set_param(ids.fall, const_lanes(16, kFrames, 0.05f));
  check_bench_budget(rig, 1.0, "slew");
}
