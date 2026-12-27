// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/engine.h>
#include <pmo/param_map.h>
#include <pmo/testing/module_rig.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "knob_steps.h"
#include "module_checks.h"
#include "noise/noise.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::noise::Noise;
using pmo::noise::NoiseScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

RigResult run_noise(int lanes, int frames, float sr, float color, float density, float rate,
                    float seed, const LaneSignals* clock = nullptr) {
  ModuleRig rig = ModuleRig::of<Noise>(
      RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = sr, .seed = 17});
  if (clock) rig.set_inlet(Noise::kClock, *clock);
  rig.set_param(Noise::kColor, const_lanes(lanes, frames, color));
  rig.set_param(Noise::kDensity, const_lanes(lanes, frames, density));
  rig.set_param(Noise::kRate, const_lanes(lanes, frames, rate));
  rig.set_param(Noise::kSeed, const_lanes(lanes, frames, seed));
  return rig.run(frames);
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
    const double ang = -2.0 * 3.141592653589793 / double(len);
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

double fitted_slope_db_per_octave(const std::vector<float>& x, double sr) {
  constexpr int kSeg = 65536;
  std::vector<double> win(static_cast<size_t>(kSeg));
  for (int i = 0; i < kSeg; ++i)
    win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(kSeg - 1));
  std::vector<double> psd(size_t(kSeg / 2 + 1), 0.0);
  int segs = 0;
  std::vector<double> re(static_cast<size_t>(kSeg));
  std::vector<double> im(static_cast<size_t>(kSeg));
  for (size_t start = 0; start + size_t(kSeg) <= x.size(); start += size_t(kSeg)) {
    for (int i = 0; i < kSeg; ++i) {
      re[size_t(i)] = double(x[start + size_t(i)]) * win[size_t(i)];
      im[size_t(i)] = 0.0;
    }
    fft_inplace(re, im);
    for (int i = 0; i <= kSeg / 2; ++i)
      psd[size_t(i)] += re[size_t(i)] * re[size_t(i)] + im[size_t(i)] * im[size_t(i)];
    ++segs;
  }
  REQUIRE(segs > 0);
  std::vector<double> logf, level;
  double lo = 50.0;
  while (lo < 10000.0) {
    const double hi = lo * std::pow(2.0, 1.0 / 6.0);
    double sum = 0.0;
    int cnt = 0;
    const int i0 = int(std::ceil(lo * double(kSeg) / sr));
    const int i1 = int(std::floor(hi * double(kSeg) / sr));
    for (int i = i0; i <= i1 && i <= kSeg / 2; ++i) {
      if (i > 0) {
        sum += psd[size_t(i)];
        ++cnt;
      }
    }
    REQUIRE(cnt > 0);
    logf.push_back(std::log2(std::sqrt(lo * hi)));
    level.push_back(10.0 * std::log10(sum / double(cnt)));
    lo = hi;
  }
  const double n = double(logf.size());
  double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
  for (size_t i = 0; i < logf.size(); ++i) {
    sx += logf[i];
    sy += level[i];
    sxx += logf[i] * logf[i];
    sxy += logf[i] * level[i];
  }
  return (n * sxy - sx * sy) / (n * sxx - sx * sx);
}

double correlation(const std::vector<float>& a, const std::vector<float>& b) {
  const double n = double(a.size());
  double ma = 0.0, mb = 0.0;
  for (size_t i = 0; i < a.size(); ++i) {
    ma += double(a[i]);
    mb += double(b[i]);
  }
  ma /= n;
  mb /= n;
  double sab = 0.0, saa = 0.0, sbb = 0.0;
  for (size_t i = 0; i < a.size(); ++i) {
    const double da = double(a[i]) - ma, db = double(b[i]) - mb;
    sab += da * db;
    saa += da * da;
    sbb += db * db;
  }
  return sab / std::sqrt(saa * sbb);
}

struct Plateau {
  size_t start = 0;
  size_t len = 0;
  float value = 0.0f;
};

std::vector<Plateau> plateaus(const std::vector<float>& x, size_t min_len) {
  std::vector<Plateau> out;
  size_t i = 0;
  while (i < x.size()) {
    size_t j = i + 1;
    while (j < x.size() && x[j] == x[i]) ++j;
    if (j - i >= min_len) out.push_back(Plateau{i, j - i, x[i]});
    i = j;
  }
  return out;
}

LaneSignals modulated(int lanes, int frames, float lo, float hi, double freq, double sr) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  const double mid = 0.5 * (double(lo) + double(hi)), half = 0.5 * (double(hi) - double(lo));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] =
          float(mid + half * std::sin(2.0 * 3.141592653589793 * freq * double(i) / sr + 0.7 * l));
  return s;
}

}

enum class SeedRoute { Once, PerVoice, PerVoiceSlot };

