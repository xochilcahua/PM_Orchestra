// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <memory>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "table/table.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::table_block::Table;
using pmo::table_block::TableScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr float kSmallSr = 1000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Table>("in");
  int write = find_inlet<Table>("write");
  int position = find_inlet<Table>("position");
  int out = find_outlet<Table>("out");
  int model = find_param<Table>("model");
  int length = find_param<Table>("length");
  int position_offset = find_param<Table>("position_offset");
  int read = find_param<Table>("read");
};

template <class M = Table>
RigResult run_table(const Ids& ids, const LaneSignals& in, const LaneSignals& write,
                    const LaneSignals& position, const LaneSignals& model,
                    const LaneSignals& length, const LaneSignals& pos_off,
                    const LaneSignals& read, int lanes, int block = kBlock, float sr = kSmallSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 204});
  rig.set_inlet(ids.in, in);
  rig.set_inlet(ids.write, write);
  rig.set_inlet(ids.position, position);
  rig.set_param(ids.model, model);
  rig.set_param(ids.length, length);
  rig.set_param(ids.position_offset, pos_off);
  rig.set_param(ids.read, read);
  return rig.run(int(in[0].size()));
}

double lagrange3_wrap(const std::vector<float>& buf, int len, double pos) {
  const double fl = std::floor(pos);
  const double f = pos - fl;
  const double w0 = -(f * (f - 1.0) * (f - 2.0)) / 6.0;
  const double w1 = ((f + 1.0) * (f - 1.0) * (f - 2.0)) / 2.0;
  const double w2 = -((f + 1.0) * f * (f - 2.0)) / 2.0;
  const double w3 = ((f + 1.0) * f * (f - 1.0)) / 6.0;
  auto tap = [&](int off) {
    const int idx = ((int(fl) + off) % len + len) % len;
    return double(buf[size_t(idx)]);
  };
  return ((tap(-1) * w0 + tap(0) * w1) + tap(1) * w2) + tap(2) * w3;
}

}

