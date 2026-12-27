// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <span>
#include <utility>
#include <vector>

#include "module_checks.h"
#include "freq_shifter/freq_shifter.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::freq_shifter::FreqShifter;
using pmo::freq_shifter::FreqShifterScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr double kPi = 3.141592653589793;

struct Cfg {
  int lanes = 1;
  int frames = 96000;
  float sr = kSr;
  int block = 16;
  float shift = 100.0f;
  float feedback = 0.0f;
  float mix = 1.0f;
  uint64_t seed = 17;
  const LaneSignals* in = nullptr;
  const LaneSignals* shift_sig = nullptr;
  const LaneSignals* feedback_sig = nullptr;
  const LaneSignals* mix_sig = nullptr;
};

template <class M = FreqShifter>
RigResult run_shifter(const Cfg& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sr, .seed = c.seed});
  if (c.in) rig.set_inlet(FreqShifter::kIn, *c.in);
  if (c.shift_sig) rig.set_param(FreqShifter::kShift, *c.shift_sig);
  else rig.set_param(FreqShifter::kShift, const_lanes(c.lanes, c.frames, c.shift));
  if (c.feedback_sig) rig.set_param(FreqShifter::kFeedback, *c.feedback_sig);
  else rig.set_param(FreqShifter::kFeedback, const_lanes(c.lanes, c.frames, c.feedback));
  if (c.mix_sig) rig.set_param(FreqShifter::kMix, *c.mix_sig);
  else rig.set_param(FreqShifter::kMix, const_lanes(c.lanes, c.frames, c.mix));
  return rig.run(c.frames);
}

void fft_inplace(std::vector<double>& re, std::vector<double>& im) {
  const int n = int(re.size());
  for (int i = 1, j = 0; i < n; ++i) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      std::swap(re[size_t(i)], re[size_t(j)]);
      std::swap(im[size_t(i)], im[size_t(j)]);
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    const double ang = -2.0 * kPi / double(len);
    const double wre = std::cos(ang), wim = std::sin(ang);
    for (int i = 0; i < n; i += len) {
      double cre = 1.0, cim = 0.0;
      for (int j = 0; j < len / 2; ++j) {
        const double ure = re[size_t(i + j)], uim = im[size_t(i + j)];
        const double vre = re[size_t(i + j + len / 2)], vim = im[size_t(i + j + len / 2)];
        const double tre = vre * cre - vim * cim, tim = vre * cim + vim * cre;
        re[size_t(i + j)] = ure + tre;
        im[size_t(i + j)] = uim + tim;
        re[size_t(i + j + len / 2)] = ure - tre;
        im[size_t(i + j + len / 2)] = uim - tim;
        const double nre = cre * wre - cim * wim;
        cim = cre * wim + cim * wre;
        cre = nre;
      }
    }
  }
}

struct ShiftMeasure {
  double peak_freq = 0.0;
  double peak_amp = 0.0;
  double image_db = 0.0;
};

