// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "module_checks.h"
#include "blown/blown.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::blown::Blown;

namespace {

constexpr double kPi = 3.14159265358979323846;
const float kRates[3] = {32000.0f, 48000.0f, 96000.0f};

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }

int aligned(int frames) { return frames - frames % 16; }

struct Spec {
  int model = 0;
  double hz = 440.0;
  float breath = 1.0f;
  float noise = 0.02f;
  float tension = 0.5f;
  float taper = 0.35f;
  float brightness = 10.0f;
  float level = 1.0f;
  const LaneSignals* in = nullptr;
  const LaneSignals* pitch_sig = nullptr;
  const LaneSignals* breath_sig = nullptr;
  const LaneSignals* noise_sig = nullptr;
  const LaneSignals* taper_sig = nullptr;
  uint64_t seed = 17;
  uint32_t module_id = 0;
};

RigResult run(const Spec& s, float fs, int frames, int block = 16) {
  ModuleRig rig = ModuleRig::of<Blown>(RigConfig{.lanes = 1,
                                                 .block = block,
                                                 .sample_rate = fs,
                                                 .seed = s.seed,
                                                 .module_id = s.module_id});
  const LaneSignals zero = const_lanes(1, frames, 0.0f);
  rig.set_inlet(Blown::kIn, s.in ? *s.in : zero);
  rig.set_param(Blown::kModel, const_lanes(1, frames, float(s.model)));
  rig.set_param(Blown::kPitch,
                s.pitch_sig ? *s.pitch_sig : const_lanes(1, frames, note_for_hz(s.hz)));
  rig.set_param(Blown::kBreath, s.breath_sig ? *s.breath_sig : const_lanes(1, frames, s.breath));
  rig.set_param(Blown::kBreathNoise,
                s.noise_sig ? *s.noise_sig : const_lanes(1, frames, s.noise));
  rig.set_param(Blown::kTension, const_lanes(1, frames, s.tension));
  rig.set_param(Blown::kTaper, s.taper_sig ? *s.taper_sig : const_lanes(1, frames, s.taper));
  rig.set_param(Blown::kBrightness, const_lanes(1, frames, s.brightness));
  rig.set_param(Blown::kLevel, const_lanes(1, frames, s.level));
  return rig.run(frames);
}

const std::vector<float>& out_of(const RigResult& r) { return r.outlets[size_t(Blown::kOut)][0]; }

double rms_range(const std::vector<float>& x, int a, int b) {
  double sum = 0.0;
  for (int i = a; i < b; ++i) sum += double(x[size_t(i)]) * double(x[size_t(i)]);
  return std::sqrt(sum / double(std::max(1, b - a)));
}

double f0_of(const std::vector<float>& x, int start, double fs) {
  const pmo::analyze::F0Result f =
      pmo::analyze::estimate_f0(std::span<const float>(x.data() + start, x.size() - size_t(start)),
                                fs);
  return f.valid ? f.hz : 0.0;
}

double dft_amp(const std::vector<float>& x, int start, int count, double freq, double fs) {
  const double w0 = 2.0 * kPi * freq / fs;
  double re = 0.0, im = 0.0, wsum = 0.0;
  for (int j = 0; j < count; ++j) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(j) / double(count - 1));
    const double a = w0 * double(start + j);
    re += w * double(x[size_t(start + j)]) * std::cos(a);
    im += w * double(x[size_t(start + j)]) * std::sin(a);
    wsum += w;
  }
  return 2.0 * std::sqrt(re * re + im * im) / wsum;
}

void check_pitch(int model, float fs, double hz, float breath, float taper, double tol_cents) {
  const int frames = aligned(int(fs * 2.5f));
  Spec s;
  s.model = model;
  s.hz = hz;
  s.breath = breath;
  s.taper = taper;
  const RigResult r = run(s, fs, frames);
  const double f = f0_of(out_of(r), int(fs * 0.5f), fs);
  CAPTURE(model);
  CAPTURE(fs);
  CAPTURE(hz);
  CAPTURE(breath);
  CAPTURE(taper);
  REQUIRE(f > 0.0);
  const double cents = 1200.0 * std::log2(f / hz);
  CAPTURE(f);
  CAPTURE(cents);
  CHECK(std::fabs(cents) <= tol_cents);
}

}

