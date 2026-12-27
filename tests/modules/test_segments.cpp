// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/testing/module_rig.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "segments/segments.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::Json;
using pmo::segments_block::Segments;
using pmo::segments_block::SegmentsScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int gate = find_inlet<Segments>("gate");
  int velocity = find_inlet<Segments>("velocity");
  int out = find_outlet<Segments>("out");
  int model = find_param<Segments>("model");
  int rate = find_param<Segments>("rate");
  int velocity_amount = find_param<Segments>("velocity_amount");
};

struct SegPoint {
  double time;
  double level;
  double shape;
};

struct SegData {
  int sustain = 2;
  int loop_start = 1;
  int loop_end = 2;
  std::vector<SegPoint> points = {
      {0.0, 0.0, 0.0},
      {0.01, 1.0, 0.0},
      {0.1, 0.5, 0.0},
      {0.2, 0.0, 0.0},
  };
};

Json make_json(const SegData& d) {
  Json pts = Json::array();
  for (const SegPoint& p : d.points)
    pts.push_back(Json{{"time", p.time}, {"level", p.level}, {"shape", p.shape}});
  return Json{{"sustain", d.sustain},
              {"loop_start", d.loop_start},
              {"loop_end", d.loop_end},
              {"points", pts}};
}

double curve_shape_ref(double u, double shape) {
  u = std::clamp(u, 0.0, 1.0);
  const double b = shape * -3.0;
  if (std::fabs(b) < 1e-9) return u;
  const double num = std::exp2(b * u) - 1.0;
  const double den = std::exp2(b) - 1.0;
  return std::clamp(num / den, 0.0, 1.0);
}

std::vector<double> run_segments_ref(const SegData& d, int model, const std::vector<float>& gate,
                                     const std::vector<float>* velocity,
                                     const std::vector<float>& rate,
                                     const std::vector<float>& vel_amt, double sr) {
  const int count = int(d.points.size());
  const size_t n = gate.size();
  std::vector<double> out(n, 0.0);
  bool gate_high = false;
  int stage = 0;
  bool holding = false;
  bool fallback_release = false;
  int fallback_len = std::max(1, int(std::floor(0.005 * sr + 0.5)));
  int fallback_pos = 0;
  double start_level = 0.0;
  double level = 0.0;
  double u = 0.0;
  double vel_scale = 1.0;

  for (size_t i = 0; i < n; ++i) {
    const double g = finite_ref(double(gate[i]));
    const bool now_high = g > 0.5;
    const bool rise = now_high && !gate_high;
    const bool fall = !now_high && gate_high;
    gate_high = now_high;

    const double v_raw = velocity ? finite_ref(double((*velocity)[i])) : 1.0;
    const double v = std::clamp(v_raw, 0.0, 1.0);
    const double va = std::clamp(double(vel_amt[i]), 0.0, 1.0);
    const double r = std::clamp(double(rate[i]), 0.1, 10.0);

    if (rise) {
      start_level = level;
      vel_scale = 1.0 - va + va * v;
      stage = 1;
      u = 0.0;
      holding = false;
      fallback_release = false;
    } else if (fall) {
      if (model == 1 && (stage > 0 || holding)) {
        start_level = level;
        u = 0.0;
        holding = false;
        if (d.sustain + 1 < count) {
          stage = d.sustain + 1;
        } else {
          stage = count;
          holding = true;
        }
      } else if (model == 2 && (stage > 0 || holding)) {
        start_level = level;
        u = 0.0;
        holding = false;
        if (d.loop_end + 1 < count) {
          stage = d.loop_end + 1;
          fallback_release = false;
        } else {
          stage = count;
          fallback_release = true;
          fallback_pos = 0;
        }
      }
    }

    if (fallback_release) {
      ++fallback_pos;
      const double frac = std::clamp(double(fallback_pos) / double(fallback_len), 0.0, 1.0);
      level = start_level * (1.0 - frac);
      if (fallback_pos >= fallback_len) {
        level = 0.0;
        fallback_release = false;
        holding = true;
      }
    } else if (stage >= 1 && stage < count && !holding) {
      const SegPoint& pt = d.points[size_t(stage)];
      const double target = pt.level * vel_scale;
      const double step = pt.time <= 0.0 ? 1.0 : r / (pt.time * sr);
      u += step;
      if (u >= 1.0 - 1e-12) {
        level = target;
        start_level = level;
        u = 0.0;
        if (model == 0) {
          if (stage + 1 < count)
            ++stage;
          else
            holding = true;
        } else if (model == 1) {
          if (gate_high && stage == d.sustain) {
            holding = true;
          } else if (stage + 1 < count) {
            ++stage;
          } else {
            holding = true;
          }
        } else {
          if (gate_high && stage == d.loop_end) {
            stage = d.loop_start + 1;
          } else if (stage + 1 < count) {
            ++stage;
          } else {
            holding = true;
          }
        }
      } else {
        const double eff_shape = target < start_level ? -pt.shape : pt.shape;
        const double shaped = curve_shape_ref(u, eff_shape);
        level = start_level + (target - start_level) * shaped;
      }
    }

    level = std::clamp(level, 0.0, 1.0);
    out[i] = level;
  }
  return out;
}

template <class M = Segments>
RigResult run_segments(const Ids& ids, const LaneSignals& gate, const LaneSignals* velocity,
                       const LaneSignals& model, const LaneSignals& rate,
                       const LaneSignals& vel_amt, int lanes, const Json* data = nullptr,
                       int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 524});
  rig.set_inlet(ids.gate, gate);
  if (velocity) rig.set_inlet(ids.velocity, *velocity);
  rig.set_param(ids.model, model);
  rig.set_param(ids.rate, rate);
  rig.set_param(ids.velocity_amount, vel_amt);
  if (data) rig.set_data(data->dump());
  return rig.run(int(gate[0].size()));
}

LaneSignals gate_pulse(int frames, int rise, int fall) {
  LaneSignals g(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = rise; i < fall && i < frames; ++i) g[0][size_t(i)] = 1.0f;
  return g;
}

void expect_load_throws(const Json& bad, const char* label) {
  const auto entry = pmo::entry_of<Segments>();
  REQUIRE(entry.load != nullptr);
  bool threw = false;
  std::string msg;
  try {
    auto ptr = entry.load(bad, pmo::Setup{kSr, kBlock});
    (void)ptr;
  } catch (const std::exception& e) {
    threw = true;
    msg = e.what();
  }
  CAPTURE(label);
  CAPTURE(msg);
  CHECK(threw);
  CHECK(msg.rfind("segments: ", 0) == 0);
  CHECK(msg.size() > std::string("segments: ").size());
}

}

