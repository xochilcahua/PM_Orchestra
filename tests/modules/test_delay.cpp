// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "knob_steps.h"
#include "module_checks.h"
#include "delay/delay.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::delay::Delay;
using pmo::delay::DelayScalar;

namespace {

constexpr int kBlock = 16;
constexpr double kPi = 3.141592653589793;

float open_low() { return Delay::info.params[size_t(Delay::kLowCut)].min; }
float open_high() { return Delay::info.params[size_t(Delay::kHighCut)].max; }
float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }

struct Run {
  int lanes = 1;
  int frames = 48000;
  float sr = 48000.0f;
  int block = kBlock;
  float model = 0.0f;
  float time = 0.25f;
  float sync = 0.0f;
  float division = 7.0f;
  float feedback = 0.0f;
  float low_cut = open_low();
  float high_cut = open_high();
  float drive = 0.0f;
  float mix = 1.0f;
  uint64_t seed = 42;
  std::optional<LaneSignals> left;
  std::optional<LaneSignals> right;
  std::optional<LaneSignals> model_sig;
  std::optional<LaneSignals> sync_sig;
  std::optional<LaneSignals> division_sig;
  std::optional<LaneSignals> time_sig;
  std::optional<LaneSignals> feedback_sig;
  std::optional<LaneSignals> low_sig;
  std::optional<LaneSignals> high_sig;
  std::optional<LaneSignals> drive_sig;
  std::optional<LaneSignals> mix_sig;
  std::function<pmo::Transport(int)> transport;
};

template <class M = Delay>
RigResult run_delay(const Run& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sr, .seed = c.seed});
  rig.set_param(Delay::kModel, c.model_sig ? *c.model_sig : const_lanes(c.lanes, c.frames, c.model));
  rig.set_param(Delay::kTime, c.time_sig ? *c.time_sig : const_lanes(c.lanes, c.frames, c.time));
  rig.set_param(Delay::kSync, c.sync_sig ? *c.sync_sig : const_lanes(c.lanes, c.frames, c.sync));
  rig.set_param(Delay::kDivision, c.division_sig ? *c.division_sig : const_lanes(c.lanes, c.frames, c.division));
  rig.set_param(Delay::kFeedback,
                c.feedback_sig ? *c.feedback_sig : const_lanes(c.lanes, c.frames, c.feedback));
  rig.set_param(Delay::kLowCut, c.low_sig ? *c.low_sig : const_lanes(c.lanes, c.frames, c.low_cut));
  rig.set_param(Delay::kHighCut,
                c.high_sig ? *c.high_sig : const_lanes(c.lanes, c.frames, c.high_cut));
  rig.set_param(Delay::kDrive, c.drive_sig ? *c.drive_sig : const_lanes(c.lanes, c.frames, c.drive));
  rig.set_param(Delay::kMix, c.mix_sig ? *c.mix_sig : const_lanes(c.lanes, c.frames, c.mix));
  if (c.left) rig.set_inlet(Delay::kLeft, *c.left);
  if (c.right) rig.set_inlet(Delay::kRight, *c.right);
  if (c.transport) rig.set_transport(c.transport);
  return rig.run(c.frames);
}

std::pair<int, double> peak_near(const std::vector<float>& x, double centre, int radius) {
  const int c = int(std::llround(centre));
  const int lo = std::max(0, c - radius);
  const int hi = std::min(int(x.size()) - 1, c + radius);
  int best = lo;
  double mag = -1.0;
  for (int i = lo; i <= hi; ++i) {
    const double a = std::fabs(double(x[size_t(i)]));
    if (a > mag) {
      mag = a;
      best = i;
    }
  }
  return {best, mag};
}

void require_echo_at(const std::vector<float>& x, double expected_samples, double min_amp) {
  const auto [idx, mag] = peak_near(x, expected_samples, 3);
  const int centre = int(std::llround(expected_samples));
  const int lo = std::max(0, centre - 3);
  const int hi = std::min(int(x.size()), centre + 4);
  const pmo::analyze::Levels levels =
      pmo::analyze::measure_levels(std::span<const float>(x).subspan(size_t(lo), size_t(hi - lo)));
  CAPTURE(expected_samples);
  CHECK(std::fabs(double(idx) - std::round(expected_samples)) <= 1.0);
  CHECK(mag >= min_amp);
  CHECK(levels.peak >= min_amp);
}

LaneSignals impulse_lanes(int lanes, int frames, int at, float amp, int lane = 0) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames), 0.0f));
  if (at >= 0 && at < frames) s[size_t(lane)][size_t(at)] = amp;
  return s;
}

LaneSignals silent_lanes(int lanes, int frames) {
  return LaneSignals(lanes, std::vector<float>(size_t(frames), 0.0f));
}

LaneSignals noise_lanes(int lanes, int frames, uint64_t seed) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift xr(seed + 7919ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i) s[size_t(l)][size_t(i)] = (xr.next() & 1) ? 1.0f : -1.0f;
  }
  return s;
}

double dft_mag(const std::vector<float>& x, size_t begin, size_t count, double freq, double sr) {
  double re = 0.0, im = 0.0;
  const double w = 2.0 * kPi * freq / sr;
  for (size_t i = 0; i < count; ++i) {
    const double ph = w * double(i);
    const double v = double(x[begin + i]);
    re += v * std::cos(ph);
    im -= v * std::sin(ph);
  }
  return std::sqrt(re * re + im * im);
}

double max_step(const std::vector<float>& x) {
  double m = 0.0;
  for (size_t i = 1; i < x.size(); ++i) m = std::max(m, std::fabs(double(x[i]) - double(x[i - 1])));
  return m;
}

}

TEST_CASE("delay: Parameter ranges, Choices and ports") {
  const auto& model = Delay::info.params[size_t(Delay::kModel)];
  CHECK(model.unit == pmo::Unit::Choice);
  CHECK(int(model.max) == 1);
  REQUIRE(model.options.size() == 2);
  CHECK(std::string(model.options[0]) == "Stereo");
  CHECK(std::string(model.options[1]) == "Ping-pong");
  const auto& time = Delay::info.params[size_t(Delay::kTime)];
  CHECK(time.unit == pmo::Unit::Seconds);
  CHECK(time.min == doctest::Approx(0.001));
  CHECK(time.max == doctest::Approx(2.0));
  CHECK(time.curve == pmo::Curve::middle(0.12f));
  const auto& sync = Delay::info.params[size_t(Delay::kSync)];
  CHECK(int(sync.max) == 1);
  REQUIRE(sync.options.size() == 2);
  CHECK(std::string(sync.options[0]) == "Free");
  CHECK(std::string(sync.options[1]) == "Tempo");
  const auto& div = Delay::info.params[size_t(Delay::kDivision)];
  CHECK(div.unit == pmo::Unit::Choice);
  CHECK(int(div.max) == 19);
  REQUIRE(div.options.size() == 20);
  CHECK(std::string(div.options.front()) == "1/32t");
  CHECK(std::string(div.options.back()) == "4 bars");
  CHECK(std::string(div.options[7]) == "1/8");
  CHECK(std::string(div.options[8]) == "1/4t");
  const auto& fb = Delay::info.params[size_t(Delay::kFeedback)];
  CHECK(fb.min == 0.0f);
  CHECK(fb.max == doctest::Approx(1.1));
  CHECK(Delay::info.params[size_t(Delay::kLowCut)].unit == pmo::Unit::Semitones);
  CHECK(Delay::info.params[size_t(Delay::kHighCut)].unit == pmo::Unit::Semitones);
  const auto& drive = Delay::info.params[size_t(Delay::kDrive)];
  CHECK(drive.min == 0.0f);
  CHECK(drive.max == 1.0f);
  const auto& mix = Delay::info.params[size_t(Delay::kMix)];
  CHECK(mix.min == 0.0f);
  CHECK(mix.max == 1.0f);
  REQUIRE(Delay::info.inlets.size() == 2);
  CHECK(std::string(Delay::info.inlets[0].id) == "left");
  CHECK(std::string(Delay::info.inlets[1].id) == "right");
  CHECK(Delay::info.inlets[1].copies == 0);
  REQUIRE(Delay::info.outlets.size() == 2);
  CHECK(std::string(Delay::info.outlets[0].id) == "left");
  CHECK(std::string(Delay::info.outlets[1].id) == "right");
}