TEST_CASE("blown: ports and Parameters match the ticket") {
  REQUIRE(Blown::info.inlets.size() == 1);
  CHECK(std::string(Blown::info.inlets[0].id) == "in");
  CHECK(std::string(Blown::info.inlets[0].label) == "In");
  REQUIRE(Blown::info.outlets.size() == 1);
  CHECK(std::string(Blown::info.outlets[0].id) == "out");
  CHECK(std::string(Blown::info.outlets[0].label) == "Out");
  const auto& p = Blown::info.params;
  REQUIRE(p.size() == 8);
  CHECK(std::string(p[size_t(Blown::kModel)].id) == "model");
  CHECK(std::string(p[size_t(Blown::kPitch)].id) == "pitch");
  CHECK(std::string(p[size_t(Blown::kBreath)].id) == "breath");
  CHECK(std::string(p[size_t(Blown::kBreathNoise)].id) == "breath_noise");
  CHECK(std::string(p[size_t(Blown::kTension)].id) == "tension");
  CHECK(std::string(p[size_t(Blown::kTaper)].id) == "taper");
  CHECK(std::string(p[size_t(Blown::kBrightness)].id) == "brightness");
  CHECK(std::string(p[size_t(Blown::kLevel)].id) == "level");
  CHECK(std::string(p[size_t(Blown::kModel)].label) == "Model");
  CHECK(std::string(p[size_t(Blown::kBreathNoise)].label) == "Breath Noise");
  const auto& model = p[size_t(Blown::kModel)];
  CHECK(model.unit == pmo::Unit::Choice);
  CHECK(model.min == 0.0f);
  CHECK(model.max == 2.0f);
  REQUIRE(model.options.size() == 3);
  CHECK(std::string(model.options[0]) == "Reed");
  CHECK(std::string(model.options[1]) == "Jet");
  CHECK(std::string(model.options[2]) == "Lip");
  CHECK(p[size_t(Blown::kPitch)].unit == pmo::Unit::Semitones);
  CHECK(p[size_t(Blown::kPitch)].min == 0.0f);
  CHECK(p[size_t(Blown::kPitch)].max == 127.0f);
  CHECK(p[size_t(Blown::kBreath)].min == 0.0f);
  CHECK(p[size_t(Blown::kBreath)].max == 1.2f);
  CHECK(p[size_t(Blown::kBreathNoise)].def == 0.02f);
  CHECK(p[size_t(Blown::kTension)].min == 0.0f);
  CHECK(p[size_t(Blown::kTension)].max == 1.0f);
  CHECK(p[size_t(Blown::kTaper)].min == 0.0f);
  CHECK(p[size_t(Blown::kTaper)].max == 0.5f);
  CHECK(p[size_t(Blown::kTaper)].def == 0.35f);
  const auto entry = pmo::entry_of<Blown>();
  CHECK(entry.form == pmo::Form::Scalar);
}

TEST_CASE("blown: Reed pitch is within 8 cents, Taper 0.5 and 0.35, Breath 0.8 to 1.0, 55 to 1760 Hz") {
  for (float fs : kRates) {
    for (float taper : {0.5f, 0.35f}) {
      for (float breath : {0.8f, 0.9f, 1.0f}) {
        for (double hz : {55.0, 110.0, 220.0, 440.0, 880.0, 1760.0}) {
          check_pitch(0, fs, hz, breath, taper, 8.0);
        }
      }
    }
  }
}

TEST_CASE("blown: Jet pitch is within 10 cents, Breath 0.8 to 1.0 and 1.15") {
  for (float fs : kRates) {
    for (float breath : {0.8f, 0.9f, 1.0f}) {
      for (double hz : {55.0, 110.0, 220.0, 440.0, 880.0, 1760.0}) {
        check_pitch(1, fs, hz, breath, 0.35f, 10.0);
      }
    }
    for (double hz : {110.0, 220.0, 440.0, 880.0, 1760.0}) {
      check_pitch(1, fs, hz, 1.15f, 0.35f, 10.0);
    }
  }
}

TEST_CASE("blown: Lip pitch is within 15 cents, Breath 0.7 to 1.2, and within 45 cents, Breath 0.2 to 0.7") {
  for (float fs : kRates) {
    for (float breath : {0.7f, 0.9f, 1.0f, 1.2f}) {
      for (double hz : {55.0, 110.0, 220.0, 440.0, 880.0}) {
        check_pitch(2, fs, hz, breath, 0.35f, 15.0);
      }
    }
    for (float breath : {0.2f, 0.4f, 0.7f}) {
      for (double hz : {55.0, 110.0, 220.0, 440.0, 880.0}) {
        check_pitch(2, fs, hz, breath, 0.35f, 45.0);
      }
    }
  }
}

TEST_CASE("blown: Reed and Jet sing no sustained tone at Breath 0.1 or below") {
  const float threshold = 1.0e-3f;
  for (float fs : kRates) {
    const int frames = aligned(int(fs * 2.0f));
    for (int model : {0, 1}) {
      for (double hz : {110.0, 440.0}) {
        for (float breath : {0.0f, 0.05f, 0.1f}) {
          Spec s;
          s.model = model;
          s.hz = hz;
          s.breath = breath;
          const RigResult r = run(s, fs, frames);
          const double level = rms_range(out_of(r), int(fs), frames);
          CAPTURE(fs);
          CAPTURE(model);
          CAPTURE(hz);
          CAPTURE(breath);
          CAPTURE(level);
          CHECK(level <= threshold);
        }
      }
    }
  }
}

TEST_CASE("blown: onset to 90 percent of steady level is below 0.6 s for Reed and Jet and 0.2 s for Lip") {
  for (float fs : kRates) {
    const int frames = aligned(int(fs * 2.5f));
    for (int model : {0, 1, 2}) {
      const double limit = model == 2 ? 0.2 : 0.6;
      for (double hz : {220.0, 440.0, 880.0, 1760.0}) {
        if (model == 2 && hz > 880.0) continue;
        Spec s;
        s.model = model;
        s.hz = hz;
        s.breath = 1.0f;
        s.noise = 0.02f;
        const RigResult r = run(s, fs, frames);
        const std::vector<float>& x = out_of(r);
        const double steady = rms_range(x, int(fs * 2.0f), frames);
        CAPTURE(fs);
        CAPTURE(model);
        CAPTURE(hz);
        CAPTURE(steady);
        REQUIRE(steady > 1.0e-4);
        const int win = std::max(1, int(fs * 0.002f));
        double onset = -1.0;
        for (int start = 0; start + win <= frames; start += win) {
          if (rms_range(x, start, start + win) >= 0.9 * steady) {
            onset = double(start) / double(fs);
            break;
          }
        }
        CAPTURE(onset);
        REQUIRE(onset >= 0.0);
        CHECK(onset < limit);
      }
    }
  }
}

