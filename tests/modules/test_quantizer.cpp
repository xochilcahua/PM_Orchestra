// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "quantizer/quantizer.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::quantizer_block::Quantizer;
using pmo::quantizer_block::QuantizerScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Quantizer>("in");
  int trigger = find_inlet<Quantizer>("trigger");
  int out = find_outlet<Quantizer>("out");
  int change = find_outlet<Quantizer>("change");
  int scale = find_param<Quantizer>("scale");
  int root = find_param<Quantizer>("root");
  int transpose = find_param<Quantizer>("transpose");
};

template <class M = Quantizer>
RigResult run_quantizer(const Ids& ids, const LaneSignals& in, const LaneSignals& trigger,
                        const LaneSignals& scale, const LaneSignals& root,
                        const LaneSignals& transpose, int lanes, int block = kBlock,
                        float sr = kSr, bool connect_trigger = false) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 202});
  rig.set_inlet(ids.in, in);
  if (connect_trigger) rig.set_inlet(ids.trigger, trigger);
  rig.set_param(ids.scale, scale);
  rig.set_param(ids.root, root);
  rig.set_param(ids.transpose, transpose);
  return rig.run(int(in[0].size()));
}

uint16_t scale_mask(int scale) {
  static constexpr uint16_t kMasks[12] = {
      0b111111111111,
      (1u << 0) | (1u << 2) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 11),
      (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10),
      (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 11),
      (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 10),
      (1u << 0) | (1u << 1) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10),
      (1u << 0) | (1u << 2) | (1u << 4) | (1u << 6) | (1u << 7) | (1u << 9) | (1u << 11),
      (1u << 0) | (1u << 2) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 10),
      (1u << 0) | (1u << 2) | (1u << 4) | (1u << 7) | (1u << 9),
      (1u << 0) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 10),
      (1u << 0) | (1u << 3) | (1u << 5) | (1u << 6) | (1u << 7) | (1u << 10),
      (1u << 0) | (1u << 2) | (1u << 4) | (1u << 6) | (1u << 8) | (1u << 10),
  };
  return kMasks[scale];
}

int quantize_brute(int scale, int root, double note) {
  const uint16_t mask = scale_mask(scale);
  const int base = int(std::floor(note)) - 12;
  int best = base;
  double best_dist = 1.0e30;
  for (int n = base; n <= base + 24; ++n) {
    const int pc = ((n - root) % 12 + 12) % 12;
    if (((mask >> pc) & 1u) == 0u) continue;
    const double d = std::fabs(note - double(n));
    if (d < best_dist) {
      best_dist = d;
      best = n;
    }
  }
  return best;
}

int round_half_up(double x) { return int(std::floor(x + 0.5)); }

int pulse_len(float sr) {
  const int n = int(std::llround(double(sr) / 1000.0));
  return n < 1 ? 1 : n;
}

}

TEST_CASE("quantizer: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Quantizer::info.type) == "quantizer");
  CHECK(std::string(Quantizer::info.group) == "Modulation");
  CHECK(Quantizer::info.inlets.size() == 2);
  CHECK(Quantizer::info.outlets.size() == 2);
  CHECK(Quantizer::info.params.size() == 3);
  CHECK(std::string(Quantizer::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Quantizer::info.inlets[size_t(ids.trigger)].label) == "Trigger");
  CHECK(std::string(Quantizer::info.outlets[size_t(ids.out)].label) == "Out");
  CHECK(std::string(Quantizer::info.outlets[size_t(ids.change)].label) == "Change");

  const auto& scale = Quantizer::info.params[size_t(ids.scale)];
  check_choice_options(scale, {"Chromatic", "Major", "Minor", "Harmonic Minor", "Dorian",
                               "Phrygian", "Lydian", "Mixolydian", "Major Pentatonic",
                               "Minor Pentatonic", "Blues", "Whole Tone"});
  CHECK(scale.def == 1.0f);

  const auto& root = Quantizer::info.params[size_t(ids.root)];
  CHECK(root.unit == pmo::Unit::Choice);
  CHECK(root.min == 0.0f);
  CHECK(root.max == 11.0f);
  CHECK(root.def == 0.0f);
  REQUIRE(root.options.size() == 12);
  CHECK(std::string(root.options[0]) == "C");
  CHECK(std::string(root.options[11]) == "B");

  const auto& tr = Quantizer::info.params[size_t(ids.transpose)];
  CHECK(std::string(tr.label) == "Transpose");
  CHECK(tr.min == -48.0f);
  CHECK(tr.max == 48.0f);
  CHECK(tr.def == 0.0f);
  CHECK(tr.curve == pmo::Curve::linear());
}