ShiftMeasure measure_shifted(double in_freq, double shift, float sr, int outlet) {
  const int frames = int(2.0 * double(sr));
  LaneSignals in = sine_lanes(1, frames, float(in_freq), double(sr), 1.0);
  Cfg c;
  c.frames = frames;
  c.sr = sr;
  c.shift = float(shift);
  c.feedback = 0.0f;
  c.mix = 1.0f;
  c.in = &in;
  const RigResult r = run_shifter(c);
  const std::vector<float>& x = r.outlets[size_t(outlet)][0];
  const int seg_start = int(0.5 * double(sr));
  const int seg_len = sr < 60000.0f ? 65536 : 131072;
  std::vector<double> re(static_cast<size_t>(seg_len)), im(static_cast<size_t>(seg_len), 0.0);
  for (int i = 0; i < seg_len; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(seg_len - 1));
    re[size_t(i)] = double(x[size_t(seg_start + i)]) * w;
  }
  fft_inplace(re, im);
  const double bin_hz = double(sr) / double(seg_len);
  const double expected = outlet == FreqShifter::kUp ? std::fabs(in_freq + shift) : std::fabs(in_freq - shift);
  const double mirror = outlet == FreqShifter::kUp ? std::fabs(in_freq - shift) : std::fabs(in_freq + shift);
  const int blo = std::max(0, int(std::floor((expected - 30.0) / bin_hz)));
  const int bhi = std::min(seg_len / 2 - 1, int(std::ceil((expected + 30.0) / bin_hz)));
  int bmax = blo;
  double mmax = -1.0;
  for (int b = blo; b <= bhi; ++b) {
    const double m = std::sqrt(re[size_t(b)] * re[size_t(b)] + im[size_t(b)] * im[size_t(b)]);
    if (m > mmax) { mmax = m; bmax = b; }
  }
  double frac = 0.0;
  if (bmax > 0 && bmax + 1 < seg_len / 2) {
    const double a = std::log(std::sqrt(re[size_t(bmax - 1)] * re[size_t(bmax - 1)] + im[size_t(bmax - 1)] * im[size_t(bmax - 1)]));
    const double bb = std::log(mmax);
    const double cc = std::log(std::sqrt(re[size_t(bmax + 1)] * re[size_t(bmax + 1)] + im[size_t(bmax + 1)] * im[size_t(bmax + 1)]));
    const double den = a - 2.0 * bb + cc;
    if (den != 0.0) frac = 0.5 * (a - cc) / den;
  }
  const int mirror_lo = std::max(0, int(std::floor((mirror - 3.0) / bin_hz)));
  const int mirror_hi = std::min(seg_len / 2 - 1, int(std::ceil((mirror + 3.0) / bin_hz)));
  double immax = 0.0;
  for (int b = mirror_lo; b <= mirror_hi; ++b) {
    const double mag = std::sqrt(re[size_t(b)] * re[size_t(b)] + im[size_t(b)] * im[size_t(b)]);
    if (mag > immax) immax = mag;
  }
  ShiftMeasure m;
  m.peak_freq = (double(bmax) + frac) * bin_hz;
  m.peak_amp = mmax;
  m.image_db = immax > 0.0 && mmax > 0.0 ? 20.0 * std::log10(immax / mmax) : -300.0;
  return m;
}

std::complex<double> goertzel_complex(const std::vector<float>& x, size_t start, size_t count,
                                      double freq, double sr) {
  double re = 0.0, im = 0.0;
  for (size_t i = 0; i < count; ++i) {
    const double ph = -2.0 * kPi * freq * double(i) / sr;
    re += double(x[start + i]) * std::cos(ph);
    im += double(x[start + i]) * std::sin(ph);
  }
  return {2.0 * re / double(count), 2.0 * im / double(count)};
}

double goertzel_amp(const std::vector<float>& x, size_t start, size_t count, double freq, double sr) {
  double re = 0.0, im = 0.0;
  for (size_t i = 0; i < count; ++i) {
    const double ph = -2.0 * kPi * freq * double(i) / sr;
    re += double(x[start + i]) * std::cos(ph);
    im += double(x[start + i]) * std::sin(ph);
  }
  return 2.0 * std::sqrt(re * re + im * im) / double(count);
}

LaneSignals modulated_sig(int lanes, int frames, float lo, float hi, double freq, double sr, double phase0 = 0.0) {
  LaneSignals s(lanes, std::vector<float>(static_cast<size_t>(frames)));
  const double mid = 0.5 * (double(lo) + double(hi)), half = 0.5 * (double(hi) - double(lo));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[size_t(l)][size_t(i)] = float(mid + half * std::sin(2.0 * kPi * freq * double(i) / double(sr) + phase0 + 0.7 * l));
  return s;
}

LaneSignals full_scale_noise(int lanes, int frames, uint64_t seed) {
  LaneSignals s(lanes, std::vector<float>(static_cast<size_t>(frames)));
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift r(seed + 7919ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i) s[size_t(l)][size_t(i)] = (r.next() & 1) ? 1.0f : -1.0f;
  }
  return s;
}

double sine_gain_rms(double freq, double sr) {
  const int frames = int(0.75 * sr);
  LaneSignals in = sine_lanes(1, frames, float(freq), sr, 0.5);
  Cfg c;
  c.frames = frames;
  c.sr = float(sr);
  c.shift = 0.0f;
  c.in = &in;
  const RigResult r = run_shifter(c);
  const std::vector<float>& x = r.outlets[size_t(FreqShifter::kUp)][0];
  const std::span<const float> out_span = std::span<const float>(x).subspan(size_t(frames / 3));
  const std::span<const float> in_span = std::span<const float>(in[0]).subspan(size_t(frames / 3));
  const pmo::analyze::Levels out_levels = pmo::analyze::measure_levels(out_span);
  const pmo::analyze::Levels in_levels = pmo::analyze::measure_levels(in_span);
  return out_levels.rms / in_levels.rms;
}

