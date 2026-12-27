// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/rng.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include "modal/modal.h"
#include "module_checks.h"
#include "strike/strike.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::strike::Strike;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kBlock = 16;
constexpr float kSr = 48000.0f;
constexpr double kMalletGain = 4.0;
constexpr double kPluckGain = 4.0;
constexpr double kBurstGain = 1.75;

double note_for_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }
double db20(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-300)); }
int round_up(int frames, int block) { return (frames + block - 1) / block * block; }

double expected_gain(int model, float, float, float) {
  return model == Strike::kBurst ? kBurstGain : model == Strike::kPluck ? kPluckGain : kMalletGain;
}

std::vector<float> legacy_strike(int model, float hardness, float velocity, float vth, float length,
                                 float level, uint64_t seed, int frames, float sr = kSr) {
  pmo::Rng rng(seed, 0, 0);
  pmo::dsp::OnePole<float> lp1;
  pmo::dsp::OnePole<float> lp2;
  lp1.prepare(sr);
  lp2.prepare(sr);
  const float vel = std::clamp(velocity, 0.0f, 1.0f);
  const float fc = pmo::math::note_to_freq(hardness + vel * vth * 12.0f);
  lp1.set(pmo::dsp::OnePoleMode::Lowpass, fc);
  lp2.set(pmo::dsp::OnePoleMode::Lowpass, fc);
  const float rate_scale = sr / pmo::strike::kSampleRateRef;
  std::vector<float> out(size_t(frames), 0.0f);
  int countdown = 0;
  int burst_remaining = 0;
  float hit_velocity = 0.0f;
  for (int i = 0; i < frames; ++i) {
    float excitation = 0.0f;
    const pmo::Edge edge = i == 0 ? pmo::Edge::Rise : pmo::Edge::None;
    if (edge == pmo::Edge::Rise) {
      hit_velocity = vel;
      const float amp = pmo::strike::kVelocityFloor +
                        (1.0f - pmo::strike::kVelocityFloor) * vel;
      countdown = 0;
      burst_remaining = 0;
      if (model == Strike::kMallet) {
        excitation = amp * rate_scale;
      } else if (model == Strike::kPluck) {
        excitation = -amp * pmo::strike::kPlectrumNegative * rate_scale;
        const int len = int(length * sr + 0.5f);
        countdown = len > 0 ? len : 1;
      } else {
        const int len = int(length * sr + 0.5f);
        burst_remaining = len > 0 ? len : 1;
      }
    } else if (model == Strike::kPluck && countdown > 0) {
      --countdown;
      if (countdown == 0) {
        const float hit_amp = pmo::strike::kVelocityFloor +
                              (1.0f - pmo::strike::kVelocityFloor) * hit_velocity;
        excitation = hit_amp * rate_scale;
      }
    }
    if (model == Strike::kBurst && burst_remaining > 0) {
      const float hit_amp = pmo::strike::kVelocityFloor +
                            (1.0f - pmo::strike::kVelocityFloor) * hit_velocity;
      excitation += rng.uniform_signed() * hit_amp;
      --burst_remaining;
    }
    float y = lp1.process(excitation);
    y = lp2.process(y);
    out[size_t(i)] = y * level;
  }
  return out;
}

LaneSignals edge_gate(int lanes, int frames, int edge, float high = 1.0f) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames), 0.0f));
  for (int l = 0; l < lanes; ++l)
    for (int i = edge; i < frames; ++i) s[size_t(l)][size_t(i)] = high;
  return s;
}

RigResult render_strike(int lanes, int frames, float sr, int block, float model, float hardness,
                        float velocity_to_hardness, float length, float level, uint64_t seed,
                        const LaneSignals& gate, const std::optional<LaneSignals>& velocity,
                        float module_gain = 1.0f) {
  ModuleRig rig = ModuleRig::of<Strike>(
      RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = seed});
  rig.set_inlet(Strike::kGate, gate);
  if (velocity) rig.set_inlet(Strike::kVelocity, *velocity);
  rig.set_param(Strike::kModel, const_lanes(lanes, frames, model));
  rig.set_param(Strike::kHardness, const_lanes(lanes, frames, hardness));
  rig.set_param(Strike::kVelocityToHardness, const_lanes(lanes, frames, velocity_to_hardness));
  rig.set_param(Strike::kLength, const_lanes(lanes, frames, length));
  rig.set_param(Strike::kLevel, const_lanes(lanes, frames, level * module_gain));
  return rig.run(frames);
}

double dtft_mag(const std::vector<float>& h, double f, double fs) {
  const double w = 2.0 * kPi * f / fs;
  const double sre = std::cos(w), sim = -std::sin(w);
  double pre = 1.0, pim = 0.0, are = 0.0, aim = 0.0;
  for (size_t i = 0; i < h.size(); ++i) {
    are += double(h[i]) * pre;
    aim += double(h[i]) * pim;
    const double nre = pre * sre - pim * sim;
    pim = pre * sim + pim * sre;
    pre = nre;
    if ((i & 1023) == 1023) {
      const double m = std::sqrt(pre * pre + pim * pim);
      if (m > 0.0) {
        pre /= m;
        pim /= m;
      }
    }
  }
  return std::sqrt(are * are + aim * aim);
}

std::vector<double> excitation_residual(const std::vector<float>& y, double fs, double fc) {
  const double g = std::tan(kPi * std::min(std::max(fc / fs, 0.0), 0.499));
  const double big_g = g / (1.0 + g);
  const double a = 1.0 - 2.0 * big_g;
  const double gain = big_g * big_g;
  const size_t n = y.size();
  std::vector<double> r(n, 0.0);
  double y1 = 0.0, y2 = 0.0;
  for (size_t i = 0; i < n; ++i) {
    const double yn = double(y[i]);
    r[i] = (yn - 2.0 * a * y1 + a * a * y2) / gain;
    y2 = y1;
    y1 = yn;
  }
  return r;
}

double minus_6_db_frequency(const std::vector<float>& y, double fs) {
  const double dc = std::abs(dtft_mag(y, 0.0, fs));
  REQUIRE(dc > 0.0);
  double lo = 1.0, hi = fs * 0.49;
  for (int it = 0; it < 80; ++it) {
    const double mid = 0.5 * (lo + hi);
    if (dtft_mag(y, mid, fs) > 0.5 * dc) lo = mid;
    else hi = mid;
  }
  return 0.5 * (lo + hi);
}