TEST_CASE("quantizer: matches brute force for every scale, root and note 0 to 127 in steps of 0.05") {
  const Ids ids;
  constexpr int kSteps = 127 * 20 + 1;
  constexpr int kFrames = ((kSteps * 2 + kBlock - 1) / kBlock) * kBlock;
  std::vector<float> in_row(size_t(kFrames), 127.0f);
  std::vector<float> trig_row(size_t(kFrames), 0.0f);
  for (int s = 0; s < kSteps; ++s) {
    const float note = float(double(s) * 0.05);
    in_row[size_t(s * 2)] = note;
    in_row[size_t(s * 2 + 1)] = note;
    trig_row[size_t(s * 2 + 1)] = 1.0f;
  }
  const LaneSignals in(16, in_row);
  const LaneSignals trig(16, trig_row);
  const LaneSignals tr = const_lanes(16, kFrames, 0.0f);

  for (int batch = 0; batch < 9; ++batch) {
    std::vector<float> scales(16, 0.0f);
    std::vector<float> roots(16, 0.0f);
    for (int l = 0; l < 16; ++l) {
      const int idx = batch * 16 + l;
      scales[size_t(l)] = float(idx / 12);
      roots[size_t(l)] = float(idx % 12);
    }
    const RigResult r = run_quantizer(ids, in, trig, const_per_lane(scales, kFrames),
                                      const_per_lane(roots, kFrames), tr, 16, kBlock, kSr, true);
    for (int l = 0; l < 16; ++l) {
      const int sc = int(scales[size_t(l)]);
      const int rt = int(roots[size_t(l)]);
      const auto& out = r.outlets[size_t(ids.out)][size_t(l)];
      for (int s = 0; s < kSteps; ++s) {
        const float note = in_row[size_t(s * 2 + 1)];
        const int exp = quantize_brute(sc, rt, double(note));
        CAPTURE(sc);
        CAPTURE(rt);
        CAPTURE(s);
        CAPTURE(note);
        CHECK(out[size_t(s * 2 + 1)] == float(exp));
      }
    }
  }
}

TEST_CASE("quantizer: hysteresis margin 0.1 prevents flicker with noise of 0.04 around a border") {
  const Ids ids;
  constexpr int kFrames = 1024;
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals major = const_lanes(1, kFrames, 1.0f);

  struct BorderCase {
    float start;
    float border;
    float above_stay;
    float above_go;
    float target;
  };
  const BorderCase cases[] = {
      {60.0f, 61.0f, 61.045f, 61.055f, 62.0f},
      {62.0f, 61.0f, 60.955f, 60.945f, 60.0f},
      {64.0f, 64.5f, 64.545f, 64.555f, 65.0f},
  };
  for (const BorderCase& bc : cases) {
    LaneSignals in(1, std::vector<float>(size_t(kFrames), bc.start));
    pmot::XorShift rng(12345);
    for (int i = 1; i < kFrames; ++i) {
      const double u = double(rng.next()) * (1.0 / 4294967296.0);
      in[0][size_t(i)] = float(double(bc.border) + (u * 2.0 - 1.0) * 0.04);
    }
    const RigResult r = run_quantizer(ids, in, zero, major, zero, zero, 1, kBlock, kSr, false);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(bc.border);
      CAPTURE(i);
      CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == bc.start);
      CHECK(r.outlets[size_t(ids.change)][0][size_t(i)] == 0.0f);
    }

    LaneSignals step(1, std::vector<float>(64, bc.start));
    for (int i = 16; i < 32; ++i) step[0][size_t(i)] = bc.above_stay;
    for (int i = 32; i < 64; ++i) step[0][size_t(i)] = bc.above_go;
    const RigResult rs = run_quantizer(ids, step, const_lanes(1, 64, 0.0f),
                                       const_lanes(1, 64, 1.0f), const_lanes(1, 64, 0.0f),
                                       const_lanes(1, 64, 0.0f), 1, kBlock, kSr, false);
    CHECK(rs.outlets[size_t(ids.out)][0][31] == bc.start);
    CHECK(rs.outlets[size_t(ids.out)][0][32] == bc.target);
    CHECK(rs.outlets[size_t(ids.change)][0][31] == 0.0f);
    CHECK(rs.outlets[size_t(ids.change)][0][32] == 1.0f);
  }
}