TEST_CASE("blown: Reed at Taper 0.5 has Modes 2 and 4 at least 30 dB below Mode 1") {
  for (float fs : kRates) {
    const int frames = aligned(int(fs * 2.5f));
    const int start = int(fs * 0.5f);
    const int count = frames - start;
    for (double hz : {220.0, 440.0}) {
      Spec s;
      s.model = 0;
      s.hz = hz;
      s.breath = 1.0f;
      s.taper = 0.5f;
      const RigResult r = run(s, fs, frames);
      const std::vector<float>& x = out_of(r);
      const double a1 = dft_amp(x, start, count, hz, fs);
      const double a2 = dft_amp(x, start, count, 2.0 * hz, fs);
      const double a4 = dft_amp(x, start, count, 4.0 * hz, fs);
      CAPTURE(fs);
      CAPTURE(hz);
      REQUIRE(a1 > 1.0e-4);
      const double d2 = 20.0 * std::log10(std::max(a2, 1.0e-12) / a1);
      const double d4 = 20.0 * std::log10(std::max(a4, 1.0e-12) / a1);
      CAPTURE(d2);
      CAPTURE(d4);
      CHECK(d2 <= -30.0);
      CHECK(d4 <= -30.0);
    }
  }
}

TEST_CASE("blown: Reed at Taper 0.35 has Mode 2 clearly present within 20 dB of Mode 1") {
  for (float fs : kRates) {
    const int frames = aligned(int(fs * 2.5f));
    const int start = int(fs * 0.5f);
    const int count = frames - start;
    for (double hz : {220.0, 440.0}) {
      Spec s;
      s.model = 0;
      s.hz = hz;
      s.breath = 1.0f;
      s.taper = 0.35f;
      const RigResult r = run(s, fs, frames);
      const std::vector<float>& x = out_of(r);
      const double f = f0_of(x, start, fs);
      CAPTURE(fs);
      CAPTURE(hz);
      CAPTURE(f);
      REQUIRE(f > 0.0);
      const double a1 = dft_amp(x, start, count, f, fs);
      const double a2 = dft_amp(x, start, count, 2.0 * f, fs);
      REQUIRE(a1 > 1.0e-4);
      const double d2 = 20.0 * std::log10(std::max(a2, 1.0e-12) / a1);
      MESSAGE("Taper 0.35 fs=" << fs << " hz=" << hz << " f=" << f << " Mode 2 rel Mode 1=" << d2 << " dB");
      CAPTURE(d2);
      CHECK(std::fabs(d2) <= 20.0);
    }
  }
}

TEST_CASE("blown: Breath 0 and In 0 falls below -90 dBFS within 1 s at 110 Hz") {
  for (float fs : kRates) {
    const int frames = aligned(int(fs * 1.5f));
    LaneSignals breath(1, std::vector<float>(size_t(frames), 0.0f));
    for (int i = 0; i < int(fs * 0.5f); ++i) breath[0][size_t(i)] = 1.0f;
    LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
    for (int model : {0, 1, 2}) {
      Spec s;
      s.model = model;
      s.hz = 110.0;
      s.breath = 1.0f;
      s.breath_sig = &breath;
      s.in = &in;
      const RigResult r = run(s, fs, frames);
      const double level = rms_range(out_of(r), int(fs * 1.4f), frames);
      CAPTURE(fs);
      CAPTURE(model);
      CAPTURE(level);
      CHECK(level <= 3.1622776601683795e-5);
    }
  }
}

TEST_CASE("blown: the three Models agree within 3 dB at Breath 1 and 220 Hz") {
  for (float fs : kRates) {
    const int frames = aligned(int(fs * 2.5f));
    double level[3] = {};
    for (int model = 0; model < 3; ++model) {
      Spec s;
      s.model = model;
      s.hz = 220.0;
      s.breath = 1.0f;
      const RigResult r = run(s, fs, frames);
      level[model] = rms_range(out_of(r), int(fs), frames);
      CAPTURE(fs);
      CAPTURE(model);
      CAPTURE(level[model]);
      CHECK(level[model] > 1.0e-4);
    }
    for (int a = 0; a < 3; ++a) {
      for (int b = a + 1; b < 3; ++b) {
        const double db = 20.0 * std::log10(level[a] / level[b]);
        CAPTURE(fs);
        CAPTURE(a);
        CAPTURE(b);
        CAPTURE(db);
        CHECK(std::fabs(db) <= 3.0);
      }
    }
    for (float tension : {0.0f, 1.0f}) {
      Spec s;
      s.model = 0;
      s.hz = 220.0;
      s.breath = 1.0f;
      s.tension = tension;
      const RigResult r = run(s, fs, frames);
      const double reed_level = rms_range(out_of(r), int(fs), frames);
      CAPTURE(fs);
      CAPTURE(tension);
      CAPTURE(reed_level);
      CHECK(reed_level > 1.0e-4);
      for (int other : {1, 2}) {
        const double db = 20.0 * std::log10(reed_level / level[other]);
        CAPTURE(other);
        CAPTURE(db);
        CHECK(std::fabs(db) <= 3.0);
      }
    }
  }
}