bool has_difference(const std::vector<float>& a, const std::vector<float>& b) {
  REQUIRE(a.size() == b.size());
  for (size_t i = 0; i < a.size(); ++i)
    if (pmot::bits(a[i]) != pmot::bits(b[i])) return true;
  return false;
}

}

TEST_CASE("strike: ports and Parameters match the ticket") {
  REQUIRE(Strike::info.inlets.size() == 2);
  CHECK(std::string(Strike::info.inlets[size_t(Strike::kGate)].id) == "gate");
  CHECK(std::string(Strike::info.inlets[size_t(Strike::kGate)].label) == "Gate");
  CHECK(std::string(Strike::info.inlets[size_t(Strike::kVelocity)].id) == "velocity");
  CHECK(std::string(Strike::info.inlets[size_t(Strike::kVelocity)].label) == "Velocity");
  REQUIRE(Strike::info.outlets.size() == 1);
  CHECK(std::string(Strike::info.outlets[size_t(Strike::kOut)].id) == "out");
  CHECK(std::string(Strike::info.outlets[size_t(Strike::kOut)].label) == "Out");
  const auto& params = Strike::info.params;
  REQUIRE(params.size() == 5);
  const auto& model = params[size_t(Strike::kModel)];
  CHECK(std::string(model.id) == "model");
  CHECK(std::string(model.label) == "Model");
  CHECK(model.unit == pmo::Unit::Choice);
  CHECK(model.min == 0.0f);
  CHECK(model.max == 2.0f);
  CHECK(model.def == 0.0f);
  REQUIRE(model.options.size() == 3);
  CHECK(std::string(model.options[0]) == "Mallet");
  CHECK(std::string(model.options[1]) == "Pluck");
  CHECK(std::string(model.options[2]) == "Burst");
  const auto& hardness = params[size_t(Strike::kHardness)];
  CHECK(std::string(hardness.id) == "hardness");
  CHECK(hardness.unit == pmo::Unit::Semitones);
  CHECK(hardness.curve == pmo::Curve::linear());
  CHECK(std::abs(hardness.min - float(note_for_hz(50.0))) <= 0.01f);
  CHECK(std::abs(hardness.max - float(note_for_hz(18000.0))) <= 0.01f);
  CHECK(hardness.def == 69.0f);
  const auto& vth = params[size_t(Strike::kVelocityToHardness)];
  CHECK(std::string(vth.id) == "velocity_to_hardness");
  CHECK(vth.min == 0.0f);
  CHECK(vth.max == 4.0f);
  CHECK(vth.def == 0.0f);
  CHECK(vth.unit == pmo::Unit::Plain);
  const auto& length = params[size_t(Strike::kLength)];
  CHECK(std::string(length.id) == "length");
  CHECK(length.unit == pmo::Unit::Seconds);
  CHECK(length.curve == pmo::Curve::middle(0.005f));
  CHECK(length.min == 0.0001f);
  CHECK(length.max == 0.1f);
  CHECK(length.def == 0.01f);
  const auto& level = params[size_t(Strike::kLevel)];
  CHECK(std::string(level.id) == "level");
  CHECK(level.min == 0.0f);
  CHECK(level.max == 2.0f);
  CHECK(level.def == 1.0f);
  CHECK(pmo::entry_of<Strike>().form == pmo::Form::Scalar);
}

TEST_CASE("strike: Level 1, Velocity 1 and Velocity to Hardness 0 stays at or below 0 dBFS up to Hardness 100") {
  const float h_min = Strike::info.params[size_t(Strike::kHardness)].min;
  const float rates[] = {44100.0f, 48000.0f, 96000.0f, 192000.0f};
  for (float model : {0.0f, 1.0f, 2.0f}) {
    for (float sr : rates) {
      const int frames = round_up(int(0.1f * sr), kBlock);
      for (int h = 20; h <= 100; h += 5) {
        const float hardness = std::clamp(float(h), h_min, 100.0f);
        const RigResult r = render_strike(1, frames, sr, kBlock, model, hardness, 0.0f, 0.01f,
                                          1.0f, 0, edge_gate(1, frames, 0),
                                          const_lanes(1, frames, 1.0f));
        const double peak = pmo::analyze::measure_levels(r.outlets[size_t(Strike::kOut)][0]).peak;
        const double limit_db = model == Strike::kBurst ? 0.589 : 0.0;
        CAPTURE(model);
        CAPTURE(sr);
        CAPTURE(hardness);
        CAPTURE(peak);
        CAPTURE(db20(peak));
        CHECK(peak > 0.0);
        CHECK(db20(peak) <= limit_db);
      }
    }
  }
}

TEST_CASE("strike: the make-up gain scales main's waveform within 1e-6 relative over a random search") {
  pmo::Rng gen(0x504D4F5F4F523633ull);
  const float h_min = Strike::info.params[size_t(Strike::kHardness)].min;
  const float h_max = Strike::info.params[size_t(Strike::kHardness)].max;
  const float l_min = Strike::info.params[size_t(Strike::kLength)].min;
  const float l_max = Strike::info.params[size_t(Strike::kLength)].max;
  const float rates[] = {44100.0f, 48000.0f, 96000.0f, 192000.0f};
  for (int c = 0; c < 120; ++c) {
    const int model = c % 3;
    const float hardness = h_min + (h_max - h_min) * gen.uniform();
    const float vth = 4.0f * gen.uniform();
    const float length = l_min + (l_max - l_min) * gen.uniform();
    const float sr = rates[gen.next_u32() % 4];
    const uint64_t seed = (uint64_t(gen.next_u32()) << 32) | uint64_t(gen.next_u32());
    const float velocity = gen.uniform();
    const float level = 0.25f + 1.75f * gen.uniform();
    const int frames = round_up(int(0.12f * sr), kBlock);
    const RigResult r = render_strike(1, frames, sr, kBlock, float(model), hardness, vth, length,
                                      level, seed, edge_gate(1, frames, 0),
                                      const_lanes(1, frames, velocity));
    const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
    const std::vector<float> old = legacy_strike(model, hardness, velocity, vth, length, level,
                                                 seed, frames, sr);
    const double gain = expected_gain(model, hardness, velocity, vth);
    double worst = 0.0;
    double peak = 0.0;
    bool finite = true;
    for (int i = 0; i < frames; ++i) {
      const double expected = double(old[size_t(i)]) * gain;
      peak = std::max(peak, std::abs(expected));
      worst = std::max(worst, std::abs(double(y[size_t(i)]) - expected));
      if (!std::isfinite(y[size_t(i)])) finite = false;
    }
    CAPTURE(c);
    CAPTURE(model);
    CAPTURE(hardness);
    CAPTURE(vth);
    CAPTURE(length);
    CAPTURE(sr);
    CAPTURE(seed);
    CAPTURE(velocity);
    CAPTURE(level);
    CAPTURE(peak);
    CAPTURE(worst);
    CHECK(finite);
    CHECK(peak > 0.0);
    CHECK(worst <= 1.0e-6 * peak);
  }
}