std::vector<float> engine_noise(int block, int frames, float start_seed, int change_frame, float new_seed,
                                SeedRoute route = SeedRoute::Once) {
  pmo::Patch patch;
  patch.settings.block_size = block;
  patch.settings.polyphony = 1;
  patch.settings.seed = 23;
  patch.settings.safety_limiter = false;
  pmo::PatchModule noise;
  noise.id = 1;
  noise.type = "noise";
  noise.params["color"] = 1.0;
  noise.params["density"] = 0.0;
  noise.params["rate"] = 0.0;
  noise.params["seed"] = double(start_seed);
  patch.modules.push_back(noise);
  pmo::PatchModule out;
  out.id = 2;
  out.type = "audio_out";
  patch.modules.push_back(out);
  for (const char* inlet : {"left", "right"}) {
    pmo::PatchCable cable;
    cable.from.module = 1;
    cable.from.outlet = "out";
    cable.to.module = 2;
    cable.to.inlet = inlet;
    patch.cables.push_back(cable);
  }
  if (route != SeedRoute::Once) {
    pmo::PatchModule notes;
    notes.id = 3;
    notes.type = "note_in";
    patch.modules.push_back(notes);
    pmo::PatchCable voice;
    voice.from.module = 3;
    voice.from.outlet = "gate";
    voice.to.module = 1;
    voice.to.param = "density";
    voice.amount = 0.0;
    patch.cables.push_back(voice);
    pmo::ExposedControl seed;
    seed.module = 1;
    seed.param = "seed";
    patch.exposed.push_back(seed);
  }
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  const int latency = engine.latency();
  const int total = frames + latency;
  std::vector<float> zeros(static_cast<size_t>(total), 0.0f);
  std::vector<float> left(static_cast<size_t>(total), 0.0f);
  std::vector<float> right(static_cast<size_t>(total), 0.0f);
  int at = 0;
  bool sent = false;
  while (at < total) {
    const int n = std::min(512, total - at);
    std::vector<pmo::Event> events;
    if (at == 0 && route != SeedRoute::Once) {
      pmo::Event note;
      note.kind = pmo::Event::NoteOn;
      note.key = 60;
      note.velocity = 1.0f;
      events.push_back(note);
    }
    if (!sent && change_frame >= at && change_frame < at + n) {
      pmo::Event event;
      event.kind = pmo::Event::Param;
      event.frame = change_frame - at;
      event.module = 1;
      event.index = int(Noise::kSeed);
      event.value = new_seed;
      if (route == SeedRoute::PerVoiceSlot) {
        event.kind = pmo::Event::Slot;
        event.index = 0;
        event.value = pmo::slot_from_param(Noise::info.params[size_t(Noise::kSeed)], new_seed);
      }
      events.push_back(event);
      sent = true;
    }
    const float* in[2] = {zeros.data() + at, zeros.data() + at};
    float* to[2] = {left.data() + at, right.data() + at};
    engine.process(in, to, n, pmo::Transport{}, events);
    at += n;
  }
  return std::vector<float>(left.begin() + latency, left.end());
}

TEST_CASE("noise: ports and Parameters match the ticket") {
  REQUIRE(Noise::info.inlets.size() == 1);
  CHECK(std::string(Noise::info.inlets[0].id) == "clock");
  REQUIRE(Noise::info.outlets.size() == 1);
  CHECK(std::string(Noise::info.outlets[0].id) == "out");
  const auto& params = Noise::info.params;
  CHECK(params[size_t(Noise::kColor)].min == 0.0f);
  CHECK(params[size_t(Noise::kColor)].max == 3.0f);
  CHECK(params[size_t(Noise::kColor)].def == 1.0f);
  CHECK(params[size_t(Noise::kDensity)].min == 0.0f);
  CHECK(params[size_t(Noise::kDensity)].max == 10000.0f);
  CHECK(params[size_t(Noise::kDensity)].def == 0.0f);
  CHECK(params[size_t(Noise::kRate)].min == 0.0f);
  CHECK(params[size_t(Noise::kRate)].max == 127.0f);
  CHECK(params[size_t(Noise::kRate)].def == params[size_t(Noise::kRate)].min);
  CHECK(params[size_t(Noise::kRate)].unit == pmo::Unit::Semitones);
  CHECK(params[size_t(Noise::kSeed)].min == 0.0f);
  CHECK(params[size_t(Noise::kSeed)].def == 0.0f);
  CHECK(params[size_t(Noise::kSeed)].jump);
  CHECK_FALSE(params[size_t(Noise::kColor)].jump);
}

TEST_CASE("noise: spectral slopes are within 1 dB per octave at 44.1, 48 and 96 kHz") {
  const std::pair<float, double> colours[4] = {{0.0f, 6.0}, {1.0f, 0.0}, {2.0f, -3.0}, {3.0f, -6.0}};
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    const int frames = int(60.0 * sr);
    const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
    for (const auto& [colour, expected] : colours) {
      CAPTURE(sr);
      CAPTURE(colour);
      CAPTURE(expected);
      const RigResult r = run_noise(1, frames, sr, colour, 0.0f, rate_min, 12345.0f);
      const double slope = fitted_slope_db_per_octave(r.outlets[size_t(Noise::kOut)][0], sr);
      CAPTURE(slope);
      MESSAGE("slope sr=", sr, " colour=", colour, " slope=", slope);
      CHECK(std::fabs(slope - expected) <= 1.0);
    }
  }
}

TEST_CASE("noise: the same Seed on the same Lane is bit-identical in two runs") {
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  for (float colour : {0.0f, 0.7f, 1.0f, 2.0f, 3.0f}) {
    CAPTURE(colour);
    const RigResult a = run_noise(2, 48000, kSr, colour, 37.0f, rate_min, 999.0f);
    const RigResult b = run_noise(2, 48000, kSr, colour, 37.0f, rate_min, 999.0f);
    require_bit_exact(a.outlets[size_t(Noise::kOut)], b.outlets[size_t(Noise::kOut)]);
  }
}

