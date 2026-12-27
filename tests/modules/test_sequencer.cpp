// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/registry.h>
#include <pmo/rng.h>
#include <pmo/testing/module_rig.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "sequencer/sequencer.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::Json;
using pmo::sequencer_block::Sequencer;
using pmo::sequencer_block::SequencerScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int clock = find_inlet<Sequencer>("clock");
  int reset = find_inlet<Sequencer>("reset");
  int value = find_outlet<Sequencer>("value");
  int gate = find_outlet<Sequencer>("gate");
  int pulse = find_outlet<Sequencer>("pulse");
  int phase = find_outlet<Sequencer>("phase");
  int model = find_param<Sequencer>("model");
  int steps = find_param<Sequencer>("steps");
  int gate_length = find_param<Sequencer>("gate_length");
  int offset = find_param<Sequencer>("offset");
};

struct StepSpec {
  double value = 0.0;
  bool gate = true;
  int length = 1;
};

int round_half_up(double x) {
  const double f = std::floor(x);
  return int((x - f) >= 0.5 ? f + 1.0 : f);
}

uint64_t pulse_len(float sr) {
  const int n = round_half_up(double(sr) * 0.001);
  return uint64_t(n > 1 ? n : 1);
}

std::vector<StepSpec> default_steps() { return std::vector<StepSpec>(16, StepSpec{}); }

Json make_seq_json(const std::vector<StepSpec>& steps) {
  Json arr = Json::array();
  for (const StepSpec& s : steps)
    arr.push_back(Json{{"value", s.value}, {"gate", s.gate}, {"length", s.length}});
  return Json{{"steps", arr}};
}

struct RefOut {
  std::vector<float> value;
  std::vector<float> gate;
  std::vector<float> pulse;
  std::vector<float> phase;
  std::vector<int> step_at;
};

RefOut ref_sequencer(const std::vector<StepSpec>& data, const std::vector<float>& clk,
                     const std::vector<float>& rst, int model, const std::vector<float>& steps_p,
                     const std::vector<float>& gate_len_p, const std::vector<float>& offset_p,
                     float sr, uint64_t seed, uint32_t lane) {
  const size_t total = clk.size();
  RefOut out;
  out.value.assign(total, 0.0f);
  out.gate.assign(total, 0.0f);
  out.pulse.assign(total, 0.0f);
  out.phase.assign(total, 0.0f);
  out.step_at.assign(total, 0);

  pmo::Rng rng(seed, 0, lane);
  const uint64_t plen = pulse_len(sr);
  int step = (model == 1) ? (std::clamp(round_half_up(double(steps_p[0])), 1, 16) - 1) : 0;
  int dir = 1;
  int tick = 0;
  bool has_stepped = false;
  uint64_t gate_rem = 0;
  uint64_t pulse_rem = 0;
  uint64_t last_period = uint64_t(std::max(1, round_half_up(0.1 * double(sr))));
  uint64_t frames_since_rise = 0;
  bool seen_rise = false;
  bool was_clk = false;
  bool was_rst = false;

  for (size_t i = 0; i < total; ++i) {
    const float u = rng.uniform();
    const bool clk_h = finite_ref_f(clk[i]) > 0.5f;
    const bool clk_rise = clk_h && !was_clk;
    was_clk = clk_h;
    const bool rst_h = finite_ref_f(rst[i]) > 0.5f;
    const bool rst_rise = rst_h && !was_rst;
    was_rst = rst_h;
    const int n = std::clamp(round_half_up(double(steps_p[i])), 1, 16);
    if (seen_rise) ++frames_since_rise;

    if (rst_rise) {
      step = (model == 1) ? (n - 1) : 0;
      dir = 1;
      tick = 0;
      has_stepped = false;
      gate_rem = 0;
      pulse_rem = 0;
    } else if (!has_stepped) {
      step = (model == 1) ? (n - 1) : 0;
    }

    if (clk_rise) {
      if (seen_rise) last_period = frames_since_rise > 0 ? frames_since_rise : 1;
      frames_since_rise = 0;
      seen_rise = true;
      bool entered = false;
      if (!has_stepped) {
        step = (model == 1) ? (n - 1) : 0;
        dir = 1;
        tick = 0;
        has_stepped = true;
        entered = true;
      } else {
        ++tick;
        if (tick >= data[size_t(step)].length) {
          tick = 0;
          if (model == 0) {
            step = (step + 1) % n;
          } else if (model == 1) {
            step = (step % n + n - 1) % n;
          } else if (model == 2) {
            if (n <= 1) {
              step = 0;
              dir = 1;
            } else {
              if (step >= n) step = step % n;
              int next = step + dir;
              if (next >= n) {
                dir = -1;
                next = step - 1;
              } else if (next < 0) {
                dir = 1;
                next = step + 1;
              }
              step = std::clamp(next, 0, n - 1);
            }
          } else {
            int picked = int(std::floor(double(u) * double(n)));
            if (picked >= n) picked = n - 1;
            if (picked < 0) picked = 0;
            step = picked;
          }
          entered = true;
        }
      }
      if (entered) {
        if (data[size_t(step)].gate) {
          pulse_rem = plen;
          const float gl = gate_len_p[i];
          if (gl <= 0.0f) {
            gate_rem = plen;
          } else if (gl >= 1.0f) {
            gate_rem = UINT64_MAX;
          } else {
            const int g =
                std::max(1, round_half_up(double(data[size_t(step)].length) * double(last_period) *
                                          double(gl)));
            gate_rem = uint64_t(g);
          }
        } else {
          pulse_rem = 0;
          gate_rem = 0;
        }
      }
    }

    out.value[i] = finite_ref_f(float(data[size_t(step)].value) + offset_p[i]);
    const int shown = step < n ? step : (n - 1);
    out.phase[i] = has_stepped ? finite_ref_f(float(shown) / float(n)) : 0.0f;
    out.pulse[i] = pulse_rem > 0 ? 1.0f : 0.0f;
    if (pulse_rem > 0) --pulse_rem;
    out.gate[i] = gate_rem > 0 ? 1.0f : 0.0f;
    if (gate_rem > 0 && gate_rem != UINT64_MAX) --gate_rem;
    out.step_at[i] = step;
  }
  return out;
}

template <class M = Sequencer>
RigResult run_seq(const Ids& ids, const LaneSignals& clk, const LaneSignals& rst,
                  const LaneSignals& model, const LaneSignals& steps, const LaneSignals& gate_len,
                  const LaneSignals& offset, int lanes, const Json* data = nullptr,
                  int block = kBlock, float sr = kSr, uint64_t seed = 901, bool connect_clk = true,
                  bool connect_rst = true) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = seed});
  if (connect_clk) rig.set_inlet(ids.clock, clk);
  if (connect_rst) rig.set_inlet(ids.reset, rst);
  rig.set_param(ids.model, model);
  rig.set_param(ids.steps, steps);
  rig.set_param(ids.gate_length, gate_len);
  rig.set_param(ids.offset, offset);
  if (data != nullptr) rig.set_data(data->dump());
  return rig.run(int(model[0].size()));
}