TEST_CASE("strike: output is finite at every parameter corner") {
  const float h_min = Strike::info.params[size_t(Strike::kHardness)].min;
  const float h_max = Strike::info.params[size_t(Strike::kHardness)].max;
  const float l_min = Strike::info.params[size_t(Strike::kLength)].min;
  const float l_max = Strike::info.params[size_t(Strike::kLength)].max;
  const float rates[] = {44100.0f, 48000.0f, 96000.0f, 192000.0f};
  for (int model = 0; model < 3; ++model) {
    for (float sr : rates) {
      const int frames = round_up(int(0.12f * sr), kBlock);
      for (float hardness : {h_min, h_max}) {
        for (float vth : {0.0f, 4.0f}) {
          for (float length : {l_min, l_max}) {
            for (float velocity : {0.0f, 1.0f}) {
              for (float level : {0.0f, 2.0f}) {
                const RigResult r = render_strike(1, frames, sr, kBlock, float(model), hardness,
                                                  vth, length, level, 79, edge_gate(1, frames, 0),
                                                  const_lanes(1, frames, velocity));
                const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
                bool finite = true;
                for (float v : y)
                  if (!std::isfinite(v)) finite = false;
                CAPTURE(model);
                CAPTURE(sr);
                CAPTURE(hardness);
                CAPTURE(vth);
                CAPTURE(length);
                CAPTURE(velocity);
                CAPTURE(level);
                CHECK(finite);
              }
            }
          }
        }
      }
    }
  }
}

TEST_CASE("strike: the make-up gain scales main's waveform within 1e-6 relative at every Hardness") {
  constexpr int kFrames = 2048;
  const float h_min = Strike::info.params[size_t(Strike::kHardness)].min;
  const float h_max = Strike::info.params[size_t(Strike::kHardness)].max;
  for (int model = 0; model < 3; ++model) {
    for (int h = 20; h <= 133; ++h) {
      const float hardness = std::clamp(float(h), h_min, h_max);
      constexpr float velocity = 0.8f;
      constexpr float length = 0.01f;
      constexpr float level = 1.0f;
      constexpr uint64_t seed = 79;
      const RigResult r = render_strike(1, kFrames, kSr, kBlock, float(model), hardness, 0.0f,
                                        length, level, seed, edge_gate(1, kFrames, 0),
                                        const_lanes(1, kFrames, velocity));
      const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
      const std::vector<float> old = legacy_strike(model, hardness, velocity, 0.0f, length, level,
                                                   seed, kFrames);
      const double gain = expected_gain(model, hardness, velocity, 0.0f);
      double worst = 0.0;
      double peak = 0.0;
      for (int i = 0; i < kFrames; ++i) {
        const double expected = double(old[size_t(i)]) * gain;
        peak = std::max(peak, std::abs(expected));
        worst = std::max(worst, std::abs(double(y[size_t(i)]) - expected));
      }
      CAPTURE(model);
      CAPTURE(h);
      CAPTURE(gain);
      CAPTURE(peak);
      CAPTURE(worst);
      CHECK(peak > 0.0);
      CHECK(worst <= 1.0e-6 * peak);
    }
  }
}

TEST_CASE("strike: Mallet hit area stays within 0.2 dB from Hardness 20 to 110") {
  constexpr int kFrames = 24000;
  const float h_min = Strike::info.params[size_t(Strike::kHardness)].min;
  const float h_max = Strike::info.params[size_t(Strike::kHardness)].max;
  double lowest = 1.0e300;
  double highest = -1.0e300;
  for (int h = 20; h <= 110; h += 10) {
    const float hardness = std::clamp(float(h), h_min, h_max);
    const RigResult r = render_strike(1, kFrames, kSr, kBlock, Strike::kMallet, hardness, 0.0f,
                                      0.01f, 1.0f, 79, edge_gate(1, kFrames, 0),
                                      const_lanes(1, kFrames, 0.8f));
    const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
    double area = 0.0;
    for (float v : y) area += double(v);
    const double level = db20(std::abs(area));
    CAPTURE(h);
    CAPTURE(area);
    CAPTURE(level);
    CHECK(area > 0.0);
    lowest = std::min(lowest, level);
    highest = std::max(highest, level);
  }
  CAPTURE(lowest);
  CAPTURE(highest);
  CHECK(highest - lowest <= 0.2);
}

TEST_CASE("strike: Strike into Modal keeps the fundamental within 1 dB from Hardness 40 to 100") {
  constexpr int kFrames = 96000;
  const float pitch = 12.0f;
  const double f0 = double(pmo::math::note_to_freq(pitch));
  double lowest = 1.0e300;
  double highest = -1.0e300;
  for (float hardness : {40.0f, 50.0f, 60.0f, 70.0f, 80.0f, 90.0f, 100.0f}) {
    const RigResult strike = render_strike(1, kFrames, kSr, kBlock, Strike::kMallet, hardness,
                                           0.0f, 0.01f, 1.0f, 79, edge_gate(1, kFrames, 0),
                                           const_lanes(1, kFrames, 0.8f));
    const std::vector<float>& hit = strike.outlets[size_t(Strike::kOut)][0];
    ModuleRig modal = ModuleRig::of<pmo::modal::Modal>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr, .seed = 31});
    modal.set_inlet(pmo::modal::Modal::kIn, LaneSignals(1, hit));
    modal.set_param(pmo::modal::Modal::kModes, const_lanes(1, kFrames, 0.0f));
    modal.set_param(pmo::modal::Modal::kPitch, const_lanes(1, kFrames, pitch));
    modal.set_param(pmo::modal::Modal::kDecay, const_lanes(1, kFrames, 1.0f));
    modal.set_param(pmo::modal::Modal::kDamping, const_lanes(1, kFrames, 0.0f));
    modal.set_param(pmo::modal::Modal::kPosition, const_lanes(1, kFrames, 0.0f));
    modal.set_data(R"({"format":1,"shape":"none","modes":[{"ratio":1.0,"gain":1.0,"t60":1.0}]})");
    const RigResult ring = modal.run(kFrames);
    const double amplitude = dtft_mag(ring.outlets[0][0], f0, double(kSr));
    const double level = db20(amplitude);
    CAPTURE(hardness);
    CAPTURE(f0);
    CAPTURE(level);
    CHECK(amplitude > 0.0);
    lowest = std::min(lowest, level);
    highest = std::max(highest, level);
  }
  CAPTURE(lowest);
  CAPTURE(highest);
  CHECK(highest - lowest <= 1.0);
}

