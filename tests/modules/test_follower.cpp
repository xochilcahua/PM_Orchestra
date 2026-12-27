// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "block_checks.h"
#include "follower/follower.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::follower_block::Follower;
using pmo::follower_block::FollowerScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Follower>("in");
  int out = find_outlet<Follower>("out");
  int model = find_param<Follower>("model");
  int attack = find_param<Follower>("attack");
  int release = find_param<Follower>("release");
  int gain = find_param<Follower>("gain");
};

template <class M = Follower>
RigResult run_follower(const Ids& ids, const LaneSignals& in, const LaneSignals& model,
                       const LaneSignals& attack, const LaneSignals& release,
                       const LaneSignals& gain, int lanes, int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 203});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  rig.set_param(ids.attack, attack);
  rig.set_param(ids.release, release);
  rig.set_param(ids.gain, gain);
  return rig.run(int(in[0].size()));
}

std::vector<double> ref_follower(int model, const std::vector<float>& raw_in,
                                 const std::vector<float>& attack,
                                 const std::vector<float>& release,
                                 const std::vector<float>& gain, double sr) {
  std::vector<double> out(raw_in.size(), 0.0);
  double y = 0.0;
  for (size_t i = 0; i < raw_in.size(); ++i) {
    const double s = double(finite_ref_f(raw_in[i]));
    const double x = model == 0 ? std::fabs(s) : s * s;
    const double t = x > y ? double(attack[i]) : double(release[i]);
    const double k = 1.0 - std::exp(-1.0 / (t * sr));
    y += (x - y) * k;
    if (y < 0.0) y = 0.0;
    const double env = model == 0 ? y : std::sqrt(y);
    out[i] = finite_ref(env * double(gain[i]));
  }
  return out;
}

}

TEST_CASE("follower: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Follower::info.type) == "follower");
  CHECK(std::string(Follower::info.group) == "Modulation");
  CHECK(Follower::info.inlets.size() == 1);
  CHECK(Follower::info.outlets.size() == 1);
  CHECK(Follower::info.params.size() == 4);
  CHECK(std::string(Follower::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Follower::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Follower::info.params[size_t(ids.model)];
  check_choice_options(model, {"Peak", "RMS"});
  CHECK(model.def == 0.0f);

  const auto& att = Follower::info.params[size_t(ids.attack)];
  CHECK(att.min == doctest::Approx(0.0001));
  CHECK(att.max == 1.0f);
  CHECK(att.def == doctest::Approx(0.005));
  CHECK(att.unit == pmo::Unit::Seconds);
  CHECK(att.curve == pmo::Curve::logarithmic());

  const auto& rel = Follower::info.params[size_t(ids.release)];
  CHECK(rel.min == doctest::Approx(0.001));
  CHECK(rel.max == 5.0f);
  CHECK(rel.def == doctest::Approx(0.1));
  CHECK(rel.unit == pmo::Unit::Seconds);
  CHECK(rel.curve == pmo::Curve::logarithmic());

  const auto& gain = Follower::info.params[size_t(ids.gain)];
  CHECK(gain.min == 0.0f);
  CHECK(gain.max == 10.0f);
  CHECK(gain.def == 1.0f);
  CHECK(gain.curve == pmo::Curve::middle(1.0f));
}

TEST_CASE("follower: Peak and RMS match closed-form one-pole step up and step down formulas") {
  const Ids ids;
  constexpr int kFrames = 4096;
  const float att = 0.005f;
  const float rel = 0.02f;
  const double k_att = 1.0 - std::exp(-1.0 / (double(att) * double(kSr)));
  const double k_rel = 1.0 - std::exp(-1.0 / (double(rel) * double(kSr)));

  for (int m : {0, 1}) {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 0; i < 1024; ++i) in[0][size_t(i)] = (m == 0 && i % 2 == 1) ? -2.0f : 2.0f;
    const RigResult r = run_follower(ids, in, const_lanes(1, kFrames, float(m)),
                                     const_lanes(1, kFrames, att), const_lanes(1, kFrames, rel),
                                     const_lanes(1, kFrames, 1.5f), 1);
    const auto& out = r.outlets[size_t(ids.out)][0];
    const double target = m == 0 ? 2.0 : 4.0;
    const double y_peak = target * (1.0 - std::pow(1.0 - k_att, 1024.0));
    for (int i = 0; i < kFrames; ++i) {
      double y = 0.0;
      if (i < 1024)
        y = target * (1.0 - std::pow(1.0 - k_att, double(i + 1)));
      else
        y = y_peak * std::pow(1.0 - k_rel, double(i - 1023));
      const double exp = (m == 0 ? y : std::sqrt(y)) * 1.5;
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(out[size_t(i)], exp, 5e-4);
      CHECK(out[size_t(i)] >= 0.0f);
    }
  }
}

TEST_CASE("follower: steady sine of amplitude 1 with Attack and Release 0.5 s gives 0.7071 within 1 percent in RMS after 5 s") {
  const Ids ids;
  constexpr int kFrames = 5 * 48000;
  const LaneSignals in = sine_lanes(1, kFrames, 100.0, kSr, 1.0);
  const RigResult r = run_follower(ids, in, const_lanes(1, kFrames, 1.0f),
                                   const_lanes(1, kFrames, 0.5f), const_lanes(1, kFrames, 0.5f),
                                   const_lanes(1, kFrames, 1.0f), 1);
  const float last = r.outlets[size_t(ids.out)][0][size_t(kFrames - 1)];
  require_close_rel(last, 0.7071067811865476, 0.01, 0.0);
}

TEST_CASE("follower: scalar form does not stall at 192 kHz and 1 s over 12 s") {
  const Ids ids;
  constexpr float kHighSr = 192000.0f;
  constexpr int kBlk = 64;
  constexpr int64_t kTotalFrames = 12ll * 192000ll;
  const int n_in = int(Follower::info.inlets.size());
  const int n_param = int(Follower::info.params.size());
  const int n_out = int(Follower::info.outlets.size());
  for (int m : {0, 1}) {
    FollowerScalar mod;
    mod.prepare(pmo::Setup{kHighSr, kBlk});
    mod.reset();
    std::vector<float> in_buf(size_t(n_in * kBlk), 1.0f);
    std::vector<float> param_buf(size_t(n_param * kBlk), 0.0f);
    std::vector<float> out_buf(size_t(n_out * kBlk), 0.0f);
    for (int i = 0; i < kBlk; ++i) {
      param_buf[size_t(ids.model * kBlk + i)] = float(m);
      param_buf[size_t(ids.attack * kBlk + i)] = 1.0f;
      param_buf[size_t(ids.release * kBlk + i)] = 1.0f;
      param_buf[size_t(ids.gain * kBlk + i)] = 1.0f;
    }
    std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
    for (int k = 0; k < n_in; ++k) connected[size_t(k)] = true;
    std::vector<pmo::LaneBits> steady(size_t(n_param), 0);
    pmo::Rng rngs[4];
    pmo::Transport tr{120.0, 0.0, false};
    pmo::GroupSignals sig;
    sig.frames = kBlk;
    sig.connected = connected.get();
    sig.steady = steady.data();
    sig.rngs = rngs;
    sig.transport = &tr;

    const pmo::DenormalGuard guard;
    float last = 0.0f;
    for (int64_t base = 0; base < kTotalFrames; base += kBlk) {
      const bool fresh = base == 0;
      if (base == kBlk)
        for (int p = 0; p < n_param; ++p) steady[size_t(p)] = pmo::kAllLanes;
      pmo::LaneIo io(sig, 0, fresh, in_buf.data(), param_buf.data(), out_buf.data(), kBlk);
      mod.process(io);
      last = out_buf[size_t(ids.out * kBlk + kBlk - 1)];
    }
    CAPTURE(m);
    CAPTURE(last);
    require_close_abs(last, 1.0, 1e-4);
  }
}

TEST_CASE("follower: audio-rate movement of Attack, Release and Gain matches reference and Gain 0 gives 0") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = sine_lanes(1, kFrames, 370.0, kSr, 2.0);
  const LaneSignals att = sweep_lanes(1, kFrames, 0.0005f, 0.05f);
  const LaneSignals rel = sweep_lanes(1, kFrames, 0.001f, 0.1f);
  const LaneSignals gain = sweep_lanes(1, kFrames, 0.0f, 5.0f);
  for (int m : {0, 1}) {
    const RigResult r =
        run_follower(ids, in, const_lanes(1, kFrames, float(m)), att, rel, gain, 1);
    const std::vector<double> exp = ref_follower(m, in[0], att[0], rel[0], gain[0], kSr);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], exp[size_t(i)], 2e-3);
      CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] >= 0.0f);
    }
    const RigResult rz = run_follower(ids, in, const_lanes(1, kFrames, float(m)), att, rel,
                                      const_lanes(1, kFrames, 0.0f), 1);
    for (int i = 0; i < kFrames; ++i) CHECK(rz.outlets[size_t(ids.out)][0][size_t(i)] == 0.0f);
  }
}