TEST_CASE("blown: Breath Noise comes from io.rng and the same seed is bit-identical") {
  const float fs = 48000.0f;
  const int frames = aligned(int(fs * 0.5f));
  for (int model : {0, 1, 2}) {
    Spec s;
    s.model = model;
    s.hz = 220.0;
    s.breath = 0.8f;
    s.noise = 0.02f;
    s.seed = 0x123456789abcdef0ull;
    const RigResult a = run(s, fs, frames);
    const RigResult b = run(s, fs, frames);
    CAPTURE(model);
    require_bit_exact(a.outlets[size_t(Blown::kOut)], b.outlets[size_t(Blown::kOut)]);
    s.seed = 0x0fedcba987654321ull;
    const RigResult c = run(s, fs, frames);
    bool different = false;
    for (size_t i = 0; i < a.outlets[size_t(Blown::kOut)][0].size(); ++i) {
      if (!pmot::same(a.outlets[size_t(Blown::kOut)][0][i],
                      c.outlets[size_t(Blown::kOut)][0][i])) {
        different = true;
        break;
      }
    }
    CHECK(different);
  }
}

TEST_CASE("blown: stability for every Breath, Tension and Taper over 60 s including audio-rate Breath") {
  const float level = 1.0f;
  for (int model = 0; model < 3; ++model) {
    for (float fs : kRates) {
      const int frames = aligned(int(fs * 60.0f));
      const bool main_rate = fs == 48000.0f;
      const float breaths[] = {0.0f, 1.2f};
      const float tensions[] = {0.0f, 1.0f};
      const float tapers[] = {0.0f, 0.5f};
      for (float breath : breaths) {
        for (float tension : tensions) {
          for (float taper : tapers) {
            Spec s;
            s.model = model;
            s.hz = 220.0;
            s.breath = breath;
            s.tension = tension;
            s.taper = taper;
            s.level = level;
            const RigResult r = run(s, fs, frames);
            CAPTURE(fs);
            CAPTURE(model);
            CAPTURE(breath);
            CAPTURE(tension);
            CAPTURE(taper);
            require_stable(r, 2.0 * double(level));
          }
        }
      }
      if (main_rate) {
        for (float breath : {0.5f, 1.0f}) {
          for (float tension : {0.5f}) {
            for (float taper : {0.35f}) {
              Spec s;
              s.model = model;
              s.hz = 220.0;
              s.breath = breath;
              s.tension = tension;
              s.taper = taper;
              s.level = level;
              const RigResult r = run(s, fs, frames);
              CAPTURE(fs);
              CAPTURE(model);
              CAPTURE(breath);
              CAPTURE(tension);
              CAPTURE(taper);
              require_stable(r, 2.0 * double(level));
            }
          }
        }
      }
      LaneSignals sweep(1, std::vector<float>(size_t(frames), 0.0f));
      for (int i = 0; i < frames; ++i) {
        const double t = double(i) / double(fs);
        sweep[0][size_t(i)] = float(0.6 + 0.6 * std::sin(2.0 * kPi * 3.0 * t));
      }
      for (float tension : (main_rate ? std::vector<float>{0.0f, 1.0f}
                                      : std::vector<float>{0.5f})) {
        for (float taper : (main_rate ? std::vector<float>{0.35f, 0.5f}
                                      : std::vector<float>{0.35f})) {
          Spec s;
          s.model = model;
          s.hz = 220.0;
          s.breath = 1.0f;
          s.breath_sig = &sweep;
          s.tension = tension;
          s.taper = taper;
          s.level = level;
          const RigResult r = run(s, fs, frames);
          CAPTURE(fs);
          CAPTURE(model);
          CAPTURE(tension);
          CAPTURE(taper);
          require_stable(r, 2.0 * double(level));
        }
      }
    }
  }
}

TEST_CASE("blown: Breath 1 output RMS matches the equal-loudness calibration and has no DC offset") {
  const float fs = 48000.0f;
  const int frames = aligned(int(fs * 2.5f));
  for (int model = 0; model < 3; ++model) {
    Spec s;
    s.model = model;
    s.hz = 220.0;
    s.breath = 1.0f;
    const RigResult r = run(s, fs, frames);
    const std::vector<float>& x = out_of(r);
    const double level = rms_range(x, int(fs), frames);
    double mean = 0.0;
    for (int i = int(fs); i < frames; ++i) mean += double(x[size_t(i)]);
    mean /= double(frames - int(fs));
    CAPTURE(model);
    CAPTURE(level);
    CAPTURE(mean);
    CHECK(std::fabs(level - 0.25) <= 0.005);
    CHECK(std::fabs(mean) <= 0.0015);
  }
}

TEST_CASE("blown: own cos and sincos match std:: in double across all quadrants") {
  const double two_pi = 6.283185307179586476925286766559;
  double max_sin = 0.0, max_cos = 0.0;
  for (int i = 0; i < 20001; ++i) {
    const double x = -4.0 * two_pi + double(i) * (8.0 * two_pi / 20000.0);
    double s = 0.0, c = 0.0;
    pmo::blown::dmath::sincos(x, s, c);
    const double cs = pmo::blown::dmath::cos(x);
    max_sin = std::max(max_sin, std::fabs(s - std::sin(x)));
    max_cos = std::max(max_cos, std::fabs(c - std::cos(x)));
    max_cos = std::max(max_cos, std::fabs(cs - std::cos(x)));
  }
  for (int q = 0; q < 16; ++q) {
    const double x = double(q) * two_pi / 16.0 - 0.37;
    double s = 0.0, c = 0.0;
    pmo::blown::dmath::sincos(x, s, c);
    max_sin = std::max(max_sin, std::fabs(s - std::sin(x)));
    max_cos = std::max(max_cos, std::fabs(c - std::cos(x)));
  }
  MESSAGE("dmath max errors sin=" << max_sin << " cos=" << max_cos);
  CHECK(max_sin <= 1.0e-9);
  CHECK(max_cos <= 1.0e-9);
}