TEST_CASE("noise: two Lanes or two Seeds are decorrelated over 10 s") {
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  constexpr int kFrames = 480000;
  const RigResult lanes = run_noise(2, kFrames, kSr, 1.0f, 0.0f, rate_min, 555.0f);
  const double lane_corr =
      correlation(lanes.outlets[size_t(Noise::kOut)][0], lanes.outlets[size_t(Noise::kOut)][1]);
  CAPTURE(lane_corr);
  CHECK(std::fabs(lane_corr) < 0.01);
  const RigResult a = run_noise(1, kFrames, kSr, 1.0f, 0.0f, rate_min, 111.0f);
  const RigResult b = run_noise(1, kFrames, kSr, 1.0f, 0.0f, rate_min, 222.0f);
  const double seed_corr =
      correlation(a.outlets[size_t(Noise::kOut)][0], b.outlets[size_t(Noise::kOut)][0]);
  CAPTURE(seed_corr);
  CHECK(std::fabs(seed_corr) < 0.01);
}

TEST_CASE("noise: grain counts follow the Poisson law and Density 0 is the colour alone") {
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  constexpr int kFrames = 480000;
  const RigResult base = run_noise(1, kFrames, kSr, 1.0f, 0.0f, rate_min, 4242.0f);
  const std::vector<float>& x0 = base.outlets[size_t(Noise::kOut)][0];
  CHECK(peak_abs(base.outlets[size_t(Noise::kOut)]) <= 0.750001);
  for (float density : {1.0f, 5.0f, 20.0f}) {
    CAPTURE(density);
    const RigResult r = run_noise(1, kFrames, kSr, 1.0f, density, rate_min, 4242.0f);
    const std::vector<float>& x = r.outlets[size_t(Noise::kOut)][0];
    long count = 0;
    double gain = 1e9;
    int since_rise = 1000;
    for (size_t i = 0; i < x.size(); ++i) {
      ++since_rise;
      if (std::fabs(x[i]) > 0.74f || std::fabs(x0[i]) < 1e-3f) continue;
      const double now = double(x[i]) / double(x0[i]);
      if (now > gain * 1.02) {
        if (since_rise > 48) ++count;
        since_rise = 0;
      }
      gain = now;
    }
    const double expected = 10.0 * double(density);
    CAPTURE(count);
    CAPTURE(expected);
    CHECK(std::fabs(double(count) - expected) <= 4.0 * std::sqrt(expected));
  }
}

double grain_depth(const std::vector<float>& x, float sr) {
  const size_t window = size_t(sr * 0.005f);
  std::vector<double> power;
  double mean = 0.0;
  for (size_t start = 1; start + window <= x.size(); start += window) {
    double sum = 0.0;
    for (size_t i = start; i < start + window; ++i) sum += std::pow(double(x[i]) - double(x[i - 1]), 2.0);
    power.push_back(sum);
    mean += sum;
  }
  mean /= double(power.size());
  double spread = 0.0;
  for (const double p : power) spread += (p / mean - 1.0) * (p / mean - 1.0);
  return std::sqrt(spread / double(power.size()));
}

TEST_CASE("noise: Density goes from continuous noise through crackle to dense grains at every Color and an even level") {
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  const float densities[] = {5.0f, 16.0f, 39.0f, 90.0f, 200.0f, 440.0f, 965.0f, 2100.0f, 4600.0f, 10000.0f};
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    const int frames = int(sr) * 8;
    for (float color : {0.0f, 0.5f, 1.0f, 2.0f, 3.0f}) {
      const std::vector<float> smooth =
          run_noise(1, frames, sr, color, 0.0f, rate_min, 5.0f).outlets[size_t(Noise::kOut)][0];
      const double level = pmot::knob_steps::level_db(smooth);
      double before = grain_depth(smooth, sr);
      std::vector<double> bands = pmot::knob_steps::band_power(smooth, 0, sr);
      double level_before = level;
      CHECK(before < 0.45);
      double deepest = 0.0;
      for (float density : densities) {
        const std::vector<float> x =
            run_noise(1, frames, sr, color, density, rate_min, 5.0f).outlets[size_t(Noise::kOut)][0];
        const double depth = grain_depth(x, sr);
        CAPTURE(sr);
        CAPTURE(color);
        CAPTURE(density);
        const double loudness = pmot::knob_steps::level_db(x);
        const std::vector<double> bands_now = pmot::knob_steps::band_power(x, 0, sr);
        const double heard = std::fabs(20.0 * std::log10(depth / before)) + std::fabs(loudness - level_before) +
                             pmot::knob_steps::spectral_change_db(bands_now, bands);
        CHECK(heard > 0.6);
        CHECK(std::fabs(loudness - level) < 3.5);
        before = depth;
        level_before = loudness;
        bands = bands_now;
        deepest = std::max(deepest, depth);
      }
      CHECK(deepest > 0.8);
      CHECK(before < 0.5);
    }
  }
}