void expect_rejected(const Json& bad, const char* context) {
  std::string error;
  const auto loaded =
      pmo::load_data(pmo::entry_of<Sequencer>(), bad, pmo::Setup{kSr, kBlock}, error);
  CAPTURE(context);
  CAPTURE(error);
  CHECK(loaded == nullptr);
  CHECK(error.rfind("sequencer: ", 0) == 0);
}

void expect_accepted(const Json& good, const char* context) {
  std::string error;
  const auto loaded =
      pmo::load_data(pmo::entry_of<Sequencer>(), good, pmo::Setup{kSr, kBlock}, error);
  CAPTURE(context);
  CAPTURE(error);
  CHECK(loaded != nullptr);
}

void check_matches_ref(const Ids& ids, const RigResult& r, const RefOut& ref, size_t lane = 0) {
  const auto& v = r.outlets[size_t(ids.value)][lane];
  const auto& g = r.outlets[size_t(ids.gate)][lane];
  const auto& p = r.outlets[size_t(ids.pulse)][lane];
  const auto& ph = r.outlets[size_t(ids.phase)][lane];
  for (size_t i = 0; i < ref.value.size(); ++i) {
    if (pmot::bits(v[i]) != pmot::bits(ref.value[i]) ||
        pmot::bits(g[i]) != pmot::bits(ref.gate[i]) ||
        pmot::bits(p[i]) != pmot::bits(ref.pulse[i]) ||
        std::fabs(double(ph[i]) - double(ref.phase[i])) > 1e-6) {
      CAPTURE(lane);
      CAPTURE(i);
      require_close_abs(v[i], double(ref.value[i]), 1e-5);
      CHECK(pmot::bits(g[i]) == pmot::bits(ref.gate[i]));
      CHECK(pmot::bits(p[i]) == pmot::bits(ref.pulse[i]));
      require_close_abs(ph[i], double(ref.phase[i]), 1e-6);
    }
  }
}

}

TEST_CASE("sequencer: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Sequencer::info.type) == "sequencer");
  CHECK(std::string(Sequencer::info.group) == "Clock");
  CHECK(Sequencer::info.inlets.size() == 2);
  CHECK(Sequencer::info.outlets.size() == 4);
  CHECK(Sequencer::info.params.size() == 4);
  CHECK(std::string(Sequencer::info.inlets[size_t(ids.clock)].label) == "Clock");
  CHECK(std::string(Sequencer::info.inlets[size_t(ids.reset)].label) == "Reset");
  CHECK(std::string(Sequencer::info.outlets[size_t(ids.value)].label) == "Value");
  CHECK(std::string(Sequencer::info.outlets[size_t(ids.gate)].label) == "Gate");
  CHECK(std::string(Sequencer::info.outlets[size_t(ids.pulse)].label) == "Pulse");
  CHECK(std::string(Sequencer::info.outlets[size_t(ids.phase)].label) == "Position");

  const auto& model = Sequencer::info.params[size_t(ids.model)];
  CHECK(std::string(model.label) == "Direction");
  check_choice_options(model, {"Forward", "Reverse", "Ping-Pong", "Random"});
  CHECK(model.def == 0.0f);

  const auto& steps = Sequencer::info.params[size_t(ids.steps)];
  CHECK(std::string(steps.label) == "Steps");
  CHECK(steps.min == 1.0f);
  CHECK(steps.max == 16.0f);
  CHECK(steps.def == 8.0f);
  CHECK(steps.unit == pmo::Unit::Plain);
  CHECK(steps.curve == pmo::Curve::linear());
  CHECK(steps.jump);

  const auto& gl = Sequencer::info.params[size_t(ids.gate_length)];
  CHECK(std::string(gl.label) == "Gate Length");
  CHECK(gl.min == 0.0f);
  CHECK(gl.max == 1.0f);
  CHECK(gl.def == 0.5f);
  CHECK(gl.unit == pmo::Unit::Plain);
  CHECK(gl.curve == pmo::Curve::linear());

  const auto& off = Sequencer::info.params[size_t(ids.offset)];
  CHECK(std::string(off.label) == "Offset");
  CHECK(off.min == -100.0f);
  CHECK(off.max == 100.0f);
  CHECK(off.def == 0.0f);
  CHECK(off.unit == pmo::Unit::Plain);
  CHECK(off.curve == pmo::Curve::two_sided(1.0f));
}

