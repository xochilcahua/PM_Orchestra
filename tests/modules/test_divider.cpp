// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/dsp/u4.h>
#include <pmo/module_instance.h>
#include <pmo/testing/module_rig.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "block_checks.h"
#include "divider/divider.h"
#include "module_checks.h"
#include "support/bits.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::divider_block::Divider;
using pmo::divider_block::DividerScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int clock = find_inlet<Divider>("clock");
  int reset = find_inlet<Divider>("reset");
  int out = find_outlet<Divider>("out");
  int model = find_param<Divider>("model");
  int amount = find_param<Divider>("amount");
  int offset = find_param<Divider>("offset");
};

int pulse_len(float sr) {
  const int n = int(std::floor(double(sr) * 0.001 + 0.5));
  return n > 1 ? n : 1;
}

int round_half_up(double x) { return int(std::floor(x + 0.5)); }

int pos_mod(int a, int m) {
  const int r = a % m;
  return r < 0 ? r + m : r;
}

std::vector<int64_t> pulse_starts(const std::vector<float>& out) {
  std::vector<int64_t> starts;
  for (size_t i = 0; i < out.size(); ++i) {
    if (out[i] > 0.5f && (i == 0 || out[i - 1] <= 0.5f)) starts.push_back(int64_t(i));
  }
  return starts;
}

bool expected_divide_fires(uint32_t rise_count, uint32_t amount, uint32_t offset) {
  const uint64_t shifted = uint64_t(rise_count) + uint64_t(amount) * 64u - uint64_t(offset);
  return (shifted % uint64_t(amount)) == 0;
}

std::vector<int64_t> direct_divider_scalar(const Ids& ids, float model, float amount, float offset) {
  constexpr float kDirectSr = 400.0f;
  constexpr int kStride = pmo::kMaxFrames;
  constexpr int kFrames = 32;
  pmo::divider_block::DividerScalar mod;
  mod.prepare(pmo::Setup{kDirectSr, kStride});
  mod.reset();
  const size_t n_in = Divider::info.inlets.size();
  const size_t n_param = Divider::info.params.size();
  const size_t n_out = Divider::info.outlets.size();
  std::vector<float> in_buf(n_in * size_t(kStride), 0.0f);
  std::vector<float> param_buf(n_param * size_t(kStride), 0.0f);
  std::vector<float> out_buf(n_out * size_t(kStride), 0.0f);
  for (int i = 0; i < kFrames; ++i) {
    in_buf[size_t(ids.clock * kStride + i)] = (i >= 2 && i % 2 == 0) ? 1.0f : 0.0f;
    param_buf[size_t(ids.model * kStride + i)] = model;
    param_buf[size_t(ids.amount * kStride + i)] = amount;
    param_buf[size_t(ids.offset * kStride + i)] = offset;
  }
  std::unique_ptr<bool[]> connected(new bool[n_in]);
  for (size_t k = 0; k < n_in; ++k) connected[k] = true;
  std::vector<pmo::LaneBits> steady(n_param, 0);
  pmo::Rng rngs[4];
  pmo::Transport tr{};
  pmo::GroupSignals sig{};
  sig.frames = kFrames;
  sig.connected = connected.get();
  sig.steady = steady.data();
  sig.rngs = rngs;
  sig.transport = &tr;
  pmo::LaneIo io(sig, 0, false, in_buf.data(), param_buf.data(), out_buf.data(), kStride);
  mod.process(io);
  std::vector<float> out(size_t(kFrames), 0.0f);
  for (int i = 0; i < kFrames; ++i) out[size_t(i)] = out_buf[size_t(ids.out * kStride + i)];
  return pulse_starts(out);
}