TEST_CASE("segments: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Segments::info.type) == "segments");
  CHECK(std::string(Segments::info.group) == "Modulation");
  CHECK(Segments::info.inlets.size() == 2);
  CHECK(Segments::info.outlets.size() == 1);
  CHECK(Segments::info.params.size() == 3);
  CHECK(std::string(Segments::info.inlets[size_t(ids.gate)].label) == "Gate");
  CHECK(std::string(Segments::info.inlets[size_t(ids.velocity)].label) == "Velocity");
  CHECK(std::string(Segments::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Segments::info.params[size_t(ids.model)];
  check_choice_options(model, {"One-Shot", "Sustain", "Loop"});
  CHECK(std::string(model.label) == "Mode");
  CHECK(model.def == 1.0f);

  const auto& rate = Segments::info.params[size_t(ids.rate)];
  CHECK(std::string(rate.label) == "Rate");
  CHECK(rate.min == doctest::Approx(0.1));
  CHECK(rate.max == 10.0f);
  CHECK(rate.def == 1.0f);
  CHECK(rate.unit == pmo::Unit::Plain);
  CHECK(rate.curve == pmo::Curve::logarithmic());

  const auto& va = Segments::info.params[size_t(ids.velocity_amount)];
  CHECK(std::string(va.label) == "Velocity");
  CHECK(va.min == 0.0f);
  CHECK(va.max == 1.0f);
  CHECK(va.def == 0.0f);
  CHECK(va.unit == pmo::Unit::Plain);
  CHECK(va.curve == pmo::Curve::linear());
}

TEST_CASE("segments: all ten worked examples from the spec") {
  const Ids ids;
  const int one_shot = find_option(Segments::info.params[size_t(ids.model)], "One-Shot");
  const int sustain = find_option(Segments::info.params[size_t(ids.model)], "Sustain");
  const int loop = find_option(Segments::info.params[size_t(ids.model)], "Loop");

  SUBCASE("Example 1: Sustain before Gate Rise outputs 0.0") {
    constexpr int kFrames = 256;
    const RigResult r = run_segments(ids, const_lanes(1, kFrames, 0.0f), nullptr,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1);
    for (int i = 0; i < kFrames; ++i) CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == 0.0f);
  }

  SUBCASE("Example 2: Sustain, seg 1 time=0.01 shape=0, Gate Rise at 0 -> 0.5 at 239, 1.0 at 479") {
    constexpr int kFrames = 1024;
    const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[239], 0.5, 1e-4);
    require_close_abs(out[479], 1.0, 1e-4);
  }

  SUBCASE("Example 3: Seg 1 shape=1.0, u=0.5 -> 0.73879613") {
    SegData d;
    d.points[1].shape = 1.0;
    const Json j = make_json(d);
    constexpr int kFrames = 640;
    const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1, &j);
    const double exp = (1.0 - std::exp2(-1.5)) / 0.875;
    require_close_abs(r.outlets[size_t(ids.out)][0][239], exp, 2e-4);
  }

  SUBCASE("Example 4: Seg 1 shape=-1.0, u=0.5 -> 0.26120388") {
    SegData d;
    d.points[1].shape = -1.0;
    const Json j = make_json(d);
    constexpr int kFrames = 640;
    const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1, &j);
    const double exp = (std::exp2(1.5) - 1.0) / 7.0;
    require_close_abs(r.outlets[size_t(ids.out)][0][239], exp, 2e-4);
  }

  SUBCASE("Example 5: Sustain, sustain=2, Gate held 1 s holds 0.5") {
    constexpr int kFrames = 48000;
    const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[6000], 0.5, 1e-4);
    require_close_abs(out[24000], 0.5, 1e-4);
    require_close_abs(out[47999], 0.5, 1e-4);
  }

  SUBCASE("Example 6: Sustain, sustain=2, seg 3 time=0.2, Gate Fall at 0.5 -> 0.25 at +0.1s, 0 at +0.2s") {
    constexpr int kFall = 8000;
    constexpr int kFrames = 20000;
    const RigResult r = run_segments(ids, gate_pulse(kFrames, 0, kFall), nullptr,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[size_t(kFall - 1)], 0.5, 1e-4);
    require_close_abs(out[size_t(kFall + 4799)], 0.25, 2e-4);
    require_close_abs(out[size_t(kFall + 9599)], 0.0, 2e-4);
    require_close_abs(out[size_t(kFall + 10000)], 0.0, 1e-6);
  }

  SUBCASE("Example 7: One-Shot with 1-frame Gate Pulse walks all 3 segments to final 0.0") {
    constexpr int kFrames = 16384;
    const RigResult r = run_segments(ids, gate_pulse(kFrames, 0, 1), nullptr,
                                     const_lanes(1, kFrames, float(one_shot)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[479], 1.0, 1e-4);
    require_close_abs(out[480 + 4799], 0.5, 2e-4);
    require_close_abs(out[480 + 4800 + 4799], 0.25, 2e-4);
    require_close_abs(out[480 + 4800 + 9599], 0.0, 2e-4);
    require_close_abs(out[16000], 0.0, 1e-6);
  }

  SUBCASE("Example 8: Loop loop_start=0, loop_end=2 wraps from 0.5 to 1.0 over 0.01s then back to 0.5") {
    SegData d;
    d.loop_start = 0;
    d.loop_end = 2;
    const Json j = make_json(d);
    constexpr int kFrames = 16384;
    const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                     const_lanes(1, kFrames, float(loop)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1, &j);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[479], 1.0, 2e-4);
    require_close_abs(out[480 + 4799], 0.5, 2e-4);
    require_close_abs(out[480 + 4800 + 239], 0.75, 5e-4);
    require_close_abs(out[480 + 4800 + 479], 1.0, 5e-4);
    require_close_abs(out[480 + 4800 + 480 + 4799], 0.5, 5e-4);
  }

  SUBCASE("Example 9: rate=2.0, seg 1 time=0.01 reaches 1.0 at frame 239 (5 ms)") {
    constexpr int kFrames = 512;
    const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 2.0f),
                                     const_lanes(1, kFrames, 0.0f), 1);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[119], 0.5, 1e-4);
    require_close_abs(out[239], 1.0, 1e-4);
  }

  SUBCASE("Example 10: velocity_amount=1.0, velocity=0.5 reaches peak 0.5 at frame 479") {
    constexpr int kFrames = 640;
    const LaneSignals vel = const_lanes(1, kFrames, 0.5f);
    const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), &vel,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 1.0f), 1);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[239], 0.25, 1e-4);
    require_close_abs(out[479], 0.5, 1e-4);
  }
}

TEST_CASE("segments: double-precision reference matches One-Shot, Sustain and Loop") {
  const Ids ids;
  constexpr float kTestSr = 1000.0f;
  constexpr int kFrames = 1200;

  SegData d;
  d.sustain = 2;
  d.loop_start = 1;
  d.loop_end = 3;
  d.points = {
      {0.0, 0.0, 0.0},
      {0.05, 0.9, 0.6},
      {0.08, 0.4, 0.7},
      {0.06, 0.8, -0.5},
      {0.10, 0.2, -0.6},
  };
  const Json j = make_json(d);
  const LaneSignals gate = gate_pulse(kFrames, 20, 620);
  const LaneSignals vel = const_lanes(1, kFrames, 0.75f);
  const LaneSignals rate = const_lanes(1, kFrames, 1.25f);
  const LaneSignals va = const_lanes(1, kFrames, 0.5f);

  for (int m = 0; m < 3; ++m) {
    const RigResult r = run_segments(ids, gate, &vel, const_lanes(1, kFrames, float(m)), rate, va,
                                     1, &j, kBlock, kTestSr);
    const std::vector<double> ref =
        run_segments_ref(d, m, gate[0], &vel[0], rate[0], va[0], double(kTestSr));
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_finite_bounded(r, 1.0);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(out[size_t(i)], ref[size_t(i)], 2e-3);
    }
  }
}

