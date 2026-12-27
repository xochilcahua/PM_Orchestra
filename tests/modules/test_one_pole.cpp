// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "one_pole/one_pole.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::one_pole_block::OnePole;
using pmo::one_pole_block::OnePoleScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kPi = 3.1415926535897932384626433832795;

struct Ids {
  int in = find_inlet<OnePole>("in");
  int out = find_outlet<OnePole>("out");
  int model = find_param<OnePole>("model");
  int cutoff = find_param<OnePole>("cutoff");
};

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }
double hz_for_note(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }

template <class M = OnePole>
RigResult run_one_pole(const Ids& ids, const LaneSignals& in, const LaneSignals& model,
                       const LaneSignals& cutoff, int lanes, int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 205});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  rig.set_param(ids.cutoff, cutoff);
  return rig.run(int(in[0].size()));
}

std::vector<double> ref_one_pole(const std::vector<float>& raw_in, const std::vector<float>& model,
                                 const std::vector<float>& cutoff, double sr) {
  std::vector<double> out(raw_in.size(), 0.0);
  double s = 0.0;
  for (size_t i = 0; i < raw_in.size(); ++i) {
    const int m = int(model[i]);
    const double fc = m == 2 ? 5.0 : hz_for_note(double(cutoff[i]));
    const double ratio = std::min(std::max(fc / sr, 0.0), 0.499);
    const double g = std::tan(kPi * ratio);
    const double big_g = g / (1.0 + g);
    const double x = double(finite_ref_f(raw_in[i]));
    const double v = (x - s) * big_g;
    const double lp = v + s;
    s = lp + v;
    out[i] = finite_ref(m == 0 ? lp : x - lp);
  }
  return out;
}

double sine_amplitude(const std::vector<float>& x, int start, int count, double freq, double sr) {
  double re = 0.0, im = 0.0, wsum = 0.0;
  const double w0 = 2.0 * kPi * freq / sr;
  for (int j = 0; j < count; ++j) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(j) + 0.5) / double(count));
    const double a = w0 * double(start + j);
    re += w * double(x[size_t(start + j)]) * std::cos(a);
    im += w * double(x[size_t(start + j)]) * std::sin(a);
    wsum += w;
  }
  return 2.0 * std::sqrt(re * re + im * im) / wsum;
}

double to_db(double mag) { return 20.0 * std::log10(std::max(mag, 1.0e-30)); }

}