std::array<std::vector<int64_t>, 4> direct_divider_simd(const Ids& ids, float model, float amount,
                                                       float offset) {
  constexpr float kDirectSr = 400.0f;
  constexpr int kStride = pmo::kMaxFrames;
  constexpr int kFrames = 32;
  pmo::divider_block::Divider mod;
  mod.prepare(pmo::Setup{kDirectSr, kStride});
  mod.reset(pmo::m4::all());
  const size_t n_in = Divider::info.inlets.size();
  const size_t n_param = Divider::info.params.size();
  const size_t n_out = Divider::info.outlets.size();
  std::vector<pmo::f4> in_buf(n_in * size_t(kStride), pmo::f4(0.0f));
  std::vector<pmo::f4> param_buf(n_param * size_t(kStride), pmo::f4(0.0f));
  std::vector<pmo::f4> out_buf(n_out * size_t(kStride), pmo::f4(0.0f));
  for (int i = 0; i < kFrames; ++i) {
    const float clock_value = (i >= 2 && i % 2 == 0) ? 1.0f : 0.0f;
    in_buf[size_t(ids.clock * kStride + i)] = pmo::f4(clock_value);
    param_buf[size_t(ids.model * kStride + i)] = pmo::f4(model);
    param_buf[size_t(ids.amount * kStride + i)] = pmo::f4(amount);
    param_buf[size_t(ids.offset * kStride + i)] = pmo::f4(offset);
  }
  std::unique_ptr<bool[]> connected(new bool[n_in]);
  for (size_t k = 0; k < n_in; ++k) connected[k] = true;
  std::vector<pmo::LaneBits> steady(n_param, 0);
  std::vector<const pmo::f4*> in_ptrs(n_in);
  for (size_t k = 0; k < n_in; ++k) in_ptrs[k] = in_buf.data() + k * size_t(kStride);
  std::vector<const pmo::f4*> param_ptrs(n_param);
  for (size_t k = 0; k < n_param; ++k) param_ptrs[k] = param_buf.data() + k * size_t(kStride);
  std::vector<pmo::f4*> out_ptrs(n_out);
  for (size_t k = 0; k < n_out; ++k) out_ptrs[k] = out_buf.data() + k * size_t(kStride);
  pmo::Rng rngs[4];
  pmo::Transport tr{};
  pmo::GroupSignals sig{};
  sig.frames = kFrames;
  sig.inlets = in_ptrs.data();
  sig.connected = connected.get();
  sig.params = param_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &tr;
  pmo::GroupIo io(sig, 0);
  mod.process(io);
  std::array<std::vector<int64_t>, 4> result;
  for (int lane = 0; lane < 4; ++lane) {
    std::vector<float> out(size_t(kFrames), 0.0f);
    for (int i = 0; i < kFrames; ++i)
      out[size_t(i)] = out_buf[size_t(ids.out * kStride + i)][lane];
    result[size_t(lane)] = pulse_starts(out);
  }
  return result;
}

void check_binary(const RigResult& r) {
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

LaneSignals make_clock_frames(int frames, const std::vector<int>& rises) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int r : rises)
    if (r >= 0 && r < frames) s[0][size_t(r)] = 1.0f;
  return s;
}

template <class M = Divider>
RigResult run_divider(const Ids& ids, const LaneSignals& clock, const LaneSignals& reset,
                      const LaneSignals& model, const LaneSignals& amount,
                      const LaneSignals& offset, int lanes, int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 303});
  rig.set_inlet(ids.clock, clock);
  rig.set_inlet(ids.reset, reset);
  rig.set_param(ids.model, model);
  rig.set_param(ids.amount, amount);
  rig.set_param(ids.offset, offset);
  return rig.run(int(clock[0].size()));
}