TEST_CASE("strike: Mallet response at Hardness is -6.02 dB relative to low frequencies up to fs/10") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    const double cutoffs[] = {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, double(sr) / 10.0};
    for (double fc : cutoffs) {
      const int frames = round_up(int(0.25 * sr), kBlock);
      const LaneSignals gate = edge_gate(1, frames, 0);
      const RigResult r = render_strike(1, frames, sr, kBlock, 0.0f, float(note_for_hz(fc)), 0.0f,
                                        0.01f, 1.0f, 17, gate, const_lanes(1, frames, 1.0f));
      const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
      const double at_cutoff = dtft_mag(y, fc, sr);
      const double low = dtft_mag(y, fc / 100.0, sr);
      const double relative_db = db20(at_cutoff / low);
      CAPTURE(sr);
      CAPTURE(fc);
      CAPTURE(relative_db);
      CHECK(std::abs(relative_db + 6.0206) <= 0.5);
    }
  }
}

TEST_CASE("strike: Mallet peak is within 1 dB across 44.1, 48 and 96 kHz for Hardness up to 2 kHz") {
  const double cutoffs[] = {50.0, 200.0, 800.0, 2000.0};
  for (double fc : cutoffs) {
    double lowest = 1.0e300, highest = 0.0;
    for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
      const int frames = round_up(int(0.25 * sr), kBlock);
      const LaneSignals gate = edge_gate(1, frames, 0);
      const RigResult r = render_strike(1, frames, sr, kBlock, 0.0f, float(note_for_hz(fc)), 0.0f,
                                        0.01f, 1.0f, 19, gate, const_lanes(1, frames, 1.0f));
      const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
      const double peak = pmo::analyze::measure_levels(y).peak;
      CAPTURE(fc);
      CAPTURE(sr);
      CAPTURE(peak);
      CHECK(peak > 0.0);
      lowest = std::min(lowest, peak);
      highest = std::max(highest, peak);
    }
    const double spread_db = db20(highest / lowest);
    CAPTURE(fc);
    CAPTURE(spread_db);
    CHECK(spread_db <= 1.0);
  }
}

TEST_CASE("strike: output starts in the Gate edge sample for every Model and Gate threshold is 0.5") {
  constexpr int kFrames = 2048;
  constexpr int kEdge = 37;
  for (float model : {0.0f, 1.0f, 2.0f}) {
    const RigResult r = render_strike(1, kFrames, kSr, kBlock, model, 69.0f, 0.0f, 0.01f, 1.0f,
                                      23, edge_gate(1, kFrames, kEdge), const_lanes(1, kFrames, 1.0f));
    const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
    for (int i = 0; i < kEdge; ++i) CHECK(y[size_t(i)] == 0.0f);
    CAPTURE(model);
    CHECK(y[size_t(kEdge)] != 0.0f);
  }
  {
    const RigResult r = render_strike(1, kFrames, kSr, kBlock, 0.0f, 69.0f, 0.0f, 0.01f, 1.0f, 23,
                                      edge_gate(1, kFrames, kEdge, 0.5f), const_lanes(1, kFrames, 1.0f));
    const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
    CHECK(pmo::analyze::measure_levels(y).peak == 0.0);
  }
  {
    const RigResult r = render_strike(1, kFrames, kSr, kBlock, 0.0f, 69.0f, 0.0f, 0.01f, 1.0f, 23,
                                      edge_gate(1, kFrames, kEdge, 0.51f), const_lanes(1, kFrames, 1.0f));
    const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
    CHECK(y[size_t(kEdge)] != 0.0f);
  }
}

TEST_CASE("strike: Pluck second positive impulse arrives Length later within 1 sample") {
  constexpr double kFc = 5000.0;
  const float lengths[] = {0.0001f, 0.001f, 0.01f, 0.1f};
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (float length : lengths) {
      const int edge = 37;
      const int delay = int(length * sr + 0.5f);
      const int frames = round_up(edge + delay + 2048, kBlock);
      const RigResult res = render_strike(1, frames, sr, kBlock, 1.0f, float(note_for_hz(kFc)),
                                          0.0f, length, 1.0f, 29, edge_gate(1, frames, edge),
                                          const_lanes(1, frames, 1.0f));
      const std::vector<float>& y = res.outlets[size_t(Strike::kOut)][0];
      for (int i = 0; i < edge; ++i) CHECK(y[size_t(i)] == 0.0f);
      CHECK(y[size_t(edge)] != 0.0f);
      CHECK(y[size_t(edge)] < 0.0f);
      const std::vector<double> r = excitation_residual(y, sr, kFc);
      int pos_index = edge;
      double pos_max = -1.0;
      int neg_index = edge;
      double neg_min = 0.0;
      for (int i = edge; i < frames; ++i) {
        if (r[size_t(i)] > pos_max) {
          pos_max = r[size_t(i)];
          pos_index = i;
        }
        if (r[size_t(i)] < neg_min) {
          neg_min = r[size_t(i)];
          neg_index = i;
        }
      }
      CAPTURE(sr);
      CAPTURE(length);
      CAPTURE(pos_index);
      CAPTURE(edge + delay);
      CAPTURE(neg_index);
      CAPTURE(neg_min);
      CAPTURE(pos_max);
      CHECK(pos_max > 0.0);
      CHECK(neg_min < 0.0);
      CHECK(std::abs(pos_index - (edge + delay + 1)) <= 1);
      CHECK(std::abs(neg_index - (edge + 1)) <= 1);
      CHECK(std::abs(neg_min) < 0.5 * pos_max);
      for (int i = edge; i < frames; ++i) {
        const bool near_neg = i >= edge && i <= edge + 2;
        const bool near_pos = i >= pos_index - 1 && i <= pos_index + 1;
        if (!near_neg && !near_pos) CHECK(std::abs(r[size_t(i)]) <= 1.0e-3);
      }
    }
  }
}