struct ImageLimit {
  double f;
  double limit;
};

constexpr ImageLimit kImageLimits[] = {{100.0, -53.341},  {200.0, -52.605},
                                       {1000.0, -58.308}, {5000.0, -57.039},
                                       {10000.0, -54.109}, {15000.0, -62.172}};

}

TEST_CASE("freq_shifter: ports and Parameters match the ticket") {
  REQUIRE(FreqShifter::info.inlets.size() == 1);
  CHECK(std::string(FreqShifter::info.inlets[0].id) == "in");
  REQUIRE(FreqShifter::info.outlets.size() == 2);
  CHECK(std::string(FreqShifter::info.outlets[0].id) == "up");
  CHECK(std::string(FreqShifter::info.outlets[1].id) == "down");
  const auto& p = FreqShifter::info.params;
  for (const auto& param : p) {
    CHECK(param.def >= param.min);
    CHECK(param.def <= param.max);
  }
  const auto& shift = p[size_t(FreqShifter::kShift)];
  CHECK(shift.min == -5000.0f);
  CHECK(shift.max == 5000.0f);
  CHECK(shift.curve == pmo::Curve::two_sided(60.0f));
  const auto& fb = p[size_t(FreqShifter::kFeedback)];
  CHECK(fb.min == 0.0f);
  CHECK(fb.max == 0.95f);
  const auto& mix = p[size_t(FreqShifter::kMix)];
  CHECK(mix.min == 0.0f);
  CHECK(mix.max == 1.0f);
}

TEST_CASE("freq_shifter: tone moves by the set Hz within 0.5 Hz at 48 and 96 kHz") {
  for (float sr : {48000.0f, 96000.0f}) {
    for (double f : {200.0, 1000.0, 5000.0, 15000.0}) {
      for (double sh : {-500.0, -10.0, 10.0, 100.0, 1000.0}) {
        CAPTURE(sr);
        CAPTURE(f);
        CAPTURE(sh);
        const ShiftMeasure m = measure_shifted(f, sh, sr, FreqShifter::kUp);
        const double expected = std::fabs(f + sh);
        CAPTURE(m.peak_freq);
        CAPTURE(expected);
        CHECK(std::fabs(m.peak_freq - expected) <= 0.5);
        CHECK(m.peak_amp > 0.0);
      }
    }
  }
}

TEST_CASE("freq_shifter: image is rejected by more than the measured limit minus 3 dB from 100 Hz to 15 kHz") {
  for (float sr : {48000.0f, 96000.0f}) {
    for (const ImageLimit& fl : kImageLimits) {
      for (double sh : {-500.0, -10.0, 10.0, 100.0, 1000.0}) {
        CAPTURE(sr);
        CAPTURE(fl.f);
        CAPTURE(sh);
        const ShiftMeasure m = measure_shifted(fl.f, sh, sr, FreqShifter::kUp);
        CAPTURE(m.peak_freq);
        CAPTURE(m.image_db);
        CAPTURE(fl.limit);
        CHECK(m.image_db < fl.limit);
      }
    }
  }
}

TEST_CASE("freq_shifter: Down outlet carries the opposite shift with the same accuracy and rejection") {
  for (float sr : {48000.0f, 96000.0f}) {
    for (const ImageLimit& fl : kImageLimits) {
      for (double sh : {-500.0, -10.0, 10.0, 100.0, 1000.0}) {
        CAPTURE(sr);
        CAPTURE(fl.f);
        CAPTURE(sh);
        const double expected = std::fabs(fl.f - sh);
        if (expected < 5.0) {
          const int frames = int(2.0 * double(sr));
          LaneSignals in = sine_lanes(1, frames, float(fl.f), double(sr), 1.0);
          Cfg c;
          c.frames = frames;
          c.sr = sr;
          c.shift = float(sh);
          c.feedback = 0.0f;
          c.mix = 1.0f;
          c.in = &in;
          const RigResult r = run_shifter(c);
          const pmo::analyze::Levels levels = pmo::analyze::measure_levels(
              std::span<const float>(r.outlets[size_t(FreqShifter::kDown)][0])
                  .subspan(size_t(double(sr) * 0.5)));
          CAPTURE(levels.peak);
          CHECK(levels.peak < 0.01);
          continue;
        }
        const ShiftMeasure m = measure_shifted(fl.f, sh, sr, FreqShifter::kDown);
        CAPTURE(m.peak_freq);
        CAPTURE(m.image_db);
        CAPTURE(fl.limit);
        CHECK(std::fabs(m.peak_freq - expected) <= 0.5);
        CHECK(m.image_db < fl.limit);
      }
    }
  }
}

