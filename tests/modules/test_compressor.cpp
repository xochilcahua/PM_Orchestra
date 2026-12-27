// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <utility>
#include <vector>

#include "module_checks.h"
#include "compressor/compressor.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::compressor::Compressor;
using pmo::compressor::CompressorScalar;

namespace {

constexpr int kBlock = 16;
constexpr double kPi = 3.141592653589793;
constexpr double kSr = 48000.0;

struct Band {
  float upper_threshold = -20.0f;
  float upper_ratio = 4.0f;
  float lower_threshold = -40.0f;
  float lower_ratio = 1.0f;
  float gain = 0.0f;
};

struct Cfg {
  int lanes = 1;
  int frames = 96000;
  int block = kBlock;
  int bands = 1;
  Band low, mid, high;
  float attack = 0.01f;
  float release = 0.1f;
  float input_gain = 0.0f;
  float output_gain = 0.0f;
  float mix = 1.0f;
  LaneSignals left;
  std::optional<LaneSignals> right;
  std::optional<LaneSignals> sidechain;
  std::optional<LaneSignals> attack_sig;
  std::optional<LaneSignals> release_sig;
  std::optional<LaneSignals> input_gain_sig;
  std::optional<LaneSignals> output_gain_sig;
  std::optional<LaneSignals> mix_sig;
  std::optional<LaneSignals> mid_upper_threshold_sig;
  std::optional<LaneSignals> mid_upper_ratio_sig;
  std::optional<LaneSignals> mid_lower_threshold_sig;
  std::optional<LaneSignals> mid_lower_ratio_sig;
  std::vector<std::pair<int, const LaneSignals*>> overrides;
  uint64_t seed = 42;
};

void set_band_if(ModuleRig& rig, int lanes, int frames, int param, float value) {
  if (value != Compressor::info.params[size_t(param)].def)
    rig.set_param(param, const_lanes(lanes, frames, value));
}

void set_band(ModuleRig& rig, int lanes, int frames, const Band& b, int upper_t, int upper_r, int lower_t,
              int lower_r, int gain) {
  set_band_if(rig, lanes, frames, upper_t, b.upper_threshold);
  set_band_if(rig, lanes, frames, upper_r, b.upper_ratio);
  set_band_if(rig, lanes, frames, lower_t, b.lower_threshold);
  set_band_if(rig, lanes, frames, lower_r, b.lower_ratio);
  set_band_if(rig, lanes, frames, gain, b.gain);
}

template <class M = Compressor>
RigResult run_comp(const Cfg& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = 48000.0f, .seed = c.seed});
  rig.set_inlet(Compressor::kLeft, c.left);
  if (c.right) rig.set_inlet(Compressor::kRight, *c.right);
  if (c.sidechain) rig.set_inlet(Compressor::kSidechain, *c.sidechain);
  if (c.bands == 3) rig.set_param(Compressor::kBands, const_lanes(c.lanes, c.frames, 1.0f));
  set_band(rig, c.lanes, c.frames, c.low, Compressor::kLowUpperThreshold, Compressor::kLowUpperRatio,
           Compressor::kLowLowerThreshold, Compressor::kLowLowerRatio, Compressor::kLowGain);
  set_band(rig, c.lanes, c.frames, c.mid, Compressor::kMidUpperThreshold, Compressor::kMidUpperRatio,
           Compressor::kMidLowerThreshold, Compressor::kMidLowerRatio, Compressor::kMidGain);
  set_band(rig, c.lanes, c.frames, c.high, Compressor::kHighUpperThreshold, Compressor::kHighUpperRatio,
           Compressor::kHighLowerThreshold, Compressor::kHighLowerRatio, Compressor::kHighGain);
  if (c.mid_upper_threshold_sig) rig.set_param(Compressor::kMidUpperThreshold, *c.mid_upper_threshold_sig);
  if (c.mid_upper_ratio_sig) rig.set_param(Compressor::kMidUpperRatio, *c.mid_upper_ratio_sig);
  if (c.mid_lower_threshold_sig) rig.set_param(Compressor::kMidLowerThreshold, *c.mid_lower_threshold_sig);
  if (c.mid_lower_ratio_sig) rig.set_param(Compressor::kMidLowerRatio, *c.mid_lower_ratio_sig);
  if (c.attack_sig) rig.set_param(Compressor::kAttack, *c.attack_sig);
  else set_band_if(rig, c.lanes, c.frames, Compressor::kAttack, c.attack);
  if (c.release_sig) rig.set_param(Compressor::kRelease, *c.release_sig);
  else set_band_if(rig, c.lanes, c.frames, Compressor::kRelease, c.release);
  if (c.input_gain_sig) rig.set_param(Compressor::kInputGain, *c.input_gain_sig);
  else set_band_if(rig, c.lanes, c.frames, Compressor::kInputGain, c.input_gain);
  if (c.output_gain_sig) rig.set_param(Compressor::kOutputGain, *c.output_gain_sig);
  else set_band_if(rig, c.lanes, c.frames, Compressor::kOutputGain, c.output_gain);
  if (c.mix_sig) rig.set_param(Compressor::kMix, *c.mix_sig);
  else set_band_if(rig, c.lanes, c.frames, Compressor::kMix, c.mix);
  for (const auto& ov : c.overrides) rig.set_param(ov.first, *ov.second);
  return rig.run(c.frames);
}

LaneSignals sine_stereo(int frames, double freq, double peak, double phase = 0.0) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(peak * std::sin(phase + 2.0 * kPi * freq * double(i) / kSr));
  return s;
}

double db_of_amp(double a) { return 20.0 * std::log10(std::max(a, 1e-30)); }

double design_output_db(double input_rms_db, double upper_t_db, double upper_r, double lower_t_db,
                       double lower_r) {
  const double a = std::pow(10.0, input_rms_db / 20.0);
  const double tu = std::pow(10.0, upper_t_db / 20.0);
  const double tl = std::pow(10.0, lower_t_db / 20.0);
  double g = 1.0;
  if (a > tu) g *= std::pow(tu / a, 1.0 - 1.0 / upper_r);
  if (a < tl) g *= std::pow(tl / a, 1.0 - 1.0 / lower_r);
  g = std::min(g, 4.0);
  return input_rms_db + db_of_amp(g);
}

double measured_rms_db(const std::vector<float>& x, size_t begin, size_t end) {
  const auto lv = pmo::analyze::measure_levels(std::span<const float>(x.data() + begin, end - begin));
  return db_of_amp(lv.rms);
}

double triangle_wave(int i, int period) {
  const double phase = double(i % period) / double(period);
  return phase < 0.5 ? 2.0 * phase : 2.0 - 2.0 * phase;
}

double max_abs_diff(const std::vector<float>& a, const std::vector<float>& b) {
  REQUIRE(a.size() == b.size());
  double worst = 0.0;
  for (size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::fabs(double(a[i]) - double(b[i])));
  return worst;
}

}