TEST_CASE("segments: edge behaviors — zero-duration, retrigger, loop_end fallback, small shape, final hold") {
  const Ids ids;
  const int one_shot = find_option(Segments::info.params[size_t(ids.model)], "One-Shot");
  const int sustain = find_option(Segments::info.params[size_t(ids.model)], "Sustain");
  const int loop = find_option(Segments::info.params[size_t(ids.model)], "Loop");

  SUBCASE("zero-duration segment finishes in 1 frame") {
    SegData d;
    d.sustain = 1;
    d.loop_start = 0;
    d.loop_end = 1;
    d.points = {{0.0, 0.0, 0.0}, {0.0, 0.85, 0.0}, {0.01, 0.0, 0.0}};
    const Json j = make_json(d);
    constexpr int kFrames = 256;
    const RigResult r = run_segments(ids, gate_pulse(kFrames, 10, 100), nullptr,
                                     const_lanes(1, kFrames, float(sustain)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1, &j);
    const auto& out = r.outlets[size_t(ids.out)][0];
    CHECK(out[9] == 0.0f);
    require_close_abs(out[10], 0.85, 1e-5);
    require_close_abs(out[50], 0.85, 1e-5);
  }

  SUBCASE("Loop with loop_end == count - 1 falls to 0 in a straight line over 5 ms on Gate Fall") {
    SegData d;
    d.sustain = 1;
    d.loop_start = 0;
    d.loop_end = 2;
    d.points = {{0.0, 0.0, 0.0}, {0.01, 1.0, 0.0}, {0.01, 0.6, 0.0}};
    const Json j = make_json(d);
    constexpr int kFall = 1500;
    constexpr int kFrames = 2560;
    const RigResult r = run_segments(ids, gate_pulse(kFrames, 0, kFall), nullptr,
                                     const_lanes(1, kFrames, float(loop)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1, &j);
    const auto& out = r.outlets[size_t(ids.out)][0];
    const double start_v = double(out[size_t(kFall - 1)]);
    REQUIRE(start_v > 0.5);
    require_close_abs(out[size_t(kFall + 119)], start_v * 0.5, 0.02);
    require_close_abs(out[size_t(kFall + 239)], 0.0, 0.01);
    CHECK(out[size_t(kFall + 300)] == 0.0f);
  }

  SUBCASE("One-Shot holds non-zero final level and click-free retriggers from current level") {
    SegData d;
    d.sustain = 1;
    d.loop_start = 0;
    d.loop_end = 1;
    d.points = {{0.0, 0.0, 0.0}, {0.01, 1.0, 0.0}, {0.01, 0.35, 0.0}};
    const Json j = make_json(d);
    constexpr int kFrames = 2048;
    LaneSignals g = gate_pulse(kFrames, 0, 5);
    g[0][1400] = 1.0f;
    const RigResult r = run_segments(ids, g, nullptr, const_lanes(1, kFrames, float(one_shot)),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 0.0f), 1, &j);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[1200], 0.35, 2e-4);
    const double jump = std::fabs(double(out[1400]) - double(out[1399]));
    CHECK(jump <= (1.0 - 0.35) / 480.0 + 1e-4);
    require_close_abs(out[1400 + 479], 1.0, 5e-4);
  }

  SUBCASE("small-argument curve series |b| < 0.25 matches exact formula smoothly") {
    for (double sh : {-0.05, -0.01, 0.0, 0.01, 0.05}) {
      SegData d;
      d.points[1].shape = sh;
      const Json j = make_json(d);
      constexpr int kFrames = 512;
      const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                       const_lanes(1, kFrames, float(sustain)),
                                       const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 0.0f), 1, &j);
      const double exp = curve_shape_ref(0.5, sh);
      CAPTURE(sh);
      require_close_abs(r.outlets[size_t(ids.out)][0][239], exp, 2e-4);
    }
  }

  SUBCASE("falling segment halfway exact values for shape 1, -1 and 0.5, off-drawn Gate Fall, and equal levels") {
    for (double sh : {1.0, -1.0, 0.5}) {
      SegData d;
      d.points[2].shape = sh;
      const Json j = make_json(d);
      constexpr int kFrames = 6000;
      const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                       const_lanes(1, kFrames, float(sustain)),
                                       const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 0.0f), 1, &j);
      const auto& out = r.outlets[size_t(ids.out)][0];
      const double exp = 1.0 + (0.5 - 1.0) * curve_shape_ref(0.5, -sh);
      CAPTURE(sh);
      require_close_abs(out[480 + 2399], exp, 3e-4);
    }

    for (double sh : {1.0, -1.0, 0.5}) {
      SegData d;
      d.points[3].shape = sh;
      const Json j = make_json(d);
      constexpr int kFall = 360;
      constexpr int kFrames = 11008;
      const RigResult r = run_segments(ids, gate_pulse(kFrames, 0, kFall), nullptr,
                                       const_lanes(1, kFrames, float(sustain)),
                                       const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 0.0f), 1, &j);
      const auto& out = r.outlets[size_t(ids.out)][0];
      const double start_v = double(out[size_t(kFall - 1)]);
      REQUIRE(start_v > 0.7);
      REQUIRE(start_v < 0.8);
      const double exp = start_v + (0.0 - start_v) * curve_shape_ref(0.5, -sh);
      CAPTURE(sh);
      require_close_abs(out[size_t(kFall + 4799)], exp, 5e-4);
    }

    for (double sh : {1.0, -1.0, 0.5}) {
      SegData d;
      d.points[1].level = 0.6;
      d.points[2].level = 0.6;
      d.points[2].shape = sh;
      const Json j = make_json(d);
      constexpr int kFrames = 6000;
      const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                       const_lanes(1, kFrames, float(sustain)),
                                       const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 0.0f), 1, &j);
      const auto& out = r.outlets[size_t(ids.out)][0];
      CAPTURE(sh);
      require_close_abs(out[480 + 2399], 0.6, 2e-4);
      require_close_abs(out[480 + 4799], 0.6, 2e-4);
    }
  }

  SUBCASE("No endless notes: release never turns into hold or loop, held Mode changes leave, Sustain-at-last falls over 5 ms") {
    const auto entry = pmo::entry_of<Segments>();
    REQUIRE(entry.load != nullptr);

    auto run_scripted = [&](const std::vector<std::shared_ptr<const void>>& datas,
                            const std::vector<int>& data_at_block,
                            const std::vector<float>& gate_lane,
                            const std::vector<float>& model_lane,
                            float vel_val = 1.0f, float va_val = 0.0f) {
      const int total = int(gate_lane.size());
      std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
      inst->prepare(pmo::Setup{kSr, kBlock});
      inst->reset(0, pmo::kAllLanes);

      std::vector<pmo::f4> gate_b(kBlock, pmo::f4(0.0f));
      std::vector<pmo::f4> vel_b(kBlock, pmo::f4(vel_val));
      std::vector<pmo::f4> model_b(kBlock, pmo::f4(0.0f));
      std::vector<pmo::f4> rate_b(kBlock, pmo::f4(1.0f));
      std::vector<pmo::f4> va_b(kBlock, pmo::f4(va_val));
      std::vector<pmo::f4> out_b(kBlock, pmo::f4(0.0f));

      const int n_in = int(Segments::info.inlets.size());
      const int n_p = int(Segments::info.params.size());
      const int n_o = int(Segments::info.outlets.size());
      std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
      in_ptrs[size_t(ids.gate)] = gate_b.data();
      in_ptrs[size_t(ids.velocity)] = vel_b.data();
      std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
      p_ptrs[size_t(ids.model)] = model_b.data();
      p_ptrs[size_t(ids.rate)] = rate_b.data();
      p_ptrs[size_t(ids.velocity_amount)] = va_b.data();
      std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), out_b.data());
      std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
      for (int i = 0; i < n_in; ++i) conn[size_t(i)] = true;
      std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), 0);
      pmo::Rng rngs[4];
      pmo::Transport tr;
      pmo::GroupSignals sig;
      sig.frames = kBlock;
      sig.inlets = in_ptrs.data();
      sig.connected = conn.get();
      sig.params = p_ptrs.data();
      sig.steady = steady.data();
      sig.outlets = out_ptrs.data();
      sig.rngs = rngs;
      sig.transport = &tr;

      std::vector<float> out(static_cast<size_t>(total), 0.0f);
      const pmo::DenormalGuard guard;
      for (int blk = 0; blk * kBlock < total; ++blk) {
        const int base = blk * kBlock;
        for (int i = 0; i < kBlock; ++i) {
          gate_b[size_t(i)] = pmo::f4(gate_lane[size_t(base + i)]);
          model_b[size_t(i)] = pmo::f4(model_lane[size_t(base + i)]);
        }
        sig.data = datas[size_t(data_at_block[size_t(blk)])].get();
        inst->process(0, 1, sig);
        for (int p = 0; p < n_p; ++p) steady[size_t(p)] = pmo::kAllLanes;
        for (int i = 0; i < kBlock; ++i) out[size_t(base + i)] = out_b[size_t(i)][0];
      }
      require_clean(out);
      return out;
    };

    {
      SegData d1;
      d1.sustain = 1;
      d1.loop_start = 0;
      d1.loop_end = 2;
      d1.points = {{0.0, 0.0, 0.0}, {0.005, 1.0, 0.0}, {0.01, 0.5, 0.0}, {0.01, 0.0, 0.0}};

      SegData d2;
      d2.sustain = 3;
      d2.loop_start = 1;
      d2.loop_end = 4;
      d2.points = {{0.0, 0.0, 0.0},  {0.005, 1.0, 0.0}, {0.005, 0.8, 0.0},
                   {0.005, 0.6, 0.0}, {0.005, 0.4, 0.0}, {0.005, 0.0, 0.0}};

      auto p1 = entry.load(make_json(d1), pmo::Setup{kSr, kBlock});
      auto p2 = entry.load(make_json(d2), pmo::Setup{kSr, kBlock});
      constexpr int kTotal = 4096;
      const int n_blk = kTotal / kBlock;

      std::vector<float> g(static_cast<size_t>(kTotal), 0.0f);
      for (int i = 0; i < 480; ++i) g[size_t(i)] = 1.0f;

      std::vector<float> m_to_loop(static_cast<size_t>(kTotal), float(sustain));
      for (int i = 512; i < kTotal; ++i) m_to_loop[size_t(i)] = float(loop);
      const std::vector<int> only_d1(static_cast<size_t>(n_blk), 0);
      const std::vector<float> out_mode = run_scripted({p1}, only_d1, g, m_to_loop);
      require_close_abs(out_mode[size_t(kTotal - 1)], 0.0, 1e-4);

      std::vector<int> swap_to_d2(static_cast<size_t>(n_blk), 0);
      for (int b = 34; b < n_blk; ++b) swap_to_d2[size_t(b)] = 1;
      const std::vector<float> m_sustain(static_cast<size_t>(kTotal), float(sustain));
      const std::vector<float> out_swap_sus = run_scripted({p1, p2}, swap_to_d2, g, m_sustain);
      require_close_abs(out_swap_sus[size_t(kTotal - 1)], 0.0, 1e-4);

      const std::vector<float> out_swap_loop = run_scripted({p1, p2}, swap_to_d2, g, m_to_loop);
      require_close_abs(out_swap_loop[size_t(kTotal - 1)], 0.0, 1e-4);
    }

    {
      SegData d;
      d.sustain = 2;
      d.loop_start = 0;
      d.loop_end = 2;
      d.points = {{0.0, 0.0, 0.0}, {0.005, 1.0, 0.0}, {0.005, 0.6, 0.0}, {0.01, 0.0, 0.0}};
      auto pd = entry.load(make_json(d), pmo::Setup{kSr, kBlock});
      constexpr int kTotal = 4096;
      const int n_blk = kTotal / kBlock;
      const std::vector<int> only_d(static_cast<size_t>(n_blk), 0);

      std::vector<float> g_fall(static_cast<size_t>(kTotal), 0.0f);
      for (int i = 0; i < 1600; ++i) g_fall[size_t(i)] = 1.0f;
      std::vector<float> m_sus_to_loop(static_cast<size_t>(kTotal), float(sustain));
      for (int i = 1024; i < kTotal; ++i) m_sus_to_loop[size_t(i)] = float(loop);
      const std::vector<float> out_loop = run_scripted({pd}, only_d, g_fall, m_sus_to_loop);
      require_close_abs(out_loop[1000], 0.6, 1e-4);
      require_close_abs(out_loop[size_t(kTotal - 1)], 0.0, 1e-4);

      const std::vector<float> g_high(static_cast<size_t>(kTotal), 1.0f);
      std::vector<float> m_sus_to_one(static_cast<size_t>(kTotal), float(sustain));
      for (int i = 1024; i < kTotal; ++i) m_sus_to_one[size_t(i)] = float(one_shot);
      const std::vector<float> out_one = run_scripted({pd}, only_d, g_high, m_sus_to_one);
      require_close_abs(out_one[1000], 0.6, 1e-4);
      require_close_abs(out_one[1024 + 239], 0.3, 2e-3);
      require_close_abs(out_one[1024 + 479], 0.0, 1e-3);
      require_close_abs(out_one[size_t(kTotal - 1)], 0.0, 1e-5);
    }

    {
      SegData d;
      d.sustain = 2;
      d.loop_start = 0;
      d.loop_end = 2;
      d.points = {{0.0, 0.0, 0.0}, {0.01, 1.0, 0.0}, {0.05, 0.35, 0.0}};
      const Json j = make_json(d);
      constexpr int kFall = 360;
      constexpr int kFrames = 1536;
      const RigResult r = run_segments(ids, gate_pulse(kFrames, 0, kFall), nullptr,
                                       const_lanes(1, kFrames, float(sustain)),
                                       const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 0.0f), 1, &j);
      const auto& out = r.outlets[size_t(ids.out)][0];
      const double start_v = double(out[size_t(kFall - 1)]);
      REQUIRE(start_v > 0.7);
      require_close_abs(out[size_t(kFall + 119)], 0.5 * (start_v + 0.35), 0.01);
      require_close_abs(out[size_t(kFall + 239)], 0.35, 5e-3);
      require_close_abs(out[size_t(kFall + 600)], 0.35, 1e-4);

      SegData d2;
      d2.sustain = 1;
      d2.loop_start = 0;
      d2.loop_end = 1;
      d2.points = {{0.0, 0.0, 0.0}, {0.02, 0.8, 0.0}};
      const Json j2 = make_json(d2);
      const RigResult r2 = run_segments(ids, gate_pulse(kFrames, 0, 240), nullptr,
                                        const_lanes(1, kFrames, float(sustain)),
                                        const_lanes(1, kFrames, 1.0f),
                                        const_lanes(1, kFrames, 0.0f), 1, &j2);
      const auto& out2 = r2.outlets[size_t(ids.out)][0];
      const double start2 = double(out2[239]);
      REQUIRE(start2 < 0.3);
      require_close_abs(out2[240 + 119], 0.5 * (start2 + 0.8), 0.01);
      require_close_abs(out2[240 + 239], 0.8, 5e-3);
      require_close_abs(out2[240 + 600], 0.8, 1e-4);
    }
  }
}