TEST_CASE("blown: dmath sqrt and paired atan keep the reference fixed point bits") {
  auto bits64 = [](double x) {
    uint64_t u = 0;
    std::memcpy(&u, &x, sizeof(u));
    return u;
  };
  auto ref_sqrt = [](double x) {
    if (!(x > 0.0)) return 0.0;
    double y = x >= 1.0 ? x * 0.5 : 1.0;
    for (int i = 0; i < 24; ++i) y = 0.5 * (y + x / y);
    return y;
  };
  int sqrt_mismatch = 0;
  for (int i = 0; i < 20000; ++i) {
    const double e = -11.0 + 16.0 * double(i) / 20000.0;
    const double x = std::pow(10.0, e);
    sqrt_mismatch += bits64(pmo::blown::dmath::sqrt(x)) != bits64(ref_sqrt(x));
  }
  int atan_mismatch = 0;
  for (int64_t i = 0; i < 10000; ++i) {
    const double y0 = double((i * 7919) % 2000001 - 1000000) * 0.001;
    const double x0 = double((i * 104729) % 2000001 - 1000000) * 0.001;
    const double y1 = double((i * 15485863) % 2000001 - 1000000) * 0.001;
    const double x1 = double((i * 32452843) % 2000001 - 1000000) * 0.001;
    double a0 = 0.0, a1 = 0.0;
    pmo::blown::dmath::atan_ratio_pair(y0, x0, y1, x1, a0, a1);
    atan_mismatch += bits64(a0) != bits64(pmo::blown::dmath::atan_ratio(y0, x0));
    atan_mismatch += bits64(a1) != bits64(pmo::blown::dmath::atan_ratio(y1, x1));
  }
  CHECK(sqrt_mismatch == 0);
  CHECK(atan_mismatch == 0);
}

TEST_CASE("blown: Lip Breath 1 level holds a tight calibration against bore gain") {
  const float fs = 48000.0f;
  const int frames = aligned(int(fs * 2.5f));
  Spec s;
  s.model = 2;
  s.hz = 220.0;
  s.breath = 1.0f;
  const RigResult r = run(s, fs, frames);
  const double level = rms_range(out_of(r), int(fs), frames);
  CAPTURE(level);
  CHECK(std::fabs(level - 0.25) <= 0.0008);
}

struct ToneShape {
  double off_harmonic_db = 0.0;
  double centroid = 0.0;
};

ToneShape tone_shape(const std::vector<float>& x, int start, double hz, double fs) {
  const double f0 = f0_of(x, start, fs);
  REQUIRE(f0 > 0.0);
  const int count = int(x.size()) - start;
  double total = 0.0;
  for (int i = start; i < int(x.size()); ++i) total += double(x[size_t(i)]) * double(x[size_t(i)]);
  total /= double(count);
  double harmonic = 0.0, weighted = 0.0;
  for (int k = 1; k * f0 < 0.45 * fs && k <= 60; ++k) {
    const double a = dft_amp(x, start, count, f0 * k, fs);
    harmonic += 0.5 * a * a;
    weighted += 0.5 * a * a * k;
  }
  CAPTURE(hz);
  return {10.0 * std::log10(std::max(total - harmonic, 1.0e-12) / total), weighted / harmonic};
}

TEST_CASE("blown: Lip sings one periodic tone, with no second pitch beside the harmonics") {
  for (float fs : {48000.0f, 96000.0f}) {
    for (double hz : {110.0, 220.0, 440.0}) {
      for (float breath : {0.4f, 0.7f, 1.0f}) {
        Spec s;
        s.model = 2;
        s.hz = hz;
        s.breath = breath;
        s.noise = 0.0f;
        const RigResult r = run(s, fs, aligned(int(fs * 2.5f)));
        const ToneShape shape = tone_shape(out_of(r), int(fs), hz, fs);
        CAPTURE(fs);
        CAPTURE(hz);
        CAPTURE(breath);
        CAPTURE(shape.off_harmonic_db);
        CHECK(shape.off_harmonic_db <= -30.0);
      }
    }
  }
}

TEST_CASE("blown: Lip gets louder and brighter with Breath") {
  const float fs = 48000.0f;
  double level = 0.0, centroid = 0.0;
  for (float breath : {0.3f, 0.6f, 1.0f}) {
    Spec s;
    s.model = 2;
    s.hz = 220.0;
    s.breath = breath;
    s.noise = 0.0f;
    const RigResult r = run(s, fs, aligned(int(fs * 2.5f)));
    const double l = rms_range(out_of(r), int(fs), aligned(int(fs * 2.5f)));
    const ToneShape shape = tone_shape(out_of(r), int(fs), 220.0, fs);
    CAPTURE(breath);
    CAPTURE(l);
    CAPTURE(shape.centroid);
    CHECK(l > 1.4 * level);
    CHECK(shape.centroid > centroid);
    level = l;
    centroid = shape.centroid;
  }
}

TEST_CASE("blown: Lip starts without a thump below the note") {
  const float fs = 48000.0f;
  for (double hz : {110.0, 220.0, 440.0}) {
    Spec s;
    s.model = 2;
    s.hz = hz;
    s.breath = 0.8f;
    s.noise = 0.0f;
    const int frames = aligned(int(fs * 2.5f));
    const RigResult r = run(s, fs, frames);
    const std::vector<float>& x = out_of(r);
    const int period = int(std::lround(double(fs) / hz));
    double thump = 0.0;
    for (int start = 0; start + period < int(fs * 0.5f); ++start) {
      double mean = 0.0;
      for (int i = 0; i < period; ++i) mean += double(x[size_t(start + i)]);
      thump = std::max(thump, std::fabs(mean / double(period)));
    }
    const double steady = rms_range(x, int(fs), frames);
    CAPTURE(hz);
    CAPTURE(thump);
    CAPTURE(steady);
    CHECK(thump <= 0.2 * steady);
  }
}