TEST_CASE("sequencer: all ten worked examples match exact behaviour") {
  const Ids ids;
  constexpr int kPeriod = 4800;

  {
    constexpr int kFrames = 64;
    const LaneSignals z = const_lanes(1, kFrames, 0.0f);
    const RigResult r =
        run_seq(ids, z, z, z, const_lanes(1, kFrames, 8.0f), const_lanes(1, kFrames, 0.5f), z, 1);
    CHECK(r.outlets[size_t(ids.value)][0][0] == 0.0f);
    CHECK(r.outlets[size_t(ids.gate)][0][0] == 0.0f);
    CHECK(r.outlets[size_t(ids.pulse)][0][0] == 0.0f);
    CHECK(r.outlets[size_t(ids.phase)][0][0] == 0.0f);
  }

  {
    constexpr int kFrames = kPeriod * 5;
    std::vector<StepSpec> st = default_steps();
    st[2].value = 12.0;
    const Json data = make_seq_json(st);
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    for (int k = 0; k < 5; ++k) clk[0][size_t(k * kPeriod)] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f),
                                const_lanes(1, kFrames, 0.5f), const_lanes(1, kFrames, 7.0f), 1,
                                &data);
    CHECK(r.outlets[size_t(ids.value)][0][size_t(2 * kPeriod)] == 19.0f);
    require_close_abs(r.outlets[size_t(ids.phase)][0][size_t(2 * kPeriod)], 0.5, 1e-6);
    const double exp_fwd[] = {0.0, 0.25, 0.5, 0.75, 0.0};
    for (int k = 0; k < 5; ++k) {
      CAPTURE(k);
      require_close_abs(r.outlets[size_t(ids.phase)][0][size_t(k * kPeriod)], exp_fwd[k], 1e-6);
    }
  }

  {
    constexpr int kFrames = kPeriod * 4;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    for (int k = 0; k < 4; ++k) clk[0][size_t(k * kPeriod)] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 4.0f),
                                const_lanes(1, kFrames, 0.5f), const_lanes(1, kFrames, 0.0f), 1);
    const double exp_rev[] = {0.75, 0.5, 0.25, 0.0};
    for (int k = 0; k < 4; ++k) {
      CAPTURE(k);
      require_close_abs(r.outlets[size_t(ids.phase)][0][size_t(k * kPeriod)], exp_rev[k], 1e-6);
    }
  }

  {
    constexpr int kFrames = kPeriod * 7;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    for (int k = 0; k < 7; ++k) clk[0][size_t(k * kPeriod)] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 2.0f), const_lanes(1, kFrames, 4.0f),
                                const_lanes(1, kFrames, 0.5f), const_lanes(1, kFrames, 0.0f), 1);
    const double exp_pp[] = {0.0, 0.25, 0.5, 0.75, 0.5, 0.25, 0.0};
    for (int k = 0; k < 7; ++k) {
      CAPTURE(k);
      require_close_abs(r.outlets[size_t(ids.phase)][0][size_t(k * kPeriod)], exp_pp[k], 1e-6);
    }
  }

  {
    constexpr int kFrames = kPeriod * 4;
    std::vector<StepSpec> st = default_steps();
    st[0].length = 3;
    const Json data = make_seq_json(st);
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    for (int k = 0; k < 4; ++k) clk[0][size_t(k * kPeriod)] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f),
                                const_lanes(1, kFrames, 0.5f), const_lanes(1, kFrames, 0.0f), 1,
                                &data);
    for (int k = 0; k < 3; ++k)
      require_close_abs(r.outlets[size_t(ids.phase)][0][size_t(k * kPeriod)], 0.0, 1e-6);
    CHECK(r.outlets[size_t(ids.pulse)][0][0] == 1.0f);
    CHECK(r.outlets[size_t(ids.pulse)][0][size_t(kPeriod)] == 0.0f);
    CHECK(r.outlets[size_t(ids.pulse)][0][size_t(2 * kPeriod)] == 0.0f);
    require_close_abs(r.outlets[size_t(ids.phase)][0][size_t(3 * kPeriod)], 0.25, 1e-6);
    CHECK(r.outlets[size_t(ids.pulse)][0][size_t(3 * kPeriod)] == 1.0f);
  }

  {
    constexpr int kFrames = 256;
    std::vector<StepSpec> st = default_steps();
    st[0].gate = false;
    st[0].value = 5.0;
    const Json data = make_seq_json(st);
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    clk[0][16] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f),
                                const_lanes(1, kFrames, 0.5f), const_lanes(1, kFrames, 0.0f), 1,
                                &data);
    CHECK(r.outlets[size_t(ids.value)][0][16] == 5.0f);
    CHECK(r.outlets[size_t(ids.gate)][0][16] == 0.0f);
    CHECK(r.outlets[size_t(ids.pulse)][0][16] == 0.0f);
    CHECK(r.outlets[size_t(ids.phase)][0][16] == 0.0f);
  }

  {
    constexpr int kFrames = kPeriod * 4;
    std::vector<StepSpec> st = default_steps();
    st[1].length = 2;
    const Json data = make_seq_json(st);
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    clk[0][0] = 1.0f;
    clk[0][size_t(kPeriod)] = 1.0f;
    clk[0][size_t(2 * kPeriod)] = 1.0f;
    clk[0][size_t(3 * kPeriod)] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f),
                                const_lanes(1, kFrames, 0.5f), const_lanes(1, kFrames, 0.0f), 1,
                                &data);
    const auto& gate = r.outlets[size_t(ids.gate)][0];
    for (int i = 0; i < kPeriod; ++i) CHECK(gate[size_t(kPeriod + i)] == 1.0f);
    for (int i = kPeriod; i < 2 * kPeriod; ++i) CHECK(gate[size_t(kPeriod + i)] == 0.0f);
    CHECK(r.outlets[size_t(ids.pulse)][0][size_t(2 * kPeriod)] == 0.0f);
    CHECK(r.outlets[size_t(ids.pulse)][0][size_t(3 * kPeriod)] == 1.0f);
  }

  {
    constexpr int kFrames = 256;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    clk[0][16] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 0.0f), 1);
    const auto& gate = r.outlets[size_t(ids.gate)][0];
    const auto& pulse = r.outlets[size_t(ids.pulse)][0];
    CHECK(gate[15] == 0.0f);
    CHECK(pulse[15] == 0.0f);
    for (int i = 0; i < 48; ++i) {
      CHECK(gate[size_t(16 + i)] == 1.0f);
      CHECK(pulse[size_t(16 + i)] == 1.0f);
    }
    CHECK(gate[64] == 0.0f);
    CHECK(pulse[64] == 0.0f);
  }

  {
    constexpr int kFrames = 256;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    LaneSignals rst = const_lanes(1, kFrames, 0.0f);
    clk[0][10] = 1.0f;
    clk[0][12] = 1.0f;
    clk[0][14] = 1.0f;
    clk[0][16] = 1.0f;
    clk[0][30] = 1.0f;
    rst[0][30] = 1.0f;
    clk[0][40] = 1.0f;
    const RigResult r = run_seq(ids, clk, rst, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 4.0f), const_lanes(1, kFrames, 0.5f),
                                const_lanes(1, kFrames, 0.0f), 1);
    require_close_abs(r.outlets[size_t(ids.phase)][0][16], 0.75, 1e-6);
    require_close_abs(r.outlets[size_t(ids.phase)][0][30], 0.0, 1e-6);
    require_close_abs(r.outlets[size_t(ids.phase)][0][40], 0.25, 1e-6);
  }
}

TEST_CASE("sequencer: reference comparison over all directions, step counts 1..16, lengths and irregular clocks") {
  const Ids ids;
  constexpr float kTestSr = 1000.0f;
  constexpr int kFrames = 256;
  constexpr uint64_t kSeed = 777;

  std::vector<StepSpec> st(16);
  for (int i = 0; i < 16; ++i) {
    st[size_t(i)].value = double((i * 7) % 21 - 10) * 1.5;
    st[size_t(i)].gate = (i % 4) != 2;
    st[size_t(i)].length = 1 + (i % 3);
  }
  const Json data = make_seq_json(st);

  LaneSignals clk(1, std::vector<float>(size_t(kFrames), 0.0f));
  int pos = 3;
  int gap_idx = 0;
  const int gaps[] = {2, 5, 3, 9, 4, 2, 7, 11};
  while (pos < kFrames) {
    clk[0][size_t(pos)] = 1.0f;
    pos += gaps[gap_idx % 8];
    ++gap_idx;
  }
  const LaneSignals rst = const_lanes(1, kFrames, 0.0f);
  const LaneSignals gl = const_lanes(1, kFrames, 0.5f);
  const LaneSignals off = const_lanes(1, kFrames, 2.25f);

  for (int model = 0; model < 4; ++model) {
    for (int n = 1; n <= 16; ++n) {
      const LaneSignals steps_sig = const_lanes(1, kFrames, float(n));
      const RigResult r = run_seq(ids, clk, rst, const_lanes(1, kFrames, float(model)), steps_sig,
                                  gl, off, 1, &data, kBlock, kTestSr, kSeed);
      const RefOut ref = ref_sequencer(st, clk[0], rst[0], model, steps_sig[0], gl[0], off[0],
                                       kTestSr, kSeed, 0);
      CAPTURE(model);
      CAPTURE(n);
      check_matches_ref(ids, r, ref, 0);
    }
  }
}