void run_10min_divider_check(const Ids& ids, int model_val, int amount_val, int offset_val,
                             int64_t period_frames) {
  constexpr int kBlk = 64;
  constexpr int64_t kTotalFrames = 600ll * 48000ll;
  DividerScalar mod;
  mod.prepare(pmo::Setup{kSr, kBlk});
  mod.reset();

  const int n_in = int(Divider::info.inlets.size());
  const int n_param = int(Divider::info.params.size());
  const int n_out = int(Divider::info.outlets.size());
  std::vector<float> in_buf(size_t(n_in * kBlk), 0.0f);
  std::vector<float> param_buf(size_t(n_param * kBlk), 0.0f);
  std::vector<float> out_buf(size_t(n_out * kBlk), 0.0f);
  for (int i = 0; i < kBlk; ++i) {
    param_buf[size_t(ids.model * kBlk + i)] = float(model_val);
    param_buf[size_t(ids.amount * kBlk + i)] = float(amount_val);
    param_buf[size_t(ids.offset * kBlk + i)] = float(offset_val);
  }
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) connected[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(size_t(n_param), 0);
  pmo::Rng rngs[4];
  pmo::Transport tr{120.0, 0.0, true};
  pmo::GroupSignals sig;
  sig.frames = kBlk;
  sig.connected = connected.get();
  sig.steady = steady.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  const pmo::DenormalGuard guard;
  float prev_out = 0.0f;
  int64_t next_expected_idx = 0;
  std::vector<int64_t> expected;
  const int64_t num_rises = (kTotalFrames + period_frames - 1) / period_frames;
  if (model_val == 0) {
    for (int64_t n = 0; n < num_rises; ++n) {
      if (pos_mod(int(n) - offset_val, amount_val) == 0) expected.push_back(n * period_frames);
    }
  } else {
    expected.push_back(0);
    for (int64_t n = 1; n < num_rises; ++n) {
      const int64_t base = n * period_frames;
      for (int k = 0; k < amount_val; ++k) {
        const int64_t off = int64_t(std::floor(double(k) * double(period_frames) / double(amount_val) + 0.5));
        if (base + off < kTotalFrames) expected.push_back(base + off);
      }
    }
  }

  for (int64_t base = 0; base < kTotalFrames; base += kBlk) {
    const bool fresh = base == 0;
    if (base == kBlk)
      for (int p = 0; p < n_param; ++p) steady[size_t(p)] = pmo::kAllLanes;
    for (int i = 0; i < kBlk; ++i) {
      const int64_t gf = base + i;
      in_buf[size_t(ids.clock * kBlk + i)] = (gf % period_frames == 0) ? 1.0f : 0.0f;
    }
    pmo::LaneIo io(sig, 0, fresh, in_buf.data(), param_buf.data(), out_buf.data(), kBlk);
    mod.process(io);
    const float* out = out_buf.data() + ids.out * kBlk;
    for (int i = 0; i < kBlk; ++i) {
      const float ov = out[i];
      if (ov > 0.5f && prev_out <= 0.5f) {
        REQUIRE(size_t(next_expected_idx) < expected.size());
        const int64_t exp_f = expected[size_t(next_expected_idx)];
        const int64_t act_f = base + i;
        if (act_f != exp_f) {
          CAPTURE(model_val);
          CAPTURE(amount_val);
          CAPTURE(offset_val);
          CAPTURE(next_expected_idx);
          CAPTURE(exp_f);
          CAPTURE(act_f);
          REQUIRE(act_f == exp_f);
        }
        ++next_expected_idx;
      }
      prev_out = ov;
    }
  }
  CAPTURE(model_val);
  CAPTURE(amount_val);
  CAPTURE(offset_val);
  CHECK(size_t(next_expected_idx) == expected.size());
}

}