double decibels(double x) { return 20.0 * std::log10(std::max(x, 1.0e-9)); }

double hz_of_note(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }

struct Note {
  double level_db = 0.0;
  double cents = 1.0e9;
  double centroid = 0.0;
  std::vector<double> harmonics_db;
};

Note listen(const Spec& s, float fs, float seconds = 1.6f) {
  const int frames = aligned(int(fs * seconds));
  const int start = frames / 2;
  const RigResult r = run(s, fs, frames);
  const std::vector<float>& x = out_of(r);
  Note note;
  note.level_db = decibels(rms_range(x, start, frames));
  const double f = f0_of(x, start, fs);
  if (f > 0.0) note.cents = 1200.0 * std::log2(f / s.hz);
  double power = 0.0, weighted = 0.0;
  for (int k = 1; k <= 24 && k * s.hz < 0.45 * fs; ++k) {
    const double a = dft_amp(x, start, frames - start, k * (f > 0.0 ? f : s.hz), fs);
    if (k <= 8) note.harmonics_db.push_back(decibels(a));
    power += a * a;
    weighted += a * a * k;
  }
  note.centroid = weighted / std::max(power, 1.0e-30);
  return note;
}

double spectrum_change(const Note& a, const Note& b) {
  double sum = 0.0;
  const size_t n = std::min(a.harmonics_db.size(), b.harmonics_db.size());
  for (size_t k = 0; k < n; ++k)
    sum += std::fabs(std::max(a.harmonics_db[k], -60.0) - std::max(b.harmonics_db[k], -60.0));
  return sum / double(std::max<size_t>(n, 1));
}

Spec spec_of(int model, double note) {
  Spec s;
  s.model = model;
  s.hz = hz_of_note(note);
  s.breath = 0.8f;
  return s;
}

TEST_CASE("blown: Reed and Jet speak by a quarter of the Breath travel on notes 36 to 96") {
  for (int model : {0, 1}) {
    for (double note : {36.0, 48.0, 60.0, 72.0, 84.0, 96.0}) {
      Spec s = spec_of(model, note);
      s.breath = 0.3f;
      const Note n = listen(s, 48000.0f);
      CAPTURE(model);
      CAPTURE(note);
      CHECK(n.level_db >= -30.0);
      CHECK(std::fabs(n.cents) <= 10.0);
    }
  }
}

TEST_CASE("blown: each step of Breath above the threshold is louder, without a sudden full level") {
  for (int model : {0, 1}) {
    for (double note : {45.0, 60.0, 81.0}) {
      double previous = -1.0e9, centroid = 0.0;
      for (float breath : {0.24f, 0.36f, 0.48f, 0.6f, 0.72f, 0.84f, 0.96f, 1.08f, 1.2f}) {
        Spec s = spec_of(model, note);
        s.breath = breath;
        const Note n = listen(s, 48000.0f);
        CAPTURE(model);
        CAPTURE(note);
        CAPTURE(breath);
        CAPTURE(previous);
        CAPTURE(n.level_db);
        CHECK(n.level_db >= previous + 0.7);
        if (previous > -1.0e8) CHECK(n.level_db <= previous + 6.0);
        CHECK(n.centroid > centroid);
        previous = n.level_db;
        centroid = n.centroid;
      }
    }
  }
}

TEST_CASE("blown: Tension changes the tone of Reed and Jet, not their pitch, and never chokes them") {
  for (int model : {0, 1}) {
    for (double note : {48.0, 60.0, 72.0}) {
      for (float breath : {0.4f, 0.8f, 1.1f}) {
        Spec s = spec_of(model, note);
        s.breath = breath;
        const Note middle = listen(s, 48000.0f);
        Note before;
        for (float tension : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
          s.tension = tension;
          const Note n = listen(s, 48000.0f);
          CAPTURE(model);
          CAPTURE(note);
          CAPTURE(breath);
          CAPTURE(tension);
          CHECK(std::fabs(n.level_db - middle.level_db) <= 4.0);
          CHECK(std::fabs(n.cents) <= 10.0);
          if (tension > 0.0f) CHECK(spectrum_change(before, n) >= 1.0);
          before = n;
        }
      }
    }
  }
}

TEST_CASE("blown: Brightness, Taper and Breath Noise have no silent zone") {
  for (int model : {0, 1}) {
    for (double note : {48.0, 60.0, 84.0}) {
      const Note normal = listen(spec_of(model, note), 48000.0f);
      auto check_sings = [&](const Spec& s, double limit_db) {
        const Note n = listen(s, 48000.0f);
        CAPTURE(model);
        CAPTURE(note);
        CAPTURE(s.brightness);
        CAPTURE(s.taper);
        CAPTURE(s.noise);
        CHECK(n.level_db >= normal.level_db - limit_db);
        CHECK(std::fabs(n.cents) <= 15.0);
      };
      for (float brightness : {1.0f, 1.5f, 2.0f, 4.0f, 40.0f, 100.0f}) {
        Spec s = spec_of(model, note);
        s.brightness = brightness;
        check_sings(s, 6.0);
      }
      for (float noise : {0.5f, 0.75f, 1.0f}) {
        Spec s = spec_of(model, note);
        s.noise = noise;
        check_sings(s, 3.0);
      }
      if (model == 1) continue;
      for (float taper : {0.0f, 0.05f, 0.1f, 0.2f, 0.45f}) {
        Spec s = spec_of(model, note);
        s.taper = taper;
        check_sings(s, 6.0);
      }
    }
  }
}

