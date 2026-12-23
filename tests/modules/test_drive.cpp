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
#include <vector>

#include "module_checks.h"
#include "drive/drive.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::drive::Drive;
using pmo::drive::DriveScalar;

namespace {

constexpr int kBlock = 16;
constexpr double kPi = 3.141592653589793;
constexpr double kSr = 48000.0;

float limited_start(float y) {
  const float a = std::abs(y);
  return a > 1.0f ? y * (0.999f / std::max(a, 1e-30f)) : y;
}

const double kFolderX[] = {-10.0, -2.0, -1.0919091909190919, -0.815881588158816, -0.5986598659865987,
                           -0.3598359835983597, -0.11981198119811971, 0.11981198119811971,
                           0.3598359835983597, 0.5986598659865987, 0.8158815881588157,
                           1.0919091909190919, 2.0, 10.0};
const double kFolderY[] = {1.0, 0.9, -0.679765619488133, 0.5309659972270625, -0.6255506631744251,
                           0.5991799179917987, -0.5990599059905986, 0.5990599059905986,
                           -0.5991799179917987, 0.6255506631744251, -0.5309659972270642,
                           0.679765619488133, -0.9, -1.0};

double naive_shape(int model, double x, double drive_db, double bias) {
  const double g = std::pow(10.0, drive_db / 20.0);
  const double u = (x + bias) * g;
  switch (model) {
    case 0: return std::tanh(u);
    case 1: return std::min(1.0, std::max(-1.0, u));
    case 2: return u >= 0.0 ? std::tanh(u) : std::tanh(1.8 * u);
    case 3: {
      const double c = std::min(10.0, std::max(-10.0, u));
      for (int i = 0; i < 13; ++i) {
        if (c >= kFolderX[i] && c < kFolderX[i + 1]) {
          const double t = (c - kFolderX[i]) / (kFolderX[i + 1] - kFolderX[i]);
          return kFolderY[i] + t * (kFolderY[i + 1] - kFolderY[i]);
        }
      }
      return kFolderY[13];
    }
    case 4: return std::sin(kPi * u / 2.0);
    case 5: return std::fabs(std::min(1.0, std::max(-1.0, u)));
    default: return x;
  }
}

std::vector<float> sine_wave(int frames, double freq, double amp, double phase = 0.0) {
  std::vector<float> x;
  x.resize(size_t(frames));
  for (int i = 0; i < frames; ++i)
    x[size_t(i)] = float(amp * std::sin(phase + 2.0 * kPi * freq * double(i) / kSr));
  return x;
}

struct Cfg {
  int lanes = 1;
  int frames = 48000;
  int block = kBlock;
  int model = 0;
  float drive = 0.0f;
  float bias = 0.0f;
  float crush = 8.0f;
  float level = 1.0f;
  LaneSignals in;
  std::optional<LaneSignals> model_sig;
  std::optional<LaneSignals> drive_sig;
  std::optional<LaneSignals> bias_sig;
  std::optional<LaneSignals> crush_sig;
  std::optional<LaneSignals> level_sig;
  uint64_t seed = 42;
};

template <class M = Drive>
RigResult run_drive(const Cfg& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = 48000.0f, .seed = c.seed});
  rig.set_inlet(Drive::kIn, c.in);
  if (c.model_sig) rig.set_param(Drive::kModel, *c.model_sig);
  else rig.set_param(Drive::kModel, const_lanes(c.lanes, c.frames, float(c.model)));
  if (c.drive_sig) rig.set_param(Drive::kDrive, *c.drive_sig);
  else rig.set_param(Drive::kDrive, const_lanes(c.lanes, c.frames, c.drive));
  if (c.bias_sig) rig.set_param(Drive::kBias, *c.bias_sig);
  else rig.set_param(Drive::kBias, const_lanes(c.lanes, c.frames, c.bias));
  if (c.crush_sig) rig.set_param(Drive::kCrush, *c.crush_sig);
  else rig.set_param(Drive::kCrush, const_lanes(c.lanes, c.frames, c.crush));
  if (c.level_sig) rig.set_param(Drive::kLevel, *c.level_sig);
  else rig.set_param(Drive::kLevel, const_lanes(c.lanes, c.frames, c.level));
  return rig.run(c.frames);
}

double harmonic_db(const std::vector<float>& x, double freq, int harm) {
  const double w = 2.0 * kPi * freq * double(harm) / kSr;
  double re = 0.0, im = 0.0;
  for (size_t i = 0; i < x.size(); ++i) {
    re += double(x[i]) * std::cos(w * double(i));
    im -= double(x[i]) * std::sin(w * double(i));
  }
  const double amp = 2.0 * std::sqrt(re * re + im * im) / double(x.size());
  return 20.0 * std::log10(std::max(amp, 1e-30));
}

double segment_mean_db(const std::vector<float>& x, size_t begin, size_t end) {
  double s = 0.0;
  for (size_t i = begin; i < end; ++i) s += double(x[i]);
  const double mean = s / double(end - begin);
  return 20.0 * std::log10(std::max(std::fabs(mean), 1e-30));
}