TEST_CASE("compressor: Parameter ranges and Choices") {
  REQUIRE(Compressor::info.params.size() == 21);
  const auto& bands = Compressor::info.params[size_t(Compressor::kBands)];
  CHECK(std::string(bands.id) == "bands");
  CHECK(std::string(bands.label) == "Bands");
  CHECK(bands.unit == pmo::Unit::Choice);
  CHECK(bands.min == 0.0f);
  CHECK(int(bands.max) == 1);
  CHECK(bands.def == 0.0f);
  REQUIRE(bands.options.size() == 2);
  CHECK(std::string(bands.options[0]) == "1");
  CHECK(std::string(bands.options[1]) == "3");
  struct P { int i; const char* id; const char* label; pmo::Unit unit; float min; float max; float def; pmo::Curve curve; };
  const P ps[] = {
      {Compressor::kLowUpperThreshold, "low_upper_threshold", "Low Upper Threshold", pmo::Unit::Decibels, -60.0f, 12.0f, -20.0f, pmo::Curve::middle(-34.0f)},
      {Compressor::kLowUpperRatio, "low_upper_ratio", "Low Upper Ratio", pmo::Unit::Plain, 1.0f, 20.0f, 4.0f, pmo::Curve::middle(3.0f)},
      {Compressor::kLowLowerThreshold, "low_lower_threshold", "Low Lower Threshold", pmo::Unit::Decibels, -60.0f, 12.0f, -40.0f, pmo::Curve::linear()},
      {Compressor::kLowLowerRatio, "low_lower_ratio", "Low Lower Ratio", pmo::Unit::Plain, 1.0f, 20.0f, 1.0f, pmo::Curve::middle(3.0f)},
      {Compressor::kLowGain, "low_gain", "Low Gain", pmo::Unit::Decibels, -24.0f, 24.0f, 0.0f, pmo::Curve::linear()},
      {Compressor::kMidUpperThreshold, "mid_upper_threshold", "Mid Upper Threshold", pmo::Unit::Decibels, -60.0f, 12.0f, -20.0f, pmo::Curve::middle(-34.0f)},
      {Compressor::kMidUpperRatio, "mid_upper_ratio", "Mid Upper Ratio", pmo::Unit::Plain, 1.0f, 20.0f, 4.0f, pmo::Curve::middle(3.0f)},
      {Compressor::kMidLowerThreshold, "mid_lower_threshold", "Mid Lower Threshold", pmo::Unit::Decibels, -60.0f, 12.0f, -40.0f, pmo::Curve::linear()},
      {Compressor::kMidLowerRatio, "mid_lower_ratio", "Mid Lower Ratio", pmo::Unit::Plain, 1.0f, 20.0f, 1.0f, pmo::Curve::middle(3.0f)},
      {Compressor::kMidGain, "mid_gain", "Mid Gain", pmo::Unit::Decibels, -24.0f, 24.0f, 0.0f, pmo::Curve::linear()},
      {Compressor::kHighUpperThreshold, "high_upper_threshold", "High Upper Threshold", pmo::Unit::Decibels, -60.0f, 12.0f, -20.0f, pmo::Curve::middle(-34.0f)},
      {Compressor::kHighUpperRatio, "high_upper_ratio", "High Upper Ratio", pmo::Unit::Plain, 1.0f, 20.0f, 4.0f, pmo::Curve::middle(3.0f)},
      {Compressor::kHighLowerThreshold, "high_lower_threshold", "High Lower Threshold", pmo::Unit::Decibels, -60.0f, 12.0f, -40.0f, pmo::Curve::linear()},
      {Compressor::kHighLowerRatio, "high_lower_ratio", "High Lower Ratio", pmo::Unit::Plain, 1.0f, 20.0f, 1.0f, pmo::Curve::middle(3.0f)},
      {Compressor::kHighGain, "high_gain", "High Gain", pmo::Unit::Decibels, -24.0f, 24.0f, 0.0f, pmo::Curve::linear()},
      {Compressor::kAttack, "attack", "Attack", pmo::Unit::Seconds, 0.0005f, 2.0f, 0.01f, pmo::Curve::logarithmic()},
      {Compressor::kRelease, "release", "Release", pmo::Unit::Seconds, 0.001f, 5.0f, 0.1f, pmo::Curve::logarithmic()},
      {Compressor::kInputGain, "input_gain", "Input Gain", pmo::Unit::Decibels, -24.0f, 24.0f, 0.0f, pmo::Curve::linear()},
      {Compressor::kOutputGain, "output_gain", "Output Gain", pmo::Unit::Decibels, -24.0f, 24.0f, 0.0f, pmo::Curve::linear()},
      {Compressor::kMix, "mix", "Mix", pmo::Unit::Plain, 0.0f, 1.0f, 1.0f, pmo::Curve::linear()},
  };
  for (const P& p : ps) {
    const auto& pi = Compressor::info.params[size_t(p.i)];
    CAPTURE(p.id);
    CHECK(std::string(pi.id) == p.id);
    CHECK(std::string(pi.label) == p.label);
    CHECK(pi.unit == p.unit);
    CHECK(pi.min == p.min);
    CHECK(pi.max == p.max);
    CHECK(pi.def == p.def);
    CHECK(pi.curve == p.curve);
    CHECK(pi.options.empty());
  }
  REQUIRE(Compressor::info.inlets.size() == 3);
  CHECK(std::string(Compressor::info.inlets[0].id) == "left");
  CHECK(std::string(Compressor::info.inlets[0].label) == "Left");
  CHECK(std::string(Compressor::info.inlets[1].id) == "right");
  CHECK(std::string(Compressor::info.inlets[1].label) == "Right");
  CHECK(Compressor::info.inlets[1].copies == 0);
  CHECK(std::string(Compressor::info.inlets[2].id) == "sidechain");
  CHECK(std::string(Compressor::info.inlets[2].label) == "Sidechain");
  REQUIRE(Compressor::info.outlets.size() == 3);
  CHECK(std::string(Compressor::info.outlets[0].id) == "left");
  CHECK(std::string(Compressor::info.outlets[0].label) == "Left");
  CHECK(std::string(Compressor::info.outlets[1].id) == "right");
  CHECK(std::string(Compressor::info.outlets[1].label) == "Right");
  CHECK(std::string(Compressor::info.outlets[2].id) == "envelope");
  CHECK(std::string(Compressor::info.outlets[2].label) == "Envelope");
}

TEST_CASE("compressor: static curve within 0.5 dB for upper, lower and both") {
  struct Setting { double tu; double ru; double tl; double rl; const char* name; };
  const Setting settings[] = {{-20.0, 4.0, -60.0, 1.0, "upper"},
                              {12.0, 1.0, -40.0, 2.0, "lower"},
                              {-20.0, 4.0, -40.0, 2.0, "both"}};
  constexpr int kFrames = 96000;
  for (const Setting& s : settings) {
    for (int level_db = -60; level_db <= 0; level_db += 3) {
      const double rms_amp = std::pow(10.0, double(level_db) / 20.0);
      const double peak = rms_amp * std::sqrt(2.0);
      Cfg c;
      c.frames = kFrames;
      c.bands = 1;
      c.mid.upper_threshold = float(s.tu);
      c.mid.upper_ratio = float(s.ru);
      c.mid.lower_threshold = float(s.tl);
      c.mid.lower_ratio = float(s.rl);
      c.left = sine_stereo(kFrames, 1000.0, peak);
      const RigResult r = run_comp(c);
      const double got = measured_rms_db(r.outlets[Compressor::kLeftOut][0], 48000, 96000);
      const double want = design_output_db(double(level_db), s.tu, s.ru, s.tl, s.rl);
      CAPTURE(s.name);
      CAPTURE(level_db);
      CHECK(std::fabs(got - want) <= 0.5);
    }
  }
}