TEST_CASE("segments: randomized Modes, Gates, and 2..8 point data swaps always finish after last Gate Fall") {
  const Ids ids;
  const auto entry = pmo::entry_of<Segments>();
  REQUIRE(entry.load != nullptr);
  pmot::XorShift rng(0x5E63E475ull);

  auto rand_unit = [&]() { return double(rng.next()) * (1.0 / 4294967296.0); };

  auto make_random_data = [&]() {
    SegData d;
    const int count = 2 + int(rng.next() % 7u);
    d.points.clear();
    d.points.push_back({0.0, rand_unit(), 0.0});
    for (int i = 1; i < count; ++i) {
      const double t = (rng.next() % 8u == 0u) ? 0.0 : 0.0005 + 0.0075 * rand_unit();
      const double lvl = rand_unit();
      const double sh = -1.0 + 2.0 * rand_unit();
      d.points.push_back({t, lvl, sh});
    }
    d.sustain = int(rng.next() % uint32_t(count));
    d.loop_start = int(rng.next() % uint32_t(count - 1));
    d.loop_end = d.loop_start + 1 + int(rng.next() % uint32_t(count - 1 - d.loop_start));
    return d;
  };

  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{kSr, kBlock});

  std::vector<pmo::f4> gate_b(kBlock, pmo::f4(0.0f));
  std::vector<pmo::f4> vel_b(kBlock, pmo::f4(1.0f));
  std::vector<pmo::f4> model_b(kBlock, pmo::f4(1.0f));
  std::vector<pmo::f4> rate_b(kBlock, pmo::f4(1.0f));
  std::vector<pmo::f4> va_b(kBlock, pmo::f4(0.0f));
  std::vector<pmo::f4> out_b(kBlock, pmo::f4(0.0f));

  const int n_in = int(Segments::info.inlets.size());
  const int n_p = int(Segments::info.params.size());
  const int n_o = int(Segments::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  in_ptrs[size_t(ids.gate)] = gate_b.data();
  in_ptrs[size_t(ids.velocity)] = vel_b.data();
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = model_b.data();
  p_ptrs[size_t(ids.rate)] = rate_b.data();
  p_ptrs[size_t(ids.velocity_amount)] = va_b.data();
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), out_b.data());
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int i = 0; i < n_in; ++i) conn[size_t(i)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), 0);
  pmo::Rng rngs[4];
  pmo::Transport tr;
  pmo::GroupSignals sig;
  sig.frames = kBlock;
  sig.inlets = in_ptrs.data();
  sig.connected = conn.get();
  sig.params = p_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  const pmo::DenormalGuard guard;
  for (int trial = 0; trial < 24; ++trial) {
    inst->reset(0, pmo::kAllLanes);
    for (int p = 0; p < n_p; ++p) steady[size_t(p)] = 0;

    std::vector<SegData> pool_data;
    std::vector<std::shared_ptr<const void>> pool_ptrs;
    for (int k = 0; k < 6; ++k) {
      pool_data.push_back(make_random_data());
      pool_ptrs.push_back(entry.load(make_json(pool_data.back()), pmo::Setup{kSr, kBlock}));
      REQUIRE(pool_ptrs.back() != nullptr);
    }

    int cur_data = 0;
    float cur_gate[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float cur_model[4] = {float(trial % 3), float((trial + 1) % 3), float((trial + 2) % 3),
                          float(rng.next() % 3u)};
    float cur_rate[4] = {1.0f, 1.5f, 2.0f, 0.8f};

    for (int blk = 0; blk < 80; ++blk) {
      if (blk > 0 && (rng.next() % 5u == 0u)) cur_data = int(rng.next() % pool_ptrs.size());
      for (int l = 0; l < 4; ++l) {
        if (blk > 2 && (rng.next() % 4u == 0u)) cur_gate[l] = cur_gate[l] > 0.5f ? 0.0f : 1.0f;
        if (rng.next() % 5u == 0u) cur_model[l] = float(rng.next() % 3u);
        if (rng.next() % 6u == 0u) cur_rate[l] = float(0.5 + 3.5 * rand_unit());
      }
      for (int i = 0; i < kBlock; ++i) {
        gate_b[size_t(i)] = pmo::f4(cur_gate[0], cur_gate[1], cur_gate[2], cur_gate[3]);
        model_b[size_t(i)] = pmo::f4(cur_model[0], cur_model[1], cur_model[2], cur_model[3]);
        rate_b[size_t(i)] = pmo::f4(cur_rate[0], cur_rate[1], cur_rate[2], cur_rate[3]);
      }
      sig.data = pool_ptrs[size_t(cur_data)].get();
      inst->process(0, pmo::kAllLanes, sig);
      for (int p = 0; p < n_p; ++p) steady[size_t(p)] = 0;
      for (int i = 0; i < kBlock; ++i) {
        for (int l = 0; l < 4; ++l) {
          const float v = out_b[size_t(i)][l];
          REQUIRE(std::isfinite(v));
          REQUIRE(v >= 0.0f);
          REQUIRE(v <= 1.0f);
        }
      }
    }

    for (int l = 0; l < 4; ++l) cur_gate[l] = 0.0f;
    for (int l = 0; l < 4; ++l) cur_rate[l] = 1.0f;
    for (int blk = 0; blk < 20; ++blk) {
      if (blk == 5 || blk == 12) {
        cur_data = int(rng.next() % pool_ptrs.size());
        for (int l = 0; l < 4; ++l) cur_model[l] = float(rng.next() % 3u);
      }
      for (int i = 0; i < kBlock; ++i) {
        gate_b[size_t(i)] = pmo::f4(0.0f);
        model_b[size_t(i)] = pmo::f4(cur_model[0], cur_model[1], cur_model[2], cur_model[3]);
        rate_b[size_t(i)] = pmo::f4(1.0f);
      }
      sig.data = pool_ptrs[size_t(cur_data)].get();
      inst->process(0, pmo::kAllLanes, sig);
    }

    double sum_time = 0.0;
    for (const SegPoint& pt : pool_data[size_t(cur_data)].points) sum_time += pt.time;
    const int tail_blocks = int(std::ceil((sum_time + 0.025) * double(kSr) / double(kBlock))) + 4;
    float prev_tail[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float end_tail[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int blk = 0; blk < tail_blocks; ++blk) {
      for (int i = 0; i < kBlock; ++i) {
        gate_b[size_t(i)] = pmo::f4(0.0f);
        model_b[size_t(i)] = pmo::f4(cur_model[0], cur_model[1], cur_model[2], cur_model[3]);
        rate_b[size_t(i)] = pmo::f4(1.0f);
      }
      sig.data = pool_ptrs[size_t(cur_data)].get();
      inst->process(0, pmo::kAllLanes, sig);
      for (int i = 0; i < kBlock; ++i) {
        for (int l = 0; l < 4; ++l) {
          const float v = out_b[size_t(i)][l];
          REQUIRE(std::isfinite(v));
          REQUIRE(v >= 0.0f);
          REQUIRE(v <= 1.0f);
        }
      }
      if (blk == tail_blocks - 2) {
        for (int l = 0; l < 4; ++l) prev_tail[l] = out_b[size_t(kBlock - 1)][l];
      }
      if (blk == tail_blocks - 1) {
        for (int l = 0; l < 4; ++l) end_tail[l] = out_b[size_t(kBlock - 1)][l];
      }
    }

    const double last_level = pool_data[size_t(cur_data)].points.back().level;
    for (int l = 0; l < 4; ++l) {
      const double actual = double(end_tail[l]);
      const double drift = std::fabs(double(end_tail[l]) - double(prev_tail[l]));
      const bool at_last = std::fabs(actual - last_level) <= 2e-3;
      const bool at_zero = std::fabs(actual) <= 2e-3;
      CAPTURE(trial);
      CAPTURE(l);
      CAPTURE(actual);
      CAPTURE(last_level);
      CAPTURE(drift);
      CHECK(drift <= 1e-4);
      CHECK((at_last || at_zero));
    }
  }
}

TEST_CASE("segments: connected vs unconnected Velocity Inlet") {
  const Ids ids;
  constexpr int kFrames = 640;
  const LaneSignals gate = const_lanes(1, kFrames, 1.0f);
  const LaneSignals model = const_lanes(1, kFrames, 1.0f);
  const LaneSignals rate = const_lanes(1, kFrames, 1.0f);
  const LaneSignals va = const_lanes(1, kFrames, 1.0f);

  const RigResult unconn = run_segments(ids, gate, nullptr, model, rate, va, 1);
  require_close_abs(unconn.outlets[size_t(ids.out)][0][479], 1.0, 1e-4);

  const LaneSignals vel_zero = const_lanes(1, kFrames, 0.0f);
  const RigResult conn_zero = run_segments(ids, gate, &vel_zero, model, rate, va, 1);
  require_close_abs(conn_zero.outlets[size_t(ids.out)][0][479], 0.0, 1e-4);

  const LaneSignals vel_over = const_lanes(1, kFrames, 5.0f);
  const RigResult conn_over = run_segments(ids, gate, &vel_over, model, rate, va, 1);
  require_close_abs(conn_over.outlets[size_t(ids.out)][0][479], 1.0, 1e-4);

  const LaneSignals vel_neg = const_lanes(1, kFrames, -2.0f);
  const RigResult conn_neg = run_segments(ids, gate, &vel_neg, model, rate, va, 1);
  require_close_abs(conn_neg.outlets[size_t(ids.out)][0][479], 0.0, 1e-4);
}

TEST_CASE("segments: data validation accepts boundaries and unknown keys, rejects every violation") {
  const auto entry = pmo::entry_of<Segments>();
  REQUIRE(entry.load != nullptr);

  SUBCASE("valid boundary data and unknown top-level keys load cleanly") {
    SegData two;
    two.sustain = 0;
    two.loop_start = 0;
    two.loop_end = 1;
    two.points = {{0.0, 0.0, -1.0}, {30.0, 1.0, 1.0}};
    Json j2 = make_json(two);
    j2["unknown_extra"] = 12345;
    j2["meta"] = {{"author", "test"}};
    CHECK(entry.load(j2, pmo::Setup{kSr, kBlock}) != nullptr);

    SegData eight;
    eight.sustain = 7;
    eight.loop_start = 6;
    eight.loop_end = 7;
    eight.points.clear();
    eight.points.push_back({0.0, 0.0, 0.0});
    for (int i = 1; i < 8; ++i) eight.points.push_back({0.05 * i, double(i) / 7.0, 0.0});
    CHECK(entry.load(make_json(eight), pmo::Setup{kSr, kBlock}) != nullptr);
  }

  const Json valid = make_json(SegData{});

  expect_load_throws(Json::object(), "empty object");
  expect_load_throws(Json::array(), "root array");
  expect_load_throws(Json(42), "root number");
  expect_load_throws(Json("bad"), "root string");

  {
    Json j = valid;
    j.erase("points");
    expect_load_throws(j, "missing points");
  }
  {
    Json j = valid;
    j.erase("sustain");
    expect_load_throws(j, "missing sustain");
  }
  {
    Json j = valid;
    j.erase("loop_start");
    expect_load_throws(j, "missing loop_start");
  }
  {
    Json j = valid;
    j.erase("loop_end");
    expect_load_throws(j, "missing loop_end");
  }
  {
    Json j = valid;
    j["points"][1].erase("time");
    expect_load_throws(j, "point missing time");
  }
  {
    Json j = valid;
    j["points"][1].erase("level");
    expect_load_throws(j, "point missing level");
  }
  {
    Json j = valid;
    j["points"][1].erase("shape");
    expect_load_throws(j, "point missing shape");
  }

  {
    Json j = valid;
    j["points"] = 123;
    expect_load_throws(j, "points not array");
  }
  {
    Json j = valid;
    j["points"] = Json::array();
    expect_load_throws(j, "0 points");
  }
  {
    Json j = valid;
    j["points"] = Json::array({Json{{"time", 0.0}, {"level", 0.0}, {"shape", 0.0}}});
    j["sustain"] = 0;
    j["loop_start"] = 0;
    j["loop_end"] = 0;
    expect_load_throws(j, "1 point");
  }
  {
    Json j = valid;
    j["points"] = Json::array();
    for (int i = 0; i < 9; ++i)
      j["points"].push_back(Json{{"time", i == 0 ? 0.0 : 0.01}, {"level", 0.5}, {"shape", 0.0}});
    expect_load_throws(j, "9 points");
  }
  {
    Json j = valid;
    j["points"][1] = 7;
    expect_load_throws(j, "point not object");
  }
  {
    Json j = valid;
    j["points"][0]["time"] = 0.01;
    expect_load_throws(j, "points[0].time != 0");
  }
  {
    Json j = valid;
    j["points"][1]["time"] = -0.001;
    expect_load_throws(j, "points[1].time < 0");
  }
  {
    Json j = valid;
    j["points"][1]["time"] = 30.001;
    expect_load_throws(j, "points[1].time > 30");
  }
  {
    Json j = valid;
    j["points"][1]["time"] = "0.1";
    expect_load_throws(j, "points[1].time wrong type");
  }
  {
    Json j = valid;
    j["points"][1]["level"] = -0.01;
    expect_load_throws(j, "level < 0");
  }
  {
    Json j = valid;
    j["points"][1]["level"] = 1.01;
    expect_load_throws(j, "level > 1");
  }
  {
    Json j = valid;
    j["points"][1]["level"] = "high";
    expect_load_throws(j, "level wrong type");
  }
  {
    Json j = valid;
    j["points"][1]["shape"] = -1.01;
    expect_load_throws(j, "shape < -1");
  }
  {
    Json j = valid;
    j["points"][1]["shape"] = 1.01;
    expect_load_throws(j, "shape > 1");
  }
  {
    Json j = valid;
    j["points"][1]["shape"] = false;
    expect_load_throws(j, "shape wrong type");
  }
  {
    Json j = valid;
    j["sustain"] = -1;
    expect_load_throws(j, "sustain < 0");
  }
  {
    Json j = valid;
    j["sustain"] = 4;
    expect_load_throws(j, "sustain >= count");
  }
  {
    Json j = valid;
    j["sustain"] = 1.5;
    expect_load_throws(j, "sustain fractional");
  }
  {
    Json j = valid;
    j["sustain"] = "2";
    expect_load_throws(j, "sustain wrong type");
  }
  {
    Json j = valid;
    j["loop_start"] = -1;
    expect_load_throws(j, "loop_start < 0");
  }
  {
    Json j = valid;
    j["loop_start"] = 3;
    expect_load_throws(j, "loop_start > count - 2");
  }
  {
    Json j = valid;
    j["loop_start"] = 0.5;
    expect_load_throws(j, "loop_start fractional");
  }
  {
    Json j = valid;
    j["loop_end"] = 0;
    expect_load_throws(j, "loop_end < 1");
  }
  {
    Json j = valid;
    j["loop_end"] = 4;
    expect_load_throws(j, "loop_end >= count");
  }
  {
    Json j = valid;
    j["loop_end"] = 2.5;
    expect_load_throws(j, "loop_end fractional");
  }
  {
    Json j = valid;
    j["loop_start"] = 2;
    j["loop_end"] = 2;
    expect_load_throws(j, "loop_start == loop_end");
  }
  {
    Json j = valid;
    j["loop_start"] = 2;
    j["loop_end"] = 1;
    expect_load_throws(j, "loop_start > loop_end");
  }
}

TEST_CASE("segments: live data swap crossfades over 5 ms without clicks") {
  const Ids ids;
  const auto entry = pmo::entry_of<Segments>();
  REQUIRE(entry.load != nullptr);

  SegData da;
  da.sustain = 1;
  da.loop_start = 0;
  da.loop_end = 1;
  da.points = {{0.0, 0.0, 0.0}, {0.001, 0.2, 0.0}, {0.01, 0.0, 0.0}};

  SegData db;
  db.sustain = 1;
  db.loop_start = 0;
  db.loop_end = 1;
  db.points = {{0.0, 0.0, 0.0}, {0.001, 0.9, 0.0}, {0.01, 0.0, 0.0}};

  auto data_a = entry.load(make_json(da), pmo::Setup{kSr, kBlock});
  auto data_b = entry.load(make_json(db), pmo::Setup{kSr, kBlock});
  REQUIRE(data_a != nullptr);
  REQUIRE(data_b != nullptr);

  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kSr, kBlock});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> gate_b(kBlock, pmo::f4(1.0f));
  std::vector<pmo::f4> vel_b(kBlock, pmo::f4(1.0f));
  std::vector<pmo::f4> model_b(kBlock, pmo::f4(1.0f));
  std::vector<pmo::f4> rate_b(kBlock, pmo::f4(1.0f));
  std::vector<pmo::f4> va_b(kBlock, pmo::f4(0.0f));
  std::vector<pmo::f4> out_b(kBlock, pmo::f4(0.0f));

  const int n_in = int(Segments::info.inlets.size());
  const int n_p = int(Segments::info.params.size());
  const int n_o = int(Segments::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  in_ptrs[size_t(ids.gate)] = gate_b.data();
  in_ptrs[size_t(ids.velocity)] = vel_b.data();
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = model_b.data();
  p_ptrs[size_t(ids.rate)] = rate_b.data();
  p_ptrs[size_t(ids.velocity_amount)] = va_b.data();
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), out_b.data());
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int i = 0; i < n_in; ++i) conn[size_t(i)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), 0);
  pmo::Rng rngs[4];
  pmo::Transport tr;
  pmo::GroupSignals sig;
  sig.frames = kBlock;
  sig.inlets = in_ptrs.data();
  sig.connected = conn.get();
  sig.params = p_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  constexpr int kSwapFrame = 512;
  constexpr int kTotal = 1536;
  std::vector<float> rendered(static_cast<size_t>(kTotal), 0.0f);
  const pmo::DenormalGuard guard;
  for (int base = 0; base < kTotal; base += kBlock) {
    sig.data = base < kSwapFrame ? data_a.get() : data_b.get();
    inst->process(0, 1, sig);
    for (int p = 0; p < n_p; ++p) steady[size_t(p)] = pmo::kAllLanes;
    for (int i = 0; i < kBlock; ++i) rendered[size_t(base + i)] = out_b[size_t(i)][0];
  }

  require_clean(rendered);
  require_close_abs(rendered[size_t(kSwapFrame - 1)], 0.2, 1e-4);
  double max_step = 0.0;
  for (int i = kSwapFrame; i < kSwapFrame + 260; ++i) {
    const double step = std::fabs(double(rendered[size_t(i)]) - double(rendered[size_t(i - 1)]));
    max_step = std::max(max_step, step);
  }
  const double allowed = (0.9 - 0.2) / 240.0 + 0.01;
  CAPTURE(max_step);
  CAPTURE(allowed);
  CHECK(max_step <= allowed);
  require_close_abs(rendered[size_t(kSwapFrame + 300)], 0.9, 1e-3);
}