TEST_CASE("blown: the first notes and the last ones still sound") {
  for (int model : {0, 1}) {
    for (double note : {24.0, 30.0, 115.0, 120.0}) {
      const Note n = listen(spec_of(model, note), 48000.0f, 3.0f);
      CAPTURE(model);
      CAPTURE(note);
      CAPTURE(n.level_db);
      CHECK(n.level_db >= -20.0);
    }
  }
}

TEST_CASE("blown: Reed and Jet keep their pitch over Breath, Tension and notes 36 to 96") {
  for (int model : {0, 1}) {
    for (int note = 36; note <= 96; note += 5) {
      for (float breath : {0.3f, 0.6f, 1.2f}) {
        for (float tension : {0.0f, 1.0f}) {
          Spec s = spec_of(model, note);
          s.breath = breath;
          s.tension = tension;
          const Note n = listen(s, 48000.0f);
          CAPTURE(model);
          CAPTURE(note);
          CAPTURE(breath);
          CAPTURE(tension);
          CHECK(std::fabs(n.cents) <= 10.0);
        }
      }
    }
  }
}

TEST_CASE("blown: a breath that swells in never lands on another register") {
  const float fs = 48000.0f;
  const int frames = aligned(int(fs * 1.6f));
  for (int model : {0, 1}) {
    for (int note = 41; note <= 90; note += 7) {
      for (float seconds : {0.02f, 0.07f, 0.3f}) {
        for (float breath : {0.5f, 0.8f, 1.0f}) {
          LaneSignals swell(1, std::vector<float>(size_t(frames), breath));
          for (int i = 0; i < int(seconds * fs); ++i)
            swell[0][size_t(i)] = breath * float(i) / (seconds * fs);
          Spec s = spec_of(model, note);
          s.breath_sig = &swell;
          const Note n = listen(s, fs);
          CAPTURE(model);
          CAPTURE(note);
          CAPTURE(seconds);
          CAPTURE(breath);
          CHECK(std::fabs(n.cents) <= 10.0);
        }
      }
    }
  }
}

TEST_CASE("blown: Reed and Jet attacks are prompt from note 36 to 96") {
  const float fs = 48000.0f;
  for (int model : {0, 1}) {
    for (double note : {36.0, 48.0, 60.0, 72.0, 84.0, 96.0}) {
      const Spec s = spec_of(model, note);
      const int frames = aligned(int(fs * 2.0f));
      const RigResult r = run(s, fs, frames);
      const std::vector<float>& x = out_of(r);
      const double steady = rms_range(x, frames / 2, frames);
      const int window = int(double(fs) / s.hz) + 1;
      int start = 0;
      while (start + window < frames && rms_range(x, start, start + window) < 0.7 * steady)
        start += window / 4 + 1;
      const double periods = double(start) / double(window);
      CAPTURE(model);
      CAPTURE(note);
      CAPTURE(periods);
      CHECK(periods <= 28.0);
    }
  }
}

TEST_CASE("blown: the default Reed and Jet stay close to the sound of version 1.0") {
  const std::vector<double> reed = {-11.5, -17.5, -27.5, -30.5, -37.5};
  const std::vector<double> jet = {-10.4, -29.4, -24.4, -31.4, -40.4};
  for (int model : {0, 1}) {
    const std::vector<double>& known = model == 0 ? reed : jet;
    const Note n = listen(spec_of(model, 57.0), 48000.0f);
    CAPTURE(model);
    CHECK(std::fabs(n.level_db - (model == 0 ? -13.5 : -13.1)) <= 1.5);
    CHECK(std::fabs(n.harmonics_db[0] - known[0]) <= 2.0);
    CHECK(std::fabs(n.harmonics_db[1] - known[1]) <= 6.0);
  }
}

TEST_CASE("blown: a loud In never makes Reed or Jet run away, at any note, rate or setting") {
  uint32_t state = 7;
  auto random = [&] {
    state = state * 1664525u + 1013904223u;
    return float(state >> 8) / 16777216.0f;
  };
  auto pick = [&](float low, float high) {
    const float choice = random();
    if (choice < 0.25f) return low;
    if (choice < 0.5f) return high;
    return low + (high - low) * random();
  };
  for (int round = 0; round < 400; ++round) {
    const float fs = kRates[round % 3];
    const int frames = aligned(int(fs * 2.0f));
    LaneSignals in(1, std::vector<float>(size_t(frames)));
    const int half = std::max(1, int(fs * pick(0.0001f, 0.01f)));
    for (int i = 0; i < frames; ++i)
      in[0][size_t(i)] = round % 2 ? 4.0f * random() - 2.0f : (i / half % 2 ? 2.0f : -2.0f);
    Spec s = spec_of(round / 2 % 2, round % 5 ? pick(0.0f, 127.0f) : pick(100.0f, 127.0f));
    s.breath = pick(0.0f, 1.2f);
    s.noise = pick(0.0f, 1.0f);
    s.tension = pick(0.0f, 1.0f);
    s.taper = pick(0.0f, 0.5f);
    s.brightness = pick(1.0f, 100.0f);
    s.in = &in;
    const RigResult r = run(s, fs, frames);
    double peak = 0.0;
    for (float x : out_of(r)) peak = std::isfinite(x) ? std::max(peak, std::fabs(double(x))) : 1.0e9;
    CAPTURE(round);
    CAPTURE(s.hz);
    CAPTURE(peak);
    CHECK(peak <= 12.0);
  }
}