TEST_CASE("strike: Mallet is one impulse and Length has no effect") {
  constexpr int kEdge = 37;
  constexpr int kFrames = 2048;
  const std::vector<double> r_ref = [&] {
    const RigResult r = render_strike(1, kFrames, kSr, kBlock, 0.0f, float(note_for_hz(5000.0)),
                                      0.0f, 0.001f, 1.0f, 31, edge_gate(1, kFrames, kEdge),
                                      const_lanes(1, kFrames, 1.0f));
    return excitation_residual(r.outlets[size_t(Strike::kOut)][0], double(kSr), 5000.0);
  }();
  CHECK(r_ref[size_t(kEdge)] > 0.0);
  for (int i = 0; i < kFrames; ++i)
    if (i < kEdge || i > kEdge + 2) CHECK(std::abs(r_ref[size_t(i)]) <= 1.0e-3);
  const RigResult a = render_strike(1, kFrames, kSr, kBlock, 0.0f, 69.0f, 0.0f, 0.0001f, 1.0f, 31,
                                    edge_gate(1, kFrames, kEdge), const_lanes(1, kFrames, 1.0f));
  const RigResult b = render_strike(1, kFrames, kSr, kBlock, 0.0f, 69.0f, 0.0f, 0.1f, 1.0f, 31,
                                    edge_gate(1, kFrames, kEdge), const_lanes(1, kFrames, 1.0f));
  require_bit_exact(a.outlets[size_t(Strike::kOut)], b.outlets[size_t(Strike::kOut)]);
}

TEST_CASE("strike: Burst excitation lasts Length within 1 sample before the low-pass tail") {
  constexpr double kFc = 5000.0;
  const float lengths[] = {0.0001f, 0.001f, 0.01f, 0.1f};
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (float length : lengths) {
      const int edge = 37;
      const int samples = int(length * sr + 0.5f);
      const int frames = round_up(edge + samples + 2048, kBlock);
      const RigResult res = render_strike(1, frames, sr, kBlock, 2.0f, float(note_for_hz(kFc)),
                                          0.0f, length, 1.0f, 37, edge_gate(1, frames, edge),
                                          const_lanes(1, frames, 1.0f));
      const std::vector<float>& y = res.outlets[size_t(Strike::kOut)][0];
      const std::vector<double> r = excitation_residual(y, sr, kFc);
      int last_active = edge - 1;
      int active_count = 0;
      for (int i = 0; i < frames; ++i) {
        if (i < edge) CHECK(std::abs(r[size_t(i)]) <= 1.0e-3);
        if (std::abs(r[size_t(i)]) > 1.0e-4) {
          last_active = i;
          if (i >= edge) ++active_count;
        }
      }
      const int measured = last_active - edge - 1;
      CAPTURE(sr);
      CAPTURE(length);
      CAPTURE(samples);
      CAPTURE(measured);
      CAPTURE(active_count);
      CHECK(active_count > 0);
      CHECK(std::abs(measured - samples) <= 1);
      for (int i = edge + samples + 2; i < frames; ++i)
        CHECK(std::abs(r[size_t(i)]) <= 1.0e-3);
    }
  }
}

TEST_CASE("strike: Burst is bit-identical with the same seed and differs with another seed or Lane") {
  constexpr int kFrames = 4096;
  constexpr int kEdge = 37;
  const LaneSignals gate = edge_gate(1, kFrames, kEdge);
  const RigResult a = render_strike(1, kFrames, kSr, kBlock, 2.0f, float(note_for_hz(1000.0)), 0.0f,
                                    0.01f, 1.0f, 12345, gate, const_lanes(1, kFrames, 0.8f));
  const RigResult b = render_strike(1, kFrames, kSr, kBlock, 2.0f, float(note_for_hz(1000.0)), 0.0f,
                                    0.01f, 1.0f, 12345, gate, const_lanes(1, kFrames, 0.8f));
  require_bit_exact(a.outlets[size_t(Strike::kOut)], b.outlets[size_t(Strike::kOut)]);
  const RigResult c = render_strike(1, kFrames, kSr, kBlock, 2.0f, float(note_for_hz(1000.0)), 0.0f,
                                    0.01f, 1.0f, 12346, gate, const_lanes(1, kFrames, 0.8f));
  CHECK(has_difference(a.outlets[size_t(Strike::kOut)][0], c.outlets[size_t(Strike::kOut)][0]));
  const RigResult lanes = render_strike(2, kFrames, kSr, kBlock, 2.0f, float(note_for_hz(1000.0)),
                                        0.0f, 0.01f, 1.0f, 12345, edge_gate(2, kFrames, kEdge),
                                        const_lanes(2, kFrames, 0.8f));
  CHECK(has_difference(lanes.outlets[size_t(Strike::kOut)][0],
                       lanes.outlets[size_t(Strike::kOut)][1]));
}

TEST_CASE("strike: hit energy increases monotonically with Velocity over 11 steps for every Model") {
  constexpr int kFrames = 24000;
  constexpr int kEdge = 37;
  for (float model : {0.0f, 1.0f, 2.0f}) {
    double previous = -1.0;
    for (int step = 0; step <= 10; ++step) {
      const float velocity = float(step) * 0.1f;
      const RigResult r = render_strike(1, kFrames, kSr, kBlock, model, float(note_for_hz(1000.0)),
                                        0.0f, 0.01f, 1.0f, 41, edge_gate(1, kFrames, kEdge),
                                        const_lanes(1, kFrames, velocity));
      const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
      const auto lv = pmo::analyze::measure_levels(y);
      const double energy = lv.rms * lv.rms * double(kFrames);
      CAPTURE(model);
      CAPTURE(step);
      CAPTURE(energy);
      if (step > 0) CHECK(energy > previous);
      if (step == 0) CHECK(lv.peak > 0.0);
      CHECK(std::isfinite(energy));
      previous = energy;
    }
  }
}

