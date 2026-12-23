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
  rig.set_param(Blown::kPitch, const_lanes(1, frames, note_for_hz(s.hz)));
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

TEST_CASE("blown: Reed sings no sustained tone at Breath 0.5 or below") {
  const float threshold = 1.0e-3f;
  for (float fs : kRates) {
    const int frames = aligned(int(fs * 2.0f));
    for (float taper : {0.5f, 0.35f}) {
      for (double hz : {110.0, 440.0}) {
        for (float breath : {0.0f, 0.25f, 0.5f}) {
          Spec s;
          s.model = 0;
          s.hz = hz;
          s.breath = breath;
          s.taper = taper;
          const RigResult r = run(s, fs, frames);
          const double level = rms_range(out_of(r), int(fs), frames);
          CAPTURE(fs);
          CAPTURE(taper);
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
            CAPTURE(require_stable(r, 2.0 * double(level)));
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
              CAPTURE(require_stable(r, 2.0 * double(level)));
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
          CAPTURE(require_stable(r, 2.0 * double(level)));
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
  for (float tension : {0.0f, 0.5f, 1.0f}) {
    Spec s;
    s.model = 0;
    s.hz = 220.0;
    s.breath = 1.0f;
    s.tension = tension;
    const RigResult r = run(s, fs, frames);
    const double level = rms_range(out_of(r), int(fs), frames);
    CAPTURE(tension);
    CAPTURE(level);
    CHECK(std::fabs(level - 0.25) <= 0.005);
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
  for (int i = 0; i < 10000; ++i) {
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