TEST_CASE("follower: bad samples on Inlet stay finite, non-negative, within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 4096;
  for (int m : {0, 1}) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 1.0f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_follower(ids, in, const_lanes(1, kFrames, float(m)),
                                       const_lanes(1, kFrames, 0.0001f),
                                       const_lanes(1, kFrames, 0.001f),
                                       const_lanes(1, kFrames, 1.0f), 1);
      require_finite_bounded(r);
      const auto& out = r.outlets[size_t(ids.out)][0];
      for (int i = 0; i < kFrames; ++i) CHECK(out[size_t(i)] >= 0.0f);
      CAPTURE(m);
      CAPTURE(bad);
      require_close_abs(out[size_t(kFrames - 1)], 1.0, 0.01);
    }
  }
}

TEST_CASE("follower: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 9601);
    const LaneSignals att = random_lane_signals(lanes, kFrames, 0.0001f, 0.2f, 9602);
    const LaneSignals rel = random_lane_signals(lanes, kFrames, 0.001f, 0.5f, 9603);
    const LaneSignals gain = random_lane_signals(lanes, kFrames, 0.0f, 5.0f, 9604);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_follower<FollowerScalar>(ids, in, model, att, rel, gain, lanes);
    const RigResult rv = run_follower<Follower>(ids, in, model, att, rel, gain, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("follower: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -4.0f, 4.0f, 9701);
  const LaneSignals att = random_lane_signals(4, kFrames, 0.0001f, 0.1f, 9702);
  const LaneSignals rel = random_lane_signals(4, kFrames, 0.001f, 0.2f, 9703);
  const LaneSignals gain = random_lane_signals(4, kFrames, 0.0f, 3.0f, 9704);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_follower(ids, in, model, att, rel, gain, 4, 1);
  const RigResult r64 = run_follower(ids, in, model, att, rel, gain, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("follower: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Follower>();
}

TEST_CASE("follower: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<Follower>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr, 1.0));
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.attack, const_lanes(16, kFrames, 0.005f));
  rig.set_param(ids.release, const_lanes(16, kFrames, 0.1f));
  rig.set_param(ids.gain, const_lanes(16, kFrames, 1.0f));
  check_bench_budget(rig, 1.0, "follower");
}