TEST_CASE("sequencer: resets at every step match reference across all directions") {
  const Ids ids;
  constexpr float kTestSr = 1000.0f;
  constexpr int kFrames = 256;
  constexpr uint64_t kSeed = 888;

  std::vector<StepSpec> st(16);
  for (int i = 0; i < 16; ++i) {
    st[size_t(i)].value = double(i + 1) * 2.0;
    st[size_t(i)].gate = (i % 3) != 1;
    st[size_t(i)].length = 1 + (i % 2);
  }
  const Json data = make_seq_json(st);
  const LaneSignals gl = const_lanes(1, kFrames, 0.5f);
  const LaneSignals off = const_lanes(1, kFrames, 0.0f);

  for (int n : {1, 4, 8}) {
    const LaneSignals steps_sig = const_lanes(1, kFrames, float(n));
    for (int model = 0; model < 4; ++model) {
      for (int reset_after_rise = 1; reset_after_rise <= n; ++reset_after_rise) {
        LaneSignals clk(1, std::vector<float>(size_t(kFrames), 0.0f));
        LaneSignals rst(1, std::vector<float>(size_t(kFrames), 0.0f));
        for (int i = 4; i < kFrames; i += 6) clk[0][size_t(i)] = 1.0f;
        const int rst_frame = 4 + reset_after_rise * 6 - 3;
        if (rst_frame < kFrames) rst[0][size_t(rst_frame)] = 1.0f;
        const RigResult r = run_seq(ids, clk, rst, const_lanes(1, kFrames, float(model)), steps_sig,
                                    gl, off, 1, &data, kBlock, kTestSr, kSeed);
        const RefOut ref = ref_sequencer(st, clk[0], rst[0], model, steps_sig[0], gl[0], off[0],
                                         kTestSr, kSeed, 0);
        CAPTURE(n);
        CAPTURE(model);
        CAPTURE(reset_after_rise);
        check_matches_ref(ids, r, ref, 0);
      }
    }
  }
}

TEST_CASE("sequencer: gate length ties at 1, clamps to 1 frame, defaults to 0.1 s, and rounds steps half-up") {
  const Ids ids;
  constexpr int kFrames = 16000;

  {
    std::vector<StepSpec> st = default_steps();
    st[0].gate = true;
    st[1].gate = true;
    st[2].gate = false;
    st[3].gate = true;
    const Json data = make_seq_json(st);
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    for (int k = 0; k < 4; ++k) clk[0][size_t(100 + k * 200)] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f),
                                const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 0.0f), 1,
                                &data);
    const auto& gate = r.outlets[size_t(ids.gate)][0];
    const auto& pulse = r.outlets[size_t(ids.pulse)][0];
    for (int i = 100; i < 500; ++i) CHECK(gate[size_t(i)] == 1.0f);
    CHECK(pulse[300] == 1.0f);
    for (int i = 500; i < 700; ++i) CHECK(gate[size_t(i)] == 0.0f);
    CHECK(pulse[500] == 0.0f);
    CHECK(gate[700] == 1.0f);
  }

  {
    LaneSignals clk = const_lanes(1, 16000, 0.0f);
    clk[0][100] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, 16000, 0.0f),
                                const_lanes(1, 16000, 0.0f), const_lanes(1, 16000, 4.0f),
                                const_lanes(1, 16000, 0.5f), const_lanes(1, 16000, 0.0f), 1);
    const auto& gate = r.outlets[size_t(ids.gate)][0];
    for (int i = 100; i < 2500; ++i) CHECK(gate[size_t(i)] == 1.0f);
    CHECK(gate[2500] == 0.0f);
  }

  {
    LaneSignals clk = const_lanes(1, 64, 0.0f);
    clk[0][10] = 1.0f;
    clk[0][12] = 1.0f;
    clk[0][14] = 1.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, 64, 0.0f), const_lanes(1, 64, 0.0f),
                                const_lanes(1, 64, 4.0f), const_lanes(1, 64, 0.1f),
                                const_lanes(1, 64, 0.0f), 1);
    CHECK(r.outlets[size_t(ids.gate)][0][14] == 1.0f);
    CHECK(r.outlets[size_t(ids.gate)][0][15] == 0.0f);
  }

  {
    LaneSignals clk = const_lanes(1, 128, 0.0f);
    for (int k = 0; k < 4; ++k) clk[0][size_t(k * 2)] = 1.0f;
    const RigResult r_up = run_seq(ids, clk, const_lanes(1, 128, 0.0f), const_lanes(1, 128, 0.0f),
                                   const_lanes(1, 128, 3.5f), const_lanes(1, 128, 0.5f),
                                   const_lanes(1, 128, 0.0f), 1);
    const RigResult r_dn = run_seq(ids, clk, const_lanes(1, 128, 0.0f), const_lanes(1, 128, 0.0f),
                                   const_lanes(1, 128, 3.49f), const_lanes(1, 128, 0.5f),
                                   const_lanes(1, 128, 0.0f), 1);
    require_close_abs(r_up.outlets[size_t(ids.phase)][0][6], 0.75, 1e-6);
    require_close_abs(r_dn.outlets[size_t(ids.phase)][0][6], 0.0, 1e-6);
  }

  {
    LaneSignals clk = const_lanes(1, 128, 0.0f);
    for (int k = 0; k < 6; ++k) clk[0][size_t(k * 4)] = 1.0f;
    LaneSignals steps_sig = const_lanes(1, 128, 8.0f);
    for (int i = 20; i < 128; ++i) steps_sig[0][size_t(i)] = 3.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, 128, 0.0f), const_lanes(1, 128, 0.0f),
                                steps_sig, const_lanes(1, 128, 0.5f), const_lanes(1, 128, 0.0f), 1);
    require_close_abs(r.outlets[size_t(ids.phase)][0][16], 4.0 / 8.0, 1e-6);
    require_close_abs(r.outlets[size_t(ids.phase)][0][20], 2.0 / 3.0, 1e-6);
  }
}