TEST_CASE("segments: audio-rate movement of Rate and Velocity stays smooth and bounded") {
  const Ids ids;
  constexpr int kFrames = 2048;
  const LaneSignals gate = gate_pulse(kFrames, 0, 1500);
  const LaneSignals vel = sweep_lanes(1, kFrames, 0.0f, 1.0f);
  const LaneSignals rate = sweep_lanes(1, kFrames, 0.1f, 10.0f);
  const LaneSignals va = sweep_lanes(1, kFrames, 0.0f, 1.0f);
  for (int m = 0; m < 3; ++m) {
    const RigResult r =
        run_segments(ids, gate, &vel, const_lanes(1, kFrames, float(m)), rate, va, 1);
    require_finite_bounded(r, 1.0);
    for (float v : r.outlets[size_t(ids.out)][0]) CHECK(v >= 0.0f);
  }

  LaneSignals step_rate = const_lanes(1, 1024, 1.0f);
  for (int i = 240; i < 1024; ++i) step_rate[0][size_t(i)] = 4.0f;
  const RigResult rs = run_segments(ids, const_lanes(1, 1024, 1.0f), nullptr,
                                    const_lanes(1, 1024, 1.0f), step_rate,
                                    const_lanes(1, 1024, 0.0f), 1);
  const auto& os = rs.outlets[size_t(ids.out)][0];
  const double step_jump = std::fabs(double(os[240]) - double(os[239]));
  CHECK(step_jump <= 4.0 / 480.0 + 1e-4);
  require_close_abs(os[239 + 60], 1.0, 2e-3);
}