TEST_CASE("quantizer: Trigger connected updates only on Rise without margin, unconnected follows margin") {
  const Ids ids;
  constexpr int kFrames = 128;
  const LaneSignals major = const_lanes(1, kFrames, 1.0f);
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 60.0f));
  for (int i = 10; i < 50; ++i) in[0][size_t(i)] = 61.01f;
  for (int i = 50; i < kFrames; ++i) in[0][size_t(i)] = 67.0f;

  const RigResult r_no_rise =
      run_quantizer(ids, in, zero, major, zero, zero, 1, kBlock, kSr, true);
  for (int i = 0; i < kFrames; ++i) {
    CHECK(r_no_rise.outlets[size_t(ids.out)][0][size_t(i)] == 60.0f);
    CHECK(r_no_rise.outlets[size_t(ids.change)][0][size_t(i)] == 0.0f);
  }

  LaneSignals trig = zero;
  trig[0][20] = 1.0f;
  trig[0][60] = 1.0f;
  const RigResult r_trig = run_quantizer(ids, in, trig, major, zero, zero, 1, kBlock, kSr, true);
  CHECK(r_trig.outlets[size_t(ids.out)][0][19] == 60.0f);
  CHECK(r_trig.outlets[size_t(ids.out)][0][20] == 62.0f);
  CHECK(r_trig.outlets[size_t(ids.out)][0][59] == 62.0f);
  CHECK(r_trig.outlets[size_t(ids.out)][0][60] == 67.0f);
  CHECK(r_trig.outlets[size_t(ids.change)][0][0] == 0.0f);
  CHECK(r_trig.outlets[size_t(ids.change)][0][19] == 0.0f);
  CHECK(r_trig.outlets[size_t(ids.change)][0][20] == 1.0f);

  LaneSignals tr_move = zero;
  for (int i = 10; i < kFrames; ++i) tr_move[0][size_t(i)] = 12.0f;
  const RigResult r_tr =
      run_quantizer(ids, in, trig, major, zero, tr_move, 1, kBlock, kSr, true);
  for (int i = 0; i < 20; ++i) {
    CHECK(r_tr.outlets[size_t(ids.out)][0][size_t(i)] == 60.0f);
    CHECK(r_tr.outlets[size_t(ids.change)][0][size_t(i)] == 0.0f);
  }
  CHECK(r_tr.outlets[size_t(ids.out)][0][20] == 74.0f);
  CHECK(r_tr.outlets[size_t(ids.change)][0][20] == 1.0f);
  CHECK(r_tr.outlets[size_t(ids.out)][0][59] == 74.0f);
  CHECK(r_tr.outlets[size_t(ids.out)][0][60] == 79.0f);
}

TEST_CASE("quantizer: Scale or Root change chooses freely and Transpose rounds halves upwards") {
  const Ids ids;
  constexpr int kFrames = 64;
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  LaneSignals in = const_lanes(1, kFrames, 61.0f);
  LaneSignals scale = const_lanes(1, kFrames, 1.0f);
  for (int i = 16; i < 64; ++i) scale[0][size_t(i)] = 0.0f;
  const RigResult r_sc = run_quantizer(ids, in, zero, scale, zero, zero, 1, kBlock, kSr, false);
  CHECK(r_sc.outlets[size_t(ids.out)][0][15] == 60.0f);
  CHECK(r_sc.outlets[size_t(ids.out)][0][16] == 61.0f);

  LaneSignals root = const_lanes(1, kFrames, 0.0f);
  for (int i = 16; i < 64; ++i) root[0][size_t(i)] = 1.0f;
  const RigResult r_rt =
      run_quantizer(ids, in, zero, const_lanes(1, kFrames, 1.0f), root, zero, 1, kBlock, kSr,
                    false);
  CHECK(r_rt.outlets[size_t(ids.out)][0][15] == 60.0f);
  CHECK(r_rt.outlets[size_t(ids.out)][0][16] == 61.0f);

  const std::vector<float> tr_vals = {-48.0f, -1.5f, -0.5f, 0.0f, 0.49999997f, 0.5f, 1.5f, 48.0f};
  for (float tv : tr_vals) {
    const RigResult r = run_quantizer(ids, const_lanes(1, 16, 60.0f), const_lanes(1, 16, 0.0f),
                                      const_lanes(1, 16, 1.0f), const_lanes(1, 16, 0.0f),
                                      const_lanes(1, 16, tv), 1, kBlock, kSr, false);
    CAPTURE(tv);
    CHECK(r.outlets[size_t(ids.out)][0][0] == float(60 + round_half_up(double(tv))));
  }
}