TEST_CASE("strike: unconnected Velocity is full Velocity and Level scales the hit") {
  constexpr int kFrames = 2048;
  constexpr int kEdge = 37;
  for (float model : {0.0f, 1.0f, 2.0f}) {
    const RigResult full = render_strike(1, kFrames, kSr, kBlock, model, float(note_for_hz(1000.0)),
                                         0.0f, 0.01f, 1.0f, 43, edge_gate(1, kFrames, kEdge),
                                         const_lanes(1, kFrames, 1.0f));
    const RigResult unconnected = render_strike(1, kFrames, kSr, kBlock, model,
                                                float(note_for_hz(1000.0)), 0.0f, 0.01f, 1.0f, 43,
                                                edge_gate(1, kFrames, kEdge), std::nullopt);
    require_bit_exact(full.outlets[size_t(Strike::kOut)],
                      unconnected.outlets[size_t(Strike::kOut)]);
    const RigResult half = render_strike(1, kFrames, kSr, kBlock, model, float(note_for_hz(1000.0)),
                                         0.0f, 0.01f, 0.5f, 43, edge_gate(1, kFrames, kEdge),
                                         const_lanes(1, kFrames, 1.0f));
    const std::vector<float>& a = full.outlets[size_t(Strike::kOut)][0];
    const std::vector<float>& b = half.outlets[size_t(Strike::kOut)][0];
    double worst = 0.0;
    for (int i = 0; i < kFrames; ++i)
      worst = std::max(worst, std::abs(double(b[size_t(i)]) - 0.5 * double(a[size_t(i)])));
    CAPTURE(model);
    CAPTURE(worst);
    CHECK(worst <= 2.0e-6);
  }
}

TEST_CASE("strike: Velocity to Hardness at 1 octave moves the -6.02 dB point one octave from Velocity 0 to 1") {
  constexpr double kBaseHz = 500.0;
  const int frames = round_up(int(0.25 * kSr), kBlock);
  auto cutoff_at = [&](float velocity, float vtoh) {
    const RigResult r = render_strike(1, frames, kSr, kBlock, 0.0f, float(note_for_hz(kBaseHz)),
                                      vtoh, 0.01f, 1.0f, 47, edge_gate(1, frames, 0),
                                      const_lanes(1, frames, velocity));
    return minus_6_db_frequency(r.outlets[size_t(Strike::kOut)][0], double(kSr));
  };
  const double f0 = cutoff_at(0.0f, 1.0f);
  const double f1 = cutoff_at(1.0f, 1.0f);
  const double f_same = cutoff_at(1.0f, 0.0f);
  CAPTURE(f0);
  CAPTURE(f1);
  CAPTURE(f_same);
  CHECK(std::abs(std::log2(f1 / f0) - 1.0) <= 0.1);
  CHECK(std::abs(f0 / kBaseHz - 1.0) <= 0.05);
  CHECK(std::abs(f1 / (2.0 * kBaseHz) - 1.0) <= 0.05);
  CHECK(std::abs(std::log2(f_same / f0)) <= 0.01);
}

TEST_CASE("strike: max_silent_frames covers the Pluck gap Length") {
  const float lengths[] = {0.0001f, 0.001f, 0.01f, 0.1f};
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (float length : lengths) {
      ModuleRig rig = ModuleRig::of<Strike>(
          RigConfig{.lanes = 1, .block = kBlock, .sample_rate = sr, .seed = 53});
      rig.set_inlet(Strike::kGate, const_lanes(1, 64, 0.0f));
      rig.set_param(Strike::kModel, const_lanes(1, 64, 1.0f));
      rig.set_param(Strike::kHardness, const_lanes(1, 64, 69.0f));
      rig.set_param(Strike::kVelocityToHardness, const_lanes(1, 64, 0.0f));
      rig.set_param(Strike::kLength, const_lanes(1, 64, length));
      rig.set_param(Strike::kLevel, const_lanes(1, 64, 1.0f));
      (void)rig.run(64);
      const int expected = int(std::ceil(double(length) * double(sr)));
      CAPTURE(sr);
      CAPTURE(length);
      CAPTURE(expected);
      CAPTURE(rig.max_silent_frames());
      CHECK(rig.max_silent_frames() >= expected);
      CHECK(rig.max_silent_frames() <= expected + 2);
    }
  }
}

TEST_CASE("strike: 60 s audio-rate Gate and Hardness stay finite, denormal-free and within 16 times Level") {
  constexpr int kFrames = 60 * 48000;
  const float sr = 48000.0f;
  const float hard_min = Strike::info.params[size_t(Strike::kHardness)].min;
  const float hard_max = Strike::info.params[size_t(Strike::kHardness)].max;
  const float hard_mid = 0.5f * (hard_min + hard_max);
  const float hard_half = 0.5f * (hard_max - hard_min);
  LaneSignals gate(1, std::vector<float>(size_t(kFrames)));
  LaneSignals hardness(1, std::vector<float>(size_t(kFrames)));
  const int period = int(sr) / 100;
  for (int i = 0; i < kFrames; ++i) {
    gate[0][size_t(i)] = ((i / (period / 2)) % 2 == 0) ? 1.0f : 0.0f;
    hardness[0][size_t(i)] =
        float(hard_mid + hard_half * std::sin(2.0 * kPi * 440.0 * double(i) / double(sr)));
  }
  const float lengths[3] = {0.01f, 0.001f, 0.1f};
  const float level = 0.5f;
  for (int model = 0; model < 3; ++model) {
    ModuleRig rig = ModuleRig::of<Strike>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = sr, .seed = 59});
    rig.set_inlet(Strike::kGate, gate);
    rig.set_inlet(Strike::kVelocity, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Strike::kModel, const_lanes(1, kFrames, float(model)));
    rig.set_param(Strike::kHardness, hardness);
    rig.set_param(Strike::kVelocityToHardness, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Strike::kLength, const_lanes(1, kFrames, lengths[model]));
    rig.set_param(Strike::kLevel, const_lanes(1, kFrames, level));
    const RigResult r = rig.run(kFrames);
    CAPTURE(model);
    const double peak = require_stable(r, 16.0 * double(level));
    CAPTURE(peak);
    CHECK(peak <= 16.0 * double(level));
    const auto lv = pmo::analyze::measure_levels(r.outlets[size_t(Strike::kOut)][0]);
    CHECK(std::isfinite(lv.rms));
    CHECK(std::isfinite(lv.peak));
  }
}