TEST_CASE("compressor: the lower band never lifts a steady sound past -6 dBFS nor into the ceiling") {
  constexpr int kFrames = 48000;
  for (int bands : {1, 3})
    for (float threshold : {-24.0f, -6.0f, 0.0f, 12.0f})
      for (float ratio : {2.0f, 4.0f, 20.0f}) {
        double before = -200.0;
        for (int level_db = -48; level_db <= -3; level_db += 5) {
          Cfg c;
          c.frames = kFrames;
          c.bands = bands;
          c.mid.upper_threshold = 12.0f;
          c.mid.upper_ratio = 1.0f;
          c.mid.lower_threshold = threshold;
          c.mid.lower_ratio = ratio;
          c.left = sine_stereo(kFrames, 548.0, std::pow(10.0, double(level_db) / 20.0) * std::sqrt(2.0));
          const std::vector<float> x = run_comp(c).outlets[Compressor::kLeftOut][0];
          const double got = measured_rms_db(x, 24000, 48000);
          CAPTURE(bands);
          CAPTURE(threshold);
          CAPTURE(ratio);
          CAPTURE(level_db);
          CHECK(got <= std::max(double(level_db), -6.0) + 0.3);
          CHECK(got >= double(level_db) - 0.3);
          CHECK(got >= before - 0.05);
          CHECK(peak_abs({x}) < 3.9);
          before = got;
        }
      }
}

TEST_CASE("compressor: ratio 1 is transparent and Input Gain, Output Gain and Mix follow their formulas") {
  constexpr int kFrames = 96000;
  for (double level_db : {-30.0, -12.0, -3.0, 0.0}) {
    const double peak = std::pow(10.0, level_db / 20.0) * std::sqrt(2.0);
    Cfg c;
    c.frames = kFrames;
    c.mid.upper_threshold = -60.0f;
    c.mid.upper_ratio = 1.0f;
    c.mid.lower_threshold = -60.0f;
    c.mid.lower_ratio = 1.0f;
    c.left = sine_stereo(kFrames, 1000.0, peak);
    const RigResult r = run_comp(c);
    const double got = measured_rms_db(r.outlets[Compressor::kLeftOut][0], 48000, 96000);
    CAPTURE(level_db);
    CHECK(std::fabs(got - level_db) <= 0.02);
  }
  {
    const double peak = std::pow(10.0, -12.0 / 20.0) * std::sqrt(2.0);
    Cfg flat;
    flat.frames = kFrames;
    flat.mid.upper_ratio = 1.0f;
    flat.left = sine_stereo(kFrames, 1000.0, peak);
    const RigResult base = run_comp(flat);
    const double base_db = measured_rms_db(base.outlets[Compressor::kLeftOut][0], 48000, 96000);
    Cfg gain = flat;
    gain.output_gain = 6.0f;
    const RigResult rg = run_comp(gain);
    CHECK(std::fabs(measured_rms_db(rg.outlets[Compressor::kLeftOut][0], 48000, 96000) - (base_db + 6.0)) <= 0.05);
    gain.output_gain = -12.0f;
    const RigResult rg2 = run_comp(gain);
    CHECK(std::fabs(measured_rms_db(rg2.outlets[Compressor::kLeftOut][0], 48000, 96000) - (base_db - 12.0)) <= 0.05);
    Cfg ig = flat;
    ig.input_gain = 6.0f;
    const RigResult ri = run_comp(ig);
    CHECK(std::fabs(measured_rms_db(ri.outlets[Compressor::kLeftOut][0], 48000, 96000) - (base_db + 6.0)) <= 0.05);
  }
  {
    const double peak = std::pow(10.0, -30.0 / 20.0) * std::sqrt(2.0);
    Cfg c;
    c.frames = kFrames;
    c.input_gain = 12.0f;
    c.left = sine_stereo(kFrames, 1000.0, peak);
    const RigResult r = run_comp(c);
    const double got = measured_rms_db(r.outlets[Compressor::kLeftOut][0], 48000, 96000);
    const double want = design_output_db(-30.0 + 12.0, -20.0, 4.0, -40.0, 1.0);
    CHECK(std::fabs(got - want) <= 0.5);
  }
  {
    const double peak = 0.5;
    Cfg c;
    c.frames = kFrames;
    c.mid.upper_threshold = -30.0f;
    c.mid.upper_ratio = 8.0f;
    c.output_gain = -12.0f;
    c.left = sine_stereo(kFrames, 1000.0, peak);
    Cfg dry = c;
    dry.mix = 0.0f;
    const RigResult r0 = run_comp(dry);
    const RigResult r1 = run_comp(c);
    Cfg half = c;
    half.mix = 0.5f;
    const RigResult rh = run_comp(half);
    const std::vector<float>& d = r0.outlets[Compressor::kLeftOut][0];
    const std::vector<float>& w = r1.outlets[Compressor::kLeftOut][0];
    const std::vector<float>& h = rh.outlets[Compressor::kLeftOut][0];
    const std::vector<float>& dr = r0.outlets[Compressor::kRightOut][0];
    const std::vector<float>& wr = r1.outlets[Compressor::kRightOut][0];
    const std::vector<float>& hr = rh.outlets[Compressor::kRightOut][0];
    CHECK(max_abs_diff(d, c.left[0]) == 0.0);
    CHECK(max_abs_diff(dr, c.left[0]) == 0.0);
    CHECK(max_abs_diff(wr, w) == 0.0);
    double worst_half = 0.0;
    double worst_half_r = 0.0;
    for (size_t i = 0; i < d.size(); ++i) {
      worst_half = std::max(worst_half, std::fabs(double(h[i]) - (double(d[i]) + (double(w[i]) - double(d[i])) * 0.5)));
      worst_half_r = std::max(worst_half_r, std::fabs(double(hr[i]) - (double(dr[i]) + (double(wr[i]) - double(dr[i])) * 0.5)));
    }
    CHECK(worst_half < 1e-5);
    CHECK(worst_half_r < 1e-5);
    LaneSignals mix(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) mix[0][size_t(i)] = float(0.15 + 0.8 * triangle_wave(i, 360));
    Cfg moving = c;
    moving.mix_sig = mix;
    const RigResult rm = run_comp(moving);
    const std::vector<float>& m = rm.outlets[Compressor::kLeftOut][0];
    const std::vector<float>& mr = rm.outlets[Compressor::kRightOut][0];
    double worst_moving = 0.0;
    double worst_moving_r = 0.0;
    for (int i = 0; i < kFrames; ++i) {
      const double want = double(d[size_t(i)]) +
                          (double(w[size_t(i)]) - double(d[size_t(i)])) * double(mix[0][size_t(i)]);
      const double want_r = double(dr[size_t(i)]) +
                            (double(wr[size_t(i)]) - double(dr[size_t(i)])) * double(mix[0][size_t(i)]);
      worst_moving = std::max(worst_moving, std::fabs(double(m[size_t(i)]) - want));
      worst_moving_r = std::max(worst_moving_r, std::fabs(double(mr[size_t(i)]) - want_r));
    }
    CHECK(worst_moving < 1e-5);
    CHECK(worst_moving_r < 1e-5);
  }
  {
    const float x = 1e-4f;
    Cfg c;
    c.frames = 48000;
    c.mid.upper_threshold = 12.0f;
    c.mid.upper_ratio = 1.0f;
    c.mid.lower_threshold = -40.0f;
    c.mid.lower_ratio = 20.0f;
    c.left = const_lanes(1, 48000, x);
    const RigResult r = run_comp(c);
    const std::vector<float>& out = r.outlets[Compressor::kLeftOut][0];
    const std::vector<float>& env = r.outlets[Compressor::kEnvelope][0];
    CAPTURE(out.back());
    CAPTURE(env.back());
    CHECK(std::fabs(double(out.back()) - 4.0 * double(x)) / (4.0 * double(x)) < 0.003);
    CHECK(std::fabs(double(env.back()) - double(x)) / double(x) < 0.003);
  }
}