TEST_CASE("noise: loud grains are rounded, not cut flat, at every Color") {
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  for (float color : {0.0f, 1.0f, 2.0f, 3.0f})
    for (float density : {20.0f, 100.0f, 1000.0f, 10000.0f}) {
      const std::vector<float> x =
          run_noise(1, 96000, kSr, color, density, rate_min, 5.0f).outlets[size_t(Noise::kOut)][0];
      int flat = 0;
      for (size_t i = 1; i < x.size(); ++i) flat += x[i] == x[i - 1];
      CAPTURE(color);
      CAPTURE(density);
      CHECK(flat < 5);
    }
}

TEST_CASE("noise: leaving Density 0 is continuous") {
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  for (float color : {0.0f, 1.0f, 2.0f, 3.0f}) {
    const RigResult off = run_noise(1, 48000, kSr, color, 0.0f, rate_min, 5.0f);
    const RigResult on = run_noise(1, 48000, kSr, color, 0.001f, rate_min, 5.0f);
    double worst = 0.0;
    for (size_t i = 0; i < 48000; ++i)
      worst = std::max(worst, std::fabs(double(off.outlets[0][0][i]) - double(on.outlets[0][0][i])));
    CHECK(worst < 0.001);
  }
}

TEST_CASE("noise: clocked at note 69 changes 440 times per second and holds between changes") {
  constexpr int kFrames = 480000;
  const RigResult r = run_noise(1, kFrames, kSr, 1.0f, 0.0f, 69.0f, 777.0f);
  const std::vector<float>& x = r.outlets[size_t(Noise::kOut)][0];
  const std::vector<Plateau> held = plateaus(x, 4);
  REQUIRE(held.size() >= 2);
  const double changes = double(held.size() - 1);
  CAPTURE(changes);
  CHECK(std::fabs(changes - 4400.0) <= 0.001 * 4400.0);
  for (size_t p = 1; p < held.size(); ++p) {
    const size_t gap = held[p].start - (held[p - 1].start + held[p - 1].len);
    CAPTURE(p);
    CHECK(gap <= 2);
    CHECK(held[p].value != held[p - 1].value);
  }
}

TEST_CASE("noise: a rising edge at Clock takes one new value in that exact sample") {
  constexpr int kFrames = 20000;
  constexpr int kEdge = 10000;
  LaneSignals clock(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = kEdge; i < kFrames; ++i) clock[0][size_t(i)] = 1.0f;
  const RigResult r = run_noise(1, kFrames, kSr, 1.0f, 0.0f, 45.0f, 31337.0f, &clock);
  const std::vector<float>& x = r.outlets[size_t(Noise::kOut)][0];
  for (int i = kEdge - 10; i < kEdge; ++i) CHECK(x[size_t(i)] == x[size_t(kEdge - 1)]);
  CHECK(x[size_t(kEdge)] != x[size_t(kEdge - 1)]);
  for (int i = kEdge + 1; i < kEdge + 11; ++i) CHECK(x[size_t(i)] == x[size_t(kEdge)]);
}

TEST_CASE("noise: at its lowest setting Rate means every sample") {
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  const RigResult r = run_noise(1, 48000, kSr, 1.0f, 0.0f, rate_min, 60606.0f);
  const std::vector<float>& x = r.outlets[size_t(Noise::kOut)][0];
  long equal_adjacent = 0;
  for (size_t i = 1; i < x.size(); ++i)
    if (x[i] == x[i - 1]) ++equal_adjacent;
  CAPTURE(equal_adjacent);
  CHECK(equal_adjacent == 0);
}

TEST_CASE("noise: 60 s stability at every Color, Density maximum and Rate maximum, audio-rate modulation") {
  constexpr int kFrames = 60 * 48000;
  const float density_max = Noise::info.params[size_t(Noise::kDensity)].max;
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  const float rate_max = Noise::info.params[size_t(Noise::kRate)].max;
  const LaneSignals density = modulated(1, kFrames, 0.0f, density_max, 11.0, kSr);
  const LaneSignals rate = modulated(1, kFrames, rate_min, rate_max, 7.0, kSr);
  for (float colour : {0.0f, 1.0f, 2.0f, 3.0f}) {
    CAPTURE(colour);
    ModuleRig rig = ModuleRig::of<Noise>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr, .seed = 23});
    rig.set_param(Noise::kColor, const_lanes(1, kFrames, colour));
    rig.set_param(Noise::kDensity, density);
    rig.set_param(Noise::kRate, rate);
    rig.set_param(Noise::kSeed, const_lanes(1, kFrames, 2468.0f));
    const RigResult r = rig.run(kFrames);
    CHECK(require_stable(r, 1.0) <= 1.0);
  }
}