TEST_CASE("divider: ports, group, Parameter ranges, defaults and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Divider::info.type) == "divider");
  CHECK(std::string(Divider::info.group) == "Clock");
  CHECK(Divider::info.inlets.size() == 2);
  CHECK(Divider::info.outlets.size() == 1);
  CHECK(Divider::info.params.size() == 3);
  CHECK(std::string(Divider::info.inlets[size_t(ids.clock)].label) == "Clock");
  CHECK(std::string(Divider::info.inlets[size_t(ids.reset)].label) == "Reset");
  CHECK(std::string(Divider::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Divider::info.params[size_t(ids.model)];
  check_choice_options(model, {"Divide", "Multiply"});
  CHECK(model.def == 0.0f);

  const auto& amount = Divider::info.params[size_t(ids.amount)];
  CHECK(std::string(amount.label) == "By");
  CHECK(amount.min == 1.0f);
  CHECK(amount.max == 64.0f);
  CHECK(amount.def == 2.0f);

  const auto& offset = Divider::info.params[size_t(ids.offset)];
  CHECK(std::string(offset.label) == "Offset");
  CHECK(offset.min == 0.0f);
  CHECK(offset.max == 63.0f);
  CHECK(offset.def == 0.0f);
}

TEST_CASE("divider: Divide handles negative modulo, rounding halves-up and simultaneous Reset") {
  const Ids ids;
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 64;
  std::vector<int> rises;
  for (int i = 0; i < 20; ++i) rises.push_back(i * 2);
  const LaneSignals clk = make_clock_frames(kFrames, rises);

  SUBCASE("amount 4 offset 1 fires on n = 1, 5, 9, 13, 17") {
    const RigResult r = run_divider(ids, clk, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f),
                                    const_lanes(1, kFrames, 1.0f), 1, kBlock, kTestSr);
    check_binary(r);
    const auto starts = pulse_starts(r.outlets[size_t(ids.out)][0]);
    const std::vector<int64_t> exp = {2, 10, 18, 26, 34};
    CHECK(starts == exp);
  }

  SUBCASE("offset > amount (amount 3 offset 5) fires on n = 2, 5, 8, 11, 14, 17") {
    const RigResult r = run_divider(ids, clk, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 3.0f),
                                    const_lanes(1, kFrames, 5.0f), 1, kBlock, kTestSr);
    const auto starts = pulse_starts(r.outlets[size_t(ids.out)][0]);
    const std::vector<int64_t> exp = {4, 10, 16, 22, 28, 34};
    CHECK(starts == exp);
  }

  SUBCASE("rounding halves upwards: 1.5 -> 2, 1.499999 -> 1, 0.5 -> 1") {
    const RigResult r1 = run_divider(ids, clk, const_lanes(1, kFrames, 0.0f),
                                     const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.5f),
                                     const_lanes(1, kFrames, 0.5f), 1, kBlock, kTestSr);
    const auto s1 = pulse_starts(r1.outlets[size_t(ids.out)][0]);
    const std::vector<int64_t> exp1 = {2, 6, 10, 14, 18, 22, 26, 30, 34, 38};
    CHECK(s1 == exp1);

    const RigResult r2 = run_divider(ids, clk, const_lanes(1, kFrames, 0.0f),
                                     const_lanes(1, kFrames, 0.0f),
                                     const_lanes(1, kFrames, 1.499999f),
                                     const_lanes(1, kFrames, 0.0f), 1, kBlock, kTestSr);
    CHECK(pulse_starts(r2.outlets[size_t(ids.out)][0]).size() == 20);
  }

  SUBCASE("Reset on same frame as Clock sets n = 0 before counting") {
    const LaneSignals rst = make_clock_frames(kFrames, {6});
    const RigResult r = run_divider(ids, clk, rst, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 4.0f), const_lanes(1, kFrames, 0.0f),
                                    1, kBlock, kTestSr);
    const auto starts = pulse_starts(r.outlets[size_t(ids.out)][0]);
    const std::vector<int64_t> exp = {0, 6, 14, 22, 30, 38};
    CHECK(starts == exp);
  }
}

TEST_CASE("divider: Divide fires matches uint64 remainder for every Amount and Offset") {
  const std::vector<uint32_t> counts = {
      0u,
      1u,
      2u,
      0xFFFFu,
      0x10000u,
      (uint32_t(1) << 24) - 3u,
      (uint32_t(1) << 24) - 2u,
      (uint32_t(1) << 24) - 1u,
      uint32_t(1) << 24,
      (uint32_t(1) << 24) + 1u,
      (uint32_t(1) << 24) + 2u,
      (uint32_t(1) << 24) + 65535u,
      (uint32_t(1) << 24) + 65536u,
      0x7FFFFFFFu,
      0x80000000u,
      0xFFFF0000u,
      0xFFFFFF00u,
      0xFFFFFFFDu,
      0xFFFFFFFEu,
      0xFFFFFFFFu};
  int mismatches = 0;
  for (uint32_t amount = 1; amount <= 64; ++amount) {
    for (uint32_t offset = 0; offset <= 63; ++offset) {
      for (uint32_t n : counts) {
        const bool expected = expected_divide_fires(n, amount, offset);
        const bool got = pmo::divider_block::divide_fires(n, amount, offset);
        if (got != expected) {
          if (mismatches < 8) {
            CAPTURE(n);
            CAPTURE(amount);
            CAPTURE(offset);
            CHECK(got == expected);
          }
          ++mismatches;
        }
      }
      for (size_t i = 0; i < counts.size(); i += 4) {
        const pmo::dsp::u4 nv(counts[i], counts[i + 1], counts[i + 2], counts[i + 3]);
        const pmo::m4 got =
            pmo::divider_block::divide_fires(nv, pmo::dsp::u4(amount), pmo::dsp::u4(offset));
        for (int lane = 0; lane < 4; ++lane) {
          const bool expected = expected_divide_fires(counts[i + size_t(lane)], amount, offset);
          if (got[lane] != expected) {
            if (mismatches < 8) {
              CAPTURE(counts[i + size_t(lane)]);
              CAPTURE(amount);
              CAPTURE(offset);
              CAPTURE(lane);
              CHECK(got[lane] == expected);
            }
            ++mismatches;
          }
        }
      }
    }
  }
  CHECK(mismatches == 0);
}