TEST_CASE("one_pole: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(OnePole::info.type) == "one_pole");
  CHECK(std::string(OnePole::info.group) == "Filters");
  CHECK(OnePole::info.inlets.size() == 1);
  CHECK(OnePole::info.outlets.size() == 1);
  CHECK(OnePole::info.params.size() == 2);
  CHECK(std::string(OnePole::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(OnePole::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = OnePole::info.params[size_t(ids.model)];
  check_choice_options(model, {"Low-Pass", "High-Pass", "DC Blocker"});
  CHECK(model.def == 0.0f);

  const auto& cutoff = OnePole::info.params[size_t(ids.cutoff)];
  CHECK(std::string(cutoff.label) == "Cutoff");
  CHECK(cutoff.min == 0.0f);
  CHECK(cutoff.max == 135.0f);
  CHECK(cutoff.def == 100.0f);
  CHECK(cutoff.unit == pmo::Unit::Semitones);
  CHECK(cutoff.curve == pmo::Curve::linear());
}

TEST_CASE("one_pole: Low-Pass and High-Pass are -3.01 dB within 0.05 dB at cutoff up to 0.4 * sr") {
  const Ids ids;
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    const double max_fc = std::min(0.4 * double(sr), hz_for_note(135.0));
    const double freqs[] = {50.0, 440.0, 1000.0, 5000.0, max_fc};
    for (double fc : freqs) {
      const int settle = std::max(512, int(std::ceil(8.0 * double(sr) / fc)));
      const int win = std::max(512, int(std::ceil(6.0 * double(sr) / fc)));
      const int frames = ((settle + win + kBlock - 1) / kBlock) * kBlock;
      const LaneSignals in = sine_lanes(1, frames, fc, sr, 0.5);
      const float note = std::clamp(note_for_hz(fc), 0.0f, 135.0f);
      for (int m : {0, 1}) {
        const RigResult r = run_one_pole(ids, in, const_lanes(1, frames, float(m)),
                                         const_lanes(1, frames, note), 1, kBlock, sr);
        const double amp = sine_amplitude(r.outlets[size_t(ids.out)][0], frames - win, win, fc, sr);
        const double db = to_db(amp / 0.5);
        CAPTURE(sr);
        CAPTURE(fc);
        CAPTURE(m);
        CAPTURE(db);
        CHECK(std::fabs(db + 3.010299956639812) <= 0.05);
      }
    }
  }
}

TEST_CASE("one_pole: magnitude follows analytic 6 dB/oct bilinear response") {
  const Ids ids;
  constexpr double fc = 1000.0;
  const float note = note_for_hz(fc);
  const double g_c = std::tan(kPi * fc / double(kSr));
  for (double f : {125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0}) {
    constexpr int kFrames = 16384;
    const LaneSignals in = sine_lanes(1, kFrames, f, kSr, 0.5);
    const double ratio = std::tan(kPi * f / double(kSr)) / g_c;
    const double ref_lp = 1.0 / std::sqrt(1.0 + ratio * ratio);
    const double ref_hp = ratio / std::sqrt(1.0 + ratio * ratio);
    for (int m : {0, 1}) {
      const RigResult r = run_one_pole(ids, in, const_lanes(1, kFrames, float(m)),
                                       const_lanes(1, kFrames, note), 1);
      const double amp = sine_amplitude(r.outlets[size_t(ids.out)][0], 8192, 8192, f, kSr);
      const double db = to_db(amp / 0.5);
      const double ref_db = to_db(m == 0 ? ref_lp : ref_hp);
      CAPTURE(m);
      CAPTURE(f);
      CAPTURE(db);
      CAPTURE(ref_db);
      CHECK(std::fabs(db - ref_db) <= 0.05);
    }
  }
}

TEST_CASE("one_pole: DC Blocker is high-pass at 5 Hz regardless of Cutoff") {
  const Ids ids;
  constexpr int kFrames = 1024;
  const LaneSignals in = sine_lanes(1, kFrames, 200.0, kSr, 1.0);
  const RigResult r0 = run_one_pole(ids, in, const_lanes(1, kFrames, 2.0f),
                                    const_lanes(1, kFrames, 0.0f), 1);
  const RigResult r1 = run_one_pole(ids, in, const_lanes(1, kFrames, 2.0f),
                                    const_lanes(1, kFrames, 69.0f), 1);
  const RigResult r2 = run_one_pole(ids, in, const_lanes(1, kFrames, 2.0f),
                                    const_lanes(1, kFrames, 135.0f), 1);
  require_bit_exact_all(r0, r1);
  require_bit_exact_all(r0, r2);

  constexpr int kDcFrames = 48000 * 2;
  const RigResult r_dc = run_one_pole(ids, const_lanes(1, kDcFrames, 1.0f),
                                      const_lanes(1, kDcFrames, 2.0f),
                                      const_lanes(1, kDcFrames, 120.0f), 1);
  CHECK(std::fabs(double(r_dc.outlets[size_t(ids.out)][0][size_t(kDcFrames - 1)])) < 1e-4);

  constexpr float kLowSr = 1000.0f;
  constexpr int kFiveFrames = 8192;
  const LaneSignals s5 = sine_lanes(1, kFiveFrames, 5.0, kLowSr, 0.5);
  const RigResult r5 = run_one_pole(ids, s5, const_lanes(1, kFiveFrames, 2.0f),
                                    const_lanes(1, kFiveFrames, 135.0f), 1, kBlock, kLowSr);
  const double amp5 = sine_amplitude(r5.outlets[size_t(ids.out)][0], 4096, 4096, 5.0, kLowSr);
  CHECK(std::fabs(to_db(amp5 / 0.5) + 3.010299956639812) <= 0.05);
}

TEST_CASE("one_pole: all Models share state across switches") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = sine_lanes(1, kFrames, 370.0, kSr, 0.8);
  LaneSignals model(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 64; i < 128; ++i) model[0][size_t(i)] = 1.0f;
  for (int i = 128; i < 192; ++i) model[0][size_t(i)] = 2.0f;
  for (int i = 192; i < 256; ++i) model[0][size_t(i)] = 0.0f;
  const LaneSignals cutoff = const_lanes(1, kFrames, 90.0f);
  const RigResult r = run_one_pole(ids, in, model, cutoff, 1);
  const std::vector<double> exp = ref_one_pole(in[0], model[0], cutoff[0], kSr);
  for (int i = 0; i < kFrames; ++i) {
    CAPTURE(i);
    require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], exp[size_t(i)], 1e-4);
  }

  LaneSignals dc = const_lanes(1, 512, 1.0f);
  LaneSignals sw = const_lanes(1, 512, 0.0f);
  for (int i = 256; i < 512; ++i) sw[0][size_t(i)] = 1.0f;
  const RigResult r_sw = run_one_pole(ids, dc, sw, const_lanes(1, 512, 95.0f), 1);
  CHECK(std::fabs(double(r_sw.outlets[size_t(ids.out)][0][256])) < 0.1);
}