TEST_CASE("noise: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 8192;
  const float colour_cycle[6] = {0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f};
  const float density_cycle[6] = {0.0f, 10.0f, 100.0f, 1000.0f, 10000.0f, 3.5f};
  const float rate_cycle[6] = {0.0f, 69.0f, 45.0f, 127.0f, 12.0f, 88.0f};
  const float seed_cycle[6] = {0.0f, 1.0f, 12345.0f, 999999.0f, 16777215.0f, 77.0f};
  for (int lanes : {1, 4, 5, 16}) {
    CAPTURE(lanes);
    std::vector<float> colours(static_cast<size_t>(lanes));
    std::vector<float> densities(static_cast<size_t>(lanes));
    std::vector<float> rates(static_cast<size_t>(lanes));
    std::vector<float> seeds(static_cast<size_t>(lanes));
    LaneSignals clock(lanes, std::vector<float>(size_t(kFrames)));
    for (int l = 0; l < lanes; ++l) {
      colours[size_t(l)] = colour_cycle[size_t(l % 6)];
      densities[size_t(l)] = density_cycle[size_t(l % 6)];
      rates[size_t(l)] = rate_cycle[size_t(l % 6)];
      seeds[size_t(l)] = seed_cycle[size_t(l % 6)];
      for (int i = 0; i < kFrames; ++i)
        clock[size_t(l)][size_t(i)] = ((i / (613 + l * 77)) % 2 == 0) ? 0.0f : 1.0f;
    }
    auto rig_of = [&](auto tag) {
      using M = decltype(tag);
      ModuleRig rig = ModuleRig::of<M>(
          RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = kSr, .seed = 31});
      rig.set_inlet(Noise::kClock, clock);
      rig.set_param(Noise::kColor, const_per_lane(colours, kFrames));
      rig.set_param(Noise::kDensity, const_per_lane(densities, kFrames));
      rig.set_param(Noise::kRate, const_per_lane(rates, kFrames));
      rig.set_param(Noise::kSeed, const_per_lane(seeds, kFrames));
      return rig;
    };
    ModuleRig rs = rig_of(NoiseScalar{});
    ModuleRig rv = rig_of(Noise{});
    require_bit_exact(rs.run(kFrames).outlets[size_t(Noise::kOut)],
                      rv.run(kFrames).outlets[size_t(Noise::kOut)]);
  }
}

namespace {

double band_level_db(const std::vector<float>& x, double sr) {
  constexpr int kSeg = 16384;
  std::vector<double> win(static_cast<size_t>(kSeg));
  for (int i = 0; i < kSeg; ++i)
    win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(kSeg - 1));
  std::vector<double> psd(size_t(kSeg / 2 + 1), 0.0);
  int segs = 0;
  std::vector<double> re(static_cast<size_t>(kSeg));
  std::vector<double> im(static_cast<size_t>(kSeg));
  for (size_t start = 0; start + size_t(kSeg) <= x.size(); start += size_t(kSeg)) {
    for (int i = 0; i < kSeg; ++i) {
      re[size_t(i)] = double(x[start + size_t(i)]) * win[size_t(i)];
      im[size_t(i)] = 0.0;
    }
    fft_inplace(re, im);
    for (int i = 0; i <= kSeg / 2; ++i)
      psd[size_t(i)] += re[size_t(i)] * re[size_t(i)] + im[size_t(i)] * im[size_t(i)];
    ++segs;
  }
  REQUIRE(segs > 0);
  double sum = 0.0;
  int cnt = 0;
  const int i0 = int(std::ceil(100.0 * double(kSeg) / sr));
  const int i1 = int(std::floor(1000.0 * double(kSeg) / sr));
  for (int i = i0; i <= i1; ++i) {
    sum += psd[size_t(i)];
    ++cnt;
  }
  REQUIRE(cnt > 0);
  return 10.0 * std::log10(sum / (double(cnt) * double(segs) * sr));
}

LaneSignals run_direct(bool partial_reset, float colour) {
  constexpr int kBlocks = 200;
  constexpr int kResetBlock = 100;
  Noise mod;
  mod.prepare(pmo::Setup{kSr, kBlock});
  mod.reset(pmo::m4::all());
  std::array<pmo::f4, kBlock> clock{}, col{}, den{}, rate{}, seed{}, out{};
  const pmo::f4* ins[1] = {clock.data()};
  const pmo::f4* pars[4] = {col.data(), den.data(), rate.data(), seed.data()};
  pmo::f4* outs[1] = {out.data()};
  bool connected[1] = {true};
  pmo::LaneBits steady[4] = {pmo::kAllLanes, pmo::kAllLanes, pmo::kAllLanes, pmo::kAllLanes};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = kBlock;
  signals.inlets = ins;
  signals.connected = connected;
  signals.params = pars;
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  LaneSignals result(4, std::vector<float>(size_t(kBlocks * kBlock)));
  for (int b = 0; b < kBlocks; ++b) {
    for (int i = 0; i < kBlock; ++i) {
      float cv[4];
      for (int l = 0; l < 4; ++l)
        cv[l] = (((b * kBlock + i) / (533 + l * 101)) % 2 == 0) ? 0.0f : 1.0f;
      clock[size_t(i)] = pmo::f4(cv[0], cv[1], cv[2], cv[3]);
      col[size_t(i)] = pmo::f4(colour);
      den[size_t(i)] = pmo::f4(100.0f);
      rate[size_t(i)] = pmo::f4(69.0f);
      seed[size_t(i)] = pmo::f4(999.0f);
    }
    if (partial_reset && b == kResetBlock) mod.reset(pmo::m4(false, true, false, false));
    mod.process(pmo::GroupIo(signals, 0));
    for (int i = 0; i < kBlock; ++i)
      for (int l = 0; l < 4; ++l)
        result[size_t(l)][size_t(b * kBlock + i)] = out[size_t(i)][l];
  }
  return result;
}