TEST_CASE("divider: Multiply due matches exact 64-bit formula up to 400000-frame periods") {
  const uint32_t periods[] = {0u,      1u,       2u,       3u,       17u,      999u,
                              1000u,   65535u,   65536u,   99999u,   100000u,  399999u,
                              400000u, 800000u,  0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu};
  int mismatches = 0;
  for (uint32_t period : periods) {
    for (uint32_t amount = 1; amount <= 64; ++amount) {
      for (uint32_t k = 1; k < amount; ++k) {
        const uint32_t expected = uint32_t(
            (uint64_t(k) * uint64_t(period) + uint64_t(amount / 2u)) / uint64_t(amount));
        const uint32_t got = pmo::divider_block::multiply_due(k, period, amount);
        if (got != expected) {
          if (mismatches < 8) {
            CAPTURE(k);
            CAPTURE(period);
            CAPTURE(amount);
            CHECK(got == expected);
          }
          ++mismatches;
        }
      }
      for (uint32_t base = 1; base < amount; base += 4) {
        uint32_t ks[4];
        uint32_t expecteds[4];
        for (int lane = 0; lane < 4; ++lane) {
          const uint32_t k = (base + uint32_t(lane) < amount) ? base + uint32_t(lane) : base;
          ks[lane] = k;
          expecteds[lane] = uint32_t(
              (uint64_t(k) * uint64_t(period) + uint64_t(amount / 2u)) / uint64_t(amount));
        }
        const pmo::dsp::u4 got = pmo::divider_block::multiply_due(
            pmo::dsp::u4::load(ks), pmo::dsp::u4(period), pmo::dsp::u4(amount));
        for (int lane = 0; lane < 4; ++lane) {
          if (got[lane] != expecteds[lane]) {
            if (mismatches < 8) {
              CAPTURE(ks[lane]);
              CAPTURE(period);
              CAPTURE(amount);
              CAPTURE(lane);
              CHECK(got[lane] == expecteds[lane]);
            }
            ++mismatches;
          }
        }
      }
    }
  }
  pmot::XorShift rng(7301);
  for (int sample = 0; sample < 4096; ++sample) {
    const uint32_t period = rng.next() % 400001u;
    const uint32_t amount = 1u + rng.next() % 64u;
    const uint32_t k = amount > 1 ? 1u + rng.next() % (amount - 1u) : 1u;
    const uint32_t expected = uint32_t(
        (uint64_t(k) * uint64_t(period) + uint64_t(amount / 2u)) / uint64_t(amount));
    const uint32_t got = pmo::divider_block::multiply_due(k, period, amount);
    if (got != expected) {
      if (mismatches < 8) {
        CAPTURE(k);
        CAPTURE(period);
        CAPTURE(amount);
        CHECK(got == expected);
      }
      ++mismatches;
    }
  }
  CHECK(mismatches == 0);
}