TEST_CASE("quantizer: change pulse lasts round(rate / 1000) frames and does not fire in frame 0") {
  const Ids ids;
  for (float sr : {48000.0f, 96000.0f}) {
    const int expected = pulse_len(sr);
    constexpr int kFrames = 256;
    LaneSignals in = const_lanes(1, kFrames, 60.0f);
    for (int i = 32; i < kFrames; ++i) in[0][size_t(i)] = 64.0f;
    const RigResult r = run_quantizer(ids, in, const_lanes(1, kFrames, 0.0f),
                                      const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 0.0f),
                                      const_lanes(1, kFrames, 0.0f), 1, kBlock, sr, false);
    CHECK(r.outlets[size_t(ids.change)][0][0] == 0.0f);
    CHECK(r.outlets[size_t(ids.change)][0][31] == 0.0f);
    int count = 0;
    for (int i = 0; i < kFrames; ++i) {
      if (r.outlets[size_t(ids.change)][0][size_t(i)] == 1.0f) {
        CHECK(i >= 32);
        CHECK(i < 32 + expected);
        ++count;
      }
    }
    CAPTURE(sr);
    CHECK(count == expected);
  }
}

TEST_CASE("quantizer: negative and high notes wrap pitch classes correctly") {
  const Ids ids;
  const std::vector<float> notes = {-60.0f, -12.5f, -0.5f, 127.4f, 132.0f, 140.0f};
  for (float n : notes) {
    const RigResult r = run_quantizer(ids, const_lanes(1, 16, n), const_lanes(1, 16, 0.0f),
                                      const_lanes(1, 16, 1.0f), const_lanes(1, 16, 0.0f),
                                      const_lanes(1, 16, 0.0f), 1, kBlock, kSr, false);
    CAPTURE(n);
    CHECK(r.outlets[size_t(ids.out)][0][0] == float(quantize_brute(1, 0, double(n))));
  }
}

TEST_CASE("quantizer: audio-rate movement of Transpose follows every frame") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = const_lanes(1, kFrames, 60.0f);
  const LaneSignals tr = sweep_lanes(1, kFrames, -24.0f, 24.0f);
  const RigResult r = run_quantizer(ids, in, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 0.0f),
                                    tr, 1, kBlock, kSr, false);
  for (int i = 0; i < kFrames; ++i) {
    const int exp = 60 + round_half_up(double(tr[0][size_t(i)]));
    CAPTURE(i);
    CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == float(exp));
  }
}

TEST_CASE("quantizer: bad samples on In and Trigger stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 128;
  for (int which = 0; which < 2; ++which) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 62.0f);
      LaneSignals trig = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) {
        if (which == 0)
          in[0][size_t(i)] = bad;
        else
          trig[0][size_t(i)] = bad;
      }
      trig[0][32] = 1.0f;
      const RigResult r = run_quantizer(ids, in, trig, const_lanes(1, kFrames, 1.0f),
                                        const_lanes(1, kFrames, 0.0f),
                                        const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, true);
      require_finite_bounded(r);
      for (int i = 32; i < kFrames; ++i) {
        CAPTURE(which);
        CAPTURE(i);
        CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == 62.0f);
      }
    }
  }
}

TEST_CASE("quantizer: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, 0.0f, 127.0f, 9401);
    const LaneSignals trig = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9402);
    const LaneSignals tr = random_lane_signals(lanes, kFrames, -24.0f, 24.0f, 9403);
    std::vector<float> scales(size_t(lanes), 0.0f);
    std::vector<float> roots(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) {
      scales[size_t(l)] = float(l % 12);
      roots[size_t(l)] = float((l * 5) % 12);
    }
    const RigResult rs =
        run_quantizer<QuantizerScalar>(ids, in, trig, const_per_lane(scales, kFrames),
                                       const_per_lane(roots, kFrames), tr, lanes, kBlock, kSr,
                                       false);
    const RigResult rv =
        run_quantizer<Quantizer>(ids, in, trig, const_per_lane(scales, kFrames),
                                 const_per_lane(roots, kFrames), tr, lanes, kBlock, kSr, false);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("quantizer: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, 24.0f, 96.0f, 9501);
  const LaneSignals trig = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9502);
  const LaneSignals tr = random_lane_signals(4, kFrames, -12.0f, 12.0f, 9503);
  const LaneSignals sc = const_per_lane({1, 2, 8, 11}, kFrames);
  const LaneSignals rt = const_per_lane({0, 3, 7, 10}, kFrames);
  const RigResult r1 = run_quantizer(ids, in, trig, sc, rt, tr, 4, 1, kSr, false);
  const RigResult r64 = run_quantizer(ids, in, trig, sc, rt, tr, 4, 64, kSr, false);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("quantizer: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Quantizer>();
}

TEST_CASE("quantizer: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<Quantizer>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 3.0, kSr, 24.0));
  rig.set_param(ids.scale, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.root, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.transpose, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "quantizer");
}