template <class M>
LaneSignals run_instance(int block, int blocks, int reset_block, pmo::LaneBits reset_lanes,
                         int seed_change_frame) {
  auto entry = pmo::entry_of<M>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{kSr, block});
  std::vector<pmo::f4> clock(static_cast<size_t>(block));
  std::vector<pmo::f4> col(static_cast<size_t>(block));
  std::vector<pmo::f4> den(static_cast<size_t>(block));
  std::vector<pmo::f4> rate(static_cast<size_t>(block));
  std::vector<pmo::f4> seed(static_cast<size_t>(block));
  std::vector<pmo::f4> out(static_cast<size_t>(block));
  const pmo::f4* ins[1] = {clock.data()};
  const pmo::f4* pars[4] = {col.data(), den.data(), rate.data(), seed.data()};
  pmo::f4* outs[1] = {out.data()};
  bool connected[1] = {true};
  pmo::LaneBits steady[4] = {pmo::kAllLanes, pmo::kAllLanes, pmo::kAllLanes, pmo::kAllLanes};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(31, 0, uint32_t(l));
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = block;
  signals.inlets = ins;
  signals.connected = connected;
  signals.params = pars;
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  LaneSignals result(4, std::vector<float>(size_t(blocks * block)));
  for (int b = 0; b < blocks; ++b) {
    for (int i = 0; i < block; ++i) {
      const int gf = b * block + i;
      float cv[4];
      for (int l = 0; l < 4; ++l) cv[l] = (((gf / (613 + l * 77)) % 2 == 0) ? 0.0f : 1.0f);
      clock[size_t(i)] = pmo::f4(cv[0], cv[1], cv[2], cv[3]);
      col[size_t(i)] = pmo::f4(0.0f, 0.5f, 1.0f, 3.0f);
      den[size_t(i)] = pmo::f4(0.0f, 100.0f, 10.0f, 1000.0f);
      rate[size_t(i)] = pmo::f4(69.0f);
      seed[size_t(i)] = pmo::f4(gf < seed_change_frame ? 111.0f : 222.0f);
    }
    if (b == reset_block) inst->reset(0, reset_lanes);
    inst->process(0, pmo::kAllLanes, signals);
    for (int i = 0; i < block; ++i)
      for (int l = 0; l < 4; ++l) result[size_t(l)][size_t(b * block + i)] = out[size_t(i)][l];
  }
  return result;
}

template <class M>
LaneSignals run_proof(float sr, bool clock_connected) {
  constexpr int block = 16;
  constexpr int blocks = 512;
  constexpr int reset_block = 256;
  auto entry = pmo::entry_of<M>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{sr, block});
  std::vector<pmo::f4> clock(static_cast<size_t>(block));
  std::vector<pmo::f4> col(static_cast<size_t>(block));
  std::vector<pmo::f4> den(static_cast<size_t>(block));
  std::vector<pmo::f4> rate(static_cast<size_t>(block));
  std::vector<pmo::f4> seed(static_cast<size_t>(block));
  std::vector<pmo::f4> out(static_cast<size_t>(block));
  const pmo::f4* ins[1] = {clock.data()};
  const pmo::f4* pars[4] = {col.data(), den.data(), rate.data(), seed.data()};
  pmo::f4* outs[1] = {out.data()};
  bool connected[1] = {clock_connected};
  pmo::LaneBits steady[4] = {0, pmo::kAllLanes, pmo::kAllLanes, pmo::kAllLanes};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(31, 0, uint32_t(l));
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = block;
  signals.inlets = ins;
  signals.connected = connected;
  signals.params = pars;
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  const float densities[4] = {0.0f, 10000.0f, 0.0f, 10000.0f};
  const float rates[4] = {0.0f, 0.0f, 69.0f, 45.0f};
  const float seeds[4] = {111.0f, 22222.0f, 3333333.0f, 987654.0f};
  LaneSignals result(4, std::vector<float>(size_t(blocks * block)));
  for (int b = 0; b < blocks; ++b) {
    for (int i = 0; i < block; ++i) {
      const int gf = b * block + i;
      float cv[4], kv[4];
      for (int l = 0; l < 4; ++l) {
        cv[l] = clock_connected && ((gf / (613 + l * 77)) % 2 != 0) ? 1.0f : 0.0f;
        kv[l] = float((gf + l * 2048) % 8192) * (3.0f / 8192.0f);
      }
      clock[size_t(i)] = pmo::f4(cv[0], cv[1], cv[2], cv[3]);
      col[size_t(i)] = pmo::f4(kv[0], kv[1], kv[2], kv[3]);
      den[size_t(i)] = pmo::f4(densities[0], densities[1], densities[2], densities[3]);
      rate[size_t(i)] = pmo::f4(rates[0], rates[1], rates[2], rates[3]);
      seed[size_t(i)] = pmo::f4(seeds[0], seeds[1], seeds[2], seeds[3]);
    }
    if (b == reset_block) inst->reset(0, pmo::LaneBits(0b0100));
    inst->process(0, pmo::kAllLanes, signals);
    for (int i = 0; i < block; ++i)
      for (int l = 0; l < 4; ++l) result[size_t(l)][size_t(b * block + i)] = out[size_t(i)][l];
  }
  return result;
}