TEST_CASE("delay: echo arrives at round(Time*fs) +-1 sample for every Time and sample rate") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (double t : {0.001, 0.01, 0.25, 2.0}) {
      const double expected = std::round(t * double(sr));
      const int frames = int(std::ceil((t + 0.05) * double(sr) / 16.0)) * 16;
      Run c;
      c.sr = sr;
      c.frames = frames;
      c.time = float(t);
      c.left = impulse_lanes(1, frames, 0, 1.0f);
      c.right = silent_lanes(1, frames);
      CAPTURE(sr);
      CAPTURE(t);
      const RigResult r = run_delay(c);
      require_echo_at(r.outlets[Delay::kLeft][0], expected, 0.5);
      CHECK(peak_abs(LaneSignals{r.outlets[Delay::kRight][0]}) < 1e-4);
    }
  }
}

TEST_CASE("delay: synced Division 1/8 at 120 BPM gives 0.25 s and 1/4 triplet at 87 BPM matches tempo") {
  SUBCASE("120 BPM, 1/8") {
    constexpr int kFrames = 19200;
    Run c;
    c.frames = kFrames;
    c.sync = 1.0f;
    c.division = 7.0f;
    c.left = impulse_lanes(1, kFrames, 0, 1.0f);
    c.right = silent_lanes(1, kFrames);
    c.transport = [](int block) {
      return pmo::Transport{120.0, double(block) * kBlock * 2.0 / 48000.0, true};
    };
    const RigResult r = run_delay(c);
    require_echo_at(r.outlets[Delay::kLeft][0], 0.25 * 48000.0, 0.5);
  }
  SUBCASE("87 BPM, 1/4 triplet") {
    const double expected = (60.0 / 87.0) * (2.0 / 3.0) * 48000.0;
    const int frames = int((expected + 4800.0) / 16.0) * 16 + 16;
    Run c;
    c.frames = frames;
    c.sync = 1.0f;
    c.division = 8.0f;
    c.left = impulse_lanes(1, frames, 0, 1.0f);
    c.right = silent_lanes(1, frames);
    c.transport = [](int block) {
      return pmo::Transport{87.0, double(block) * kBlock * (87.0 / 60.0) / 48000.0, true};
    };
    const RigResult r = run_delay(c);
    require_echo_at(r.outlets[Delay::kLeft][0], expected, 0.5);
  }
}

TEST_CASE("delay: every tempo Division matches its beat length at 120 and 87 BPM") {
  const double beats[20] = {
      1.0 / 12.0, 0.125, 1.0 / 6.0, 0.1875, 0.25,
      1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75,
      1.0, 4.0 / 3.0, 1.5, 2.0, 8.0 / 3.0,
      3.0, 4.0, 6.0, 8.0, 16.0};
  for (double tempo : {120.0, 87.0, 60.0}) {
    for (int div = 0; div < 20; ++div) {
      CAPTURE(tempo);
      CAPTURE(div);
      const double expected = beats[div] * (60.0 / tempo) * 48000.0;
      const int frames = (int(std::ceil(expected)) + 4800 + kBlock - 1) / kBlock * kBlock;
      Run c;
      c.frames = frames;
      c.sync = 1.0f;
      c.division = float(div);
      c.left = impulse_lanes(1, frames, 0, 1.0f);
      c.right = silent_lanes(1, frames);
      c.transport = [tempo](int block) {
        return pmo::Transport{tempo, double(block) * kBlock * (tempo / 60.0) / 48000.0, true};
      };
      const RigResult r = run_delay(c);
      require_echo_at(r.outlets[Delay::kLeft][0], expected, 0.5);
      CHECK(peak_abs(LaneSignals{r.outlets[Delay::kRight][0]}) < 1e-4);
    }
  }
}

TEST_CASE("delay: changing tempo moves the synced time to the new value by gliding") {
  constexpr int kFrames = 115200;
  constexpr int kImpulse = 57600;
  {
    Run c;
    c.frames = kFrames;
    c.sync = 1.0f;
    c.division = 7.0f;
    c.left = impulse_lanes(1, kFrames, kImpulse, 1.0f);
    c.right = silent_lanes(1, kFrames);
    c.transport = [](int block) {
      const int frame = block * kBlock;
      const double tempo = frame < 48000 ? 120.0 : 60.0;
      const double beat = frame < 48000 ? double(frame) * 2.0 / 48000.0
                                        : 2.0 + double(frame - 48000) * 1.0 / 48000.0;
      return pmo::Transport{tempo, beat, true};
    };
    const RigResult r = run_delay(c);
    require_echo_at(r.outlets[Delay::kLeft][0], double(kImpulse) + 0.5 * 48000.0, 0.5);
  }
  {
    constexpr int kSineFrames = 96000;
    LaneSignals sine(1, std::vector<float>(size_t(kSineFrames)));
    for (int i = 0; i < kSineFrames; ++i)
      sine[0][size_t(i)] = float(0.8 * std::sin(2.0 * kPi * 440.0 * double(i) / 48000.0));
    Run steady;
    steady.frames = kSineFrames;
    steady.sync = 1.0f;
    steady.division = 7.0f;
    steady.left = sine;
    steady.right = silent_lanes(1, kSineFrames);
    steady.transport = [](int block) {
      return pmo::Transport{120.0, double(block) * kBlock * 2.0 / 48000.0, true};
    };
    const RigResult rs = run_delay(steady);
    const double steady_step = max_step(rs.outlets[Delay::kLeft][0]);
    Run glide = steady;
    glide.transport = [](int block) {
      const int frame = block * kBlock;
      const double tempo = frame < 48000 ? 120.0 : 60.0;
      const double beat = frame < 48000 ? double(frame) * 2.0 / 48000.0
                                        : 2.0 + double(frame - 48000) * 1.0 / 48000.0;
      return pmo::Transport{tempo, beat, true};
    };
    const RigResult rg = run_delay(glide);
    CAPTURE(steady_step);
    CAPTURE(max_step(rg.outlets[Delay::kLeft][0]));
    CHECK(max_step(rg.outlets[Delay::kLeft][0]) <= 2.0 * steady_step);
  }
}

TEST_CASE("delay: Sync Tempo without transport uses 120 BPM") {
  constexpr int kFrames = 24000;
  Run c;
  c.frames = kFrames;
  c.sync = 1.0f;
  c.division = 7.0f;
  c.left = impulse_lanes(1, kFrames, 0, 1.0f);
  c.right = silent_lanes(1, kFrames);
  const RigResult r = run_delay(c);
  require_echo_at(r.outlets[Delay::kLeft][0], 0.25 * 48000.0, 0.5);
}

TEST_CASE("delay: open Low Cut and High Cut bypass the loop filters") {
  constexpr int kFrames = 8192;
  constexpr int kDelay = 480;
  const LaneSignals in = noise_lanes(1, kFrames, 777);
  Run c;
  c.frames = kFrames;
  c.time = 0.01f;
  c.feedback = 0.0f;
  c.low_cut = open_low();
  c.high_cut = open_high();
  c.drive = 0.0f;
  c.mix = 1.0f;
  c.left = in;
  c.right = silent_lanes(1, kFrames);
  const RigResult r = run_delay(c);
  const std::vector<float>& out = r.outlets[Delay::kLeft][0];
  double worst = 0.0;
  for (int i = 0; i < kFrames; ++i) {
    const double expected = i >= kDelay ? double(in[0][size_t(i - kDelay)]) : 0.0;
    worst = std::max(worst, std::fabs(double(out[size_t(i)]) - expected));
  }
  CAPTURE(worst);
  CHECK(worst <= 1e-5);
}