TEST_CASE("compressor: three-band split and sum is flat within 0.1 dB with compression off") {
  constexpr int kFrames = 2 * 48000;
  auto flat_band = [](Band& b) {
    b.upper_threshold = 12.0f;
    b.upper_ratio = 1.0f;
    b.lower_threshold = -60.0f;
    b.lower_ratio = 1.0f;
    b.gain = 0.0f;
  };
  constexpr int kPoints = 120;
  const double want = db_of_amp(0.5 / std::sqrt(2.0));
  for (int k = 0; k <= kPoints; ++k) {
    const double freq = 20.0 * std::pow(1000.0, double(k) / double(kPoints));
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    flat_band(c.low);
    flat_band(c.mid);
    flat_band(c.high);
    c.left = sine_stereo(kFrames, freq, 0.5);
    c.right = sine_stereo(kFrames, freq, 0.5);
    const RigResult r = run_comp(c);
    const double got_l = measured_rms_db(r.outlets[Compressor::kLeftOut][0], 48000, 96000);
    const double got_r = measured_rms_db(r.outlets[Compressor::kRightOut][0], 48000, 96000);
    CAPTURE(freq);
    CHECK(std::fabs(got_l - want) <= 0.1);
    CHECK(std::fabs(got_r - want) <= 0.1);
  }
}

TEST_CASE("compressor: crossovers sit at 120 Hz and 2.5 kHz within 2 percent") {
  constexpr int kFrames = 2 * 48000;
  auto flat_band = [](Band& b) {
    b.upper_threshold = 12.0f;
    b.upper_ratio = 1.0f;
    b.lower_threshold = -60.0f;
    b.lower_ratio = 1.0f;
    b.gain = 0.0f;
  };
  struct Phasor { double re = 0.0; double im = 0.0; };
  auto phasor_at = [&](const std::vector<float>& x, double freq) {
    Phasor p;
    const size_t begin = 48000;
    for (size_t i = begin; i < x.size(); ++i) {
      const double w = 2.0 * kPi * freq * double(i - begin) / kSr;
      p.re += double(x[i]) * std::sin(w);
      p.im += double(x[i]) * std::cos(w);
    }
    const double scale = 2.0 / double(x.size() - begin);
    p.re *= scale;
    p.im *= scale;
    return p;
  };
  auto run_phasor = [&](double freq, float low_gain, float mid_gain, float high_gain) {
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    flat_band(c.low);
    flat_band(c.mid);
    flat_band(c.high);
    c.low.gain = low_gain;
    c.mid.gain = mid_gain;
    c.high.gain = high_gain;
    c.left = sine_stereo(kFrames, freq, 0.5);
    const RigResult r = run_comp(c);
    return phasor_at(r.outlets[Compressor::kLeftOut][0], freq);
  };
  const double eps = std::pow(10.0, -24.0 / 20.0);
  auto band_amp = [&](double freq, int which) {
    const Phasor oc = run_phasor(freq, -24.0f, -24.0f, -24.0f);
    Phasor o;
    if (which == 0) o = run_phasor(freq, 0.0f, -24.0f, -24.0f);
    else o = run_phasor(freq, -24.0f, -24.0f, 0.0f);
    const double dre = (o.re - oc.re) / (1.0 - eps);
    const double dim = (o.im - oc.im) / (1.0 - eps);
    return std::sqrt(dre * dre + dim * dim);
  };
  auto find_crossover = [&](int which) {
    double lo = 20.0, hi = 20000.0;
    for (int it = 0; it < 22; ++it) {
      const double mid = std::sqrt(lo * hi);
      const double amp = band_amp(mid, which);
      if (which == 0) {
        if (amp > 0.25) lo = mid;
        else hi = mid;
      } else {
        if (amp > 0.25) hi = mid;
        else lo = mid;
      }
    }
    return 0.5 * (lo + hi);
  };
  const double low_x = find_crossover(0);
  const double high_x = find_crossover(1);
  std::printf("XOVER low=%.2f high=%.2f\n", low_x, high_x);
  CHECK(std::fabs(low_x - 120.0) / 120.0 <= 0.02);
  CHECK(std::fabs(high_x - 2500.0) / 2500.0 <= 0.02);
}

TEST_CASE("compressor: a tone in each band is compressed only by that band") {
  constexpr int kFrames = 96000;
  const double tones[] = {20.0, 550.0, 15000.0};
  const double want_levels[] = {-15.0, -15.0, -15.0};
  for (int band = 0; band < 3; ++band) {
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    c.attack = 0.1f;
    c.release = 0.5f;
    Band* bands3[] = {&c.low, &c.mid, &c.high};
    for (int b = 0; b < 3; ++b) {
      bands3[b]->upper_threshold = -20.0f;
      bands3[b]->upper_ratio = 1.0f;
      bands3[b]->lower_threshold = -60.0f;
      bands3[b]->lower_ratio = 1.0f;
    }
    bands3[band]->upper_ratio = 4.0f;
    const double rms_db = 0.0;
    const double peak = std::pow(10.0, rms_db / 20.0) * std::sqrt(2.0);
    c.left = sine_stereo(kFrames, tones[band], std::min(peak, 1.3));
    const RigResult r = run_comp(c);
    const double got = measured_rms_db(r.outlets[Compressor::kLeftOut][0], 48000, 96000);
    const double in_db = db_of_amp(std::min(peak, 1.3) / std::sqrt(2.0));
    const double want = design_output_db(in_db, -20.0, 4.0, -60.0, 1.0);
    CAPTURE(band);
    CHECK(std::fabs(got - want) <= 0.5);
    CHECK(std::fabs(got - want_levels[band]) <= 0.6);
    Cfg alt = c;
    Band* alt3[] = {&alt.low, &alt.mid, &alt.high};
    for (int b = 0; b < 3; ++b) {
      if (b == band) continue;
      alt3[b]->upper_threshold = -60.0f;
      alt3[b]->upper_ratio = 20.0f;
      alt3[b]->lower_threshold = -60.0f;
      alt3[b]->lower_ratio = 1.0f;
    }
    const RigResult r2 = run_comp(alt);
    const double got2 = measured_rms_db(r2.outlets[Compressor::kLeftOut][0], 48000, 96000);
    CHECK(std::fabs(got2 - got) <= 0.1);
  }
}