double triangle_wave(int i, int period) {
  const double phase = double(i % period) / double(period);
  return phase < 0.5 ? 2.0 * phase : 2.0 - 2.0 * phase;
}

void require_exact_range(const std::vector<float>& got, size_t offset, const std::vector<float>& want) {
  REQUIRE(got.size() >= offset + want.size());
  int mismatches = 0;
  size_t first = 0;
  for (size_t i = 0; i < want.size(); ++i) {
    if (pmot::bits(got[offset + i]) != pmot::bits(want[i])) {
      ++mismatches;
      if (mismatches == 1) first = i;
    }
  }
  CAPTURE(mismatches);
  CAPTURE(first);
  CHECK(mismatches == 0);
}

}

TEST_CASE("drive: Parameter ranges and Choices") {
  const auto& model = Drive::info.params[size_t(Drive::kModel)];
  CHECK(std::string(model.id) == "model");
  CHECK(std::string(model.label) == "Model");
  CHECK(model.unit == pmo::Unit::Choice);
  CHECK(model.min == 0.0f);
  CHECK(int(model.max) == 7);
  REQUIRE(model.options.size() == 8);
  CHECK(std::string(model.options[0]) == "Soft");
  CHECK(std::string(model.options[1]) == "Hard");
  CHECK(std::string(model.options[2]) == "Asymmetric");
  CHECK(std::string(model.options[3]) == "West-coast Fold");
  CHECK(std::string(model.options[4]) == "Sine Fold");
  CHECK(std::string(model.options[5]) == "Rectifier");
  CHECK(std::string(model.options[6]) == "Bit Crush");
  CHECK(std::string(model.options[7]) == "Rate Crush");
  const auto& drv = Drive::info.params[size_t(Drive::kDrive)];
  CHECK(std::string(drv.id) == "drive");
  CHECK(std::string(drv.label) == "Drive");
  CHECK(drv.unit == pmo::Unit::Decibels);
  CHECK(drv.min == -30.0f);
  CHECK(drv.max == 30.0f);
  CHECK(drv.def == 0.0f);
  const auto& bias = Drive::info.params[size_t(Drive::kBias)];
  CHECK(std::string(bias.id) == "bias");
  CHECK(std::string(bias.label) == "Bias");
  CHECK(bias.min == -1.0f);
  CHECK(bias.max == 1.0f);
  CHECK(bias.def == 0.0f);
  const auto& crush = Drive::info.params[size_t(Drive::kCrush)];
  CHECK(std::string(crush.id) == "crush");
  CHECK(std::string(crush.label) == "Crush");
  CHECK(crush.min == 1.0f);
  CHECK(crush.max == 24.0f);
  CHECK(crush.def == 8.0f);
  const auto& level = Drive::info.params[size_t(Drive::kLevel)];
  CHECK(std::string(level.id) == "level");
  CHECK(std::string(level.label) == "Level");
  CHECK(level.min == 0.0f);
  CHECK(level.max == 2.0f);
  CHECK(level.def == 1.0f);
  REQUIRE(Drive::info.inlets.size() == 1);
  CHECK(std::string(Drive::info.inlets[0].id) == "in");
  REQUIRE(Drive::info.outlets.size() == 1);
  CHECK(std::string(Drive::info.outlets[0].id) == "out");
  CHECK(crush.taper == pmo::Taper::Fine);
}

TEST_CASE("drive: alias level at 2 kHz and 5 kHz is at least 15 dB below the naive shaper") {
  constexpr int kFrames = 48000;
  constexpr int kSkip = 12000;
  for (double freq : {2017.0, 5000.0}) {
    const std::vector<float> in0 = sine_wave(kFrames, freq, 0.5);
    std::vector<float> naive_sig;
    naive_sig.resize(size_t(kFrames));
    for (int i = 0; i < kFrames; ++i) naive_sig[size_t(i)] = float(naive_shape(0, in0[size_t(i)], 24.0, 0.0));
    for (int model = 0; model < 6; ++model) {
      for (int i = 0; i < kFrames; ++i)
        naive_sig[size_t(i)] = float(naive_shape(model, in0[size_t(i)], 24.0, 0.0));
      Cfg c;
      c.frames = kFrames;
      c.model = model;
      c.drive = 24.0f;
      c.in = LaneSignals{in0};
      const RigResult r = run_drive(c);
      const std::vector<float>& out = r.outlets[Drive::kOut][0];
      const double module_alias =
          pmo::analyze::alias_level_db(std::span<const float>(out.data() + kSkip, out.size() - size_t(kSkip)),
                                       kSr, freq);
      const double naive_alias =
          pmo::analyze::alias_level_db(std::span<const float>(naive_sig.data() + kSkip, naive_sig.size() - size_t(kSkip)),
                                       kSr, freq);
      CAPTURE(freq);
      CAPTURE(model);
      REQUIRE(std::isfinite(module_alias));
      REQUIRE(std::isfinite(naive_alias));
      std::printf("ALIAS freq=%.0f model=%d module=%.2f naive=%.2f\n", freq, model, module_alias, naive_alias);
      CHECK(module_alias <= naive_alias - 15.0);
    }
  }
}