TEST_CASE("delay: ping-pong alternates sides at multiples of Time and stereo stays on its own side") {
  constexpr double kTime = 0.01;
  constexpr double kDelay = kTime * 48000.0;
  constexpr int kFrames = 48000;
  SUBCASE("ping-pong, impulse into Left only") {
    Run c;
    c.frames = kFrames;
    c.model = 1.0f;
    c.time = float(kTime);
    c.feedback = 0.5f;
    c.left = impulse_lanes(1, kFrames, 0, 1.0f);
    c.right = silent_lanes(1, kFrames);
    const RigResult r = run_delay(c);
    const std::vector<float>& left = r.outlets[Delay::kLeft][0];
    const std::vector<float>& right = r.outlets[Delay::kRight][0];
    for (int k = 1; k <= 5; ++k) {
      const double at = double(k) * kDelay;
      if (k % 2 == 1) {
        require_echo_at(right, at, 0.05);
        CHECK(peak_near(left, at, 2).second < 1e-3);
      } else {
        require_echo_at(left, at, 0.02);
        CHECK(peak_near(right, at, 2).second < 1e-3);
      }
    }
  }
  SUBCASE("stereo, impulse into Left only") {
    Run c;
    c.frames = kFrames;
    c.model = 0.0f;
    c.time = float(kTime);
    c.feedback = 0.5f;
    c.left = impulse_lanes(1, kFrames, 0, 1.0f);
    c.right = silent_lanes(1, kFrames);
    const RigResult r = run_delay(c);
    for (int k = 1; k <= 4; ++k) {
      require_echo_at(r.outlets[Delay::kLeft][0], double(k) * kDelay, 0.02);
      CHECK(peak_near(r.outlets[Delay::kRight][0], double(k) * kDelay, 2).second < 1e-3);
    }
  }
  SUBCASE("stereo, impulse into Right only") {
    Run c;
    c.frames = kFrames;
    c.model = 0.0f;
    c.time = float(kTime);
    c.feedback = 0.5f;
    c.left = silent_lanes(1, kFrames);
    c.right = impulse_lanes(1, kFrames, 0, 1.0f);
    const RigResult r = run_delay(c);
    require_echo_at(r.outlets[Delay::kRight][0], kDelay, 0.5);
    CHECK(peak_abs(LaneSignals{r.outlets[Delay::kLeft][0]}) < 1e-4);
  }
}

TEST_CASE("delay: fractional read matches the Lagrange-3 interpolation weights") {
  constexpr int kFrames = 16;
  const float time = float(480.37 / 48000.0);
  const double d = double(time) * 48000.0;
  const double read_delay = d - 1.0;
  const double fl = std::floor(read_delay);
  const double f = read_delay - fl;
  const double w0 = -(f * (f - 1.0) * (f - 2.0)) / 6.0;
  const double w1 = ((f + 1.0) * (f - 1.0) * (f - 2.0)) / 2.0;
  const double w2 = -((f + 1.0) * f * (f - 2.0)) / 2.0;
  const double w3 = ((f + 1.0) * f * (f - 1.0)) / 6.0;
  ModuleRig rig = ModuleRig::of<Delay>(
      RigConfig{.lanes = 1, .block = kFrames, .sample_rate = 48000.0f});
  const int frames = 704;
  rig.set_param(Delay::kModel, const_lanes(1, frames, 0.0f));
  rig.set_param(Delay::kTime, const_lanes(1, frames, time));
  rig.set_param(Delay::kSync, const_lanes(1, frames, 0.0f));
  rig.set_param(Delay::kDivision, const_lanes(1, frames, 7.0f));
  rig.set_param(Delay::kFeedback, const_lanes(1, frames, 0.0f));
  rig.set_param(Delay::kLowCut, const_lanes(1, frames, open_low()));
  rig.set_param(Delay::kHighCut, const_lanes(1, frames, open_high()));
  rig.set_param(Delay::kDrive, const_lanes(1, frames, 0.0f));
  rig.set_param(Delay::kMix, const_lanes(1, frames, 1.0f));
  rig.set_inlet(Delay::kLeft, impulse_lanes(1, frames, 0, 1.0f));
  rig.set_inlet(Delay::kRight, silent_lanes(1, frames));
  const RigResult r = rig.run(frames);
  const std::vector<float>& out = r.outlets[Delay::kLeft][0];
  const int base = int(fl) + 1;
  CAPTURE(d);
  CAPTURE(w0);
  CAPTURE(w1);
  CAPTURE(w2);
  CAPTURE(w3);
  CHECK(out[size_t(base - 1)] == doctest::Approx(w0).epsilon(1e-5));
  CHECK(out[size_t(base)] == doctest::Approx(w1).epsilon(1e-5));
  CHECK(out[size_t(base + 1)] == doctest::Approx(w2).epsilon(1e-5));
  CHECK(out[size_t(base + 2)] == doctest::Approx(w3).epsilon(1e-5));
}

TEST_CASE("delay: Feedback 0.5 falls by 6.02 dB per echo with filters open and minimum Drive") {
  constexpr double kDelay = 480.0;
  constexpr int kFrames = 48000;
  Run c;
  c.frames = kFrames;
  c.time = 0.01f;
  c.feedback = 0.5f;
  c.drive = 0.0f;
  c.left = impulse_lanes(1, kFrames, 0, 1.0f);
  c.right = silent_lanes(1, kFrames);
  const RigResult r = run_delay(c);
  const std::vector<float>& left = r.outlets[Delay::kLeft][0];
  double prev = 0.0;
  for (int k = 1; k <= 5; ++k) {
    const double mag = peak_near(left, double(k) * kDelay, 2).second;
    CAPTURE(k);
    CHECK(mag > 0.01);
    if (k > 1) {
      const double db = 20.0 * std::log10(mag / prev);
      CHECK(std::fabs(db + 6.020599913279624) <= 0.2);
    }
    prev = mag;
  }
}

std::vector<float> plucked_repeats(float drive, float peak, float feedback, int frames, float sr = 48000.0f) {
  Run c;
  c.frames = frames;
  c.sr = sr;
  c.feedback = feedback;
  c.drive = drive;
  LaneSignals in = silent_lanes(1, frames);
  double loudest = 0.0;
  for (int i = 0; i < int(0.4f * sr); ++i) {
    const double t = double(i) / double(sr);
    double v = 0.0;
    for (int k = 1; k <= 20; ++k) v += std::sin(2.0 * kPi * 220.0 * double(k) * t) / double(k);
    in[0][size_t(i)] = float(v * std::exp(-t / 0.08) * std::min(1.0, t / 0.002));
    loudest = std::max(loudest, std::fabs(double(in[0][size_t(i)])));
  }
  for (float& v : in[0]) v *= float(double(peak) / loudest);
  c.left = in;
  return run_delay(c).outlets[Delay::kLeft][0];
}

TEST_CASE("delay: every tenth of Drive changes the repeats at usual levels without a level jump") {
  for (const float peak : {0.2f, 0.4f, 0.8f}) {
    std::vector<double> before;
    double level_before = 0.0;
    for (int step = 0; step <= 10; ++step) {
      const std::vector<float> out = plucked_repeats(float(step) * 0.1f, peak, 0.6f, 48000);
      const std::vector<double> bands = pmot::knob_steps::band_power(out, 0, 48000.0);
      const double level = pmot::knob_steps::level_db(out);
      if (step > 0) {
        CAPTURE(peak);
        CAPTURE(step);
        CHECK(pmot::knob_steps::spectral_change_db(bands, before) > 0.12);
        CHECK(std::fabs(level - level_before) < 1.25);
      }
      before = bands;
      level_before = level;
    }
  }
}

TEST_CASE("delay: a small Drive is continuous with Drive 0") {
  const std::vector<float> off = plucked_repeats(0.0f, 0.5f, 0.6f, 48000);
  const std::vector<float> on = plucked_repeats(0.001f, 0.5f, 0.6f, 48000);
  double worst = 0.0;
  for (size_t i = 0; i < off.size(); ++i) worst = std::max(worst, std::fabs(double(off[i]) - double(on[i])));
  CHECK(worst < 0.001);
}