TEST_CASE("one_pole: audio-rate movement of Cutoff matches closed-form ZDF reference") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = sine_lanes(1, kFrames, 440.0, kSr, 1.0);
  const LaneSignals cutoff = sweep_lanes(1, kFrames, 36.0f, 120.0f);
  for (int m : {0, 1}) {
    const LaneSignals model = const_lanes(1, kFrames, float(m));
    const RigResult r = run_one_pole(ids, in, model, cutoff, 1);
    const std::vector<double> exp = ref_one_pole(in[0], model[0], cutoff[0], kSr);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], exp[size_t(i)], 2e-4);
    }
  }
}

TEST_CASE("one_pole: bad samples on Inlet stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (int m : {0, 1, 2}) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 0.5f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_one_pole(ids, in, const_lanes(1, kFrames, float(m)),
                                       const_lanes(1, kFrames, 110.0f), 1);
      require_finite_bounded(r);
      const std::vector<double> exp =
          ref_one_pole(in[0], std::vector<float>(size_t(kFrames), float(m)),
                       std::vector<float>(size_t(kFrames), 110.0f), kSr);
      if (m == 0)
        require_close_rel(r.outlets[size_t(ids.out)][0][size_t(kFrames - 1)], 0.5, 1e-5, 0.01);
      else
        require_close_rel(r.outlets[size_t(ids.out)][0][size_t(kFrames - 1)],
                          exp[size_t(kFrames - 1)], 1e-5, 0.01);
    }
  }
}

TEST_CASE("one_pole: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 10101);
    const LaneSignals cutoff = random_lane_signals(lanes, kFrames, 0.0f, 135.0f, 10102);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 3);
    const RigResult rs =
        run_one_pole<OnePoleScalar>(ids, in, const_per_lane(models, kFrames), cutoff, lanes);
    const RigResult rv =
        run_one_pole<OnePole>(ids, in, const_per_lane(models, kFrames), cutoff, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("one_pole: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(3, kFrames, -2.0f, 2.0f, 10201);
  const LaneSignals cutoff = random_lane_signals(3, kFrames, 20.0f, 125.0f, 10202);
  const LaneSignals model = const_per_lane({0, 1, 2}, kFrames);
  const RigResult r1 = run_one_pole(ids, in, model, cutoff, 3, 1);
  const RigResult r64 = run_one_pole(ids, in, model, cutoff, 3, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("one_pole: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<OnePole>();
}

TEST_CASE("one_pole: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<OnePole>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 440.0, kSr, 1.0));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.cutoff, const_lanes(16, kFrames, 100.0f));
  check_bench_budget(rig, 1.0, "one_pole");
}