TEST_CASE("freq_shifter: Feedback 0.5 at Shift 10 Hz falls by about 6 dB per 10 Hz step") {
  constexpr int kFrames = 2 * 48000;
  LaneSignals in = sine_lanes(1, kFrames, 1000.0, double(kSr), 1.0);
  Cfg c;
  c.frames = kFrames;
  c.shift = 10.0f;
  c.feedback = 0.5f;
  c.mix = 1.0f;
  c.in = &in;
  const RigResult r = run_shifter(c);
  const std::vector<float>& x = r.outlets[size_t(FreqShifter::kUp)][0];
  CHECK(peak_abs(r.outlets[size_t(FreqShifter::kUp)]) <= 4.0);
  double amps[6];
  for (int k = 0; k < 6; ++k) amps[k] = goertzel_amp(x, 48000, 48000, 1010.0 + 10.0 * double(k), double(kSr));
  for (int k = 0; k < 6; ++k) {
    CAPTURE(k);
    CAPTURE(amps[k]);
    CHECK(amps[k] > 0.001);
  }
  for (int k = 0; k < 5; ++k) {
    const double step_db = 20.0 * std::log10(amps[k + 1] / amps[k]);
    CAPTURE(k);
    CAPTURE(step_db);
    CHECK(std::fabs(step_db + 6.0) <= 1.0);
  }
}

TEST_CASE("freq_shifter: Shift 0 magnitude is flat within 0.1 dB from 100 Hz to 15 kHz") {
  for (float sr : {48000.0f, 96000.0f}) {
    for (double f : {100.0, 150.0, 200.0, 300.0, 500.0, 700.0, 1000.0, 1500.0, 2000.0,
                     3000.0, 5000.0, 7000.0, 10000.0, 12000.0, 15000.0}) {
      CAPTURE(sr);
      CAPTURE(f);
      const double g = sine_gain_rms(f, double(sr));
      const double db = 20.0 * std::log10(g);
      CAPTURE(db);
      CHECK(std::fabs(db) <= 0.1);
    }
  }
}