TEST_CASE("delay: Drive adds odd harmonics that grow and alias little") {
  constexpr int kFrames = 48000;
  constexpr int kWindow = 8192;
  for (const double sr : {44100.0, 48000.0, 96000.0}) {
    for (const int cycles : {171, 853}) {
      double previous = -200.0;
      for (const float drive : {0.0f, 0.1f, 0.3f}) {
        Run c;
        c.frames = kFrames;
        c.sr = float(sr);
        c.time = 0.05f;
        c.feedback = 0.6f;
        c.drive = drive;
        LaneSignals in = silent_lanes(1, kFrames);
        for (int i = 0; i < kFrames; ++i)
          in[0][size_t(i)] = float(0.4 * std::sin(2.0 * kPi * double(int64_t(cycles) * i % kWindow) / kWindow));
        c.left = in;
        const std::vector<float> out = run_delay(c).outlets[Delay::kLeft][0];
        const double bin = sr / kWindow;
        const auto at = [&](int k) { return dft_mag(out, kFrames - kWindow, kWindow, double(k) * bin, sr); };
        const double tone = at(cycles);
        const double third = 20.0 * std::log10(at(3 * cycles) / tone + 1e-12);
        CAPTURE(sr);
        CAPTURE(cycles);
        CAPTURE(drive);
        CHECK(third > previous + 6.0);
        previous = third;
        CHECK(at(0) / tone < 1e-3);
        double alias = 0.0;
        for (int k = 9; k * cycles < 4 * kWindow; k += 2) {
          int folded = k * cycles % kWindow;
          if (folded > kWindow / 2) folded = kWindow - folded;
          if (k * cycles > kWindow / 2) alias = std::max(alias, at(folded) / tone);
        }
        CHECK(20.0 * std::log10(alias + 1e-12) < -38.0);
      }
    }
  }
}

TEST_CASE("delay: with Feedback above 1 Drive settles the loop below its Drive 0 limit and keeps the repeat time") {
  constexpr int kFrames = 48000 * 8;
  double level_before = 100.0;
  for (const float drive : {0.0f, 0.2f, 0.5f, 1.0f}) {
    const std::vector<float> out = plucked_repeats(drive, 0.5f, 1.1f, kFrames);
    const double level = pmot::knob_steps::level_db(out, kFrames - 48000);
    CAPTURE(drive);
    CHECK(level < level_before);
    CHECK(std::isfinite(level));
    level_before = level;
    if (drive > 0.0f) {
      double best = -1.0;
      int lag_at = 0;
      for (int lag = 11990; lag <= 12010; ++lag) {
        double sum = 0.0;
        for (int i = kFrames - 48000; i < kFrames; ++i) sum += double(out[size_t(i)]) * double(out[size_t(i - lag)]);
        if (sum > best) {
          best = sum;
          lag_at = lag;
        }
      }
      CHECK(std::abs(lag_at - 12000) <= 1);
    }
  }
}

TEST_CASE("delay: turning Drive leaves the sound already in the line at its level") {
  constexpr int kFrames = 4 * 48000;
  Run c;
  c.frames = kFrames;
  c.time = 1.0f;
  c.feedback = 0.8f;
  LaneSignals in = silent_lanes(1, kFrames);
  for (int i = 0; i < 48000; ++i) in[0][size_t(i)] = float(0.5 * std::sin(2.0 * kPi * 220.0 * i / 48000.0));
  c.left = in;
  for (const float from : {0.0f, 1.0f}) {
    c.drive_sig = LaneSignals(1, std::vector<float>(size_t(kFrames), from));
    const std::vector<float> kept = run_delay(c).outlets[Delay::kLeft][0];
    for (int i = 50000; i < kFrames; ++i)
      (*c.drive_sig)[0][size_t(i)] = std::clamp(from + (from > 0.5f ? -1.0f : 1.0f) * float(i - 50000) / 4800.0f, 0.0f, 1.0f);
    const std::vector<float> turned = run_delay(c).outlets[Delay::kLeft][0];
    double worst = 0.0;
    for (size_t i = 0; i < 97000; ++i) worst = std::max(worst, std::fabs(double(kept[i]) - double(turned[i])));
    CAPTURE(from);
    CHECK(worst < 0.001);
    double loudest = 0.0;
    for (const float v : turned) loudest = std::max(loudest, std::fabs(double(v)));
    CHECK(loudest < 0.6);
  }
}

TEST_CASE("delay: Drive sounds the same at every sample rate and keeps the treble of quiet repeats") {
  for (const float amp : {0.003f, 0.1f, 0.5f})
    for (const float drive : {0.2f, 0.5f, 1.0f})
      for (const double freq : {1000.0, 5000.0, 10000.0}) {
        double first = 0.0;
        for (const float sr : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
          const int beat = int(0.05f * sr);
          Run c;
          c.sr = sr;
          c.frames = beat * 6 / 64 * 64;
          c.time = float(beat) / sr;
          c.feedback = 0.9f;
          c.drive = drive;
          LaneSignals in = silent_lanes(1, c.frames);
          for (int i = 0; i < beat * 4 / 5; ++i) {
            const double window = std::sin(kPi * i / (beat * 0.8));
            in[0][size_t(i)] = float(double(amp) * window * window * std::sin(2.0 * kPi * freq * i / double(sr)));
          }
          c.left = in;
          const std::vector<float> out = run_delay(c).outlets[Delay::kLeft][0];
          const auto level = [&](int beat_index) {
            double re = 0.0, im = 0.0;
            for (int i = beat_index * beat; i < (beat_index + 1) * beat - 64; ++i) {
              re += double(out[size_t(i)]) * std::cos(2.0 * kPi * freq * i / double(sr));
              im += double(out[size_t(i)]) * std::sin(2.0 * kPi * freq * i / double(sr));
            }
            return 20.0 * std::log10(std::sqrt(re * re + im * im) / double(sr));
          };
          const double now = level(5) - level(1);
          CAPTURE(amp);
          CAPTURE(drive);
          CAPTURE(freq);
          CAPTURE(sr);
          if (sr == 44100.0f) first = now;
          CHECK(std::fabs(now - first) < 0.6);
          if (amp < 0.01f) CHECK(std::fabs(now - 80.0 * std::log10(0.9)) < 0.1);
        }
      }
}

TEST_CASE("delay: a little Drive also holds the highest treble with Feedback above 1") {
  Run c;
  c.frames = 48000 * 6;
  c.time = 0.05f;
  c.feedback = 1.1f;
  c.drive = 0.02f;
  LaneSignals in = silent_lanes(1, c.frames);
  for (int i = 0; i < 2000; ++i) in[0][size_t(i)] = i % 2 ? 0.5f : -0.5f;
  c.left = in;
  const std::vector<float> out = run_delay(c).outlets[Delay::kLeft][0];
  double loudest = 0.0;
  for (const float v : out) loudest = std::max(loudest, std::fabs(double(v)));
  CHECK(loudest < 2.95);
}

TEST_CASE("delay: sweeping Drive on a sine makes no clicks") {
  constexpr int kFrames = 48000;
  Run c;
  c.frames = kFrames;
  c.time = 0.05f;
  c.feedback = 0.5f;
  LaneSignals in = silent_lanes(1, kFrames), drive = silent_lanes(1, kFrames);
  for (int i = 0; i < kFrames; ++i) {
    in[0][size_t(i)] = float(0.3 * std::sin(2.0 * kPi * 220.0 * i / 48000.0));
    drive[0][size_t(i)] = i < 24000 ? std::min(1.0f, float(std::max(0, i - 12000)) / 240.0f) : std::max(0.0f, 1.0f - float(i - 24000) / 240.0f);
  }
  c.left = in;
  c.drive = 1.0f;
  const double steepest_still = max_step(run_delay(c).outlets[Delay::kLeft][0]);
  c.drive_sig = drive;
  CHECK(max_step(run_delay(c).outlets[Delay::kLeft][0]) < 1.1 * steepest_still);
}

TEST_CASE("delay: maximum Feedback and Drive with full-scale noise for 60 s stays finite and bounded") {
  constexpr int kFrames = 60 * 48000;
  Run c;
  c.frames = kFrames;
  c.time = 0.25f;
  c.feedback = 1.1f;
  c.drive = 1.0f;
  c.left = noise_lanes(1, kFrames, 4242);
  c.right = noise_lanes(1, kFrames, 987654);
  const RigResult r = run_delay(c);
  const double peak = require_stable(r, 4.0);
  std::printf("delay max feedback peak=%.6f\n", peak);
}

