// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <vector>

#include "block_checks.h"
#include "logic/logic.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::logic_block::Logic;
using pmo::logic_block::LogicScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in_a = find_inlet<Logic>("a");
  int in_b = find_inlet<Logic>("b");
  int out = find_outlet<Logic>("out");
  int out_not = find_outlet<Logic>("not");
  int model = find_param<Logic>("model");
};

template <class M = Logic>
RigResult run_logic(const Ids& ids, const LaneSignals& a, const LaneSignals& b,
                    const LaneSignals& model, int lanes, int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 106});
  rig.set_inlet(ids.in_a, a);
  rig.set_inlet(ids.in_b, b);
  rig.set_param(ids.model, model);
  return rig.run(int(a[0].size()));
}

void check_binary_opposite(const Ids& ids, const RigResult& r) {
  const auto& o = r.outlets[size_t(ids.out)];
  const auto& n = r.outlets[size_t(ids.out_not)];
  REQUIRE(o.size() == n.size());
  for (size_t l = 0; l < o.size(); ++l) {
    REQUIRE(o[l].size() == n[l].size());
    for (size_t i = 0; i < o[l].size(); ++i) {
      const float ov = o[l][i];
      const float nv = n[l][i];
      const bool ok_o = pmot::bits(ov) == pmot::bits(0.0f) || pmot::bits(ov) == pmot::bits(1.0f);
      const bool ok_n = pmot::bits(nv) == pmot::bits(0.0f) || pmot::bits(nv) == pmot::bits(1.0f);
      CAPTURE(l);
      CAPTURE(i);
      CHECK(ok_o);
      CHECK(ok_n);
      CHECK(ov + nv == 1.0f);
    }
  }
}

std::vector<float> ref_logic(const std::vector<float>& raw_a, const std::vector<float>& raw_b,
                             const std::vector<float>& models) {
  std::vector<float> out(raw_a.size(), 0.0f);
  bool state = false;
  bool was_a = false;
  bool was_b = false;
  for (size_t i = 0; i < raw_a.size(); ++i) {
    const bool a = finite_ref_f(raw_a[i]) > 0.5f;
    const bool b = finite_ref_f(raw_b[i]) > 0.5f;
    const bool rise_a = a && !was_a;
    const bool rise_b = b && !was_b;
    was_a = a;
    was_b = b;
    const int m = int(models[i]);
    bool y = false;
    if (m == 0) {
      y = a && b;
    } else if (m == 1) {
      y = a || b;
    } else if (m == 2) {
      y = a != b;
    } else if (m == 3) {
      if (rise_a) state = !state;
      if (rise_b) state = false;
      y = state;
    } else {
      if (rise_a) state = true;
      if (rise_b) state = false;
      y = state;
    }
    out[i] = y ? 1.0f : 0.0f;
  }
  return out;
}

}

TEST_CASE("logic: ports, group, Parameter ranges, defaults and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Logic::info.type) == "logic");
  CHECK(std::string(Logic::info.group) == "Logic");
  CHECK(Logic::info.inlets.size() == 2);
  CHECK(Logic::info.outlets.size() == 2);
  CHECK(Logic::info.params.size() == 1);
  CHECK(std::string(Logic::info.inlets[size_t(ids.in_a)].label) == "A");
  CHECK(std::string(Logic::info.inlets[size_t(ids.in_b)].label) == "B");
  CHECK(std::string(Logic::info.outlets[size_t(ids.out)].label) == "Out");
  CHECK(std::string(Logic::info.outlets[size_t(ids.out_not)].label) == "Not");

  const auto& model = Logic::info.params[size_t(ids.model)];
  check_choice_options(model, {"And", "Or", "Exclusive Or", "Toggle", "Latch"});
  CHECK(model.def == 0.0f);
}

TEST_CASE("logic: And, Or, Exclusive Or, Toggle and Latch match truth tables and threshold 0.5") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> a = {0.0f, 0.5f, 0.500001f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f,
                                1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f};
  const std::vector<float> b = {0.0f, 1.0f, 0.5f, 0.500001f, 0.0f, 1.0f, 0.0f, 0.0f,
                                1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f};
  for (int m = 0; m < 5; ++m) {
    const LaneSignals model = const_lanes(1, kFrames, float(m));
    const RigResult r = run_logic(ids, {a}, {b}, model, 1);
    check_binary_opposite(ids, r);
    const std::vector<float> exp = ref_logic(a, b, model[0]);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
}

TEST_CASE("logic: B wins on simultaneous Rise in Toggle and Latch") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> a = {1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f,
                                0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f};
  const std::vector<float> b = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
  for (int m : {3, 4}) {
    const LaneSignals model = const_lanes(1, kFrames, float(m));
    const RigResult r = run_logic(ids, {a}, {b}, model, 1);
    check_binary_opposite(ids, r);
    const std::vector<float> exp = ref_logic(a, b, model[0]);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
  const LaneSignals m_tog = const_lanes(1, kFrames, 3.0f);
  const RigResult rt = run_logic(ids, {a}, {b}, m_tog, 1);
  CHECK(rt.outlets[size_t(ids.out)][0][0] == 1.0f);
  CHECK(rt.outlets[size_t(ids.out)][0][2] == 0.0f);
  CHECK(rt.outlets[size_t(ids.out)][0][4] == 1.0f);
  CHECK(rt.outlets[size_t(ids.out)][0][6] == 0.0f);
}