TEST_CASE("divider: Multiply over a 400000-frame period places pulses on the exact frames") {
  const Ids ids;
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 800000;
  constexpr int kPeriod = 400000;
  constexpr int kAmount = 64;
  LaneSignals clk(4, std::vector<float>(size_t(kFrames), 0.0f));
  for (int lane = 0; lane < 4; ++lane) {
    clk[size_t(lane)][0] = 1.0f;
    clk[size_t(lane)][size_t(kPeriod)] = 1.0f;
  }
  const RigResult r =
      run_divider(ids, clk, const_lanes(4, kFrames, 0.0f), const_lanes(4, kFrames, 1.0f),
                  const_lanes(4, kFrames, float(kAmount)), const_lanes(4, kFrames, 0.0f), 4, 64,
                  kTestSr);
  std::vector<int64_t> expected = {0, kPeriod};
  for (int k = 1; k < kAmount; ++k) {
    const int64_t due =
        int64_t((uint64_t(k) * uint64_t(kPeriod) + uint64_t(kAmount / 2)) / uint64_t(kAmount));
    expected.push_back(kPeriod + due);
  }
  for (int lane = 0; lane < 4; ++lane) {
    CAPTURE(lane);
    CHECK(pulse_starts(r.outlets[size_t(ids.out)][size_t(lane)]) == expected);
  }
}

TEST_CASE("divider: Multiply does not make up pulses once the period is over") {
  const Ids ids;
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 64;
  const LaneSignals clk = make_clock_frames(kFrames, {2, 12});
  const LaneSignals mult = const_lanes(1, kFrames, 1.0f);
  for (int rise_at : {15, 22, 23, 30, 40}) {
    LaneSignals amount = const_lanes(1, kFrames, 1.0f);
    for (int i = rise_at; i < kFrames; ++i) amount[0][size_t(i)] = 4.0f;
    const RigResult rs =
        run_divider<DividerScalar>(ids, clk, const_lanes(1, kFrames, 0.0f), mult, amount,
                                   const_lanes(1, kFrames, 0.0f), 1, kBlock, kTestSr);
    const RigResult rv = run_divider(ids, clk, const_lanes(1, kFrames, 0.0f), mult, amount,
                                     const_lanes(1, kFrames, 0.0f), 1, kBlock, kTestSr);
    require_bit_exact_all(rs, rv);
    const std::vector<int64_t> expected =
        rise_at < 22 ? std::vector<int64_t>{2, 12, 15, 17, 20} : std::vector<int64_t>{2, 12};
    CAPTURE(rise_at);
    CHECK(pulse_starts(rs.outlets[size_t(ids.out)][0]) == expected);
    CHECK(pulse_starts(rv.outlets[size_t(ids.out)][0]) == expected);
  }
}

TEST_CASE("divider: invalid Amount and Offset clamp before casts in scalar and SIMD") {
  const Ids ids;
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  const float neg_inf = -inf;
  std::vector<int64_t> every_rise;
  for (int i = 2; i <= 30; i += 2) every_rise.push_back(i);
  for (float bad : {nan, inf, neg_inf}) {
    const bool positive_inf = bad == inf;
    const std::vector<int64_t> expected_amount =
        positive_inf ? std::vector<int64_t>{2} : every_rise;
    const std::vector<int64_t> expected_offset =
        positive_inf ? std::vector<int64_t>{8, 16, 24} : std::vector<int64_t>{2, 10, 18, 26};
    const auto scalar_amount = direct_divider_scalar(ids, 0.0f, bad, 0.0f);
    const auto simd_amount = direct_divider_simd(ids, 0.0f, bad, 0.0f);
    CAPTURE(bad);
    CHECK(scalar_amount == expected_amount);
    for (int lane = 0; lane < 4; ++lane) {
      CAPTURE(lane);
      CHECK(simd_amount[size_t(lane)] == expected_amount);
    }
    const auto scalar_offset = direct_divider_scalar(ids, 0.0f, 4.0f, bad);
    const auto simd_offset = direct_divider_simd(ids, 0.0f, 4.0f, bad);
    CHECK(scalar_offset == expected_offset);
    for (int lane = 0; lane < 4; ++lane) {
      CAPTURE(lane);
      CHECK(simd_offset[size_t(lane)] == expected_offset);
    }
  }
}