TEST_CASE("delay: in-loop Low Cut 500 Hz and High Cut 2 kHz strip the 10th echo outside the band") {
  constexpr int kFrames = 48000 * 3;
  constexpr int kDelay = 4800;
  constexpr int kBurst = 960;
  Run c;
  c.frames = kFrames;
  c.time = 0.1f;
  c.feedback = 0.9f;
  c.low_cut = note_for_hz(500.0);
  c.high_cut = note_for_hz(2000.0);
  c.left = noise_lanes(1, kBurst, 13579);
  for (int i = 0; i < kBurst; ++i) c.left.value()[0][size_t(i)] *= 0.5f;
  c.left.value()[0].resize(size_t(kFrames), 0.0f);
  c.right = silent_lanes(1, kFrames);
  const RigResult r = run_delay(c);
  const std::vector<float>& left = r.outlets[Delay::kLeft][0];
  const size_t begin = size_t(10 * kDelay);
  const double at100 = dft_mag(left, begin, size_t(kDelay), 100.0, 48000.0);
  const double at1k = dft_mag(left, begin, size_t(kDelay), 1000.0, 48000.0);
  const double at8k = dft_mag(left, begin, size_t(kDelay), 8000.0, 48000.0);
  CAPTURE(at100);
  CAPTURE(at1k);
  CAPTURE(at8k);
  REQUIRE(at1k > 0.0);
  CHECK(20.0 * std::log10(at1k / std::max(at100, 1e-30)) >= 20.0);
  CHECK(20.0 * std::log10(at1k / std::max(at8k, 1e-30)) >= 20.0);
  Run d = c;
  d.left = silent_lanes(1, kFrames);
  d.right = noise_lanes(1, kBurst, 24680);
  for (int i = 0; i < kBurst; ++i) d.right.value()[0][size_t(i)] *= 0.5f;
  d.right.value()[0].resize(size_t(kFrames), 0.0f);
  const RigResult rr = run_delay(d);
  const std::vector<float>& right = rr.outlets[Delay::kRight][0];
  const double r100 = dft_mag(right, begin, size_t(kDelay), 100.0, 48000.0);
  const double r1k = dft_mag(right, begin, size_t(kDelay), 1000.0, 48000.0);
  const double r8k = dft_mag(right, begin, size_t(kDelay), 8000.0, 48000.0);
  CAPTURE(r100);
  CAPTURE(r1k);
  CAPTURE(r8k);
  REQUIRE(r1k > 0.0);
  CHECK(20.0 * std::log10(r1k / std::max(r100, 1e-30)) >= 20.0);
  CHECK(20.0 * std::log10(r1k / std::max(r8k, 1e-30)) >= 20.0);
}

TEST_CASE("delay: gliding Time from 100 ms to 300 ms bends pitch with no large sample step") {
  constexpr int kFrames = 48000 * 2;
  auto sine = [&]() {
    LaneSignals s(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i)
      s[0][size_t(i)] = float(0.8 * std::sin(2.0 * kPi * 440.0 * double(i) / 48000.0));
    return s;
  };
  Run steady;
  steady.frames = kFrames;
  steady.time = 0.1f;
  steady.left = sine();
  steady.right = silent_lanes(1, kFrames);
  const RigResult rs = run_delay(steady);
  const double steady_step = max_step(rs.outlets[Delay::kLeft][0]);
  Run glide = steady;
  LaneSignals t(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) t[0][size_t(i)] = i < 24000 ? 0.1f : 0.3f;
  glide.time_sig = t;
  const RigResult rg = run_delay(glide);
  const double glide_step = max_step(rg.outlets[Delay::kLeft][0]);
  CAPTURE(steady_step);
  CAPTURE(glide_step);
  CHECK(glide_step <= 2.0 * steady_step);
}

TEST_CASE("delay: max_silent_frames is at least the current delay time") {
  {
    constexpr int kFrames = 48000;
    Run c;
    c.frames = kFrames;
    c.time = 0.25f;
    c.left = silent_lanes(1, kFrames);
    c.right = silent_lanes(1, kFrames);
    ModuleRig rig = ModuleRig::of<Delay>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f});
    rig.set_param(Delay::kModel, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kTime, const_lanes(1, kFrames, 0.25f));
    rig.set_param(Delay::kSync, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kDivision, const_lanes(1, kFrames, 7.0f));
    rig.set_param(Delay::kFeedback, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kLowCut, const_lanes(1, kFrames, open_low()));
    rig.set_param(Delay::kHighCut, const_lanes(1, kFrames, open_high()));
    rig.set_param(Delay::kDrive, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kMix, const_lanes(1, kFrames, 1.0f));
    rig.set_inlet(Delay::kLeft, silent_lanes(1, kFrames));
    rig.set_inlet(Delay::kRight, silent_lanes(1, kFrames));
    (void)rig.run(kFrames);
    CHECK(rig.max_silent_frames() >= int(0.25 * 48000.0));
  }
  {
    constexpr int kFrames = 1600;
    ModuleRig rig = ModuleRig::of<Delay>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 96000.0f});
    rig.set_param(Delay::kModel, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kTime, const_lanes(1, kFrames, 2.0f));
    rig.set_param(Delay::kSync, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kDivision, const_lanes(1, kFrames, 7.0f));
    rig.set_param(Delay::kFeedback, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kLowCut, const_lanes(1, kFrames, open_low()));
    rig.set_param(Delay::kHighCut, const_lanes(1, kFrames, open_high()));
    rig.set_param(Delay::kDrive, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kMix, const_lanes(1, kFrames, 1.0f));
    rig.set_inlet(Delay::kLeft, silent_lanes(1, kFrames));
    rig.set_inlet(Delay::kRight, silent_lanes(1, kFrames));
    (void)rig.run(kFrames);
    CHECK(rig.max_silent_frames() >= int(2.0 * 96000.0));
  }
  {
    constexpr int kFrames = 480;
    constexpr float kTime = 0.50001f;
    const double expected = double(kTime) * 44100.0;
    ModuleRig rig = ModuleRig::of<Delay>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 44100.0f});
    rig.set_param(Delay::kModel, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kTime, const_lanes(1, kFrames, kTime));
    rig.set_param(Delay::kSync, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kDivision, const_lanes(1, kFrames, 7.0f));
    rig.set_param(Delay::kFeedback, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kLowCut, const_lanes(1, kFrames, open_low()));
    rig.set_param(Delay::kHighCut, const_lanes(1, kFrames, open_high()));
    rig.set_param(Delay::kDrive, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kMix, const_lanes(1, kFrames, 1.0f));
    rig.set_inlet(Delay::kLeft, silent_lanes(1, kFrames));
    rig.set_inlet(Delay::kRight, silent_lanes(1, kFrames));
    (void)rig.run(kFrames);
    CHECK(rig.max_silent_frames() >= int(std::ceil(expected)));
  }
  {
    constexpr int kFrames = 480;
    const double expected = 0.5 * (60.0 / 87.0) * 44100.0;
    ModuleRig rig = ModuleRig::of<Delay>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 44100.0f});
    rig.set_param(Delay::kModel, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kTime, const_lanes(1, kFrames, 0.25f));
    rig.set_param(Delay::kSync, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Delay::kDivision, const_lanes(1, kFrames, 7.0f));
    rig.set_param(Delay::kFeedback, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kLowCut, const_lanes(1, kFrames, open_low()));
    rig.set_param(Delay::kHighCut, const_lanes(1, kFrames, open_high()));
    rig.set_param(Delay::kDrive, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kMix, const_lanes(1, kFrames, 1.0f));
    rig.set_inlet(Delay::kLeft, silent_lanes(1, kFrames));
    rig.set_inlet(Delay::kRight, silent_lanes(1, kFrames));
    rig.set_transport([](int block) {
      return pmo::Transport{87.0, double(block) * kBlock * (87.0 / 60.0) / 44100.0, true};
    });
    (void)rig.run(kFrames);
    CHECK(rig.max_silent_frames() >= int(std::ceil(expected)));
  }
  {
    constexpr int kFrames = 24000;
    const double max_delay = 0.5 * 48000.0;
    LaneSignals time(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i)
      time[0][size_t(i)] = float(0.5 - (0.5 - 0.01) * double(i) / double(kFrames - 1));
    ModuleRig rig = ModuleRig::of<Delay>(
        RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f});
    rig.set_param(Delay::kModel, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kTime, time);
    rig.set_param(Delay::kSync, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kDivision, const_lanes(1, kFrames, 7.0f));
    rig.set_param(Delay::kFeedback, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kLowCut, const_lanes(1, kFrames, open_low()));
    rig.set_param(Delay::kHighCut, const_lanes(1, kFrames, open_high()));
    rig.set_param(Delay::kDrive, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Delay::kMix, const_lanes(1, kFrames, 1.0f));
    rig.set_inlet(Delay::kLeft, silent_lanes(1, kFrames));
    rig.set_inlet(Delay::kRight, silent_lanes(1, kFrames));
    (void)rig.run(kFrames);
    CHECK(rig.max_silent_frames() >= int(std::ceil(max_delay)));
  }
}