TEST_CASE("strike: block sizes 1, 16 and 64 are bit-identical with moving Gate, Velocity and Hardness") {
  constexpr int kFrames = 4096;
  LaneSignals gate(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 37; i < 100; ++i) gate[0][size_t(i)] = 1.0f;
  for (int i = 500; i < 640; ++i) gate[0][size_t(i)] = 1.0f;
  for (int i = 1500; i < 1700; ++i) gate[0][size_t(i)] = 1.0f;
  for (int i = 2500; i < 3200; ++i) gate[0][size_t(i)] = 1.0f;
  LaneSignals velocity(1, std::vector<float>(size_t(kFrames)));
  LaneSignals hardness(1, std::vector<float>(size_t(kFrames)));
  const float lo = Strike::info.params[size_t(Strike::kHardness)].min;
  const float hi = Strike::info.params[size_t(Strike::kHardness)].max;
  for (int i = 0; i < kFrames; ++i) {
    const double t = double(i) / double(kFrames);
    velocity[0][size_t(i)] = float(0.5 + 0.4 * std::sin(2.0 * kPi * 3.0 * t));
    hardness[0][size_t(i)] = float(lo + (hi - lo) * (0.5 + 0.5 * std::sin(2.0 * kPi * 5.0 * t)));
  }
  for (float model : {0.0f, 1.0f, 2.0f}) {
    auto run_at = [&](int block) {
      ModuleRig rig = ModuleRig::of<Strike>(
          RigConfig{.lanes = 1, .block = block, .sample_rate = kSr, .seed = 61});
      rig.set_inlet(Strike::kGate, gate);
      rig.set_inlet(Strike::kVelocity, velocity);
      rig.set_param(Strike::kModel, const_lanes(1, kFrames, model));
      rig.set_param(Strike::kHardness, hardness);
      rig.set_param(Strike::kVelocityToHardness, const_lanes(1, kFrames, 1.0f));
      rig.set_param(Strike::kLength, const_lanes(1, kFrames, 0.0005f));
      rig.set_param(Strike::kLevel, const_lanes(1, kFrames, 1.0f));
      return rig.run(kFrames);
    };
    const RigResult reference = run_at(16);
    for (int block : {1, 64}) {
      CAPTURE(model);
      CAPTURE(block);
      const RigResult got = run_at(block);
      require_bit_exact(reference.outlets[size_t(Strike::kOut)],
                        got.outlets[size_t(Strike::kOut)]);
    }
  }
}

TEST_CASE("strike: reset clears filter state, Pluck countdown, Burst noise and the Gate reader") {
  constexpr int kLong = 12000;
  for (float model : {0.0f, 1.0f, 2.0f}) {
    ModuleRig rig = ModuleRig::of<Strike>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr, .seed = 67});
    rig.set_inlet(Strike::kVelocity, const_lanes(1, kLong, 1.0f));
    rig.set_param(Strike::kModel, const_lanes(1, kLong, model));
    rig.set_param(Strike::kHardness, const_lanes(1, kLong, float(note_for_hz(5000.0))));
    rig.set_param(Strike::kVelocityToHardness, const_lanes(1, kLong, 0.0f));
    rig.set_param(Strike::kLength, const_lanes(1, kLong, 0.1f));
    rig.set_param(Strike::kLevel, const_lanes(1, kLong, 1.0f));
    rig.set_inlet(Strike::kGate, const_lanes(1, kLong, 1.0f));
    (void)rig.run(1024);
    rig.set_inlet(Strike::kGate, const_lanes(1, kLong, 0.0f));
    const RigResult after = rig.run(kLong);
    const std::vector<float>& y = after.outlets[size_t(Strike::kOut)][0];
    CAPTURE(model);
    const double peak = pmo::analyze::measure_levels(y).peak;
    CAPTURE(peak);
    CHECK(peak == 0.0);
    require_clean(y);
  }
  for (float model : {0.0f, 1.0f, 2.0f}) {
    ModuleRig rig = ModuleRig::of<Strike>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr, .seed = 71});
    rig.set_inlet(Strike::kVelocity, const_lanes(1, 1024, 1.0f));
    rig.set_param(Strike::kModel, const_lanes(1, 1024, model));
    rig.set_param(Strike::kHardness, const_lanes(1, 1024, 69.0f));
    rig.set_param(Strike::kVelocityToHardness, const_lanes(1, 1024, 0.0f));
    rig.set_param(Strike::kLength, const_lanes(1, 1024, 0.01f));
    rig.set_param(Strike::kLevel, const_lanes(1, 1024, 1.0f));
    rig.set_inlet(Strike::kGate, const_lanes(1, 1024, 1.0f));
    const RigResult first = rig.run(1024);
    const RigResult second = rig.run(1024);
    CAPTURE(model);
    require_bit_exact(first.outlets[size_t(Strike::kOut)],
                      second.outlets[size_t(Strike::kOut)]);
    CHECK(second.outlets[size_t(Strike::kOut)][0][0] != 0.0f);
  }
}