TEST_CASE("compressor: sidechain detector ducks a steady input by the static curve amount") {
  constexpr int kFrames = 96000;
  {
    Cfg c;
    c.frames = kFrames;
    c.bands = 1;
    c.mid.upper_threshold = -20.0f;
    c.mid.upper_ratio = 4.0f;
    c.mid.lower_threshold = -60.0f;
    c.mid.lower_ratio = 1.0f;
    c.left = sine_stereo(kFrames, 1000.0, 0.2 * std::sqrt(2.0));
    const RigResult r = run_comp(c);
    const double got = measured_rms_db(r.outlets[Compressor::kLeftOut][0], 48000, 96000);
    const double want = design_output_db(db_of_amp(0.2), -20.0, 4.0, -60.0, 1.0);
    CHECK(std::fabs(got - want) <= 0.5);
  }
  {
    Cfg c;
    c.frames = kFrames;
    c.bands = 1;
    c.mid.upper_threshold = -20.0f;
    c.mid.upper_ratio = 4.0f;
    c.mid.lower_threshold = -60.0f;
    c.mid.lower_ratio = 1.0f;
    c.left = sine_stereo(kFrames, 1000.0, 0.2 * std::sqrt(2.0));
    c.sidechain = sine_stereo(kFrames, 1000.0, 1.0 * std::sqrt(2.0));
    const RigResult r = run_comp(c);
    const double got = measured_rms_db(r.outlets[Compressor::kLeftOut][0], 48000, 96000);
    const double sc_rms_db = 0.0;
    const double duck_db = design_output_db(sc_rms_db, -20.0, 4.0, -60.0, 1.0) - sc_rms_db;
    const double want = db_of_amp(0.2) + duck_db;
    CHECK(std::fabs(got - want) <= 0.5);
  }
}

TEST_CASE("compressor: sidechain burst ducks a steady input by the static curve amount") {
  constexpr int kFrames = 120000;
  const int burst_start = 48000;
  const int burst_end = 72000;
  const double in_peak = 0.2 * std::sqrt(2.0);
  LaneSignals sc(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = burst_start; i < burst_end; ++i)
    sc[0][size_t(i)] = float(1.0 * std::sqrt(2.0) * std::sin(2.0 * kPi * 1000.0 * double(i) / kSr));
  Cfg c;
  c.frames = kFrames;
  c.bands = 1;
  c.attack = 0.005f;
  c.release = 0.05f;
  c.mid.upper_threshold = -20.0f;
  c.mid.upper_ratio = 4.0f;
  c.mid.lower_threshold = -60.0f;
  c.mid.lower_ratio = 1.0f;
  c.left = sine_stereo(kFrames, 1000.0, in_peak);
  c.sidechain = sc;
  const RigResult r = run_comp(c);
  const std::vector<float>& out = r.outlets[Compressor::kLeftOut][0];
  const double in_db = db_of_amp(0.2);
  const double duck_db = design_output_db(0.0, -20.0, 4.0, -60.0, 1.0);
  const double pre = measured_rms_db(out, 24000, 48000);
  const double during = measured_rms_db(out, 67200, 72000);
  const double post = measured_rms_db(out, 108000, 120000);
  CAPTURE(pre);
  CAPTURE(during);
  CAPTURE(post);
  CHECK(std::fabs(pre - in_db) <= 0.5);
  CHECK(std::fabs(during - (in_db + duck_db)) <= 0.5);
  CHECK(std::fabs(post - in_db) <= 0.5);
  Cfg uncabled = c;
  uncabled.sidechain.reset();
  const RigResult ru = run_comp(uncabled);
  const double during_uncabled = measured_rms_db(ru.outlets[Compressor::kLeftOut][0], 67200, 72000);
  const double want_uncabled = design_output_db(in_db, -20.0, 4.0, -60.0, 1.0);
  CAPTURE(during_uncabled);
  CAPTURE(want_uncabled);
  CHECK(std::fabs(during_uncabled - want_uncabled) <= 0.5);
  CHECK(std::fabs(during_uncabled - during) > 5.0);
}

TEST_CASE("compressor: three-band sidechain burst ducks each band by its static curve") {
  constexpr int kFrames = 240000;
  const int burst_start = 72000;
  const int burst_end = 168000;
  const double tones[] = {40.0, 700.0, 10000.0};
  const double in_peak = 0.2 * std::sqrt(2.0);
  for (int band = 0; band < 3; ++band) {
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    c.attack = 0.05f;
    c.release = 0.5f;
    Band* bands3[] = {&c.low, &c.mid, &c.high};
    for (int b = 0; b < 3; ++b) {
      bands3[b]->upper_threshold = -20.0f;
      bands3[b]->upper_ratio = 1.0f;
      bands3[b]->lower_threshold = -60.0f;
      bands3[b]->lower_ratio = 1.0f;
    }
    bands3[band]->upper_ratio = 4.0f;
    c.left = sine_stereo(kFrames, tones[band], in_peak);
    LaneSignals sc(1, std::vector<float>(size_t(kFrames), 0.0f));
    for (int i = burst_start; i < burst_end; ++i)
      sc[0][size_t(i)] = float(1.0 * std::sqrt(2.0) * std::sin(2.0 * kPi * tones[band] * double(i) / kSr));
    c.sidechain = sc;
    const RigResult r = run_comp(c);
    const std::vector<float>& out = r.outlets[Compressor::kLeftOut][0];
    const double in_db = db_of_amp(0.2);
    const double duck_db = design_output_db(0.0, -20.0, 4.0, -60.0, 1.0);
    const double pre = measured_rms_db(out, 48000, 72000);
    const double during = measured_rms_db(out, 156000, 168000);
    const double post = measured_rms_db(out, 216000, 240000);
    CAPTURE(band);
    CAPTURE(pre);
    CAPTURE(during);
    CAPTURE(post);
    CHECK(std::fabs(pre - in_db) <= 0.5);
    CHECK(std::fabs(during - (in_db + duck_db)) <= 0.5);
    CHECK(std::fabs(post - in_db) <= 0.5);
  }
}