TEST_CASE("drive: Bit Crush is bit-identical to its reference formula") {
  constexpr int kFrames = 9600;
  for (float crush : {1.0f, 4.0f, 8.0f, 16.0f, 24.0f}) {
    const std::vector<float> in0 = sine_wave(kFrames, 440.0, 0.9, 0.3);
    Cfg c;
    c.frames = kFrames;
    c.model = 6;
    c.crush = crush;
    c.in = LaneSignals{in0};
    const RigResult r = run_drive(c);
    const long bits = std::lround(double(crush));
    const double steps = std::ldexp(1.0, int(bits) - 1);
    for (int i = 0; i < kFrames; ++i) {
      const double q = std::round(double(in0[size_t(i)]) * steps) / steps;
      const float want = float(std::min(1.0, std::max(-1.0, q)));
      CAPTURE(crush);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[Drive::kOut][0][size_t(i)]) == pmot::bits(want));
    }
  }
}

TEST_CASE("drive: Rate Crush is bit-identical to its reference hold") {
  constexpr int kFrames = 9600;
  for (float crush : {1.0f, 2.0f, 4.0f, 7.0f, 24.0f}) {
    const std::vector<float> in0 = sine_wave(kFrames, 440.0, 0.9, 0.3);
    Cfg c;
    c.frames = kFrames;
    c.model = 7;
    c.crush = crush;
    c.in = LaneSignals{in0};
    const RigResult r = run_drive(c);
    const long period = std::lround(double(crush));
    double held = 0.0;
    double counter = 0.0;
    for (int i = 0; i < kFrames; ++i) {
      counter += 1.0;
      if (counter >= double(period)) {
        held = double(in0[size_t(i)]);
        counter -= double(period);
      }
      CAPTURE(crush);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[Drive::kOut][0][size_t(i)]) == pmot::bits(float(held)));
    }
  }
}

TEST_CASE("drive: crushers apply Drive, Bias, Level and fractional Crush to their reference formulas") {
  constexpr int kFrames = 4800;
  const double amp = 0.3;
  const std::vector<float> in0 = sine_wave(kFrames, 440.0, amp, 0.3);
  struct Case { float crush; float drive; float bias; float level; };
  const Case cases[] = {
      {1.0f, 0.0f, 0.0f, 1.0f},     {4.0f, 0.0f, 0.0f, 1.0f},
      {5.3f, 0.0f, 0.0f, 1.0f},     {8.0f, -12.0f, 0.1f, 0.7f},
      {16.0f, 6.0f, 0.1f, 0.5f},    {24.0f, 0.0f, 0.0f, 1.0f},
      {3.7f, -12.0f, 0.1f, 0.6f},   {9.4f, 6.0f, 0.1f, 0.8f},
  };
  for (int model : {6, 7}) {
    for (const Case& cs : cases) {
      Cfg c;
      c.frames = kFrames;
      c.model = model;
      c.crush = cs.crush;
      c.drive = cs.drive;
      c.bias = cs.bias;
      c.level = cs.level;
      c.in = LaneSignals{in0};
      const RigResult r = run_drive(c);
      const long quant = std::lround(std::floor(double(cs.crush) + 0.5));
      const float gain = pmo::math::db_to_gain(cs.drive);
      const float pole = 0.995f;
      const float u0 = cs.bias * gain;
      float counter = 0.0f;
      float held = model == 7 ? u0 : 0.0f;
      float y0 = u0;
      if (model == 6) {
        const float steps0 = std::ldexp(1.0f, int(std::clamp(quant, 1L, 24L)) - 1);
        const float q0 = u0 >= 0.0f ? std::floor(u0 * steps0 + 0.5f) / steps0
                                    : -std::floor(-u0 * steps0 + 0.5f) / steps0;
        y0 = std::min(1.0f, std::max(-1.0f, q0));
      }
      float bx1 = limited_start(y0);
      float by1 = 0.0f;
      int mismatches = 0;
      int first_bad = -1;
      for (int i = 0; i < kFrames; ++i) {
        const float v = (in0[size_t(i)] + cs.bias) * gain;
        float y = 0.0f;
        if (model == 6) {
          const long bits = quant;
          const float steps = std::ldexp(1.0f, int(bits) - 1);
          const float q = v >= 0.0f ? std::floor(v * steps + 0.5f) / steps
                                    : -std::floor(-v * steps + 0.5f) / steps;
          y = std::min(1.0f, std::max(-1.0f, q));
        } else {
          const float period = float(std::max(quant, 1L));
          counter += 1.0f;
          if (counter >= period) {
            held = v;
            counter -= period;
          }
          y = held;
        }
        const float blocked = (y - bx1) + pole * by1;
        bx1 = y;
        by1 = blocked;
        const float want = (cs.bias != 0.0f ? blocked : y) * cs.level;
        if (pmot::bits(r.outlets[Drive::kOut][0][size_t(i)]) != pmot::bits(want)) {
          ++mismatches;
          if (first_bad < 0) first_bad = i;
        }
      }
      CAPTURE(model);
      CAPTURE(cs.crush);
      CAPTURE(cs.drive);
      CAPTURE(cs.bias);
      CAPTURE(cs.level);
      CAPTURE(first_bad);
      CHECK(mismatches == 0);
    }
  }
}