TEST_CASE("divider: Multiply places pulses at round(k * period / amount), handles slow/fast and Reset") {
  const Ids ids;
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 128;

  SUBCASE("before second Rise only Rises pass; then odd period 17 divided by 4") {
    const LaneSignals clk = make_clock_frames(kFrames, {4, 21, 50, 56, 90});
    const RigResult r_off0 = run_divider(ids, clk, const_lanes(1, kFrames, 0.0f),
                                         const_lanes(1, kFrames, 1.0f),
                                         const_lanes(1, kFrames, 4.0f),
                                         const_lanes(1, kFrames, 0.0f), 1, kBlock, kTestSr);
    const RigResult r_off9 = run_divider(ids, clk, const_lanes(1, kFrames, 0.0f),
                                         const_lanes(1, kFrames, 1.0f),
                                         const_lanes(1, kFrames, 4.0f),
                                         const_lanes(1, kFrames, 9.0f), 1, kBlock, kTestSr);
    require_bit_exact_all(r_off0, r_off9);
    check_binary(r_off0);

    std::vector<int64_t> exp;
    exp.push_back(4);
    for (int k = 0; k < 4; ++k) exp.push_back(21 + round_half_up(double(k) * 17.0 / 4.0));
    for (int k = 0; k < 4; ++k) {
      const int64_t t = 50 + round_half_up(double(k) * 29.0 / 4.0);
      if (t < 56) exp.push_back(t);
    }
    for (int k = 0; k < 4; ++k) exp.push_back(56 + round_half_up(double(k) * 6.0 / 4.0));
    for (int k = 0; k < 4; ++k) {
      const int64_t t = 90 + round_half_up(double(k) * 34.0 / 4.0);
      if (t < kFrames) exp.push_back(t);
    }
    std::vector<float> expected(size_t(kFrames), 0.0f);
    for (int64_t t : exp) expected[size_t(t)] = 1.0f;
    CHECK(r_off0.outlets[size_t(ids.out)][0] == expected);
  }

  SUBCASE("Reset clears measured period even when simultaneous with Clock") {
    const LaneSignals clk = make_clock_frames(kFrames, {4, 24, 44, 64});
    const LaneSignals rst = make_clock_frames(kFrames, {44});
    const RigResult r = run_divider(ids, clk, rst, const_lanes(1, kFrames, 1.0f),
                                    const_lanes(1, kFrames, 4.0f), const_lanes(1, kFrames, 0.0f),
                                    1, kBlock, kTestSr);
    const std::vector<int64_t> exp = {4, 24, 29, 34, 39, 44, 64, 69, 74, 79};
    CHECK(pulse_starts(r.outlets[size_t(ids.out)][0]) == exp);
  }

  SUBCASE("pulse duration at 48 kHz is 1 ms") {
    const int plen = pulse_len(kSr);
    const LaneSignals clk = make_clock_frames(512, {100});
    const RigResult r = run_divider(ids, clk, const_lanes(1, 512, 0.0f),
                                    const_lanes(1, 512, 0.0f), const_lanes(1, 512, 1.0f),
                                    const_lanes(1, 512, 0.0f), 1, kBlock, kSr);
    const auto& out = r.outlets[size_t(ids.out)][0];
    CHECK(out[99] == 0.0f);
    CHECK(out[100] == 1.0f);
    CHECK(out[size_t(100 + plen - 1)] == 1.0f);
    CHECK(out[size_t(100 + plen)] == 0.0f);
  }
}

TEST_CASE("divider: 10 minutes at 48 kHz hits exact frames for Divide and Multiply") {
  const Ids ids;
  run_10min_divider_check(ids, 0, 7, 3, 2400);
  run_10min_divider_check(ids, 1, 5, 0, 2401);
}

TEST_CASE("divider: audio-rate movement of By and Offset keeps output binary and clean") {
  const Ids ids;
  constexpr int kFrames = 1024;
  std::vector<int> rises;
  for (int i = 0; i < kFrames; i += 64) rises.push_back(i);
  const LaneSignals clk = make_clock_frames(kFrames, rises);
  const LaneSignals amount = sweep_lanes(1, kFrames, 1.0f, 16.0f);
  const LaneSignals offset = sweep_lanes(1, kFrames, 0.0f, 15.0f);
  for (int m : {0, 1}) {
    const RigResult r = run_divider(ids, clk, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, float(m)), amount, offset, 1);
    check_binary(r);
    CHECK(!pulse_starts(r.outlets[size_t(ids.out)][0]).empty());
  }
}