TEST_CASE("compressor: upward compression of a steady peaky sound adds no tones of its own") {
  constexpr int kFrames = 96000;
  constexpr int kSecond = 48000;
  constexpr double kPi = 3.141592653589793;
  for (const int freq : {137, 2003}) {
    const int partials = freq < 500 ? 23 : 3;
    std::vector<float> in(size_t(kFrames), 0.0f);
    for (int i = 0; i < kFrames; ++i)
      for (int h = 1; h <= partials; ++h)
        in[size_t(i)] += float(0.09 * std::cos(2.0 * kPi * double(freq) * h * i / 48000.0));
    for (const float bands : {0.0f, 1.0f}) {
      ModuleRig rig = ModuleRig::of<Compressor>(RigConfig{});
      rig.set_inlet(Compressor::kLeft, LaneSignals{in});
      rig.set_param(Compressor::kBands, const_lanes(1, kFrames, bands));
      for (const int first : {int(Compressor::kLowUpperThreshold), int(Compressor::kMidUpperThreshold),
                              int(Compressor::kHighUpperThreshold)}) {
        rig.set_param(first + 1, const_lanes(1, kFrames, 1.0f));
        rig.set_param(first + 2, const_lanes(1, kFrames, 0.0f));
        rig.set_param(first + 3, const_lanes(1, kFrames, 4.0f));
      }
      const std::vector<float> x = rig.run(kFrames).outlets[size_t(Compressor::kLeftOut)][0];
      double total = 0.0, kept = 0.0;
      for (int i = kSecond; i < kFrames; ++i) total += double(x[size_t(i)]) * double(x[size_t(i)]);
      for (int h = 1; h * freq < kSecond / 2; ++h) {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < kSecond; ++i) {
          const double phase = 2.0 * kPi * double(freq) * h * i / kSecond;
          re += double(x[size_t(kSecond + i)]) * std::cos(phase);
          im += double(x[size_t(kSecond + i)]) * std::sin(phase);
        }
        kept += (re * re + im * im) * 2.0 / kSecond;
      }
      CAPTURE(freq);
      CAPTURE(bands);
      CHECK(10.0 * std::log10(std::fabs(total - kept) / total + 1e-14) < -65.0);
    }
  }
}

TEST_CASE("compressor: Envelope Outlet attack and release times are within 10 percent") {
  constexpr int kFrames = 48000;
  {
    Cfg c;
    c.frames = kFrames;
    c.attack = 0.01f;
    c.release = 0.1f;
    c.mid.upper_threshold = 12.0f;
    c.mid.upper_ratio = 1.0f;
    c.mid.lower_threshold = -60.0f;
    c.mid.lower_ratio = 1.0f;
    c.left = const_lanes(1, kFrames, 0.8f);
    const RigResult r = run_comp(c);
    const std::vector<float>& env = r.outlets[Compressor::kEnvelope][0];
    int cross = -1;
    for (int i = 0; i < kFrames; ++i) {
      if (env[size_t(i)] >= 0.63f * 0.8f) { cross = i; break; }
    }
    REQUIRE(cross > 0);
    const double t = double(cross) / kSr;
    CHECK(std::fabs(t - 0.01) / 0.01 <= 0.10);
  }
  {
    LaneSignals step(1, std::vector<float>(size_t(kFrames), 0.8f));
    for (int i = 24000; i < kFrames; ++i) step[0][size_t(i)] = 0.0f;
    Cfg c;
    c.frames = kFrames;
    c.attack = 0.001f;
    c.release = 0.05f;
    c.mid.upper_threshold = 12.0f;
    c.mid.upper_ratio = 1.0f;
    c.mid.lower_threshold = -60.0f;
    c.mid.lower_ratio = 1.0f;
    c.left = step;
    const RigResult r = run_comp(c);
    const std::vector<float>& env = r.outlets[Compressor::kEnvelope][0];
    double before = 0.0;
    for (int i = 23000; i < 24000; ++i) before = std::max(before, double(env[size_t(i)]));
    REQUIRE(before > 0.7);
    int cross = -1;
    for (int i = 24000; i < kFrames; ++i) {
      if (env[size_t(i)] <= 0.37f * float(before)) { cross = i; break; }
    }
    REQUIRE(cross > 24000);
    const double t = double(cross - 24000) / kSr;
    CHECK(std::fabs(t - 0.05) / 0.05 <= 0.10);
  }
}

TEST_CASE("compressor: envelope follows the full-band detector in three-band mode") {
  constexpr int kFrames = 48000;
  Cfg c;
  c.frames = kFrames;
  c.bands = 3;
  c.attack = 0.001f;
  c.release = 0.1f;
  c.left = sine_stereo(kFrames, 1000.0, 0.5 * std::sqrt(2.0));
  const RigResult r = run_comp(c);
  const std::vector<float>& env = r.outlets[Compressor::kEnvelope][0];
  double mean = 0.0;
  for (int i = 24000; i < kFrames; ++i) mean += double(env[size_t(i)]);
  mean /= 24000.0;
  CHECK(mean > 0.5);
  CHECK(mean < 0.70710678);
}

TEST_CASE("compressor: Envelope Outlet is linear and three-band attack and release are within 10 percent") {
  constexpr int kFrames = 48000;
  {
    Cfg c;
    c.frames = kFrames;
    c.attack = 0.001f;
    c.release = 0.05f;
    c.left = const_lanes(1, kFrames, 0.8f);
    Cfg c3 = c;
    c3.bands = 3;
    const RigResult r1 = run_comp(c);
    const RigResult r3 = run_comp(c3);
    const std::vector<float>& e1 = r1.outlets[Compressor::kEnvelope][0];
    const std::vector<float>& e3 = r3.outlets[Compressor::kEnvelope][0];
    CAPTURE(e1.back());
    CAPTURE(e3.back());
    CHECK(std::fabs(double(e1.back()) - 0.8) < 0.002);
    CHECK(std::fabs(double(e3.back()) - 0.8) < 0.002);
    CHECK(max_abs_diff(e1, e3) < 1e-7);
  }
  {
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    c.attack = 0.01f;
    c.release = 0.1f;
    c.left = const_lanes(1, kFrames, 0.8f);
    const RigResult r = run_comp(c);
    const std::vector<float>& env = r.outlets[Compressor::kEnvelope][0];
    int cross = -1;
    for (int i = 0; i < kFrames; ++i) {
      if (env[size_t(i)] >= 0.63f * 0.8f) {
        cross = i;
        break;
      }
    }
    REQUIRE(cross > 0);
    const double t = double(cross) / kSr;
    CAPTURE(t);
    CHECK(std::fabs(t - 0.01) / 0.01 <= 0.10);
  }
  {
    LaneSignals step(1, std::vector<float>(size_t(kFrames), 0.8f));
    for (int i = 24000; i < kFrames; ++i) step[0][size_t(i)] = 0.0f;
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    c.attack = 0.001f;
    c.release = 0.05f;
    c.left = step;
    const RigResult r = run_comp(c);
    const std::vector<float>& env = r.outlets[Compressor::kEnvelope][0];
    double before = 0.0;
    for (int i = 23000; i < 24000; ++i) before = std::max(before, double(env[size_t(i)]));
    REQUIRE(before > 0.7);
    int cross = -1;
    for (int i = 24000; i < kFrames; ++i) {
      if (env[size_t(i)] <= 0.37f * float(before)) {
        cross = i;
        break;
      }
    }
    REQUIRE(cross > 24000);
    const double t = double(cross - 24000) / kSr;
    CAPTURE(t);
    CHECK(std::fabs(t - 0.05) / 0.05 <= 0.10);
  }
  {
    Cfg c;
    c.frames = 48000;
    c.mid.upper_threshold = 12.0f;
    c.mid.upper_ratio = 1.0f;
    c.mid.lower_threshold = -60.0f;
    c.mid.lower_ratio = 1.0f;
    c.left = const_lanes(1, 48000, 10.0f);
    const RigResult r = run_comp(c);
    CHECK(r.outlets[Compressor::kLeftOut][0].back() == 4.0f);
    CHECK(r.outlets[Compressor::kRightOut][0].back() == 4.0f);
    CHECK(r.outlets[Compressor::kEnvelope][0].back() == 4.0f);
  }
}