TEST_CASE("delay: 60 s stable at Parameter minima and maxima and with audio-rate modulation") {
  constexpr int kFrames = 60 * 48000;
  const auto& params = Delay::info.params;
  SUBCASE("every Parameter at its minimum") {
    Run c;
    c.frames = kFrames;
    c.model = params[size_t(Delay::kModel)].min;
    c.time = params[size_t(Delay::kTime)].min;
    c.sync = params[size_t(Delay::kSync)].min;
    c.division = params[size_t(Delay::kDivision)].min;
    c.feedback = params[size_t(Delay::kFeedback)].min;
    c.low_cut = params[size_t(Delay::kLowCut)].min;
    c.high_cut = params[size_t(Delay::kHighCut)].min;
    c.drive = params[size_t(Delay::kDrive)].min;
    c.mix = params[size_t(Delay::kMix)].min;
    c.left = noise_lanes(1, kFrames, 111);
    c.right = noise_lanes(1, kFrames, 222);
    const RigResult r = run_delay(c);
    require_stable(r, 4.0);
  }
  SUBCASE("every Parameter at its maximum") {
    Run c;
    c.frames = kFrames;
    c.model = params[size_t(Delay::kModel)].max;
    c.time = params[size_t(Delay::kTime)].max;
    c.sync = params[size_t(Delay::kSync)].max;
    c.division = params[size_t(Delay::kDivision)].max;
    c.feedback = params[size_t(Delay::kFeedback)].max;
    c.low_cut = params[size_t(Delay::kLowCut)].max;
    c.high_cut = params[size_t(Delay::kHighCut)].max;
    c.drive = params[size_t(Delay::kDrive)].max;
    c.mix = params[size_t(Delay::kMix)].max;
    c.left = noise_lanes(1, kFrames, 333);
    c.right = noise_lanes(1, kFrames, 444);
    const RigResult r = run_delay(c);
    require_stable(r, 4.0);
  }
  SUBCASE("every continuous Parameter modulated at audio rate") {
    Run c;
    c.frames = kFrames;
    c.model = 1.0f;
    c.left = noise_lanes(1, kFrames, 555);
    c.right = noise_lanes(1, kFrames, 666);
    auto mod = [&](float lo, float hi, double hz, double phase) {
      LaneSignals s(1, std::vector<float>(size_t(kFrames)));
      for (int i = 0; i < kFrames; ++i) {
        const double u = 0.5 + 0.5 * std::sin(2.0 * kPi * hz * double(i) / 48000.0 + phase);
        s[0][size_t(i)] = float(double(lo) + (double(hi) - double(lo)) * u);
      }
      return s;
    };
    const float tmin = params[size_t(Delay::kTime)].min;
    const float tmax = params[size_t(Delay::kTime)].max;
    const float fmax = params[size_t(Delay::kFeedback)].max;
    const float cmin = params[size_t(Delay::kLowCut)].min;
    const float cmax = params[size_t(Delay::kLowCut)].max;
    c.time_sig = mod(tmin, tmax, 997.0, 0.0);
    c.feedback_sig = mod(0.0f, fmax, 1103.0, 1.0);
    c.low_sig = mod(cmin, cmax, 1201.0, 2.0);
    c.high_sig = mod(cmin, cmax, 1303.0, 3.0);
    c.drive_sig = mod(0.0f, 1.0f, 1409.0, 4.0);
    c.mix_sig = mod(0.0f, 1.0f, 1511.0, 5.0);
    const RigResult r = run_delay(c);
    require_stable(r, 4.0);
  }
  SUBCASE("both Choices cycle through every option once per block") {
    Run c;
    c.frames = kFrames;
    c.left = noise_lanes(1, kFrames, 555);
    c.right = noise_lanes(1, kFrames, 666);
    auto choices = [&](int n_options, int period_blocks, int offset) {
      LaneSignals s(1, std::vector<float>(size_t(kFrames)));
      for (int i = 0; i < kFrames; ++i) {
        const int block = i / kBlock;
        s[0][size_t(i)] = float((block / period_blocks + offset) % n_options);
      }
      return s;
    };
    c.model_sig = choices(2, 1, 0);
    c.sync_sig = choices(2, 2, 1);
    c.division_sig = choices(20, 3, 0);
    const RigResult r = run_delay(c);
    require_stable(r, 4.0);
  }
}

TEST_CASE("delay: output is bit-identical at block sizes 1, 4, 16 and 64") {
  constexpr int kFrames = 48000;
  auto run_at = [&](int block) {
    Run c;
    c.frames = kFrames;
    c.block = block;
    c.time = 0.05f;
    c.feedback = 0.6f;
    c.low_cut = note_for_hz(500.0);
    c.high_cut = note_for_hz(2000.0);
    c.drive = 0.4f;
    c.mix = 0.7f;
    c.left = noise_lanes(1, 2400, 777);
    c.left.value()[0].resize(size_t(kFrames), 0.0f);
    c.right = noise_lanes(1, 2400, 888);
    c.right.value()[0].resize(size_t(kFrames), 0.0f);
    LaneSignals t(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) t[0][size_t(i)] = 0.05f + 0.00001f * float(i % 37);
    c.time_sig = t;
    return run_delay(c);
  };
  const RigResult ref = run_at(1);
  for (int block : {4, 16, 64}) {
    CAPTURE(block);
    const RigResult r = run_at(block);
    require_bit_exact(r.outlets[Delay::kLeft], ref.outlets[Delay::kLeft]);
    require_bit_exact(r.outlets[Delay::kRight], ref.outlets[Delay::kRight]);
  }
}

TEST_CASE("delay: scalar and SIMD forms are bit-exact") {
  constexpr int kFrames = 96000;
  for (int lanes : {1, 4, 5}) {
    Run c;
    c.lanes = lanes;
    c.frames = kFrames;
    c.time = 0.03f;
    c.feedback = 0.65f;
    c.low_cut = note_for_hz(400.0);
    c.high_cut = note_for_hz(3000.0);
    c.drive = 0.5f;
    c.mix = 0.8f;
    c.left = noise_lanes(lanes, 4800, 2468);
    for (int l = 0; l < lanes; ++l) c.left.value()[size_t(l)].resize(size_t(kFrames), 0.0f);
    c.right = noise_lanes(lanes, 4800, 1357);
    for (int l = 0; l < lanes; ++l) c.right.value()[size_t(l)].resize(size_t(kFrames), 0.0f);
    const RigResult a = run_delay<DelayScalar>(c);
    const RigResult b = run_delay<Delay>(c);
    CAPTURE(lanes);
    require_bit_exact(a.outlets[Delay::kLeft], b.outlets[Delay::kLeft]);
    require_bit_exact(a.outlets[Delay::kRight], b.outlets[Delay::kRight]);
  }
  SUBCASE("ping-pong with per-lane parameters") {
    constexpr int kLanes = 4;
    Run c;
    c.lanes = kLanes;
    c.frames = 48000;
    c.model = 1.0f;
    c.feedback = 0.7f;
    c.drive = 0.3f;
    c.mix = 0.6f;
    LaneSignals times(kLanes, std::vector<float>(size_t(c.frames)));
    LaneSignals lows(kLanes, std::vector<float>(size_t(c.frames)));
    LaneSignals highs(kLanes, std::vector<float>(size_t(c.frames)));
    for (int l = 0; l < kLanes; ++l) {
      std::fill(times[size_t(l)].begin(), times[size_t(l)].end(), 0.01f * float(l + 1));
      std::fill(lows[size_t(l)].begin(), lows[size_t(l)].end(), note_for_hz(300.0 + 200.0 * l));
      std::fill(highs[size_t(l)].begin(), highs[size_t(l)].end(), note_for_hz(2500.0 + 500.0 * l));
    }
    c.time_sig = times;
    c.low_sig = lows;
    c.high_sig = highs;
    c.left = noise_lanes(kLanes, 2400, 999);
    for (int l = 0; l < kLanes; ++l) c.left.value()[size_t(l)].resize(size_t(c.frames), 0.0f);
    c.right = noise_lanes(kLanes, 2400, 111);
    for (int l = 0; l < kLanes; ++l) c.right.value()[size_t(l)].resize(size_t(c.frames), 0.0f);
    const RigResult a = run_delay<DelayScalar>(c);
    const RigResult b = run_delay<Delay>(c);
    require_bit_exact(a.outlets[Delay::kLeft], b.outlets[Delay::kLeft]);
    require_bit_exact(a.outlets[Delay::kRight], b.outlets[Delay::kRight]);
  }
}