TEST_CASE("freq_shifter: Mix 0 passes both Inlets to both Outlets bit for bit") {
  constexpr int kFrames = 8192;
  LaneSignals in(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    in[0][size_t(i)] = float(0.7 * std::sin(2.0 * kPi * 440.0 * double(i) / double(kSr)) +
                             0.2 * std::sin(2.0 * kPi * 1333.0 * double(i) / double(kSr)));
  Cfg c;
  c.frames = kFrames;
  c.shift = 1000.0f;
  c.feedback = 0.8f;
  c.mix = 0.0f;
  c.in = &in;
  const RigResult r = run_shifter(c);
  require_bit_exact(r.outlets[size_t(FreqShifter::kUp)], in);
  require_bit_exact(r.outlets[size_t(FreqShifter::kDown)], in);
}

TEST_CASE("freq_shifter: reset clears every filter and oscillator state") {
  constexpr int kBlock = 1;
  FreqShifterScalar mod;
  FreqShifterScalar fresh;
  mod.prepare(pmo::Setup{48000.0f, kBlock});
  fresh.prepare(pmo::Setup{48000.0f, kBlock});
  mod.reset();
  fresh.reset();
  pmo::LaneBits steady[3] = {0, 0, 0};
  pmo::Rng rngs[4];
  pmo::Transport transport;
  pmo::GroupSignals sig{};
  sig.frames = kBlock;
  sig.steady = steady;
  sig.rngs = rngs;
  sig.transport = &transport;
  float in[1] = {};
  float param[3] = {};
  float out_mod[2] = {};
  float out_fresh[2] = {};
  auto run_one = [&](float x) {
    in[0] = x;
    param[0] = 1000.0f;
    param[1] = 0.8f;
    param[2] = 1.0f;
    mod.process(pmo::LaneIo(sig, 0, false, in, param, out_mod, 1));
    return out_mod[0];
  };
  for (int i = 0; i < 400; ++i) (void)run_one(float(std::sin(0.1 * double(i))));
  mod.reset();
  for (int i = 0; i < 400; ++i) {
    const float x = float(0.6 * std::sin(2.0 * kPi * 440.0 * double(i) / 48000.0));
    const float y_mod = run_one(x);
    in[0] = x;
    fresh.process(pmo::LaneIo(sig, 0, false, in, param, out_fresh, 1));
    CAPTURE(i);
    CHECK(y_mod == out_fresh[0]);
  }
}

TEST_CASE("freq_shifter: feedback saturation is linear to 1 and soft above it") {
  using pmo::freq_shifter::saturate_feedback;
  CHECK(saturate_feedback(0.5f) == doctest::Approx(0.5f).epsilon(1e-6));
  CHECK(saturate_feedback(-0.5f) == doctest::Approx(-0.5f).epsilon(1e-6));
  CHECK(saturate_feedback(1.0f) == doctest::Approx(1.0f).epsilon(1e-6));
  const float expected_pos = 1.0f + 0.2f * std::tanh(5.0f);
  const float expected_neg = -expected_pos;
  CHECK(saturate_feedback(1.05f) ==
        doctest::Approx(1.0f + 0.2f * std::tanh(0.25f)).epsilon(1e-5));
  CHECK(saturate_feedback(2.0f) == doctest::Approx(expected_pos).epsilon(1e-5));
  CHECK(saturate_feedback(-2.0f) == doctest::Approx(expected_neg).epsilon(1e-5));
  CHECK(saturate_feedback(1000.0f) <= 1.2001f);
  CHECK(saturate_feedback(1000.0f) >= 1.19f);
}

TEST_CASE("freq_shifter: positive feedback gives the in-phase shifted echo at 1020 Hz") {
  constexpr int kFrames = 2 * 48000;
  LaneSignals in = sine_lanes(1, kFrames, 1000.0, double(kSr), 1.0);
  auto run = [&](float fb, const LaneSignals* source) {
    Cfg c;
    c.frames = kFrames;
    c.shift = 10.0f;
    c.feedback = fb;
    c.mix = 1.0f;
    c.in = source;
    return run_shifter(c);
  };
  const RigResult primary = run(0.0f, &in);
  const LaneSignals& y1 = primary.outlets[size_t(FreqShifter::kUp)];
  const RigResult reference = run(0.0f, &y1);
  const RigResult feedback = run(0.5f, &in);
  const std::complex<double> c_ref =
      goertzel_complex(reference.outlets[size_t(FreqShifter::kUp)][0], 48000, 48000, 1020.0, double(kSr));
  const std::complex<double> c_fb =
      goertzel_complex(feedback.outlets[size_t(FreqShifter::kUp)][0], 48000, 48000, 1020.0, double(kSr));
  const double delay_phase = -2.0 * kPi * 1010.0 / double(kSr);
  const std::complex<double> expected =
      0.5 * std::polar(1.0, delay_phase) * c_ref;
  CAPTURE(c_fb.real());
  CAPTURE(c_fb.imag());
  CAPTURE(expected.real());
  CAPTURE(expected.imag());
  REQUIRE(std::abs(expected) > 0.0001);
  CHECK(std::abs(c_fb - expected) / std::abs(expected) <= 0.2);
}

TEST_CASE("freq_shifter: block sizes 1, 4, 16 and 64 are bit-identical") {
  constexpr int kFrames = 8192;
  LaneSignals in = sine_lanes(2, kFrames, 440.0, double(kSr), 0.8);
  LaneSignals shift_sig = modulated_sig(2, kFrames, -2000.0f, 2000.0f, 3.0, double(kSr));
  auto run_at = [&](auto tag, int block) {
    using M = decltype(tag);
    Cfg c;
    c.lanes = 2;
    c.frames = kFrames;
    c.block = block;
    c.shift_sig = &shift_sig;
    c.feedback = 0.3f;
    c.mix = 0.7f;
    c.in = &in;
    return run_shifter<M>(c);
  };
  const RigResult ref = run_at(FreqShifter{}, 1);
  for (int block : {4, 16, 64}) {
    CAPTURE(block);
    const RigResult r = run_at(FreqShifter{}, block);
    require_bit_exact(r.outlets[size_t(FreqShifter::kUp)], ref.outlets[size_t(FreqShifter::kUp)]);
    require_bit_exact(r.outlets[size_t(FreqShifter::kDown)], ref.outlets[size_t(FreqShifter::kDown)]);
  }
}

TEST_CASE("freq_shifter: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 8192;
  for (int lanes : {1, 4, 5, 16}) {
    CAPTURE(lanes);
    std::vector<float> shifts(static_cast<size_t>(lanes)), fbs(static_cast<size_t>(lanes)), mixes(static_cast<size_t>(lanes));
    LaneSignals in(lanes, std::vector<float>(static_cast<size_t>(kFrames)));
    for (int l = 0; l < lanes; ++l) {
      shifts[size_t(l)] = -1200.0f + 300.0f * float(l % 9);
      fbs[size_t(l)] = 0.2f * float(l % 5);
      mixes[size_t(l)] = 0.3f + 0.15f * float(l % 5);
      for (int i = 0; i < kFrames; ++i)
        in[size_t(l)][size_t(i)] = float(0.8 * std::sin(2.0 * kPi * (220.0 + 110.0 * l) * i / double(kSr) + 0.3 * l));
    }
    auto rig_of = [&](auto tag) {
      using M = decltype(tag);
      ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = 16, .sample_rate = kSr, .seed = 37});
      rig.set_inlet(FreqShifter::kIn, in);
      rig.set_param(FreqShifter::kShift, const_per_lane(shifts, kFrames));
      rig.set_param(FreqShifter::kFeedback, const_per_lane(fbs, kFrames));
      rig.set_param(FreqShifter::kMix, const_per_lane(mixes, kFrames));
      return rig.run(kFrames);
    };
    const RigResult a = rig_of(FreqShifterScalar{});
    const RigResult b = rig_of(FreqShifter{});
    require_bit_exact(a.outlets[size_t(FreqShifter::kUp)], b.outlets[size_t(FreqShifter::kUp)]);
    require_bit_exact(a.outlets[size_t(FreqShifter::kDown)], b.outlets[size_t(FreqShifter::kDown)]);
  }
}