TEST_CASE("sequencer: data validation rejects every damaged shape and accepts valid edges") {
  expect_accepted(make_seq_json(default_steps()), "default 16 steps");
  {
    std::vector<StepSpec> edges = default_steps();
    edges[0] = {-100.0, false, 1};
    edges[15] = {100.0, true, 16};
    Json j = make_seq_json(edges);
    j["future_key"] = "kept";
    expect_accepted(j, "edges and unknown top-level key");
  }

  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double pinf = std::numeric_limits<double>::infinity();
  const double ninf = -std::numeric_limits<double>::infinity();
  const Json base = make_seq_json(default_steps());

  expect_rejected(Json(nullptr), "data is null");
  expect_rejected(Json::array(), "data is array");
  expect_rejected(Json("steps"), "data is string");
  expect_rejected(Json(12), "data is number");
  expect_rejected(Json(false), "data is bool");
  expect_rejected(Json{{"other", 1}}, "missing steps key");
  expect_rejected(Json{{"steps", Json::object()}}, "steps is object");
  expect_rejected(Json{{"steps", Json::array()}}, "0 steps");
  expect_rejected(make_seq_json(std::vector<StepSpec>(1)), "1 step");
  expect_rejected(make_seq_json(std::vector<StepSpec>(15)), "15 steps");
  expect_rejected(make_seq_json(std::vector<StepSpec>(17)), "17 steps");
  {
    Json j = base;
    j["steps"][0] = 5;
    expect_rejected(j, "step entry not object");
  }
  {
    Json j = base;
    j["steps"][0].erase("value");
    expect_rejected(j, "missing value");
  }
  {
    Json j = base;
    j["steps"][0].erase("gate");
    expect_rejected(j, "missing gate");
  }
  {
    Json j = base;
    j["steps"][0].erase("length");
    expect_rejected(j, "missing length");
  }
  for (const Json& bad_v : {Json("0"), Json(true), Json(nullptr)}) {
    Json j = base;
    j["steps"][2]["value"] = bad_v;
    expect_rejected(j, "value not a number");
  }
  for (double bad_v : {nan, pinf, ninf, -100.01, 100.01}) {
    Json j = base;
    j["steps"][3]["value"] = bad_v;
    expect_rejected(j, "value out of range or non-finite");
  }
  for (const Json& bad_g : {Json(1), Json(0), Json("true"), Json(nullptr)}) {
    Json j = base;
    j["steps"][4]["gate"] = bad_g;
    expect_rejected(j, "gate not a bool");
  }
  for (const Json& bad_l : {Json("1"), Json(true), Json(nullptr)}) {
    Json j = base;
    j["steps"][5]["length"] = bad_l;
    expect_rejected(j, "length not a number");
  }
  for (double bad_l : {nan, pinf, ninf, 1.5, 0.0, -1.0, 17.0}) {
    Json j = base;
    j["steps"][6]["length"] = bad_l;
    expect_rejected(j, "length invalid");
  }
}

TEST_CASE("sequencer: live data edit updates current and future steps immediately") {
  const Ids ids;
  constexpr int kBlk = 16;
  std::vector<StepSpec> st_a = default_steps();
  st_a[0] = {1.0, true, 2};
  st_a[1] = {2.0, true, 1};
  std::vector<StepSpec> st_b = default_steps();
  st_b[0] = {10.0, true, 1};
  st_b[1] = {20.0, false, 1};
  std::string err;
  const auto entry = pmo::entry_of<Sequencer>();
  const auto a = pmo::load_data(entry, make_seq_json(st_a), pmo::Setup{kSr, kBlk}, err);
  const auto b = pmo::load_data(entry, make_seq_json(st_b), pmo::Setup{kSr, kBlk}, err);
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);

  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kSr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> clk_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> rst_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> m_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> s_b(kBlk, pmo::f4(4.0f));
  std::vector<pmo::f4> g_b(kBlk, pmo::f4(0.5f));
  std::vector<pmo::f4> o_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_v(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_g(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_p(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_ph(kBlk, pmo::f4(0.0f));

  const int n_in = int(Sequencer::info.inlets.size());
  const int n_p = int(Sequencer::info.params.size());
  const int n_o = int(Sequencer::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  in_ptrs[size_t(ids.clock)] = clk_b.data();
  in_ptrs[size_t(ids.reset)] = rst_b.data();
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = m_b.data();
  p_ptrs[size_t(ids.steps)] = s_b.data();
  p_ptrs[size_t(ids.gate_length)] = g_b.data();
  p_ptrs[size_t(ids.offset)] = o_b.data();
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), nullptr);
  out_ptrs[size_t(ids.value)] = out_v.data();
  out_ptrs[size_t(ids.gate)] = out_g.data();
  out_ptrs[size_t(ids.pulse)] = out_p.data();
  out_ptrs[size_t(ids.phase)] = out_ph.data();
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) conn[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), pmo::kAllLanes);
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
  sig.data = a.get();
  clk_b[0] = pmo::f4(1.0f);
  inst->process(0, 1, sig);
  CHECK(out_v[0][0] == 1.0f);
  CHECK(out_v[kBlk - 1][0] == 1.0f);

  sig.data = b.get();
  clk_b[0] = pmo::f4(0.0f);
  inst->process(0, 1, sig);
  CHECK(out_v[0][0] == 10.0f);

  clk_b[0] = pmo::f4(1.0f);
  inst->process(0, 1, sig);
  CHECK(out_v[0][0] == 20.0f);
  CHECK(out_g[0][0] == 0.0f);
  CHECK(out_p[0][0] == 0.0f);
}

TEST_CASE("sequencer: connected vs unconnected Inlets, audio-rate Offset and bad Inlet samples") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals z = const_lanes(1, kFrames, 0.0f);
  const LaneSignals off = sweep_lanes(1, kFrames, -20.0f, 20.0f);
  const RigResult r_unconn =
      run_seq(ids, z, z, z, const_lanes(1, kFrames, 4.0f), const_lanes(1, kFrames, 0.5f), off, 1,
              nullptr, kBlock, kSr, 901, false, false);
  for (int i = 0; i < kFrames; ++i) {
    require_close_abs(r_unconn.outlets[size_t(ids.value)][0][size_t(i)], double(off[0][size_t(i)]),
                      1e-5);
    CHECK(r_unconn.outlets[size_t(ids.gate)][0][size_t(i)] == 0.0f);
    CHECK(r_unconn.outlets[size_t(ids.pulse)][0][size_t(i)] == 0.0f);
    CHECK(r_unconn.outlets[size_t(ids.phase)][0][size_t(i)] == 0.0f);
  }

  LaneSignals clk = const_lanes(1, kFrames, 0.0f);
  clk[0][16] = 1.0f;
  const RigResult r_conn =
      run_seq(ids, clk, z, z, const_lanes(1, kFrames, 4.0f), const_lanes(1, kFrames, 0.5f), off, 1,
              nullptr, kBlock, kSr, 901, true, false);
  CHECK(r_conn.outlets[size_t(ids.pulse)][0][16] == 1.0f);

  for (int which = 0; which < 2; ++which) {
    for (float bad : bad_inlet_values()) {
      LaneSignals c = const_lanes(1, kFrames, 0.0f);
      LaneSignals rs = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) {
        if (which == 0)
          c[0][size_t(i)] = bad;
        else
          rs[0][size_t(i)] = bad;
      }
      rs[0][100] = 1.0f;
      c[0][110] = 1.0f;
      const RigResult r = run_seq(ids, c, rs, z, const_lanes(1, kFrames, 4.0f),
                                  const_lanes(1, kFrames, 0.5f), z, 1);
      require_finite_bounded(r, 100.0);
      CHECK(r.outlets[size_t(ids.pulse)][0][110] == 1.0f);
      CHECK(r.outlets[size_t(ids.phase)][0][110] == 0.0f);
    }
  }
}