TEST_CASE("delay: resetting one Lane leaves the other Lanes bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Delay>();
}

TEST_CASE("delay: reset clears one SIMD Lane buffer and the scalar buffer") {
  constexpr int kBlock = 16;
  constexpr int kDelay = 240;
  {
    Delay mod;
    mod.prepare(pmo::Setup{48000.0f, kBlock});
    mod.reset(pmo::m4::all());
    alignas(16) pmo::f4 in_left[kBlock];
    alignas(16) pmo::f4 in_right[kBlock];
    alignas(16) pmo::f4 pars[9][kBlock];
    alignas(16) pmo::f4 out_left[kBlock];
    alignas(16) pmo::f4 out_right[kBlock];
    const float param_defaults[9] = {0.0f, float(kDelay) / 48000.0f, 0.0f, 7.0f, 0.0f,
                                     open_low(), open_high(), 0.0f, 1.0f};
    for (int p = 0; p < 9; ++p)
      for (int i = 0; i < kBlock; ++i) pars[p][i] = pmo::f4(param_defaults[p]);
    const pmo::f4* ins[2] = {in_left, in_right};
    const pmo::f4* par_ptrs[9] = {pars[0], pars[1], pars[2], pars[3], pars[4],
                                  pars[5], pars[6], pars[7], pars[8]};
    pmo::f4* outs[2] = {out_left, out_right};
    bool connected[2] = {true, true};
    pmo::LaneBits steady[9] = {};
    pmo::Rng rngs[4];
    for (int l = 0; l < 4; ++l) rngs[l].seed(31, 0, uint32_t(l));
    pmo::Transport transport{120.0, 0.0, true};
    pmo::GroupSignals sig;
    sig.frames = kBlock;
    sig.inlets = ins;
    sig.connected = connected;
    sig.params = par_ptrs;
    sig.steady = steady;
    sig.outlets = outs;
    sig.rngs = rngs;
    sig.transport = &transport;
    sig.data = nullptr;
    for (int b = 0; b < 20; ++b) {
      for (int i = 0; i < kBlock; ++i) {
        const int frame = b * kBlock + i;
        in_left[i] = pmo::f4(frame == 200 ? 1.0f : 0.0f, 0.0f, frame == 200 ? 1.0f : 0.0f, 0.0f);
        in_right[i] = pmo::f4(0.0f);
      }
      mod.process(pmo::GroupIo(sig, 0));
    }
    mod.reset(pmo::m4(0, 0, 1, 0));
    bool leak = false;
    for (int b = 0; b < 40; ++b) {
      for (int i = 0; i < kBlock; ++i) {
        in_left[i] = pmo::f4(0.0f);
        in_right[i] = pmo::f4(0.0f);
      }
      mod.process(pmo::GroupIo(sig, 0));
      for (int i = 0; i < kBlock; ++i)
        if (out_left[i][2] != 0.0f || out_right[i][2] != 0.0f) leak = true;
    }
    CHECK_FALSE(leak);
  }
  {
    DelayScalar mod;
    mod.prepare(pmo::Setup{48000.0f, kBlock});
    mod.reset();
    pmo::LaneBits steady[9] = {};
    pmo::Rng rngs[4];
    pmo::Transport transport{120.0, 0.0, true};
    pmo::GroupSignals sig{};
    sig.frames = kBlock;
    sig.steady = steady;
    sig.rngs = rngs;
    sig.transport = &transport;
    alignas(16) float inputs[2 * kBlock];
    alignas(16) float pars[9 * kBlock];
    alignas(16) float outs[2 * kBlock];
    const float param_defaults[9] = {0.0f, float(kDelay) / 48000.0f, 0.0f, 7.0f, 0.0f,
                                     open_low(), open_high(), 0.0f, 1.0f};
    for (int p = 0; p < 9; ++p)
      for (int i = 0; i < kBlock; ++i) pars[p * kBlock + i] = param_defaults[p];
    auto run_block = [&]() {
      mod.process(pmo::LaneIo(sig, 0, false, &inputs[0], &pars[0], &outs[0], kBlock));
    };
    for (int b = 0; b < 20; ++b) {
      for (int i = 0; i < kBlock; ++i) {
        const int frame = b * kBlock + i;
        inputs[i] = frame == 200 ? 1.0f : 0.0f;
        inputs[kBlock + i] = 0.0f;
      }
      run_block();
    }
    mod.reset();
    bool leak = false;
    for (int b = 0; b < 40; ++b) {
      for (int i = 0; i < 2 * kBlock; ++i) inputs[i] = 0.0f;
      run_block();
      for (int i = 0; i < 2 * kBlock; ++i)
        if (outs[i] != 0.0f) leak = true;
    }
    CHECK_FALSE(leak);
  }
}