TEST_CASE("divider: bad samples on both Inlets stay binary within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (int m : {0, 1}) {
    for (int which = 0; which < 2; ++which) {
      for (float bad : bad_inlet_values()) {
        LaneSignals clk = const_lanes(1, kFrames, 0.0f);
        LaneSignals rst = const_lanes(1, kFrames, 0.0f);
        for (int i = 0; i < 16; ++i) {
          if (which == 0)
            clk[0][size_t(i)] = bad;
          else
            rst[0][size_t(i)] = bad;
        }
        rst[0][100] = 1.0f;
        clk[0][100] = 1.0f;
        const RigResult r = run_divider(ids, clk, rst, const_lanes(1, kFrames, float(m)),
                                        const_lanes(1, kFrames, 2.0f),
                                        const_lanes(1, kFrames, 0.0f), 1);
        require_finite_bounded(r, 1.0);
        check_binary(r);
        CHECK(r.outlets[size_t(ids.out)][0][100] == 1.0f);
      }
    }
  }
}

TEST_CASE("divider: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes across block sizes") {
  const Ids ids;
  constexpr int kFrames = 512;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals clk = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5301);
    const LaneSignals rst = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5302);
    const LaneSignals amount = random_lane_signals(lanes, kFrames, 1.0f, 64.0f, 5303);
    const LaneSignals offset = random_lane_signals(lanes, kFrames, 0.0f, 63.0f, 5304);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    for (int block : {1, 2, 4, 8, 16, 32, 64}) {
      CAPTURE(lanes);
      CAPTURE(block);
      const RigResult rs = run_divider<DividerScalar>(
          ids, clk, rst, const_per_lane(models, kFrames), amount, offset, lanes, block);
      const RigResult rv = run_divider<Divider>(
          ids, clk, rst, const_per_lane(models, kFrames), amount, offset, lanes, block);
      require_bit_exact_all(rs, rv);
    }
  }
}

TEST_CASE("divider: every block size from 1 to 64 gives bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals clk = random_lane_signals(4, kFrames, 0.0f, 1.0f, 5401);
  const LaneSignals rst = random_lane_signals(4, kFrames, 0.0f, 1.0f, 5402);
  const LaneSignals amount = random_lane_signals(4, kFrames, 1.0f, 64.0f, 5403);
  const LaneSignals offset = random_lane_signals(4, kFrames, 0.0f, 63.0f, 5404);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r64 = run_divider(ids, clk, rst, model, amount, offset, 4, 64);
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const RigResult r = run_divider(ids, clk, rst, model, amount, offset, 4, block);
    require_bit_exact_all(r64, r);
  }
}

TEST_CASE("divider: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Divider>();
}

TEST_CASE("divider: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  LaneSignals clk(16, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 16; ++l)
    for (int i = 0; i < kFrames; i += 2400) clk[size_t(l)][size_t(i)] = 1.0f;
  ModuleRig rig = ModuleRig::of<Divider>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.clock, clk);
  rig.set_inlet(ids.reset, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.amount, const_lanes(16, kFrames, 4.0f));
  rig.set_param(ids.offset, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "divider");
}

TEST_CASE("divider: tells the Engine that a multiplied pulse is still to come, and nothing afterwards") {
  constexpr int kFrames = 4800;
  LaneSignals clock(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int start : {0, 2400})
    for (int i = 0; i < 48; ++i) clock[0][size_t(start + i)] = 1.0f;
  const auto wait_after = [&](int frames) {
    ModuleRig rig = ModuleRig::of<Divider>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 1});
    LaneSignals heard(1, std::vector<float>(clock[0].begin(), clock[0].begin() + frames));
    rig.set_inlet(Divider::kClock, heard);
    rig.set_param(Divider::kModel, const_lanes(1, frames, 1.0f));
    rig.set_param(Divider::kAmount, const_lanes(1, frames, 2.0f));
    rig.set_param(Divider::kOffset, const_lanes(1, frames, 0.0f));
    rig.run(frames);
    return rig.max_silent_frames();
  };
  CHECK(wait_after(2400) == 0);
  CHECK(wait_after(3200) == pmo::kEventWaiting);
  CHECK(wait_after(4800) == 0);
}