TEST_CASE("sequencer: long clock period measures frame count accurately without float drift") {
  const Ids ids;
  constexpr int kBlk = 64;
  constexpr int kPeriod = 240000;
  constexpr int kTotal = kPeriod * 3;
  const auto entry = pmo::entry_of<Sequencer>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kSr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> clk_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> rst_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> m_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> s_b(kBlk, pmo::f4(4.0f));
  std::vector<pmo::f4> g_b(kBlk, pmo::f4(0.5f));
  std::vector<pmo::f4> o_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_v(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_g(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_p(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_ph(kBlk, pmo::f4(0.0f));

  const int n_in = int(Sequencer::info.inlets.size());
  const int n_p = int(Sequencer::info.params.size());
  const int n_o = int(Sequencer::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  in_ptrs[size_t(ids.clock)] = clk_b.data();
  in_ptrs[size_t(ids.reset)] = rst_b.data();
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = m_b.data();
  p_ptrs[size_t(ids.steps)] = s_b.data();
  p_ptrs[size_t(ids.gate_length)] = g_b.data();
  p_ptrs[size_t(ids.offset)] = o_b.data();
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), nullptr);
  out_ptrs[size_t(ids.value)] = out_v.data();
  out_ptrs[size_t(ids.gate)] = out_g.data();
  out_ptrs[size_t(ids.pulse)] = out_p.data();
  out_ptrs[size_t(ids.phase)] = out_ph.data();
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) conn[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), pmo::kAllLanes);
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
  sig.data = nullptr;

  const pmo::DenormalGuard guard;
  int rise3_gate_high = 0;
  for (int base = 0; base < kTotal; base += kBlk) {
    std::fill(clk_b.begin(), clk_b.end(), pmo::f4(0.0f));
    for (int i = 0; i < kBlk; ++i) {
      const int f = base + i;
      if (f == 0 || f == kPeriod || f == kPeriod * 2) clk_b[size_t(i)] = pmo::f4(1.0f);
    }
    inst->process(0, 1, sig);
    if (base >= kPeriod * 2) {
      for (int i = 0; i < kBlk; ++i)
        if (out_g[size_t(i)][0] > 0.5f) ++rise3_gate_high;
    }
  }
  CHECK(rise3_gate_high == kPeriod / 2);
}

TEST_CASE("sequencer: before first Rise step and value follow Direction and Steps immediately") {
  const Ids ids;
  constexpr int kBlk = 16;
  std::vector<StepSpec> st(16);
  for (int i = 0; i < 16; ++i) st[size_t(i)] = {double(i + 1) * 3.0, true, 1};
  const Json data = make_seq_json(st);
  const float off_val = 1.5f;

  struct Case {
    int model;
    int steps;
    int exp_step;
  };
  const Case cases[] = {
      {0, 4, 0}, {1, 4, 3}, {1, 6, 5}, {1, 12, 11}, {1, 3, 2}, {2, 6, 0},
      {3, 6, 0}, {1, 16, 15}, {1, 1, 0}, {0, 8, 0},
  };
  const int total = int(sizeof(cases) / sizeof(cases[0])) * kBlk;
  const LaneSignals z = const_lanes(1, total, 0.0f);
  LaneSignals model = const_lanes(1, total, 0.0f);
  LaneSignals steps = const_lanes(1, total, 4.0f);
  const LaneSignals gl = const_lanes(1, total, 0.5f);
  const LaneSignals off = const_lanes(1, total, off_val);
  for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c) {
    for (int i = 0; i < kBlk; ++i) {
      model[0][c * size_t(kBlk) + size_t(i)] = float(cases[c].model);
      steps[0][c * size_t(kBlk) + size_t(i)] = float(cases[c].steps);
    }
  }
  const RigResult r = run_seq(ids, z, z, model, steps, gl, off, 1, &data, kBlk, kSr);
  for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c) {
    const double exp_v = st[size_t(cases[c].exp_step)].value + double(off_val);
    for (int i = 0; i < kBlk; ++i) {
      const size_t f = c * size_t(kBlk) + size_t(i);
      CAPTURE(c);
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.value)][0][f], exp_v, 1e-5);
      CHECK(r.outlets[size_t(ids.gate)][0][f] == 0.0f);
      CHECK(r.outlets[size_t(ids.pulse)][0][f] == 0.0f);
      CHECK(r.outlets[size_t(ids.phase)][0][f] == 0.0f);
    }
  }
}

TEST_CASE("sequencer: gate switched off and on again within its step does not revive after expiry") {
  const Ids ids;
  constexpr int kBlk = 16;
  std::vector<StepSpec> st_on = default_steps();
  st_on[0] = {1.0, true, 1};
  std::vector<StepSpec> st_off = default_steps();
  st_off[0] = {1.0, false, 1};
  std::string err;
  const auto entry = pmo::entry_of<Sequencer>();
  const auto d_on = pmo::load_data(entry, make_seq_json(st_on), pmo::Setup{kSr, kBlk}, err);
  const auto d_off = pmo::load_data(entry, make_seq_json(st_off), pmo::Setup{kSr, kBlk}, err);
  REQUIRE(d_on != nullptr);
  REQUIRE(d_off != nullptr);

  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kSr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> clk_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> rst_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> m_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> s_b(kBlk, pmo::f4(4.0f));
  std::vector<pmo::f4> g_b(kBlk, pmo::f4(0.5f));
  std::vector<pmo::f4> o_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_v(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_g(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_p(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_ph(kBlk, pmo::f4(0.0f));

  const int n_in = int(Sequencer::info.inlets.size());
  const int n_p = int(Sequencer::info.params.size());
  const int n_o = int(Sequencer::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  in_ptrs[size_t(ids.clock)] = clk_b.data();
  in_ptrs[size_t(ids.reset)] = rst_b.data();
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = m_b.data();
  p_ptrs[size_t(ids.steps)] = s_b.data();
  p_ptrs[size_t(ids.gate_length)] = g_b.data();
  p_ptrs[size_t(ids.offset)] = o_b.data();
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), nullptr);
  out_ptrs[size_t(ids.value)] = out_v.data();
  out_ptrs[size_t(ids.gate)] = out_g.data();
  out_ptrs[size_t(ids.pulse)] = out_p.data();
  out_ptrs[size_t(ids.phase)] = out_ph.data();
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) conn[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), pmo::kAllLanes);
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
  for (int base = 0; base < 3200; base += kBlk) {
    clk_b[0] = (base == 0) ? pmo::f4(1.0f) : pmo::f4(0.0f);
    sig.data = (base >= 960 && base < 2880) ? d_off.get() : d_on.get();
    inst->process(0, 1, sig);
    for (int i = 0; i < kBlk; ++i) {
      const int f = base + i;
      CAPTURE(f);
      if (f < 960) CHECK(out_g[size_t(i)][0] == 1.0f);
      else {
        CHECK(out_g[size_t(i)][0] == 0.0f);
        CHECK(out_p[size_t(i)][0] == 0.0f);
      }
    }
  }
}