TEST_CASE("drive: moving crusher Parameters match the reference formulas") {
  constexpr int kFrames = 2400;
  const std::vector<float> in0 = sine_wave(kFrames, 440.0, 0.3, 0.3);
  const float crush_cycle[] = {24.0f, 23.9f, 4.5f, 4.497f, 4.503f, 1.0f, 8.0f, 5.5f, 16.0f, 12.5f};
  const float drive_cycle[] = {-12.0f, 0.0f, 6.0f, -6.0f};
  const float bias_cycle[] = {0.1f, -0.2f, 0.0f, 0.15f};
  const float level_cycle[] = {1.0f, 0.7f, 0.5f, 0.9f};
  LaneSignals crush(1, std::vector<float>(size_t(kFrames)));
  LaneSignals drv(1, std::vector<float>(size_t(kFrames)));
  LaneSignals bias(1, std::vector<float>(size_t(kFrames)));
  LaneSignals level(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) {
    crush[0][size_t(i)] = crush_cycle[i % 10];
    drv[0][size_t(i)] = drive_cycle[i % 4];
    bias[0][size_t(i)] = bias_cycle[i % 4];
    level[0][size_t(i)] = level_cycle[i % 4];
  }
  for (int model : {6, 7}) {
    Cfg c;
    c.frames = kFrames;
    c.model = model;
    c.in = LaneSignals{in0};
    c.crush_sig = crush;
    c.drive_sig = drv;
    c.bias_sig = bias;
    c.level_sig = level;
    const RigResult r = run_drive(c);
    const float u0 = bias[0][0] * pmo::math::db_to_gain(drv[0][0]);
    float counter = 0.0f;
    float held = model == 7 ? u0 : 0.0f;
    float y0 = u0;
    if (model == 6) {
      const long quant0 = std::clamp(std::lround(std::floor(double(crush[0][0]) + 0.5)), 1L, 24L);
      const float steps0 = std::ldexp(1.0f, int(quant0) - 1);
      const float q0 = u0 >= 0.0f ? std::floor(u0 * steps0 + 0.5f) / steps0
                                  : -std::floor(-u0 * steps0 + 0.5f) / steps0;
      y0 = std::min(1.0f, std::max(-1.0f, q0));
    }
    float bx1 = limited_start(y0);
    float by1 = 0.0f;
    int mismatches = 0;
    int first_bad = -1;
    for (int i = 0; i < kFrames; ++i) {
      const float cr = crush[0][size_t(i)];
      const long quant = std::lround(std::floor(double(cr) + 0.5));
      const float v = (in0[size_t(i)] + bias[0][size_t(i)]) * pmo::math::db_to_gain(drv[0][size_t(i)]);
      float y = 0.0f;
      if (model == 6) {
        const float steps = std::ldexp(1.0f, int(quant) - 1);
        const float q = v >= 0.0f ? std::floor(v * steps + 0.5f) / steps
                                  : -std::floor(-v * steps + 0.5f) / steps;
        y = std::min(1.0f, std::max(-1.0f, q));
      } else {
        const float period = float(std::max(quant, 1L));
        counter += 1.0f;
        if (counter >= period) {
          held = v;
          counter -= period;
        }
        y = held;
      }
      const float blocked = (y - bx1) + 0.995f * by1;
      bx1 = y;
      by1 = blocked;
      const float want = (bias[0][size_t(i)] != 0.0f ? blocked : y) * level[0][size_t(i)];
      if (pmot::bits(r.outlets[Drive::kOut][0][size_t(i)]) != pmot::bits(want)) {
        ++mismatches;
        if (first_bad < 0) first_bad = i;
      }
    }
    CAPTURE(model);
    CAPTURE(first_bad);
    CHECK(mismatches == 0);
  }
}

TEST_CASE("drive: changing Model clears Rate Crush hold and counter") {
  constexpr int kBlock = 16;
  constexpr int kBlocks = 4;
  constexpr int kFrames = kBlock * kBlocks;
  LaneSignals model(1, std::vector<float>(size_t(kFrames)));
  LaneSignals in(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) {
    const int b = i / kBlock;
    model[0][size_t(i)] = b == 1 ? 0.0f : 7.0f;
    in[0][size_t(i)] = b == 0 ? 0.5f : (b == 1 ? 0.0f : -0.5f);
  }
  Cfg c;
  c.frames = kFrames;
  c.model_sig = model;
  c.crush = 5.0f;
  c.in = in;
  const RigResult simd = run_drive<Drive>(c);
  const RigResult scalar = run_drive<DriveScalar>(c);
  for (int i = 0; i < kBlock; ++i) {
    CAPTURE(i);
    const float want = i < 4 ? 0.0f : -0.5f;
    CHECK(pmot::bits(scalar.outlets[Drive::kOut][0][size_t(2 * kBlock + i)]) == pmot::bits(want));
    CHECK(pmot::bits(simd.outlets[Drive::kOut][0][size_t(2 * kBlock + i)]) == pmot::bits(want));
  }
}