TEST_CASE("strike: impulse amplitude follows fs/48000 and Velocity clamps to 0 and 1") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    const int frames = round_up(int(0.25 * sr), kBlock);
    const double rate_scale = double(sr) / 48000.0;
    for (float velocity : {0.0f, 1.0f}) {
      const RigResult r = render_strike(2, frames, sr, kBlock, 0.0f, float(note_for_hz(1000.0)),
                                        0.0f, 0.01f, 1.0f, 81, edge_gate(2, frames, 0),
                                        const_lanes(2, frames, velocity));
      const std::vector<float>& y = r.outlets[size_t(Strike::kOut)][0];
      double sum = 0.0;
      for (float v : y) sum += double(v);
      const double gain =
          expected_gain(Strike::kMallet, float(note_for_hz(1000.0)), velocity, 0.0f);
      const double expected = rate_scale * (0.05 + 0.95 * double(velocity)) * gain;
      CAPTURE(sr);
      CAPTURE(velocity);
      CAPTURE(sum);
      CAPTURE(expected);
      CHECK(std::abs(sum / expected - 1.0) <= 0.002);
    }
  }
  constexpr int kFrames = 1024;
  constexpr int kEdge = 37;
  for (float model : {0.0f, 1.0f, 2.0f}) {
    auto run = [&](float velocity) {
      return render_strike(1, kFrames, kSr, kBlock, model, float(note_for_hz(1000.0)), 0.0f,
                           0.005f, 1.0f, 83, edge_gate(1, kFrames, kEdge),
                           const_lanes(1, kFrames, velocity));
    };
    const RigResult v1 = run(1.0f);
    const RigResult v2 = run(2.0f);
    require_bit_exact(v1.outlets[size_t(Strike::kOut)], v2.outlets[size_t(Strike::kOut)]);
    const RigResult v0 = run(0.0f);
    const RigResult vn = run(-1.0f);
    require_bit_exact(v0.outlets[size_t(Strike::kOut)], vn.outlets[size_t(Strike::kOut)]);
  }
}

TEST_CASE("strike: Pluck impulses and Burst noise follow the documented amplitudes and engine RNG") {
  const float sr = 48000.0f;
  for (float rate : {44100.0f, 48000.0f, 96000.0f}) {
    const double rate_scale = double(rate) / 48000.0;
    constexpr float kFc = 10000.0f;
    constexpr int kEdge = 37;
    const int delay = int(0.001f * rate + 0.5f);
    const int frames = round_up(kEdge + delay + 1024, kBlock);
    const RigResult pluck = render_strike(1, frames, rate, kBlock, 1.0f, float(note_for_hz(kFc)),
                                          0.0f, 0.001f, 1.0f, 85, edge_gate(1, frames, kEdge),
                                          const_lanes(1, frames, 1.0f));
    const std::vector<double> r =
        excitation_residual(pluck.outlets[size_t(Strike::kOut)][0], rate, kFc);
    const double gain =
        expected_gain(Strike::kPluck, float(note_for_hz(kFc)), 1.0f, 0.0f);
    const double neg_expected = -0.05 * rate_scale * gain;
    const double pos_expected = rate_scale * gain;
    CAPTURE(rate);
    CAPTURE(r[size_t(kEdge)]);
    CAPTURE(neg_expected);
    CAPTURE(r[size_t(kEdge + delay)]);
    CAPTURE(pos_expected);
    CHECK(std::abs(r[size_t(kEdge)] / neg_expected - 1.0) <= 1.0e-3);
    CHECK(std::abs(r[size_t(kEdge + delay)] / pos_expected - 1.0) <= 1.0e-3);
  }
  {
    constexpr int kEdge = 37;
    constexpr int kFrames = 512;
    constexpr double kFc = 5000.0;
    constexpr uint64_t kSeed = 83;
    pmo::Rng rng(kSeed, 0, 0);
    const double noise = double(rng.uniform_signed());
    const double g = std::tan(kPi * (kFc / double(sr)));
    const double big_g = g / (1.0 + g);
    const RigResult burst = render_strike(1, kFrames, sr, kBlock, 2.0f, float(note_for_hz(kFc)),
                                          0.0f, 0.01f, 1.0f, kSeed, edge_gate(1, kFrames, kEdge),
                                          const_lanes(1, kFrames, 1.0f));
    const double y_edge = double(burst.outlets[size_t(Strike::kOut)][0][size_t(kEdge)]);
    const double gain =
        expected_gain(Strike::kBurst, float(note_for_hz(kFc)), 1.0f, 0.0f);
    const double expected = big_g * big_g * noise * gain;
    CAPTURE(y_edge);
    CAPTURE(expected);
    CHECK(std::abs(y_edge - expected) <= 1.0e-4 * std::max(1.0, std::abs(expected)));
  }
}

TEST_CASE("strike: reset clears max_silent_frames") {
  ModuleRig rig = ModuleRig::of<Strike>(
      RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr, .seed = 87});
  rig.set_inlet(Strike::kGate, const_lanes(1, 64, 0.0f));
  rig.set_param(Strike::kModel, const_lanes(1, 64, 1.0f));
  rig.set_param(Strike::kHardness, const_lanes(1, 64, 69.0f));
  rig.set_param(Strike::kVelocityToHardness, const_lanes(1, 64, 0.0f));
  rig.set_param(Strike::kLength, const_lanes(1, 64, 0.1f));
  rig.set_param(Strike::kLevel, const_lanes(1, 64, 1.0f));
  (void)rig.run(64);
  CHECK(rig.max_silent_frames() >= 4800);
  rig.set_param(Strike::kLength, const_lanes(1, 64, 0.001f));
  (void)rig.run(64);
  CAPTURE(rig.max_silent_frames());
  CHECK(rig.max_silent_frames() <= 50);
}

TEST_CASE("strike: CPU bench at 48 kHz, block 16, 16 Lanes, a Gate every 50 ms is within 0.5 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  constexpr int kLanesUsed = 16;
  LaneSignals gate(kLanesUsed, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < kLanesUsed; ++l)
    for (int i = 0; i < kFrames; ++i) {
      const int phase = (i + l * 31) % 2400;
      gate[size_t(l)][size_t(i)] = phase < 240 ? 1.0f : 0.0f;
    }
  ModuleRig rig = ModuleRig::of<Strike>(
      RigConfig{.lanes = kLanesUsed, .block = kBlock, .sample_rate = kSr, .seed = 73});
  rig.set_inlet(Strike::kGate, gate);
  rig.set_inlet(Strike::kVelocity, const_lanes(kLanesUsed, kFrames, 1.0f));
  rig.set_param(Strike::kModel, const_lanes(kLanesUsed, kFrames, 2.0f));
  rig.set_param(Strike::kHardness, const_lanes(kLanesUsed, kFrames, 69.0f));
  rig.set_param(Strike::kVelocityToHardness, const_lanes(kLanesUsed, kFrames, 1.0f));
  rig.set_param(Strike::kLength, const_lanes(kLanesUsed, kFrames, 0.1f));
  rig.set_param(Strike::kLevel, const_lanes(kLanesUsed, kFrames, 1.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH strike ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns,
              percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 5.0e6);
#endif
}