TEST_CASE("logic: Toggle and Latch share state, other Models leave it alone and follow Rises") {
  const Ids ids;
  constexpr int kFrames = 80;
  LaneSignals a = const_lanes(1, kFrames, 0.0f);
  LaneSignals b = const_lanes(1, kFrames, 0.0f);
  LaneSignals model = const_lanes(1, kFrames, 0.0f);

  for (int i = 0; i < 16; ++i) model[0][size_t(i)] = 3.0f;
  for (int i = 16; i < 32; ++i) model[0][size_t(i)] = 4.0f;
  for (int i = 32; i < 48; ++i) model[0][size_t(i)] = 0.0f;
  for (int i = 48; i < 64; ++i) model[0][size_t(i)] = 3.0f;
  for (int i = 64; i < 80; ++i) model[0][size_t(i)] = 4.0f;

  a[0][0] = 1.0f;
  a[0][1] = 1.0f;
  b[0][35] = 1.0f;
  for (int i = 36; i < 80; ++i) b[0][size_t(i)] = 0.0f;
  for (int i = 40; i < 80; ++i) a[0][size_t(i)] = 1.0f;

  const RigResult r = run_logic(ids, a, b, model, 1);
  check_binary_opposite(ids, r);
  CHECK(r.outlets[size_t(ids.out)][0][0] == 1.0f);
  CHECK(r.outlets[size_t(ids.out)][0][16] == 1.0f);
  CHECK(r.outlets[size_t(ids.out)][0][48] == 1.0f);
  CHECK(r.outlets[size_t(ids.out)][0][64] == 1.0f);

  LaneSignals a2 = const_lanes(1, 64, 0.0f);
  LaneSignals b2 = const_lanes(1, 64, 0.0f);
  LaneSignals m2 = const_lanes(1, 64, 4.0f);
  for (int i = 16; i < 32; ++i) m2[0][size_t(i)] = 1.0f;
  for (int i = 32; i < 48; ++i) m2[0][size_t(i)] = 3.0f;
  for (int i = 48; i < 64; ++i) m2[0][size_t(i)] = 4.0f;
  a2[0][0] = 1.0f;
  for (int i = 20; i < 64; ++i) a2[0][size_t(i)] = 1.0f;
  const RigResult r2 = run_logic(ids, a2, b2, m2, 1);
  CHECK(r2.outlets[size_t(ids.out)][0][15] == 1.0f);
  CHECK(r2.outlets[size_t(ids.out)][0][32] == 1.0f);
  CHECK(r2.outlets[size_t(ids.out)][0][48] == 1.0f);

  LaneSignals a3 = const_lanes(1, 48, 0.0f);
  LaneSignals b3 = const_lanes(1, 48, 0.0f);
  LaneSignals m3 = const_lanes(1, 48, 2.0f);
  for (int i = 16; i < 48; ++i) m3[0][size_t(i)] = 4.0f;
  for (int i = 0; i < 48; ++i) a3[0][size_t(i)] = 1.0f;
  const RigResult r3 = run_logic(ids, a3, b3, m3, 1);
  CHECK(r3.outlets[size_t(ids.out)][0][0] == 1.0f);
  CHECK(r3.outlets[size_t(ids.out)][0][16] == 0.0f);
}

TEST_CASE("logic: audio-rate toggling matches reference across all Models") {
  const Ids ids;
  constexpr int kFrames = 256;
  LaneSignals a(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals b(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i) {
    a[0][size_t(i)] = (i % 2 == 0) ? 1.0f : 0.0f;
    b[0][size_t(i)] = ((i / 3) % 2 == 0) ? 1.0f : 0.0f;
  }
  for (int m = 0; m < 5; ++m) {
    const LaneSignals model = const_lanes(1, kFrames, float(m));
    const RigResult r = run_logic(ids, a, b, model, 1);
    check_binary_opposite(ids, r);
    const std::vector<float> exp = ref_logic(a[0], b[0], model[0]);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
}

TEST_CASE("logic: bad samples on either Inlet stay binary and recover cleanly") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m = 0; m < 5; ++m) {
    for (int which = 0; which < 2; ++which) {
      for (float bad : bad_inlet_values()) {
        LaneSignals a = const_lanes(1, kFrames, 0.0f);
        LaneSignals b = const_lanes(1, kFrames, 0.0f);
        for (int i = 0; i < 16; ++i) {
          if (which == 0)
            a[0][size_t(i)] = bad;
          else
            b[0][size_t(i)] = bad;
        }
        a[0][32] = 1.0f;
        const LaneSignals model = const_lanes(1, kFrames, float(m));
        const RigResult r = run_logic(ids, a, b, model, 1);
        require_finite_bounded(r, 1.0);
        check_binary_opposite(ids, r);
        const std::vector<float> exp = ref_logic(a[0], b[0], model[0]);
        for (int i = 0; i < kFrames; ++i) {
          CAPTURE(m);
          CAPTURE(which);
          CAPTURE(i);
          CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
        }
      }
    }
  }
}

TEST_CASE("logic: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals a = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 8101);
    const LaneSignals b = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 8102);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 5);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_logic<LogicScalar>(ids, a, b, model, lanes);
    const RigResult rv = run_logic<Logic>(ids, a, b, model, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("logic: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals a = random_lane_signals(5, kFrames, 0.0f, 1.0f, 8201);
  const LaneSignals b = random_lane_signals(5, kFrames, 0.0f, 1.0f, 8202);
  const LaneSignals model = const_per_lane({0, 1, 2, 3, 4}, kFrames);
  const RigResult r1 = run_logic(ids, a, b, model, 5, 1);
  const RigResult r64 = run_logic(ids, a, b, model, 5, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("logic: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Logic>();
}

TEST_CASE("logic: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Logic>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in_a, sine_lanes(16, kFrames, 200.0, kSr, 1.0));
  rig.set_inlet(ids.in_b, sine_lanes(16, kFrames, 137.0, kSr, 1.0));
  rig.set_param(ids.model, const_lanes(16, kFrames, 3.0f));
  check_bench_budget(rig, 1.0, "logic");
}