TEST_CASE("drive: output of every Model matches its formula") {
  const double us[] = {-15.0, -10.5, -3.2, -2.2, -2.02, -2.0, -1.9, -1.2, -1.0919,
                       -0.8, -0.4, -0.12, 0.0, 0.12, 0.36, 0.6, 0.816, 1.0,
                       1.0919, 1.5, 2.0, 2.2, 3.0, 10.5, 15.0};
  constexpr int kSettle = 48000;
  for (int model : {0, 1, 3, 4}) {
    for (double u : us) {
      Cfg c;
      c.frames = kSettle;
      c.model = model;
      c.in = const_lanes(1, kSettle, float(u));
      const RigResult r = run_drive(c);
      const double want = naive_shape(model, u, 0.0, 0.0);
      const double got = double(r.outlets[Drive::kOut][0][size_t(kSettle - 1)]);
      CAPTURE(model);
      CAPTURE(u);
      CHECK(std::fabs(got - want) < 2e-4);
    }
  }
  struct Slow { int model; float drive; double amp; };
  const Slow slows[] = {{2, 0.0f, 0.8}, {2, 12.0f, 0.4}, {5, 0.0f, 1.5}, {5, 12.0f, 0.4}};
  constexpr int kFrames = 4 * 48000;
  for (const Slow& sc : slows) {
    const std::vector<float> in0 = sine_wave(kFrames, 1.0, sc.amp);
    Cfg c;
    c.frames = kFrames;
    c.model = sc.model;
    c.drive = sc.drive;
    c.in = LaneSignals{in0};
    const RigResult r = run_drive(c);
    double x_prev = 0.0, y_prev = 0.0;
    double worst = 0.0;
    for (int i = 0; i < kFrames; ++i) {
      const double y = double(r.outlets[Drive::kOut][0][size_t(i)]);
      const double x = x_prev + y - 0.995 * y_prev;
      x_prev = x;
      y_prev = y;
      const double shaped = naive_shape(sc.model, double(in0[size_t(i)]), double(sc.drive), 0.0);
      if (i >= 48000) worst = std::max(worst, std::fabs(x - shaped));
    }
    CAPTURE(sc.model);
    CAPTURE(sc.drive);
    CAPTURE(sc.amp);
    CAPTURE(worst);
    CHECK(worst < 2.5e-3);
  }
}

TEST_CASE("drive: clipping and folding Models match their curves on moving input and keep allowed overshoot") {
  {
    constexpr int kFrames = 96000;
    const double amp = 1.2;
    const std::vector<float> in0 = sine_wave(kFrames, 20.0, amp);
    Cfg c;
    c.frames = kFrames;
    c.model = 1;
    c.in = LaneSignals{in0};
    const RigResult r = run_drive(c);
    const auto lv = pmo::analyze::measure_levels(std::span<const float>(r.outlets[Drive::kOut][0].data() + 48000, 48000));
    const double theta = std::asin(1.0 / amp);
    const double mean_square =
        (2.0 / kPi) * (amp * amp * (theta / 2.0 - std::sin(2.0 * theta) / 4.0) + (kPi / 2.0 - theta));
    const double want = std::sqrt(mean_square);
    CAPTURE(lv.rms);
    CAPTURE(want);
    CHECK(std::fabs(lv.rms - want) / want < 0.02);
  }
  {
    constexpr int kFrames = 192000;
    const std::vector<float> in0 = sine_wave(kFrames, 1.0, 3.0);
    Cfg c;
    c.frames = kFrames;
    c.model = 3;
    c.in = LaneSignals{in0};
    const RigResult r = run_drive(c);
    double worst = 0.0;
    for (int i = 48000; i < kFrames; ++i) {
      const double want = naive_shape(3, double(in0[size_t(i)]), 0.0, 0.0);
      worst = std::max(worst, std::fabs(double(r.outlets[Drive::kOut][0][size_t(i)]) - want));
    }
    CAPTURE(worst);
    CHECK(worst < 0.01);
  }
  {
    constexpr int kFrames = 48000;
    const std::vector<float> in0 = sine_wave(kFrames, 220.0, 0.8);
    for (int model : {3, 4, 5}) {
      Cfg c;
      c.frames = kFrames;
      c.model = model;
      c.drive = 24.0f;
      c.in = LaneSignals{in0};
      const RigResult r = run_drive(c);
      double peak = 0.0;
      for (float x : r.outlets[Drive::kOut][0]) peak = std::max(peak, double(std::fabs(x)));
      CAPTURE(model);
      CAPTURE(peak);
      CHECK(peak > 1.0);
      CHECK(peak <= 2.0);
    }
  }
}