TEST_CASE("delay: 1000 Lane resets after 20 s stay below 1 us and match a fresh instance") {
  constexpr int kBlock = 16;
  constexpr int kFillFrames = 20 * 48000;
  constexpr int kCompareFrames = 1024;
  const float param_defaults[9] = {0.0f, 0.25f, 0.0f, 7.0f, 0.5f,
                                   open_low(), open_high(), 0.3f, 1.0f};
  auto make_params = [&](auto& pars) {
    for (int p = 0; p < 9; ++p)
      for (int i = 0; i < kBlock; ++i) pars[p][i] = pmo::f4(param_defaults[p]);
  };
  auto make_signals = [&](const pmo::f4** ins, const pmo::f4** pars, pmo::f4** outs,
                          bool* connected, pmo::LaneBits* steady, pmo::Rng* rngs,
                          pmo::Transport* transport, pmo::GroupSignals& sig) {
    sig.frames = kBlock;
    sig.inlets = ins;
    sig.connected = connected;
    sig.params = pars;
    sig.steady = steady;
    sig.outlets = outs;
    sig.rngs = rngs;
    sig.transport = transport;
    sig.data = nullptr;
  };
  Delay mod;
  mod.prepare(pmo::Setup{48000.0f, kBlock});
  mod.reset(pmo::m4::all());
  alignas(16) pmo::f4 in_left[kBlock];
  alignas(16) pmo::f4 in_right[kBlock];
  alignas(16) pmo::f4 pars[9][kBlock];
  alignas(16) pmo::f4 out_left[kBlock];
  alignas(16) pmo::f4 out_right[kBlock];
  make_params(pars);
  const pmo::f4* ins[2] = {in_left, in_right};
  const pmo::f4* par_ptrs[9] = {pars[0], pars[1], pars[2], pars[3], pars[4],
                                pars[5], pars[6], pars[7], pars[8]};
  pmo::f4* outs[2] = {out_left, out_right};
  bool connected[2] = {true, true};
  pmo::LaneBits steady[9] = {};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(41, 0, uint32_t(l));
  pmo::Transport transport{120.0, 0.0, true};
  pmo::GroupSignals sig;
  make_signals(ins, par_ptrs, outs, connected, steady, rngs, &transport, sig);
  for (int b = 0; b < kFillFrames / kBlock; ++b) {
    for (int i = 0; i < kBlock; ++i) {
      const int frame = b * kBlock + i;
      const float l0 = (frame % 97 < 48) ? 0.4f : -0.3f;
      const float l1 = float(std::sin(0.013 * double(frame)));
      const float l2 = (frame % 131 < 60) ? -0.6f : 0.2f;
      const float l3 = (frame % 53 < 25) ? 0.7f : -0.1f;
      in_left[i] = pmo::f4(l0, l1, l2, l3);
      in_right[i] = pmo::f4(l1, l2, l3, l0);
    }
    mod.process(pmo::GroupIo(sig, 0));
  }
  const auto t0 = std::chrono::steady_clock::now();
  for (int reset = 0; reset < 1000; ++reset) {
    mod.reset(pmo::m4(0, 0, 1, 0));
    std::atomic_signal_fence(std::memory_order_acq_rel);
  }
  std::atomic_signal_fence(std::memory_order_acq_rel);
  const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - t0;
  const double per_reset_ns = elapsed.count() * 1e9 / 1000.0;
  std::printf("RESET delay per_reset_ns=%.2f per_reset_us=%.6f\n", per_reset_ns, per_reset_ns / 1000.0);
  CHECK(per_reset_ns < 1000.0);
  LaneSignals test_left(4, std::vector<float>(size_t(kCompareFrames)));
  LaneSignals test_right(4, std::vector<float>(size_t(kCompareFrames)));
  for (int l = 0; l < 4; ++l) {
    for (int i = 0; i < kCompareFrames; ++i) {
      const double t = double(i) / 48000.0;
      test_left[size_t(l)][size_t(i)] = float(0.6 * std::sin(2.0 * kPi * (220.0 + 70.0 * l) * t + 0.2 * l));
      test_right[size_t(l)][size_t(i)] = float(0.4 * std::cos(2.0 * kPi * (330.0 + 50.0 * l) * t));
    }
  }
  auto run_compare = [&](auto& machine, LaneSignals& out_l, LaneSignals& out_r) {
    pmo::f4 bufs_l[kBlock], bufs_r[kBlock];
    pmo::f4 o_l[kBlock], o_r[kBlock];
    const pmo::f4* cmp_ins[2] = {bufs_l, bufs_r};
    pmo::f4* cmp_outs[2] = {o_l, o_r};
    pmo::GroupSignals cmp_sig;
    make_signals(cmp_ins, par_ptrs, cmp_outs, connected, steady, rngs, &transport, cmp_sig);
    for (int b = 0; b < kCompareFrames / kBlock; ++b) {
      for (int i = 0; i < kBlock; ++i) {
        const int frame = b * kBlock + i;
        bufs_l[i] = pmo::f4(test_left[0][size_t(frame)], test_left[1][size_t(frame)],
                            test_left[2][size_t(frame)], test_left[3][size_t(frame)]);
        bufs_r[i] = pmo::f4(test_right[0][size_t(frame)], test_right[1][size_t(frame)],
                            test_right[2][size_t(frame)], test_right[3][size_t(frame)]);
      }
      machine.process(pmo::GroupIo(cmp_sig, 0));
      for (int i = 0; i < kBlock; ++i) {
        const int frame = b * kBlock + i;
        for (int l = 0; l < 4; ++l) {
          out_l[size_t(l)][size_t(frame)] = o_l[i][l];
          out_r[size_t(l)][size_t(frame)] = o_r[i][l];
        }
      }
    }
  };
  LaneSignals mod_l(4, std::vector<float>(size_t(kCompareFrames)));
  LaneSignals mod_r(4, std::vector<float>(size_t(kCompareFrames)));
  run_compare(mod, mod_l, mod_r);
  Delay fresh;
  fresh.prepare(pmo::Setup{48000.0f, kBlock});
  fresh.reset(pmo::m4::all());
  LaneSignals fresh_l(4, std::vector<float>(size_t(kCompareFrames)));
  LaneSignals fresh_r(4, std::vector<float>(size_t(kCompareFrames)));
  run_compare(fresh, fresh_l, fresh_r);
  require_bit_exact(LaneSignals{mod_l[2]}, LaneSignals{fresh_l[2]});
  require_bit_exact(LaneSignals{mod_r[2]}, LaneSignals{fresh_r[2]});
}

TEST_CASE("delay: bypassing one Lane's filters leaves other Lanes bit-identical") {
  constexpr int kLanes = 4;
  constexpr int kFrames = 768;
  constexpr int kSwitch = 384;
  const LaneSignals left = noise_lanes(kLanes, kFrames, 31415);
  const LaneSignals right = noise_lanes(kLanes, kFrames, 27182);
  const float low_active = note_for_hz(500.0);
  const float low_bypass = open_low();
  const float high_active = note_for_hz(2000.0);
  const float high_bypass = open_high();
  for (int filter_index : {0, 1}) {
    CAPTURE(filter_index);
    const float active = filter_index == 0 ? low_active : high_active;
    const float bypass = filter_index == 0 ? low_bypass : high_bypass;
    LaneSignals a(kLanes, std::vector<float>(size_t(kFrames)));
    LaneSignals b(kLanes, std::vector<float>(size_t(kFrames)));
    for (int l = 0; l < kLanes; ++l) {
      for (int i = 0; i < kFrames; ++i) {
        float va = bypass;
        float vb = bypass;
        if (l == 0) {
          va = active;
          vb = bypass;
        } else if (l == 1) {
          const float v = i < kSwitch ? bypass : active;
          va = v;
          vb = v;
        }
        a[size_t(l)][size_t(i)] = va;
        b[size_t(l)][size_t(i)] = vb;
      }
    }
    Run ra;
    ra.lanes = kLanes;
    ra.frames = kFrames;
    ra.time = 0.001f;
    ra.feedback = 0.3f;
    ra.drive = 0.0f;
    ra.mix = 1.0f;
    ra.left = left;
    ra.right = right;
    ra.low_cut = low_bypass;
    ra.high_cut = high_bypass;
    if (filter_index == 0)
      ra.low_sig = a;
    else
      ra.high_sig = a;
    Run rb = ra;
    if (filter_index == 0)
      rb.low_sig = b;
    else
      rb.high_sig = b;
    const RigResult out_a = run_delay(ra);
    const RigResult out_b = run_delay(rb);
    for (int outlet : {int(Delay::kLeft), int(Delay::kRight)}) {
      CAPTURE(outlet);
      for (int l = 1; l < kLanes; ++l) {
        CAPTURE(l);
        require_bit_exact(LaneSignals{out_a.outlets[size_t(outlet)][size_t(l)]},
                          LaneSignals{out_b.outlets[size_t(outlet)][size_t(l)]});
      }
    }
  }
}

TEST_CASE("delay: CPU bench at 48 kHz, block 16, once per Patch is within 2% of one core") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Delay>(
      RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f});
  rig.set_param(Delay::kModel, const_lanes(1, kFrames, 0.0f));
  rig.set_param(Delay::kTime, const_lanes(1, kFrames, 0.25f));
  rig.set_param(Delay::kSync, const_lanes(1, kFrames, 0.0f));
  rig.set_param(Delay::kDivision, const_lanes(1, kFrames, 7.0f));
  rig.set_param(Delay::kFeedback, const_lanes(1, kFrames, 0.5f));
  rig.set_param(Delay::kLowCut, const_lanes(1, kFrames, note_for_hz(500.0)));
  rig.set_param(Delay::kHighCut, const_lanes(1, kFrames, note_for_hz(2000.0)));
  rig.set_param(Delay::kDrive, const_lanes(1, kFrames, 0.5f));
  rig.set_param(Delay::kMix, const_lanes(1, kFrames, 0.5f));
  rig.set_inlet(Delay::kLeft, sine_lanes(1, kFrames, 440.0, 48000.0));
  rig.set_inlet(Delay::kRight, sine_lanes(1, kFrames, 554.0, 48000.0));
  const double ns = rig.bench(1.0);
  const double pct = percent_of_one_core(ns);
  std::printf("BENCH delay ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns, pct);
  std::printf("MEMORY delay bytes_per_lane_at_96k_2s=%.1f\n", 2.0 * 262144.0 * 4.0);
  std::printf("MEMORY delay bytes_allocated_at_96k=%.1f\n", 2.0 * 2097152.0 * 16.0);
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(pct <= 2.0);
#endif
}