TEST_CASE("compressor: output is bit-identical for block sizes 1, 4, 16 and 64") {
  constexpr int kFrames = 8192;
  for (int bands : {1, 3}) {
    LaneSignals left(2, std::vector<float>(size_t(kFrames)));
    LaneSignals right(2, std::vector<float>(size_t(kFrames)));
    LaneSignals atk(2, std::vector<float>(size_t(kFrames)));
    LaneSignals rel(2, std::vector<float>(size_t(kFrames)));
    LaneSignals ig(2, std::vector<float>(size_t(kFrames)));
    LaneSignals og(2, std::vector<float>(size_t(kFrames)));
    LaneSignals mix(2, std::vector<float>(size_t(kFrames)));
    for (int l = 0; l < 2; ++l) {
      for (int i = 0; i < kFrames; ++i) {
        left[size_t(l)][size_t(i)] = float(0.7 * std::sin(2.0 * kPi * 440.0 * i / kSr + 0.4 * l));
        right[size_t(l)][size_t(i)] = float(0.6 * std::sin(2.0 * kPi * 660.0 * i / kSr + 0.2 * l));
        atk[size_t(l)][size_t(i)] = float(0.008 + 0.004 * std::sin(2.0 * kPi * i / kFrames));
        rel[size_t(l)][size_t(i)] = float(0.08 + 0.03 * std::sin(2.0 * kPi * 3.0 * i / kFrames + l));
        ig[size_t(l)][size_t(i)] = float(6.0 * std::sin(2.0 * kPi * 2.0 * i / kFrames));
        og[size_t(l)][size_t(i)] = float(-3.0 + 2.0 * std::sin(2.0 * kPi * i / kFrames + l));
        mix[size_t(l)][size_t(i)] = float(0.75 + 0.25 * std::sin(2.0 * kPi * 4.0 * i / kFrames));
      }
    }
    Cfg base;
    base.lanes = 2;
    base.frames = kFrames;
    base.bands = bands;
    base.left = left;
    base.right = right;
    base.attack_sig = atk;
    base.release_sig = rel;
    base.input_gain_sig = ig;
    base.output_gain_sig = og;
    base.mix_sig = mix;
    base.seed = 17;
    RigResult ref;
    bool have = false;
    for (int block : {1, 4, 16, 64}) {
      Cfg c = base;
      c.block = block;
      const RigResult r = run_comp(c);
      CAPTURE(bands);
      CAPTURE(block);
      if (!have) {
        ref = r;
        have = true;
      } else {
        require_bit_exact(r.outlets[Compressor::kLeftOut], ref.outlets[Compressor::kLeftOut]);
        require_bit_exact(r.outlets[Compressor::kRightOut], ref.outlets[Compressor::kRightOut]);
        require_bit_exact(r.outlets[Compressor::kEnvelope], ref.outlets[Compressor::kEnvelope]);
      }
    }
  }
}

TEST_CASE("compressor: 60 s stability at extremes with full-scale noise and with silence") {
  constexpr int kFrames = 60 * 48000;
  SUBCASE("full-scale noise with every Parameter at its maximum-side extreme") {
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    Band* bands3[] = {&c.low, &c.mid, &c.high};
    for (Band* b : bands3) {
      b->upper_threshold = -60.0f;
      b->upper_ratio = 20.0f;
      b->lower_threshold = 12.0f;
      b->lower_ratio = 20.0f;
      b->gain = 24.0f;
    }
    c.attack = 0.0005f;
    c.release = 0.001f;
    c.input_gain = 24.0f;
    c.output_gain = 24.0f;
    c.mix = 1.0f;
    c.left = full_scale_lanes(1, kFrames, 777);
    c.right = full_scale_lanes(1, kFrames, 888);
    const RigResult r = run_comp(c);
    require_stable(r, 4.0);
  }
  SUBCASE("full-scale noise with every Parameter at its minimum-side extreme") {
    Cfg c;
    c.frames = kFrames;
    c.bands = 1;
    Band* bands3[] = {&c.low, &c.mid, &c.high};
    for (Band* b : bands3) {
      b->upper_threshold = 12.0f;
      b->upper_ratio = 1.0f;
      b->lower_threshold = -60.0f;
      b->lower_ratio = 1.0f;
      b->gain = -24.0f;
    }
    c.attack = 2.0f;
    c.release = 5.0f;
    c.input_gain = -24.0f;
    c.output_gain = -24.0f;
    c.mix = 0.0f;
    c.left = full_scale_lanes(1, kFrames, 777);
    c.right = full_scale_lanes(1, kFrames, 888);
    const RigResult r = run_comp(c);
    require_stable(r, 4.0);
  }
  SUBCASE("silence with upward compression at maximum for 60 s (gain capped)") {
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    Band* bands3[] = {&c.low, &c.mid, &c.high};
    for (Band* b : bands3) {
      b->upper_threshold = 12.0f;
      b->upper_ratio = 1.0f;
      b->lower_threshold = 12.0f;
      b->lower_ratio = 20.0f;
      b->gain = 24.0f;
    }
    c.attack = 0.0005f;
    c.release = 0.001f;
    c.input_gain = 24.0f;
    c.output_gain = 24.0f;
    c.mix = 1.0f;
    c.left = const_lanes(1, kFrames, 0.0f);
    c.right = const_lanes(1, kFrames, 0.0f);
    const RigResult r = run_comp(c);
    require_stable(r, 4.0);
    for (const float x : r.outlets[Compressor::kLeftOut][0]) CHECK(x == 0.0f);
    for (const float x : r.outlets[Compressor::kRightOut][0]) CHECK(x == 0.0f);
    double env_peak = 0.0;
    for (const float x : r.outlets[Compressor::kEnvelope][0]) env_peak = std::max(env_peak, double(std::fabs(x)));
    CHECK(env_peak < 1e-12);
  }
  SUBCASE("tiny noise with upward compression is amplified by at most the cap") {
    Cfg c;
    c.frames = kFrames;
    c.mid.upper_threshold = 12.0f;
    c.mid.upper_ratio = 1.0f;
    c.mid.lower_threshold = -40.0f;
    c.mid.lower_ratio = 20.0f;
    const double in_peak = std::pow(10.0, -80.0 / 20.0) * std::sqrt(2.0);
    c.left = sine_stereo(kFrames, 1000.0, in_peak);
    const RigResult r = run_comp(c);
    require_stable(r, 4.0);
    double peak = 0.0;
    for (float x : r.outlets[Compressor::kLeftOut][0]) peak = std::max(peak, double(std::fabs(x)));
    CHECK(peak <= in_peak * 4.0 * (1.0 + 1e-6));
  }
  SUBCASE("every Parameter modulated at audio rate") {
    LaneSignals thr(1, std::vector<float>(size_t(kFrames)));
    LaneSignals ratio(1, std::vector<float>(size_t(kFrames)));
    LaneSignals gain(1, std::vector<float>(size_t(kFrames)));
    LaneSignals atk(1, std::vector<float>(size_t(kFrames)));
    LaneSignals rel(1, std::vector<float>(size_t(kFrames)));
    LaneSignals ig(1, std::vector<float>(size_t(kFrames)));
    LaneSignals og(1, std::vector<float>(size_t(kFrames)));
    LaneSignals mix(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) {
      thr[0][size_t(i)] = float(-60.0 + 72.0 * triangle_wave(i, 320));
      ratio[0][size_t(i)] = float(1.0 + 19.0 * triangle_wave(i, 360));
      gain[0][size_t(i)] = float(-24.0 + 48.0 * triangle_wave(i, 400));
      atk[0][size_t(i)] = float(0.0005 + (2.0 - 0.0005) * triangle_wave(i, 420));
      rel[0][size_t(i)] = float(0.001 + (5.0 - 0.001) * triangle_wave(i, 460));
      ig[0][size_t(i)] = float(-24.0 + 48.0 * triangle_wave(i, 500));
      og[0][size_t(i)] = float(-24.0 + 48.0 * triangle_wave(i, 540));
      mix[0][size_t(i)] = float(triangle_wave(i, 600));
    }
    Cfg c;
    c.frames = kFrames;
    c.bands = 3;
    c.left = full_scale_lanes(1, kFrames, 4242);
    for (int p : {Compressor::kLowUpperThreshold, Compressor::kLowLowerThreshold,
                  Compressor::kMidUpperThreshold, Compressor::kMidLowerThreshold,
                  Compressor::kHighUpperThreshold, Compressor::kHighLowerThreshold})
      c.overrides.push_back({p, &thr});
    for (int p : {Compressor::kLowUpperRatio, Compressor::kLowLowerRatio, Compressor::kMidUpperRatio,
                  Compressor::kMidLowerRatio, Compressor::kHighUpperRatio, Compressor::kHighLowerRatio})
      c.overrides.push_back({p, &ratio});
    for (int p : {Compressor::kLowGain, Compressor::kMidGain, Compressor::kHighGain})
      c.overrides.push_back({p, &gain});
    c.overrides.push_back({Compressor::kAttack, &atk});
    c.overrides.push_back({Compressor::kRelease, &rel});
    c.overrides.push_back({Compressor::kInputGain, &ig});
    c.overrides.push_back({Compressor::kOutputGain, &og});
    c.overrides.push_back({Compressor::kMix, &mix});
    const RigResult r = run_comp(c);
    require_stable(r, 4.0);
  }
}