TEST_CASE("drive: DC is below -80 dBFS after asymmetric shapes and whenever Bias is nonzero") {
  constexpr int kFrames = 2 * 48000;
  const std::vector<float> in0 = sine_wave(kFrames, 220.0, 0.8);
  struct Case { int model; float bias; float drive; };
  std::vector<Case> cases = {{2, 0.0f, 12.0f}, {5, 0.0f, 12.0f}, {2, 0.0f, 0.0f}, {5, 0.0f, 0.0f}};
  for (int m = 0; m < 8; ++m) cases.push_back({m, 0.3f, 12.0f});
  for (const Case& cs : cases) {
    Cfg c;
    c.frames = kFrames;
    c.model = cs.model;
    c.drive = cs.drive;
    c.bias = cs.bias;
    c.level = 1.0f;
    c.in = LaneSignals{in0};
    const RigResult r = run_drive(c);
    const double mean_db = segment_mean_db(r.outlets[Drive::kOut][0], 48000, 96000);
    CAPTURE(cs.model);
    CAPTURE(cs.bias);
    CHECK(mean_db < -80.0);
  }
}

TEST_CASE("drive: Bias 0 with Soft has no even harmonics above -100 dB, Bias 0.3 gives second above -40 dB") {
  constexpr int kFrames = 96000;
  constexpr int kSeg = 48000;
  const std::vector<float> in0 = sine_wave(kFrames, 240.0, 0.5);
  {
    Cfg c;
    c.frames = kFrames;
    c.model = 0;
    c.drive = 0.0f;
    c.bias = 0.0f;
    c.in = LaneSignals{in0};
    const RigResult r = run_drive(c);
    const std::vector<float> seg(r.outlets[Drive::kOut][0].begin() + (kFrames - kSeg),
                                 r.outlets[Drive::kOut][0].end());
    for (int harm = 2; harm <= 20; harm += 2) {
      CAPTURE(harm);
      CHECK(harmonic_db(seg, 240.0, harm) < -100.0);
    }
  }
  {
    Cfg c;
    c.frames = kFrames;
    c.model = 0;
    c.drive = 0.0f;
    c.bias = 0.3f;
    c.in = LaneSignals{in0};
    const RigResult r = run_drive(c);
    const std::vector<float> seg(r.outlets[Drive::kOut][0].begin() + (kFrames - kSeg),
                                 r.outlets[Drive::kOut][0].end());
    CHECK(harmonic_db(seg, 240.0, 2) > -40.0);
  }
}

TEST_CASE("drive: Soft at Drive 0 dB on a -40 dBFS sine changes level by less than 0.1 dB") {
  constexpr int kFrames = 48000;
  const double amp = std::pow(10.0, -40.0 / 20.0);
  const std::vector<float> in0 = sine_wave(kFrames, 1000.0, amp);
  Cfg c;
  c.frames = kFrames;
  c.model = 0;
  c.drive = 0.0f;
  c.in = LaneSignals{in0};
  const RigResult r = run_drive(c);
  const auto in_levels = pmo::analyze::measure_levels(
      std::span<const float>(in0.data() + 24000, 24000));
  const auto out_levels = pmo::analyze::measure_levels(
      std::span<const float>(r.outlets[Drive::kOut][0].data() + 24000, 24000));
  const double diff = 20.0 * std::log10(out_levels.rms / in_levels.rms);
  CHECK(std::fabs(diff) < 0.1);
}

TEST_CASE("drive: output is bit-identical for block sizes 1, 4, 16 and 64") {
  constexpr int kFrames = 8192;
  for (int model = 0; model < 8; ++model) {
    LaneSignals in(2, std::vector<float>(size_t(kFrames)));
    LaneSignals drv(2, std::vector<float>(size_t(kFrames)));
    LaneSignals bias(2, std::vector<float>(size_t(kFrames)));
    LaneSignals crush(2, std::vector<float>(size_t(kFrames)));
    for (int l = 0; l < 2; ++l) {
      for (int i = 0; i < kFrames; ++i) {
        in[size_t(l)][size_t(i)] = float(0.85 * std::sin(0.31 * l + 2.0 * kPi * 317.0 * i / kSr));
        drv[size_t(l)][size_t(i)] = float(14.0 + 12.0 * std::sin(2.0 * kPi * 3.0 * i / kFrames + l));
        bias[size_t(l)][size_t(i)] = float(0.4 * std::sin(2.0 * kPi * 5.0 * i / kFrames + 0.7 * l) +
                                           (l == 0 ? 0.1f : -0.05f));
        crush[size_t(l)][size_t(i)] = float(6.0 + 5.0 + 4.0 * std::sin(2.0 * kPi * 2.0 * i / kFrames));
      }
    }
    Cfg base;
    base.frames = kFrames;
    base.lanes = 2;
    base.model = model;
    base.in = in;
    base.drive_sig = drv;
    base.bias_sig = bias;
    base.crush_sig = crush;
    base.seed = 9;
    RigResult ref;
    bool have_ref = false;
    for (int block : {1, 4, 16, 64}) {
      Cfg c = base;
      c.block = block;
      const RigResult r = run_drive(c);
      CAPTURE(model);
      CAPTURE(block);
      if (!have_ref) {
        ref = r;
        have_ref = true;
      } else {
        require_bit_exact(r.outlets[Drive::kOut], ref.outlets[Drive::kOut]);
      }
    }
  }
}