TEST_CASE("table: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Table::info.type) == "table");
  CHECK(std::string(Table::info.group) == "Modulation");
  CHECK(Table::info.inlets.size() == 3);
  CHECK(Table::info.outlets.size() == 1);
  CHECK(Table::info.params.size() == 4);
  CHECK(std::string(Table::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Table::info.inlets[size_t(ids.write)].label) == "Write");
  CHECK(std::string(Table::info.inlets[size_t(ids.position)].label) == "Position");
  CHECK(std::string(Table::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Table::info.params[size_t(ids.model)];
  check_choice_options(model, {"Loop", "One Shot"});
  CHECK(std::string(model.label) == "Record");
  CHECK(model.def == 0.0f);

  const auto& length = Table::info.params[size_t(ids.length)];
  CHECK(length.min == doctest::Approx(0.01));
  CHECK(length.max == 10.0f);
  CHECK(length.def == 1.0f);
  CHECK(length.unit == pmo::Unit::Seconds);
  CHECK(length.curve == pmo::Curve::logarithmic());

  const auto& pos_off = Table::info.params[size_t(ids.position_offset)];
  CHECK(std::string(pos_off.label) == "Position");
  CHECK(pos_off.min == 0.0f);
  CHECK(pos_off.max == 1.0f);
  CHECK(pos_off.def == 0.0f);
  CHECK(pos_off.curve == pmo::Curve::linear());

  const auto& read = Table::info.params[size_t(ids.read)];
  check_choice_options(read, {"Smooth", "Step"});
  CHECK(std::string(read.label) == "Read");
  CHECK(read.def == 0.0f);
}

TEST_CASE("table: never written reads 0, Step records and plays back exactly, read before write") {
  const Ids ids;
  constexpr int kLen = 16;
  constexpr int kFrames = 64;
  const float len_s = float(kLen) / kSmallSr;

  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals pos_sweep = sweep_lanes(1, kFrames, -2.0f, 3.0f);
  for (int rd : {0, 1}) {
    const RigResult r_empty = run_table(ids, const_lanes(1, kFrames, 5.0f), zero, pos_sweep, zero,
                                        const_lanes(1, kFrames, len_s), zero,
                                        const_lanes(1, kFrames, float(rd)), 1);
    for (int i = 0; i < kFrames; ++i) CHECK(r_empty.outlets[size_t(ids.out)][0][size_t(i)] == 0.0f);
  }

  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals write(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals pos(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kLen; ++i) {
    in[0][size_t(i)] = float(i + 1) * 0.25f;
    write[0][size_t(i)] = 1.0f;
    pos[0][size_t(i)] = float(i) / float(kLen);
  }
  for (int i = kLen; i < kFrames; ++i) pos[0][size_t(i)] = float(i % kLen) / float(kLen);
  const RigResult r = run_table(ids, in, write, pos, zero, const_lanes(1, kFrames, len_s), zero,
                                const_lanes(1, kFrames, 1.0f), 1);
  const auto& out = r.outlets[size_t(ids.out)][0];
  for (int i = 0; i < kLen; ++i) {
    CAPTURE(i);
    CHECK(out[size_t(i)] == 0.0f);
  }
  for (int i = kLen; i < kFrames; ++i) {
    CAPTURE(i);
    CHECK(pmot::bits(out[size_t(i)]) == pmot::bits(float((i % kLen) + 1) * 0.25f));
  }
}

TEST_CASE("table: Loop wraps and overwrites, One Shot stops until next Rise, length latched at Rise") {
  const Ids ids;
  constexpr int kLen = 16;
  constexpr int kFrames = 64;
  const float len_s = float(kLen) / kSmallSr;
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals one = const_lanes(1, kFrames, 1.0f);

  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals write(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals pos(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals len_param(1, std::vector<float>(size_t(kFrames), len_s));
  for (int i = 0; i < 20; ++i) {
    in[0][size_t(i)] = float(i + 1);
    write[0][size_t(i)] = 1.0f;
  }
  for (int i = 4; i < kFrames; ++i) len_param[0][size_t(i)] = 0.032f;
  for (int i = 20; i < 36; ++i) pos[0][size_t(i)] = float(i - 20) / float(kLen);

  const RigResult r_loop = run_table(ids, in, write, pos, zero, len_param, zero, one, 1);
  const auto& ol = r_loop.outlets[size_t(ids.out)][0];
  for (int idx = 0; idx < 4; ++idx) {
    CAPTURE(idx);
    CHECK(pmot::bits(ol[size_t(20 + idx)]) == pmot::bits(float(17 + idx)));
  }
  for (int idx = 4; idx < kLen; ++idx) {
    CAPTURE(idx);
    CHECK(pmot::bits(ol[size_t(20 + idx)]) == pmot::bits(float(idx + 1)));
  }

  const RigResult r_shot = run_table(ids, in, write, pos, one, len_param, zero, one, 1);
  const auto& os = r_shot.outlets[size_t(ids.out)][0];
  for (int idx = 0; idx < kLen; ++idx) {
    CAPTURE(idx);
    CHECK(pmot::bits(os[size_t(20 + idx)]) == pmot::bits(float(idx + 1)));
  }

  LaneSignals in2(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals write2(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals pos2(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < 16; ++i) {
    in2[0][size_t(i)] = float(i + 1);
    write2[0][size_t(i)] = 1.0f;
  }
  for (int i = 20; i < 24; ++i) {
    in2[0][size_t(i)] = float(100 + i);
    write2[0][size_t(i)] = 1.0f;
  }
  for (int i = 24; i < 40; ++i) pos2[0][size_t(i)] = float(i - 24) / float(kLen);
  const RigResult r_retrig =
      run_table(ids, in2, write2, pos2, one, const_lanes(1, kFrames, len_s), zero, one, 1);
  const auto& or_ = r_retrig.outlets[size_t(ids.out)][0];
  CHECK(pmot::bits(or_[24]) == pmot::bits(120.0f));
  CHECK(pmot::bits(or_[27]) == pmot::bits(123.0f));
  CHECK(pmot::bits(or_[28]) == pmot::bits(5.0f));
}

TEST_CASE("table: minimum length is 4 frames and Position + Offset wraps to 0 .. 1") {
  const Ids ids;
  constexpr float sr = 100.0f;
  constexpr int kFrames = 32;
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals one = const_lanes(1, kFrames, 1.0f);
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals write(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < 4; ++i) {
    in[0][size_t(i)] = float((i + 1) * 10);
    write[0][size_t(i)] = 1.0f;
  }
  const std::vector<float> test_pos = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, -0.25f, -0.5f,
                                       2.75f, -1.75f, 0.0f, 0.0f};
  const std::vector<float> test_off = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                       0.0f, 0.0f, 0.5f, 0.75f};
  const std::vector<float> exp = {10.0f, 20.0f, 30.0f, 40.0f, 10.0f, 20.0f, 40.0f, 30.0f,
                                  40.0f, 20.0f, 30.0f, 40.0f};
  LaneSignals pos(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals off(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (size_t k = 0; k < test_pos.size(); ++k) {
    pos[0][8 + k] = test_pos[k];
    off[0][8 + k] = test_off[k];
  }
  const RigResult r = run_table(ids, in, write, pos, one, const_lanes(1, kFrames, 0.01f), off, one,
                                1, kBlock, sr);
  const auto& out = r.outlets[size_t(ids.out)][0];
  for (size_t k = 0; k < exp.size(); ++k) {
    CAPTURE(k);
    CHECK(pmot::bits(out[8 + k]) == pmot::bits(exp[k]));
  }
}

TEST_CASE("table: Smooth matches Lagrange-3 cubic kernel including wrap at the end") {
  const Ids ids;
  constexpr int kLen = 16;
  constexpr int kFrames = 64;
  const float len_s = float(kLen) / kSmallSr;
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  std::vector<float> table(kLen, 0.0f);
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals write(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kLen; ++i) {
    table[size_t(i)] = std::sin(2.0f * 3.141592653589793f * float(i) / float(kLen)) +
                       0.3f * float((i % 3) - 1);
    in[0][size_t(i)] = table[size_t(i)];
    write[0][size_t(i)] = 1.0f;
  }
  LaneSignals pos(1, std::vector<float>(size_t(kFrames), 0.0f));
  const std::vector<double> frac_indices = {0.0, 0.25, 0.5, 0.75, 1.3, 7.6, 14.5, 15.0, 15.25,
                                            15.5, 15.75, 16.25, -0.5, -1.25};
  for (size_t k = 0; k < frac_indices.size(); ++k)
    pos[0][kLen + k] = float(frac_indices[k] / double(kLen));
  const RigResult r = run_table(ids, in, write, pos, zero, const_lanes(1, kFrames, len_s), zero,
                                zero, 1);
  const auto& out = r.outlets[size_t(ids.out)][0];
  for (size_t k = 0; k < frac_indices.size(); ++k) {
    const double raw = double(pos[0][kLen + k]);
    const double wrapped = (raw - std::floor(raw)) * double(kLen);
    const double exp = lagrange3_wrap(table, kLen, wrapped);
    CAPTURE(k);
    CAPTURE(frac_indices[k]);
    require_close_abs(out[kLen + k], exp, 1e-5);
  }
}

TEST_CASE("table: partial write leaves unwritten tail 0 and reset leaves nothing old") {
  const Ids ids;
  constexpr int kBlk = 16;
  constexpr int kLen = 32;
  const float len_s = float(kLen) / kSmallSr;
  const auto entry = pmo::entry_of<Table>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{kSmallSr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> in_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> w_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> p_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> m_b(kBlk, pmo::f4(1.0f));
  std::vector<pmo::f4> l_b(kBlk, pmo::f4(len_s));
  std::vector<pmo::f4> o_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> r_b(kBlk, pmo::f4(1.0f));
  std::vector<pmo::f4> out_b(kBlk, pmo::f4(0.0f));

  const int n_in = int(Table::info.inlets.size());
  const int n_p = int(Table::info.params.size());
  const int n_o = int(Table::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(size_t(n_in), nullptr);
  in_ptrs[size_t(ids.in)] = in_b.data();
  in_ptrs[size_t(ids.write)] = w_b.data();
  in_ptrs[size_t(ids.position)] = p_b.data();
  std::vector<const pmo::f4*> p_ptrs(size_t(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = m_b.data();
  p_ptrs[size_t(ids.length)] = l_b.data();
  p_ptrs[size_t(ids.position_offset)] = o_b.data();
  p_ptrs[size_t(ids.read)] = r_b.data();
  std::vector<pmo::f4*> out_ptrs(size_t(n_o), out_b.data());
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int i = 0; i < n_in; ++i) conn[size_t(i)] = true;
  std::vector<pmo::LaneBits> steady(size_t(n_p), 0);
  pmo::Rng rngs[4];
  pmo::Transport tr;
  pmo::GroupSignals sig;
  sig.frames = kBlk;
  sig.inlets = in_ptrs.data();
  sig.connected = conn.get();
  sig.params = p_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  const pmo::DenormalGuard guard;
  for (int blk = 0; blk < 2; ++blk) {
    for (int i = 0; i < kBlk; ++i) {
      in_b[size_t(i)] = pmo::f4(float(blk * kBlk + i + 1));
      w_b[size_t(i)] = pmo::f4(1.0f);
    }
    inst->process(0, pmo::kAllLanes, sig);
    for (int p = 0; p < n_p; ++p) steady[size_t(p)] = pmo::kAllLanes;
  }

  inst->reset(0, pmo::LaneBits(0b0010));
  for (int i = 0; i < kBlk; ++i) {
    w_b[size_t(i)] = pmo::f4(0.0f);
    p_b[size_t(i)] = pmo::f4(float(i) / float(kLen));
  }
  inst->process(0, pmo::kAllLanes, sig);
  for (int i = 0; i < kBlk; ++i) {
    CAPTURE(i);
    CHECK(out_b[size_t(i)][1] == 0.0f);
    CHECK(out_b[size_t(i)][0] == float(i + 1));
    CHECK(out_b[size_t(i)][2] == float(i + 1));
  }

  for (int i = 0; i < kBlk; ++i) {
    in_b[size_t(i)] = pmo::f4(99.0f);
    w_b[size_t(i)] = pmo::f4(0.0f, i < 8 ? 1.0f : 0.0f, 0.0f, 0.0f);
    p_b[size_t(i)] = pmo::f4(float(i) / float(kLen));
  }
  inst->process(0, pmo::kAllLanes, sig);
  for (int i = 0; i < kBlk; ++i) {
    w_b[size_t(i)] = pmo::f4(0.0f);
    p_b[size_t(i)] = pmo::f4(float(i) / float(kLen));
  }
  inst->process(0, pmo::kAllLanes, sig);
  for (int i = 0; i < kBlk; ++i) {
    CAPTURE(i);
    const float exp = i < 8 ? 99.0f : 0.0f;
    CHECK(out_b[size_t(i)][1] == exp);
  }
}

TEST_CASE("table: bad samples on all three Inlets stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kLen = 16;
  constexpr int kFrames = 64;
  const float len_s = float(kLen) / kSmallSr;
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals one = const_lanes(1, kFrames, 1.0f);
  for (int which = 0; which < 3; ++which) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 3.0f);
      LaneSignals write = const_lanes(1, kFrames, 0.0f);
      LaneSignals pos = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 8; ++i) {
        if (which == 0)
          in[0][size_t(i)] = bad;
        else if (which == 1)
          write[0][size_t(i)] = bad;
        else
          pos[0][size_t(i)] = bad;
      }
      for (int i = 16; i < 32; ++i) write[0][size_t(i)] = 1.0f;
      const RigResult r =
          run_table(ids, in, write, pos, one, const_lanes(1, kFrames, len_s), zero, one, 1);
      require_finite_bounded(r);
      for (int i = 32; i < kFrames; ++i) {
        CAPTURE(which);
        CAPTURE(bad);
        CAPTURE(i);
        CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == 3.0f);
      }
    }
  }
}

TEST_CASE("table: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 512;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 9801);
    const LaneSignals write = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9802);
    const LaneSignals pos = random_lane_signals(lanes, kFrames, -1.5f, 2.5f, 9803);
    const LaneSignals len = random_lane_signals(lanes, kFrames, 0.01f, 0.2f, 9804);
    const LaneSignals off = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9805);
    std::vector<float> models(size_t(lanes), 0.0f);
    std::vector<float> reads(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) {
      models[size_t(l)] = float(l % 2);
      reads[size_t(l)] = float((l / 2) % 2);
    }
    const RigResult rs = run_table<TableScalar>(ids, in, write, pos, const_per_lane(models, kFrames),
                                                len, off, const_per_lane(reads, kFrames), lanes);
    const RigResult rv = run_table<Table>(ids, in, write, pos, const_per_lane(models, kFrames),
                                          len, off, const_per_lane(reads, kFrames), lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("table: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -2.0f, 2.0f, 9901);
  const LaneSignals write = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9902);
  const LaneSignals pos = random_lane_signals(4, kFrames, -1.0f, 2.0f, 9903);
  const LaneSignals len = random_lane_signals(4, kFrames, 0.01f, 0.1f, 9904);
  const LaneSignals off = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9905);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const LaneSignals read = const_per_lane({0, 0, 1, 1}, kFrames);
  const RigResult r1 = run_table(ids, in, write, pos, model, len, off, read, 4, 1);
  const RigResult r64 = run_table(ids, in, write, pos, model, len, off, read, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("table: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Table>();
}

TEST_CASE("table: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<Table>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr, 1.0));
  rig.set_inlet(ids.write, const_lanes(16, kFrames, 1.0f));
  rig.set_inlet(ids.position, sweep_lanes(16, kFrames, 0.0f, 1.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.length, const_lanes(16, kFrames, 0.1f));
  rig.set_param(ids.position_offset, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.read, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "table");
}