TEST_CASE("sequencer: shrinking Steps clamps phase below 1 while keeping step until next Rise") {
  const Ids ids;
  constexpr int kFrames = 128;
  std::vector<StepSpec> st(16);
  for (int i = 0; i < 16; ++i) st[size_t(i)] = {double(i + 1) * 5.0, true, 1};
  const Json data = make_seq_json(st);
  LaneSignals clk = const_lanes(1, kFrames, 0.0f);
  for (int k = 0; k < 7; ++k) clk[0][size_t(k * 4)] = 1.0f;
  clk[0][80] = 1.0f;
  LaneSignals steps = const_lanes(1, kFrames, 8.0f);
  for (int i = 40; i < 60; ++i) steps[0][size_t(i)] = 4.0f;
  for (int i = 60; i < 72; ++i) steps[0][size_t(i)] = 1.0f;
  for (int i = 72; i < kFrames; ++i) steps[0][size_t(i)] = 4.0f;
  const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                              const_lanes(1, kFrames, 0.0f), steps, const_lanes(1, kFrames, 0.5f),
                              const_lanes(1, kFrames, 0.0f), 1, &data);
  const auto& val = r.outlets[size_t(ids.value)][0];
  const auto& ph = r.outlets[size_t(ids.phase)][0];
  CHECK(val[24] == 35.0f);
  require_close_abs(ph[24], 6.0 / 8.0, 1e-6);
  for (int i = 40; i < 60; ++i) {
    CAPTURE(i);
    CHECK(val[size_t(i)] == 35.0f);
    require_close_abs(ph[size_t(i)], 3.0 / 4.0, 1e-6);
    CHECK(ph[size_t(i)] < 1.0f);
  }
  for (int i = 60; i < 72; ++i) {
    CAPTURE(i);
    CHECK(val[size_t(i)] == 35.0f);
    require_close_abs(ph[size_t(i)], 0.0, 1e-6);
  }
  CHECK(val[80] == 20.0f);
  require_close_abs(ph[80], 3.0 / 4.0, 1e-6);
}

TEST_CASE("sequencer: step length shrinking inside a step advances on the next Rise") {
  const Ids ids;
  constexpr int kBlk = 16;
  std::vector<StepSpec> st_long = default_steps();
  st_long[0] = {1.0, true, 4};
  st_long[1] = {11.0, true, 1};
  std::vector<StepSpec> st_short = default_steps();
  st_short[0] = {1.0, true, 1};
  st_short[1] = {11.0, true, 1};
  std::string err;
  const auto entry = pmo::entry_of<Sequencer>();
  const auto d_long = pmo::load_data(entry, make_seq_json(st_long), pmo::Setup{kSr, kBlk}, err);
  const auto d_short = pmo::load_data(entry, make_seq_json(st_short), pmo::Setup{kSr, kBlk}, err);
  REQUIRE(d_long != nullptr);
  REQUIRE(d_short != nullptr);

  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kSr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> clk_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> rst_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> m_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> s_b(kBlk, pmo::f4(4.0f));
  std::vector<pmo::f4> g_b(kBlk, pmo::f4(0.5f));
  std::vector<pmo::f4> o_b(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_v(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_g(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_p(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> out_ph(kBlk, pmo::f4(0.0f));

  const int n_in = int(Sequencer::info.inlets.size());
  const int n_p = int(Sequencer::info.params.size());
  const int n_o = int(Sequencer::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  in_ptrs[size_t(ids.clock)] = clk_b.data();
  in_ptrs[size_t(ids.reset)] = rst_b.data();
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = m_b.data();
  p_ptrs[size_t(ids.steps)] = s_b.data();
  p_ptrs[size_t(ids.gate_length)] = g_b.data();
  p_ptrs[size_t(ids.offset)] = o_b.data();
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), nullptr);
  out_ptrs[size_t(ids.value)] = out_v.data();
  out_ptrs[size_t(ids.gate)] = out_g.data();
  out_ptrs[size_t(ids.pulse)] = out_p.data();
  out_ptrs[size_t(ids.phase)] = out_ph.data();
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) conn[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), pmo::kAllLanes);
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
  sig.data = d_long.get();
  clk_b[0] = pmo::f4(1.0f);
  inst->process(0, 1, sig);
  CHECK(out_v[0][0] == 1.0f);
  CHECK(out_p[0][0] == 1.0f);

  clk_b[0] = pmo::f4(0.0f);
  for (int k = 0; k < 4; ++k) inst->process(0, 1, sig);

  clk_b[0] = pmo::f4(1.0f);
  inst->process(0, 1, sig);
  CHECK(out_v[0][0] == 1.0f);
  CHECK(out_ph[0][0] == 0.0f);
  CHECK(out_p[0][0] == 0.0f);

  sig.data = d_short.get();
  clk_b[0] = pmo::f4(0.0f);
  inst->process(0, 1, sig);

  clk_b[0] = pmo::f4(1.0f);
  inst->process(0, 1, sig);
  CHECK(out_v[0][0] == 11.0f);
  require_close_abs(out_ph[0][0], 0.25, 1e-6);
  CHECK(out_p[0][0] == 1.0f);
}

TEST_CASE("sequencer: Gate Length counts from the start of a step, later changes wait for the next step") {
  const Ids ids;
  constexpr int kPeriod = 4800;

  {
    constexpr int kFrames = 12000;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    clk[0][0] = 1.0f;
    clk[0][kPeriod] = 1.0f;
    LaneSignals gl = const_lanes(1, kFrames, 0.5f);
    for (int i = kPeriod + 200; i < kFrames; ++i) gl[0][size_t(i)] = 0.0f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f), gl,
                                const_lanes(1, kFrames, 0.0f), 1);
    const auto& gate = r.outlets[size_t(ids.gate)][0];
    CHECK(gate[kPeriod + 199] == 1.0f);
    CHECK(gate[kPeriod + 200] == 1.0f);
    CHECK(gate[kPeriod + kPeriod / 2 - 1] == 1.0f);
    CHECK(gate[kPeriod + kPeriod / 2] == 0.0f);
  }

  {
    constexpr int kFrames = 12000;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    clk[0][0] = 1.0f;
    clk[0][kPeriod] = 1.0f;
    LaneSignals gl = const_lanes(1, kFrames, 1.0f);
    for (int i = 200; i < kPeriod; ++i) gl[0][size_t(i)] = 0.0f;
    for (int i = kPeriod; i < kFrames; ++i) gl[0][size_t(i)] = 0.5f;
    const RigResult r = run_seq(ids, clk, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 4.0f), gl,
                                const_lanes(1, kFrames, 0.0f), 1);
    const auto& gate = r.outlets[size_t(ids.gate)][0];
    CHECK(gate[199] == 1.0f);
    CHECK(gate[200] == 1.0f);
    CHECK(gate[kPeriod - 1] == 1.0f);
    for (int i = kPeriod; i < kPeriod + kPeriod / 2; ++i) {
      CAPTURE(i);
      CHECK(gate[size_t(i)] == 1.0f);
    }
    CHECK(gate[kPeriod + kPeriod / 2] == 0.0f);
  }
}