TEST_CASE("drive: 60 s stability at extremes modulated at audio rate with full-scale noise") {
  constexpr int kFrames = 60 * 48000;
  const LaneSignals noise = full_scale_lanes(1, kFrames, 12345);
  for (int model = 0; model < 8; ++model) {
    LaneSignals drv(1, std::vector<float>(size_t(kFrames)));
    LaneSignals bias(1, std::vector<float>(size_t(kFrames)));
    LaneSignals crush(1, std::vector<float>(size_t(kFrames)));
    LaneSignals level(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) {
      drv[0][size_t(i)] = float(-30.0 + 60.0 * triangle_wave(i, 300));
      bias[0][size_t(i)] = float(-1.0 + 2.0 * triangle_wave(i, 500));
      crush[0][size_t(i)] = float(1.0 + 23.0 * triangle_wave(i, 700));
      level[0][size_t(i)] = float(2.0 * triangle_wave(i, 400));
    }
    Cfg c;
    c.frames = kFrames;
    c.model = model;
    c.in = noise;
    c.drive_sig = drv;
    c.bias_sig = bias;
    c.crush_sig = crush;
    c.level_sig = level;
    const RigResult r = run_drive(c);
    const std::vector<float>& out = r.outlets[Drive::kOut][0];
    require_clean(out);
    const double base = (model == 3 || model == 4 || model == 5) ? 2.0 : 1.0;
    int violations = 0;
    double worst_ratio = 0.0;
    for (int i = 0; i < kFrames; ++i) {
      const double bound = base * double(level[0][size_t(i)]);
      const double a = std::fabs(double(out[size_t(i)]));
      if (a > bound) {
        ++violations;
        worst_ratio = std::max(worst_ratio, bound > 0.0 ? a / bound : a);
      }
    }
    CAPTURE(model);
    CAPTURE(violations);
    CAPTURE(worst_ratio);
    CHECK(violations == 0);
  }
}

TEST_CASE("drive: equal consecutive inputs stay finite for every shape and extreme setting") {
  constexpr int kFrames = 2048;
  for (int model = 0; model < 8; ++model) {
    for (float value : {-1.0f, 0.0f, 1.0f, 0.7f}) {
      for (float drive : {-30.0f, 30.0f}) {
        for (float bias : {-1.0f, 1.0f}) {
          Cfg c;
          c.frames = kFrames;
          c.model = model;
          c.drive = drive;
          c.bias = bias;
          c.crush = 4.5f;
          c.in = const_lanes(1, kFrames, value);
          const RigResult r = run_drive(c);
          CAPTURE(model);
          CAPTURE(value);
          CAPTURE(drive);
          CAPTURE(bias);
          require_clean(r.outlets[Drive::kOut][0]);
        }
      }
    }
  }
}

TEST_CASE("drive: changing Model resets all state like a fresh instance") {
  constexpr int kBlock = 16;
  constexpr int kPrefixBlocks = 4;
  constexpr int kSuffixBlocks = 8;
  constexpr int kPrefix = kPrefixBlocks * kBlock;
  constexpr int kSuffix = kSuffixBlocks * kBlock;
  const LaneSignals all_in = full_scale_lanes(1, kPrefix + kSuffix, 321);
  const std::pair<int, int> pairs[] = {{1, 3}, {2, 5}, {3, 0}, {6, 1}, {7, 3}, {0, 6}};
  for (const auto& pr : pairs) {
    LaneSignals model_sig(1, std::vector<float>(size_t(kPrefix + kSuffix)));
    for (int i = 0; i < kPrefix + kSuffix; ++i) model_sig[0][size_t(i)] = float(i < kPrefix ? pr.first : pr.second);
    LaneSignals suffix_in(1, std::vector<float>(all_in[0].begin() + kPrefix, all_in[0].end()));
    Cfg switched;
    switched.frames = kPrefix + kSuffix;
    switched.model_sig = model_sig;
    switched.in = all_in;
    switched.drive = 24.0f;
    switched.bias = 0.3f;
    switched.crush = 4.5f;
    Cfg fresh;
    fresh.frames = kSuffix;
    fresh.model = pr.second;
    fresh.in = suffix_in;
    fresh.drive = 24.0f;
    fresh.bias = 0.3f;
    fresh.crush = 4.5f;
    const RigResult sw_scalar = run_drive<DriveScalar>(switched);
    const RigResult sw_simd = run_drive<Drive>(switched);
    const RigResult fr_scalar = run_drive<DriveScalar>(fresh);
    const RigResult fr_simd = run_drive<Drive>(fresh);
    CAPTURE(pr.first);
    CAPTURE(pr.second);
    require_exact_range(sw_scalar.outlets[Drive::kOut][0], kPrefix, fr_scalar.outlets[Drive::kOut][0]);
    require_exact_range(sw_simd.outlets[Drive::kOut][0], kPrefix, fr_simd.outlets[Drive::kOut][0]);
  }
}