TEST_CASE("segments: long 30 s segment at rate 0.1 completes without stalling") {
  const Ids ids;
  SegData d;
  d.sustain = 1;
  d.loop_start = 0;
  d.loop_end = 1;
  d.points = {{0.0, 0.0, 0.0}, {30.0, 1.0, 0.0}};
  const Json j = make_json(d);

  constexpr float kLowSr = 100.0f;
  constexpr int kFrames = 30400;
  const RigResult r = run_segments(ids, const_lanes(1, kFrames, 1.0f), nullptr,
                                   const_lanes(1, kFrames, 1.0f),
                                   const_lanes(1, kFrames, 0.1f),
                                   const_lanes(1, kFrames, 0.0f), 1, &j, kBlock, kLowSr);
  const auto& out = r.outlets[size_t(ids.out)][0];
  require_finite_bounded(r, 1.0);
  require_close_abs(out[14999], 0.5, 5e-3);
  require_close_abs(out[29999], 1.0, 5e-3);
  CHECK(out[30399] == 1.0f);
}

TEST_CASE("segments: bad samples on both Inlets stay finite in [0, 1] and recover") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int which = 0; which < 2; ++which) {
    for (float bad : bad_inlet_values()) {
      LaneSignals gate = const_lanes(1, kFrames, 0.0f);
      LaneSignals vel = const_lanes(1, kFrames, 0.5f);
      for (int i = 0; i < 16; ++i) {
        if (which == 0)
          gate[0][size_t(i)] = bad;
        else
          vel[0][size_t(i)] = bad;
      }
      for (int i = 100; i < kFrames; ++i) gate[0][size_t(i)] = 1.0f;
      const RigResult r = run_segments(ids, gate, &vel, const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 1.0f), 1);
      require_finite_bounded(r, 1.0);
      for (float v : r.outlets[size_t(ids.out)][0]) CHECK(v >= 0.0f);
      CAPTURE(which);
      CAPTURE(bad);
      require_close_abs(r.outlets[size_t(ids.out)][0][100 + 479], 0.5, 5e-4);
    }
  }
}