TEST_CASE("blown: Jet passes In without a step while Pitch glides or shakes across a period of 32 samples") {
  for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const int frames = aligned(int(fs * 3.0f));
    const float border = note_for_hz(double(fs) / 32.0);
    LaneSignals in(1, std::vector<float>(size_t(frames)));
    for (int i = 0; i < frames; ++i)
      in[0][size_t(i)] = float(0.25 * std::sin(2.0 * kPi * 220.0 * double(i) / double(fs)));
    for (bool vibrato : {false, true}) {
      LaneSignals pitch(1, std::vector<float>(size_t(frames)));
      for (int i = 0; i < frames; ++i) {
        const double t = double(i) / double(fs);
        pitch[0][size_t(i)] = vibrato ? border + float(0.5 * std::sin(2.0 * kPi * 5.5 * t))
                                      : border - 4.0f + float(8.0 * t / 3.0);
      }
      Spec s = spec_of(1, 90.0);
      s.breath = 0.0f;
      s.noise = 0.0f;
      s.in = &in;
      s.pitch_sig = &pitch;
      const RigResult r = run(s, fs, frames);
      const std::vector<float>& x = out_of(r);
      const int start = int(fs * 0.5f);
      double peak = 0.0;
      double step = 0.0;
      for (int i = start; i < frames; ++i) {
        peak = std::max(peak, std::fabs(double(x[size_t(i)])));
        step = std::max(step, std::fabs(double(x[size_t(i)]) - double(x[size_t(i - 1)])));
      }
      CAPTURE(fs);
      CAPTURE(vibrato);
      CAPTURE(peak);
      CAPTURE(step);
      CHECK(peak > 1.0e-4);
      CHECK(step <= 1.5 * peak * 2.0 * kPi * 220.0 / double(fs));
    }
  }
}

TEST_CASE("blown: max_silent_frames covers the way through the Jet bore at every note") {
  const float fs = 48000.0f;
  for (double note : {48.0, 84.0, 89.0, 90.5, 91.0, 92.0, 93.0, 96.0, 108.0}) {
    ModuleRig rig = ModuleRig::of<Blown>(RigConfig{.lanes = 1, .block = 16, .sample_rate = fs});
    const int frames = 2048;
    const int impulse = 512;
    LaneSignals in = const_lanes(1, frames, 0.0f);
    in[0][size_t(impulse)] = 1.0f;
    rig.set_inlet(Blown::kIn, in);
    rig.set_param(Blown::kModel, const_lanes(1, frames, 1.0f));
    rig.set_param(Blown::kPitch, const_lanes(1, frames, float(note)));
    rig.set_param(Blown::kBreath, const_lanes(1, frames, 0.0f));
    rig.set_param(Blown::kBreathNoise, const_lanes(1, frames, 0.0f));
    const RigResult r = rig.run(frames);
    const std::vector<float>& x = out_of(r);
    double peak = 0.0;
    for (float v : x) peak = std::max(peak, std::fabs(double(v)));
    int first = impulse;
    while (first < frames && std::fabs(double(x[size_t(first)])) < 0.5 * peak) ++first;
    CAPTURE(note);
    CAPTURE(rig.max_silent_frames());
    CHECK(peak > 0.0);
    CHECK(first - impulse <= rig.max_silent_frames());
  }
}

TEST_CASE("blown: CPU bench at 48 kHz, block 16, 16 Lanes with audio-rate Pitch is within 0.5 percent of one core per Voice for each Model") {
  const int frames = 48000;
  const float pitch_note = note_for_hz(220.0);
  const LaneSignals pitch = sweep_lanes(16, frames, pitch_note - 0.05f, pitch_note + 0.05f);
  for (int model = 0; model < 3; ++model) {
    ModuleRig rig = ModuleRig::of<Blown>(
        RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 53});
    rig.set_inlet(Blown::kIn, const_lanes(16, frames, 0.0f));
    rig.set_param(Blown::kModel, const_lanes(16, frames, float(model)));
    rig.set_param(Blown::kPitch, pitch);
    rig.set_param(Blown::kBreath, const_lanes(16, frames, 1.0f));
    rig.set_param(Blown::kBreathNoise, const_lanes(16, frames, 0.02f));
    rig.set_param(Blown::kTension, const_lanes(16, frames, 0.5f));
    rig.set_param(Blown::kTaper, const_lanes(16, frames, 0.35f));
    rig.set_param(Blown::kBrightness, const_lanes(16, frames, 10.0f));
    rig.set_param(Blown::kLevel, const_lanes(16, frames, 1.0f));
    const double ns = rig.bench(1.0);
    const char* names[3] = {"Reed", "Jet", "Lip"};
    std::printf("BENCH blown model=%s ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
                names[model], ns, percent_of_one_core(ns));
    CHECK(std::isfinite(ns));
    CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    CHECK(ns <= 5.0e6);
#endif
  }
}

TEST_CASE("blown: Lip holds its resonance below the Nyquist frequency on the highest notes") {
  constexpr float kEcoRate = 22050.0f;
  constexpr int kFrames = 8000;
  Spec at_limit;
  at_limit.model = 2;
  at_limit.hz = 8000.0;
  at_limit.noise = 0.0f;
  at_limit.tension = 0.9f;
  Spec above = at_limit;
  above.tension = 1.0f;
  const RigResult a = run(at_limit, kEcoRate, kFrames);
  const RigResult b = run(above, kEcoRate, kFrames);
  int different = 0;
  for (size_t i = 0; i < size_t(kFrames); ++i)
    if (pmot::bits(out_of(a)[i]) != pmot::bits(out_of(b)[i])) ++different;
  CHECK(different == 0);
}