TEST_CASE("drive: scalar and SIMD match when Models differ across Lanes") {
  constexpr int kFrames = 2048;
  constexpr int kLanes = 8;
  LaneSignals in(kLanes, std::vector<float>(size_t(kFrames)));
  LaneSignals model(kLanes, std::vector<float>(size_t(kFrames)));
  LaneSignals drv(kLanes, std::vector<float>(size_t(kFrames)));
  LaneSignals bias(kLanes, std::vector<float>(size_t(kFrames)));
  LaneSignals crush(kLanes, std::vector<float>(size_t(kFrames)));
  LaneSignals level(kLanes, std::vector<float>(size_t(kFrames)));
  const float crush_cycle[] = {24.0f, 23.9f, 4.5f, 4.497f, 4.503f, 1.0f, 8.0f, 5.5f, 16.0f, 12.5f};
  for (int l = 0; l < kLanes; ++l) {
    for (int i = 0; i < kFrames; ++i) {
      in[size_t(l)][size_t(i)] = float(0.8 * std::sin(0.37 * l + 2.0 * kPi * (173.0 + 29.0 * l) * i / kSr));
      model[size_t(l)][size_t(i)] = float(l % 8);
      drv[size_t(l)][size_t(i)] = float(-18.0 + 5.0 * l + 4.0 * std::sin(i * 0.013));
      bias[size_t(l)][size_t(i)] = float(-0.5 + 0.1 * l);
      crush[size_t(l)][size_t(i)] = crush_cycle[(i + l) % 10];
      level[size_t(l)][size_t(i)] = float(0.5 + 0.1 * l);
    }
  }
  Cfg c;
  c.lanes = kLanes;
  c.frames = kFrames;
  c.model_sig = model;
  c.in = in;
  c.drive_sig = drv;
  c.bias_sig = bias;
  c.crush_sig = crush;
  c.level_sig = level;
  c.seed = 57;
  const RigResult a = run_drive<DriveScalar>(c);
  const RigResult b = run_drive<Drive>(c);
  require_bit_exact(a.outlets[Drive::kOut], b.outlets[Drive::kOut]);
}

TEST_CASE("drive: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 4096;
  for (int model = 0; model < 8; ++model) {
    for (int lanes : {1, 4, 5, 16}) {
      LaneSignals in(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals drv(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals bias(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals crush(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals level(lanes, std::vector<float>(size_t(kFrames)));
      for (int l = 0; l < lanes; ++l) {
        for (int i = 0; i < kFrames; ++i) {
          in[size_t(l)][size_t(i)] = float(
              0.9 * std::sin(0.43 * l + 2.0 * kPi * (211.0 + 37.0 * l) * i / kSr));
          drv[size_t(l)][size_t(i)] = float(-20.0 + 3.0 * (l % 16) + 4.0 * std::sin(i * 0.01));
          bias[size_t(l)][size_t(i)] = float(-0.75 + 0.1 * (l % 16));
          crush[size_t(l)][size_t(i)] = float(2.0 + l);
          level[size_t(l)][size_t(i)] = float(0.5 + 0.1 * l);
        }
      }
      Cfg c;
      c.lanes = lanes;
      c.frames = kFrames;
      c.model = model;
      c.in = in;
      c.drive_sig = drv;
      c.bias_sig = bias;
      c.crush_sig = crush;
      c.level_sig = level;
      c.seed = 31;
      const RigResult a = run_drive<DriveScalar>(c);
      const RigResult b = run_drive<Drive>(c);
      CAPTURE(model);
      CAPTURE(lanes);
      require_bit_exact(a.outlets[Drive::kOut], b.outlets[Drive::kOut]);
    }
  }
}

TEST_CASE("drive: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Drive>();
}

TEST_CASE("drive: CPU bench for the most expensive shape is within 0.5% of one core per Voice") {
  constexpr int kFrames = 48000;
  Cfg c;
  c.lanes = 16;
  c.frames = kFrames;
  c.model = 3;
  c.drive = 24.0f;
  c.bias = 0.3f;
  c.in = sine_lanes(16, kFrames, 1000.0, kSr, 0.8);
  ModuleRig rig = ModuleRig::of<Drive>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = 48000.0f});
  rig.set_inlet(Drive::kIn, c.in);
  rig.set_param(Drive::kModel, const_lanes(16, kFrames, 3.0f));
  rig.set_param(Drive::kDrive, const_lanes(16, kFrames, 24.0f));
  rig.set_param(Drive::kBias, const_lanes(16, kFrames, 0.3f));
  rig.set_param(Drive::kCrush, const_lanes(16, kFrames, 8.0f));
  rig.set_param(Drive::kLevel, const_lanes(16, kFrames, 1.0f));
  const double ns = rig.bench(1.0);
  const double pct = percent_of_one_core(ns);
  std::printf("BENCH drive ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns, pct);
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(pct <= 0.5);
#endif
}