TEST_CASE("segments: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  SegData d;
  d.points[1].shape = 0.7;
  d.points[2].shape = -0.4;
  d.loop_start = 0;
  d.loop_end = 2;
  const Json j = make_json(d);

  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals gate = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 8101);
    const LaneSignals vel = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 8102);
    const LaneSignals rate = random_lane_signals(lanes, kFrames, 0.1f, 10.0f, 8103);
    const LaneSignals va = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 8104);
    std::vector<float> models(static_cast<size_t>(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 3);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_segments<SegmentsScalar>(ids, gate, &vel, model, rate, va, lanes, &j);
    const RigResult rv = run_segments<Segments>(ids, gate, &vel, model, rate, va, lanes, &j);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("segments: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals gate = random_lane_signals(4, kFrames, 0.0f, 1.0f, 8201);
  const LaneSignals vel = random_lane_signals(4, kFrames, 0.0f, 1.0f, 8202);
  const LaneSignals rate = random_lane_signals(4, kFrames, 0.2f, 5.0f, 8203);
  const LaneSignals va = random_lane_signals(4, kFrames, 0.0f, 1.0f, 8204);
  const LaneSignals model = const_per_lane({0, 1, 2, 1}, kFrames);
  const RigResult r1 = run_segments(ids, gate, &vel, model, rate, va, 4, nullptr, 1);
  const RigResult r64 = run_segments(ids, gate, &vel, model, rate, va, 4, nullptr, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("segments: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Segments>();
}

TEST_CASE("segments: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  LaneSignals gate(16, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 16; ++l)
    for (int i = 0; i < kFrames; ++i)
      gate[size_t(l)][size_t(i)] = ((i + l * 300) % 12000) < 6000 ? 1.0f : 0.0f;
  ModuleRig rig =
      ModuleRig::of<Segments>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.gate, gate);
  rig.set_inlet(ids.velocity, const_lanes(16, kFrames, 0.8f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 2.0f));
  rig.set_param(ids.rate, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.velocity_amount, const_lanes(16, kFrames, 0.5f));
  check_bench_budget(rig, 1.0, "segments");
}

TEST_CASE("segments: a first point above 0 is where the note starts, scaled by Velocity, and a louder rest is kept") {
  const Ids ids;
  constexpr int kFrames = 9600;
  const Json decay = {{"points", Json::array({{{"time", 0.0}, {"level", 0.8}, {"shape", 0.0}},
                                              {{"time", 0.1}, {"level", 0.0}, {"shape", 0.0}}})},
                      {"sustain", 1},
                      {"loop_start", 0},
                      {"loop_end", 1}};
  const LaneSignals velocity = const_lanes(1, kFrames, 0.5f);
  const auto play = [&](float amount, const LaneSignals& gate) {
    const RigResult r = run_segments(ids, gate, &velocity, const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, amount), 1, &decay);
    return r.outlets[size_t(ids.out)][0];
  };
  const std::vector<float> full = play(0.0f, gate_pulse(kFrames, 0, 480));
  CHECK(full[0] == doctest::Approx(0.8).epsilon(0.001));
  CHECK(full[2399] == doctest::Approx(0.4).epsilon(0.001));
  CHECK(full[4799] == doctest::Approx(0.0));
  CHECK(play(1.0f, gate_pulse(kFrames, 0, 480))[0] == doctest::Approx(0.4).epsilon(0.001));

  Json fall_from_top = decay;
  fall_from_top["points"][0]["level"] = 0.2;
  fall_from_top["points"].insert(fall_from_top["points"].begin() + 1, Json{{"time", 0.0}, {"level", 1.0}, {"shape", 0.0}});
  LaneSignals twice = gate_pulse(kFrames, 0, 480);
  for (int i = 960; i < 1440; ++i) twice[0][size_t(i)] = 1.0f;
  fall_from_top["points"][1]["time"] = 0.01;
  fall_from_top["sustain"] = 2;
  fall_from_top["loop_end"] = 2;
  const RigResult again = run_segments(ids, twice, nullptr, const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 0.0f), 1, &fall_from_top);
  const std::vector<float>& out = again.outlets[size_t(ids.out)][0];
  CHECK(out[959] > 0.85f);
  CHECK(out[960] >= out[959] - 0.001f);
}