uint64_t hash_bits(const LaneSignals& x) {
  uint64_t h = 1469598103934665603ull;
  for (const auto& lane : x) {
    for (float v : lane) {
      const uint32_t w = pmot::bits(v);
      for (int b = 0; b < 4; ++b) {
        h ^= uint64_t((w >> (8 * b)) & 0xFFu);
        h *= 1099511628211ull;
      }
    }
  }
  return h;
}

}

TEST_CASE("noise: Group form hash is bit-identical to the scalar form and to stored values across colours, densities, rates, clock, reset and sample rates") {
  constexpr uint64_t stored[4] = {14229537364724604712ull, 1962261369642659540ull, 3264790618562965376ull,
                                  8052712630559106268ull};
  for (float sr : {44100.0f, 96000.0f}) {
    for (bool conn : {false, true}) {
      CAPTURE(sr);
      CAPTURE(conn);
      const LaneSignals group = run_proof<Noise>(sr, conn);
      const LaneSignals scalar = run_proof<NoiseScalar>(sr, conn);
      require_bit_exact(scalar, group);
#ifdef __APPLE__
      const size_t idx = size_t(sr > 48000.0f ? 2 : 0) + size_t(conn ? 1 : 0);
      const uint64_t h = hash_bits(group);
      CAPTURE(idx);
      CAPTURE(h);
      CHECK(h == stored[idx]);
#endif
    }
  }
}

TEST_CASE("noise: reset of one Lane leaves the other three bit-identical, for every Color, with dust and Clock in use") {
  for (float colour : {0.0f, 1.0f, 2.0f, 3.0f}) {
    CAPTURE(colour);
    const LaneSignals base = run_direct(false, colour);
    const LaneSignals partial = run_direct(true, colour);
    constexpr int kResetFrame = 100 * kBlock;
    long lane1_diffs = 0;
    for (size_t i = 0; i < base[0].size(); ++i) {
      if (i < size_t(kResetFrame)) {
        CAPTURE(i);
        REQUIRE(pmot::bits(partial[1][i]) == pmot::bits(base[1][i]));
      } else if (pmot::bits(partial[1][i]) != pmot::bits(base[1][i])) {
        ++lane1_diffs;
      }
      for (int l : {0, 2, 3}) {
        CAPTURE(l);
        CAPTURE(i);
        REQUIRE(pmot::bits(partial[size_t(l)][i]) == pmot::bits(base[size_t(l)][i]));
      }
    }
    CAPTURE(lane1_diffs);
    CHECK(lane1_diffs > 0);
  }
}

TEST_CASE("noise: after a reset a Lane's noise is not a copy of what it played after prepare") {
  const float rate_min = Noise::info.params[size_t(Noise::kRate)].min;
  ModuleRig rig = ModuleRig::of<Noise>(
      RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr, .seed = 17});
  rig.set_param(Noise::kColor, const_lanes(1, 48000, 1.0f));
  rig.set_param(Noise::kDensity, const_lanes(1, 48000, 100.0f));
  rig.set_param(Noise::kRate, const_lanes(1, 48000, rate_min));
  rig.set_param(Noise::kSeed, const_lanes(1, 48000, 999.0f));
  const RigResult first = rig.run(48000);
  const RigResult second = rig.run(48000);
  const double corr = correlation(first.outlets[size_t(Noise::kOut)][0],
                                  second.outlets[size_t(Noise::kOut)][0]);
  CAPTURE(corr);
  CHECK(std::fabs(corr) < 0.05);
}

TEST_CASE("noise: scalar and SIMD stay bit-exact with resets and a Seed change in the middle of a run") {
  const LaneSignals scalar =
      run_instance<NoiseScalar>(16, 600, 100, pmo::LaneBits(0b0010), 4800);
  const LaneSignals simd = run_instance<Noise>(16, 600, 100, pmo::LaneBits(0b0010), 4800);
  require_bit_exact(scalar, simd);
}

TEST_CASE("noise: a Seed change at frame 4800 gives bit-identical output at block sizes 16 and 64") {
  constexpr int kFrames = 9600;
  LaneSignals seed_sig(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) seed_sig[0][size_t(i)] = i < 4800 ? 111.0f : 222.0f;
  auto run_at_block = [&](int block) {
    ModuleRig rig = ModuleRig::of<Noise>(
        RigConfig{.lanes = 1, .block = block, .sample_rate = kSr, .seed = 17});
    rig.set_param(Noise::kColor, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Noise::kDensity, const_lanes(1, kFrames, 37.0f));
    rig.set_param(Noise::kRate, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Noise::kSeed, seed_sig);
    return rig.run(kFrames);
  };
  const RigResult a = run_at_block(16);
  const RigResult b = run_at_block(64);
  require_bit_exact(a.outlets[size_t(Noise::kOut)], b.outlets[size_t(Noise::kOut)]);
}

TEST_CASE("noise: a Seed ramp gives bit-identical output at block sizes 16 and 64") {
  constexpr int kFrames = 9600;
  LaneSignals seed_sig(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) {
    if (i < 4800)
      seed_sig[0][size_t(i)] = 100.0f;
    else if (i < 5040)
      seed_sig[0][size_t(i)] = 100.0f + 100.0f * float(i - 4800) / 240.0f;
    else
      seed_sig[0][size_t(i)] = 200.0f;
  }
  auto run_at_block = [&](int block) {
    ModuleRig rig = ModuleRig::of<Noise>(
        RigConfig{.lanes = 1, .block = block, .sample_rate = kSr, .seed = 17});
    rig.set_param(Noise::kColor, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Noise::kDensity, const_lanes(1, kFrames, 37.0f));
    rig.set_param(Noise::kRate, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Noise::kSeed, seed_sig);
    return rig.run(kFrames);
  };
  const RigResult a = run_at_block(16);
  const RigResult b = run_at_block(64);
  require_bit_exact(a.outlets[size_t(Noise::kOut)], b.outlets[size_t(Noise::kOut)]);
}