TEST_CASE("freq_shifter: 60 s stability at Shift and Feedback extremes modulated at audio rate with full-scale noise") {
  constexpr int kFrames = 60 * 48000;
  const LaneSignals in = full_scale_noise(1, kFrames, 999);
  const LaneSignals shift_sig = modulated_sig(1, kFrames, -5000.0f, 5000.0f, 997.0, double(kSr));
  const LaneSignals fb_sig = modulated_sig(1, kFrames, 0.0f, 0.95f, 1103.0, double(kSr));
  const LaneSignals mix_sig = modulated_sig(1, kFrames, 0.0f, 1.0f, 1201.0, double(kSr), 1.0);
  {
    Cfg c;
    c.frames = kFrames;
    c.in = &in;
    c.shift_sig = &shift_sig;
    c.feedback_sig = &fb_sig;
    c.mix_sig = &mix_sig;
    const RigResult r = run_shifter(c);
    CHECK(require_stable(r, 4.0) <= 4.0);
  }
  const auto& params = FreqShifter::info.params;
  for (float shift : {params[size_t(FreqShifter::kShift)].min, params[size_t(FreqShifter::kShift)].max}) {
    for (float feedback : {params[size_t(FreqShifter::kFeedback)].min, params[size_t(FreqShifter::kFeedback)].max}) {
      CAPTURE(shift);
      CAPTURE(feedback);
      Cfg c;
      c.frames = kFrames;
      c.in = &in;
      c.shift = shift;
      c.feedback = feedback;
      c.mix = params[size_t(FreqShifter::kMix)].max;
      const RigResult r = run_shifter(c);
      CHECK(require_stable(r, 4.0) <= 4.0);
    }
  }
}

TEST_CASE("freq_shifter: CPU bench at 48 kHz, block 16, 16 Lanes is within 0.5 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  LaneSignals in = sine_lanes(16, kFrames, 440.0, double(kSr), 0.8);
  ModuleRig rig = ModuleRig::of<FreqShifter>(RigConfig{.lanes = 16, .block = 16, .sample_rate = kSr, .seed = 41});
  rig.set_inlet(FreqShifter::kIn, in);
  rig.set_param(FreqShifter::kShift, const_lanes(16, kFrames, 100.0f));
  rig.set_param(FreqShifter::kFeedback, const_lanes(16, kFrames, 0.3f));
  rig.set_param(FreqShifter::kMix, const_lanes(16, kFrames, 0.5f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH freq_shifter ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns, percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(percent_of_one_core(ns) <= 0.5);
#endif
}

TEST_CASE("freq_shifter: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<FreqShifter>();
}