TEST_CASE("compressor: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 4096;
  for (int bands : {1, 3}) {
    for (int lanes : {1, 4, 5, 16}) {
      LaneSignals left(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals right(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals atk(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals rel(lanes, std::vector<float>(size_t(kFrames)));
      for (int l = 0; l < lanes; ++l) {
        for (int i = 0; i < kFrames; ++i) {
          left[size_t(l)][size_t(i)] = float(0.8 * std::sin(0.3 * l + 2.0 * kPi * 330.0 * i / kSr));
          right[size_t(l)][size_t(i)] = float(0.7 * std::sin(0.2 * l + 2.0 * kPi * 554.0 * i / kSr));
          atk[size_t(l)][size_t(i)] = float(0.005 + 0.001 * l);
          rel[size_t(l)][size_t(i)] = float(0.05 + 0.01 * l);
        }
      }
      Cfg c;
      c.lanes = lanes;
      c.frames = kFrames;
      c.bands = bands;
      c.left = left;
      c.right = right;
      c.attack_sig = atk;
      c.release_sig = rel;
      c.seed = 23;
      const RigResult a = run_comp<CompressorScalar>(c);
      const RigResult b = run_comp<Compressor>(c);
      CAPTURE(bands);
      CAPTURE(lanes);
      require_bit_exact(a.outlets[Compressor::kLeftOut], b.outlets[Compressor::kLeftOut]);
      require_bit_exact(a.outlets[Compressor::kRightOut], b.outlets[Compressor::kRightOut]);
      require_bit_exact(a.outlets[Compressor::kEnvelope], b.outlets[Compressor::kEnvelope]);
    }
  }
}

TEST_CASE("compressor: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Compressor>();
}

TEST_CASE("compressor: CPU bench once-per-Patch at 48 kHz, block 16, three bands is within 2% of one core") {
  constexpr int kFrames = 48000;
  Cfg c;
  c.lanes = 4;
  c.frames = kFrames;
  c.bands = 3;
  c.left = sine_lanes(4, kFrames, 1000.0, kSr, 0.8);
  c.right = sine_lanes(4, kFrames, 1000.0, kSr, 0.8);
  ModuleRig rig = ModuleRig::of<Compressor>(RigConfig{.lanes = 4, .block = kBlock, .sample_rate = 48000.0f});
  rig.set_inlet(Compressor::kLeft, c.left);
  rig.set_inlet(Compressor::kRight, *c.right);
  rig.set_param(Compressor::kBands, const_lanes(4, kFrames, 1.0f));
  Band b;
  set_band(rig, 4, kFrames, b, Compressor::kLowUpperThreshold, Compressor::kLowUpperRatio,
           Compressor::kLowLowerThreshold, Compressor::kLowLowerRatio, Compressor::kLowGain);
  set_band(rig, 4, kFrames, b, Compressor::kMidUpperThreshold, Compressor::kMidUpperRatio,
           Compressor::kMidLowerThreshold, Compressor::kMidLowerRatio, Compressor::kMidGain);
  set_band(rig, 4, kFrames, b, Compressor::kHighUpperThreshold, Compressor::kHighUpperRatio,
           Compressor::kHighLowerThreshold, Compressor::kHighLowerRatio, Compressor::kHighGain);
  rig.set_param(Compressor::kAttack, const_lanes(4, kFrames, 0.01f));
  rig.set_param(Compressor::kRelease, const_lanes(4, kFrames, 0.1f));
  rig.set_param(Compressor::kInputGain, const_lanes(4, kFrames, 0.0f));
  rig.set_param(Compressor::kOutputGain, const_lanes(4, kFrames, 0.0f));
  rig.set_param(Compressor::kMix, const_lanes(4, kFrames, 1.0f));
  const double ns = rig.bench(1.0);
  const double pct = percent_of_one_core(ns) * 4.0;
  std::printf("BENCH compressor ns_per_lane_second=%.1f percent_one_core=%.5f\n", ns, pct);
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(pct <= 2.0);
#endif
}