TEST_CASE("noise: a live Seed change jumps at its event frame and is identical at blocks 1, 16 and 64") {
  constexpr int kFrames = 9600;
  constexpr int kChange = 4805;
  constexpr float kOld = 0.0f;
  constexpr float kNew = 16777215.0f;
  for (const SeedRoute route : {SeedRoute::Once, SeedRoute::PerVoice, SeedRoute::PerVoiceSlot}) {
    CAPTURE(int(route));
    const std::vector<float> live1 = engine_noise(1, kFrames, kOld, kChange, kNew, route);
    const std::vector<float> live16 = engine_noise(16, kFrames, kOld, kChange, kNew, route);
    const std::vector<float> live64 = engine_noise(64, kFrames, kOld, kChange, kNew, route);
    REQUIRE(live1.size() == size_t(kFrames));
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::same(live1[size_t(i)], live16[size_t(i)]));
      CHECK(pmot::same(live1[size_t(i)], live64[size_t(i)]));
    }
    const std::vector<float> before = engine_noise(1, kFrames, kOld, -1, kOld, route);
    const std::vector<float> after = engine_noise(1, kFrames, kNew, -1, kNew, route);
    for (int i = 0; i < kChange; ++i) {
      CAPTURE(i);
      CHECK(pmot::same(live1[size_t(i)], before[size_t(i)]));
    }
    for (int k = 0; kChange + k < kFrames; ++k) {
      CAPTURE(k);
      CHECK(pmot::same(live1[size_t(kChange + k)], after[size_t(k)]));
    }
    CHECK_FALSE(pmot::same(live1[size_t(kChange)], before[size_t(kChange)]));
  }
}

TEST_CASE("noise: brown level in the 100 Hz to 1 kHz band differs by at most 1 dB between 24, 48 and 96 kHz") {
  std::vector<double> levels;
  for (float sr : {24000.0f, 48000.0f, 96000.0f}) {
    CAPTURE(sr);
    const int frames = int(20.0 * sr);
    const RigResult r = run_noise(1, frames, sr, 3.0f, 0.0f, 0.0f, 12345.0f);
    levels.push_back(band_level_db(r.outlets[size_t(Noise::kOut)][0], sr));
  }
  CAPTURE(levels[0]);
  CAPTURE(levels[1]);
  CAPTURE(levels[2]);
  double lo = levels[0], hi = levels[0];
  for (double v : levels) {
    lo = std::min(lo, v);
    hi = std::max(hi, v);
  }
  CHECK(hi - lo <= 1.0);
}

TEST_CASE("noise: CPU bench at 48 kHz, block 16, 16 Lanes is within 0.1 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  const float density_max = Noise::info.params[size_t(Noise::kDensity)].max;
  const float rate_max = Noise::info.params[size_t(Noise::kRate)].max;
  ModuleRig rig = ModuleRig::of<Noise>(
      RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr, .seed = 41});
  rig.set_param(Noise::kColor, const_lanes(16, kFrames, 1.5f));
  rig.set_param(Noise::kDensity, const_lanes(16, kFrames, density_max));
  rig.set_param(Noise::kRate, const_lanes(16, kFrames, rate_max));
  rig.set_param(Noise::kSeed, const_lanes(16, kFrames, 1357.0f));
  check_bench_budget(rig, 1.0, "noise");
}

TEST_CASE("noise: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Noise>();
}

TEST_CASE("noise: a Lane whose Density rests at 0 forgets its grains, whatever the other Lanes of the Group play") {
  constexpr int kFrames = 9600;
  const auto density = [&](float others) {
    LaneSignals d = const_lanes(4, kFrames, others);
    for (int i = 0; i < kFrames; ++i) d[0][size_t(i)] = i >= 3200 && i < 3280 ? 0.0f : 400.0f;
    return d;
  };
  const auto play = [&](float others) {
    ModuleRig rig = ModuleRig::of<Noise>(RigConfig{.lanes = 4, .block = kBlock, .sample_rate = kSr, .seed = 17});
    rig.set_param(Noise::kColor, const_lanes(4, kFrames, 0.0f));
    rig.set_param(Noise::kDensity, density(others));
    rig.set_param(Noise::kRate, const_lanes(4, kFrames, Noise::info.params[size_t(Noise::kRate)].min));
    rig.set_param(Noise::kSeed, const_lanes(4, kFrames, 5.0f));
    return rig.run(kFrames);
  };
  const RigResult alone = play(0.0f);
  const RigResult beside = play(400.0f);
  int different = 0;
  for (size_t i = 0; i < size_t(kFrames); ++i)
    if (pmot::bits(alone.outlets[0][0][i]) != pmot::bits(beside.outlets[0][0][i])) ++different;
  CHECK(different == 0);
}