TEST_CASE("sequencer: Reset, Clock, new Steps and new Direction all in one frame") {
  const Ids ids;
  std::vector<StepSpec> st(16);
  for (int i = 0; i < 16; ++i) st[size_t(i)] = {double(i + 1) * 5.0, true, 1};
  const Json data = make_seq_json(st);

  {
    constexpr int kFrames = 128;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    LaneSignals rst = const_lanes(1, kFrames, 0.0f);
    LaneSignals model = const_lanes(1, kFrames, 0.0f);
    LaneSignals steps = const_lanes(1, kFrames, 4.0f);
    clk[0][16] = 1.0f;
    clk[0][32] = 1.0f;
    clk[0][48] = 1.0f;
    clk[0][64] = 1.0f;
    rst[0][64] = 1.0f;
    clk[0][80] = 1.0f;
    for (int i = 64; i < kFrames; ++i) {
      model[0][size_t(i)] = 1.0f;
      steps[0][size_t(i)] = 6.0f;
    }
    const RigResult r = run_seq(ids, clk, rst, model, steps, const_lanes(1, kFrames, 0.5f),
                                const_lanes(1, kFrames, 0.0f), 1, &data);
    require_close_abs(r.outlets[size_t(ids.phase)][0][48], 0.5, 1e-6);
    CHECK(r.outlets[size_t(ids.value)][0][64] == 30.0f);
    require_close_abs(r.outlets[size_t(ids.phase)][0][64], 5.0 / 6.0, 1e-6);
    CHECK(r.outlets[size_t(ids.gate)][0][64] == 1.0f);
    CHECK(r.outlets[size_t(ids.pulse)][0][64] == 1.0f);
    CHECK(r.outlets[size_t(ids.value)][0][80] == 25.0f);
    require_close_abs(r.outlets[size_t(ids.phase)][0][80], 4.0 / 6.0, 1e-6);
  }

  {
    constexpr int kFrames = 128;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    LaneSignals rst = const_lanes(1, kFrames, 0.0f);
    LaneSignals model = const_lanes(1, kFrames, 1.0f);
    LaneSignals steps = const_lanes(1, kFrames, 8.0f);
    clk[0][16] = 1.0f;
    clk[0][32] = 1.0f;
    clk[0][64] = 1.0f;
    rst[0][64] = 1.0f;
    clk[0][80] = 1.0f;
    for (int i = 64; i < kFrames; ++i) {
      model[0][size_t(i)] = 2.0f;
      steps[0][size_t(i)] = 4.0f;
    }
    const RigResult r = run_seq(ids, clk, rst, model, steps, const_lanes(1, kFrames, 0.5f),
                                const_lanes(1, kFrames, 0.0f), 1, &data);
    require_close_abs(r.outlets[size_t(ids.phase)][0][32], 6.0 / 8.0, 1e-6);
    CHECK(r.outlets[size_t(ids.value)][0][64] == 5.0f);
    require_close_abs(r.outlets[size_t(ids.phase)][0][64], 0.0, 1e-6);
    CHECK(r.outlets[size_t(ids.gate)][0][64] == 1.0f);
    CHECK(r.outlets[size_t(ids.pulse)][0][64] == 1.0f);
    CHECK(r.outlets[size_t(ids.value)][0][80] == 10.0f);
    require_close_abs(r.outlets[size_t(ids.phase)][0][80], 0.25, 1e-6);
  }
}

TEST_CASE("sequencer: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  std::vector<StepSpec> st(16);
  for (int i = 0; i < 16; ++i)
    st[size_t(i)] = {double(i - 8) * 3.0, (i % 3) != 0, 1 + (i % 3)};
  const Json data = make_seq_json(st);

  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals clk = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9401);
    const LaneSignals rst = random_lane_signals(lanes, kFrames, 0.0f, 0.55f, 9402);
    const LaneSignals steps = random_lane_signals(lanes, kFrames, 1.0f, 16.0f, 9403);
    const LaneSignals gl = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9404);
    const LaneSignals off = random_lane_signals(lanes, kFrames, -25.0f, 25.0f, 9405);
    std::vector<float> models(static_cast<size_t>(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 4);
    const RigResult rs =
        run_seq<SequencerScalar>(ids, clk, rst, const_per_lane(models, kFrames), steps, gl, off,
                                 lanes, &data, kBlock, kSr, 9406);
    const RigResult rv = run_seq<Sequencer>(ids, clk, rst, const_per_lane(models, kFrames), steps,
                                            gl, off, lanes, &data, kBlock, kSr, 9406);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("sequencer: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals clk = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9501);
  const LaneSignals rst = random_lane_signals(4, kFrames, 0.0f, 0.55f, 9502);
  const LaneSignals steps = random_lane_signals(4, kFrames, 1.0f, 16.0f, 9503);
  const LaneSignals gl = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9504);
  const LaneSignals off = random_lane_signals(4, kFrames, -10.0f, 10.0f, 9505);
  const LaneSignals model = const_per_lane({0, 1, 2, 3}, kFrames);
  const RigResult r1 = run_seq(ids, clk, rst, model, steps, gl, off, 4, nullptr, 1, kSr, 9506);
  const RigResult r64 = run_seq(ids, clk, rst, model, steps, gl, off, 4, nullptr, 64, kSr, 9506);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("sequencer: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Sequencer>();
}

TEST_CASE("sequencer: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  LaneSignals clk(16, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 16; ++l)
    for (int i = 0; i < kFrames; i += 2400) clk[size_t(l)][size_t(i)] = 1.0f;
  ModuleRig rig =
      ModuleRig::of<Sequencer>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.clock, clk);
  rig.set_inlet(ids.reset, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.steps, const_lanes(16, kFrames, 8.0f));
  rig.set_param(ids.gate_length, const_lanes(16, kFrames, 0.5f));
  rig.set_param(ids.offset, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "sequencer");
}
