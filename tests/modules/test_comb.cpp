// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/math.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "block_checks.h"
#include "comb/comb.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::comb::Comb;
using pmo::comb::CombScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kPi = 3.1415926535897932384626433832795;

struct Ids {
  int in = find_inlet<Comb>("in");
  int out = find_outlet<Comb>("out");
  int model = find_param<Comb>("model");
  int pitch = find_param<Comb>("pitch");
  int feedback = find_param<Comb>("feedback");
};

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }

template <class M = Comb>
RigResult run_comb(const Ids& ids, const LaneSignals& in, const LaneSignals& model,
                   const LaneSignals& pitch, const LaneSignals& feedback, int lanes,
                   int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 66});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  rig.set_param(ids.pitch, pitch);
  rig.set_param(ids.feedback, feedback);
  return rig.run(int(in[0].size()));
}

LaneSignals impulse_lanes(int lanes, int frames, int at = 0, float amp = 1.0f) {
  LaneSignals s(size_t(lanes), std::vector<float>(size_t(frames), 0.0f));
  if (at >= 0 && at < frames) s[0][size_t(at)] = amp;
  return s;
}

double rms_range(const std::vector<float>& x, size_t begin, size_t end) {
  double sum = 0.0;
  for (size_t i = begin; i < end; ++i) sum += double(x[i]) * double(x[i]);
  return std::sqrt(sum / double(end - begin));
}

double estimate_freq_phase(const std::vector<float>& x, size_t start, size_t win, size_t hop,
                           double f0, double sr) {
  double re1 = 0.0, im1 = 0.0;
  double re2 = 0.0, im2 = 0.0;
  for (size_t m = 0; m < win; ++m) {
    const double w = 0.5 * (1.0 - std::cos(2.0 * kPi * double(m) / double(win)));
    const double a1 = -2.0 * kPi * f0 * double(start + m) / sr;
    const double a2 = -2.0 * kPi * f0 * double(start + hop + m) / sr;
    const double v1 = w * double(x[start + m]);
    const double v2 = w * double(x[start + hop + m]);
    re1 += v1 * std::cos(a1);
    im1 += v1 * std::sin(a1);
    re2 += v2 * std::cos(a2);
    im2 += v2 * std::sin(a2);
  }
  const double cross_re = re2 * re1 + im2 * im1;
  const double cross_im = im2 * re1 - re2 * im1;
  const double dphi = std::atan2(cross_im, cross_re);
  return f0 + dphi * sr / (2.0 * kPi * double(hop));
}

double max_step(const std::vector<float>& x, size_t begin, size_t end) {
  double m = 0.0;
  for (size_t i = begin + 1; i < end; ++i)
    m = std::max(m, std::fabs(double(x[i]) - double(x[i - 1])));
  return m;
}

double max_abs(const std::vector<float>& x, size_t begin, size_t end) {
  double m = 0.0;
  for (size_t i = begin; i < end; ++i) m = std::max(m, std::fabs(double(x[i])));
  return m;
}

LaneSignals lowpass_4k_noise(int frames, uint64_t seed) {
  constexpr int kOrder = 8;
  constexpr int kSections = kOrder / 2;
  constexpr double kFc = 4000.0;
  const double k = std::tan(kPi * kFc / double(kSr));
  struct Biquad {
    double b0, b1, b2, a1, a2;
    double z1 = 0.0, z2 = 0.0;
    double step(double x) {
      const double y = b0 * x + z1;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
  };
  Biquad sec[kSections];
  for (int s = 0; s < kSections; ++s) {
    const double angle = kPi * double(2 * s + 1) / double(2 * kOrder);
    const double q = 1.0 / (2.0 * std::sin(angle));
    const double norm = 1.0 / (1.0 + k / q + k * k);
    sec[s].b0 = k * k * norm;
    sec[s].b1 = 2.0 * sec[s].b0;
    sec[s].b2 = sec[s].b0;
    sec[s].a1 = 2.0 * (k * k - 1.0) * norm;
    sec[s].a2 = (1.0 - k / q + k * k) * norm;
  }
  const LaneSignals white = full_scale_lanes(1, frames, seed);
  LaneSignals out(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i) {
    double x = double(white[0][size_t(i)]);
    for (int s = 0; s < kSections; ++s) x = sec[s].step(x);
    out[0][size_t(i)] = float(x);
  }
  return out;
}

}

TEST_CASE("comb: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Comb::info.type) == "comb");
  CHECK(std::string(Comb::info.group) == "Effects");
  CHECK(Comb::info.inlets.size() == 1);
  CHECK(Comb::info.outlets.size() == 1);
  CHECK(Comb::info.params.size() == 3);
  CHECK(std::string(Comb::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Comb::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Comb::info.params[size_t(ids.model)];
  check_choice_options(model, {"Delay", "Comb", "Allpass"});
  CHECK(model.def == 1.0f);

  const auto& pitch = Comb::info.params[size_t(ids.pitch)];
  CHECK(pitch.min == 0.0f);
  CHECK(pitch.max == 127.0f);
  CHECK(pitch.def == 69.0f);
  CHECK(pitch.unit == pmo::Unit::Semitones);
  CHECK(pitch.curve == pmo::Curve::linear());

  const auto& fb = Comb::info.params[size_t(ids.feedback)];
  CHECK(fb.min == doctest::Approx(-0.995));
  CHECK(fb.max == doctest::Approx(0.995));
  CHECK(fb.def == doctest::Approx(0.9));
  CHECK(fb.curve == pmo::Curve::two_sided(0.8f));
}

TEST_CASE("comb: Delay, Comb and Allpass impulse responses match spec formulas") {
  const Ids ids;
  constexpr int kFrames = 512;
  const float pitch = note_for_hz(480.0);
  const LaneSignals in = impulse_lanes(1, kFrames, 0, 1.0f);

  SUBCASE("Delay echoes at D and ignores Feedback") {
    const RigResult r0 = run_comb(ids, in, const_lanes(1, kFrames, 0.0f),
                                  const_lanes(1, kFrames, pitch), const_lanes(1, kFrames, 0.0f), 1);
    const RigResult rpos = run_comb(ids, in, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, pitch), const_lanes(1, kFrames, 0.995f), 1);
    const RigResult rneg = run_comb(ids, in, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, pitch), const_lanes(1, kFrames, -0.995f), 1);
    require_bit_exact_all(r0, rpos);
    require_bit_exact_all(r0, rneg);
    const auto& out = r0.outlets[size_t(ids.out)][0];
    require_close_abs(out[0], 0.0, 1e-6);
    require_close_abs(out[100], 1.0, 1e-3);
    require_close_abs(out[200], 0.0, 1e-4);
  }

  SUBCASE("Comb matches s*in + g*y[n-D] for zero, positive and negative Feedback") {
    const RigResult rz = run_comb(ids, in, const_lanes(1, kFrames, 1.0f),
                                  const_lanes(1, kFrames, pitch), const_lanes(1, kFrames, 0.0f), 1);
    CHECK(rz.outlets[size_t(ids.out)][0][0] == 1.0f);
    CHECK(rz.outlets[size_t(ids.out)][0][100] == 0.0f);

    for (float g : {0.6f, -0.8f}) {
      const double s = std::sqrt(1.0 - double(g) * double(g));
      const RigResult r = run_comb(ids, in, const_lanes(1, kFrames, 1.0f),
                                   const_lanes(1, kFrames, pitch), const_lanes(1, kFrames, g), 1);
      const auto& out = r.outlets[size_t(ids.out)][0];
      CAPTURE(g);
      require_close_abs(out[0], s, 1e-5);
      require_close_abs(out[100], s * double(g), 1e-3);
      require_close_abs(out[200], s * double(g) * double(g), 1e-3);
      require_close_abs(out[300], s * double(g) * double(g) * double(g), 1e-3);
    }
  }

  SUBCASE("Allpass matches v=in+g*v[n-D], out=v[n-D]-g*v for zero, positive and negative Feedback") {
    const RigResult rz = run_comb(ids, in, const_lanes(1, kFrames, 2.0f),
                                  const_lanes(1, kFrames, pitch), const_lanes(1, kFrames, 0.0f), 1);
    require_close_abs(rz.outlets[size_t(ids.out)][0][0], 0.0, 1e-6);
    require_close_abs(rz.outlets[size_t(ids.out)][0][100], 1.0, 1e-3);

    for (float g : {0.7f, -0.7f}) {
      const RigResult r = run_comb(ids, in, const_lanes(1, kFrames, 2.0f),
                                   const_lanes(1, kFrames, pitch), const_lanes(1, kFrames, g), 1);
      const auto& out = r.outlets[size_t(ids.out)][0];
      CAPTURE(g);
      require_close_abs(out[0], -double(g), 1e-5);
      require_close_abs(out[100], 1.0 - double(g) * double(g), 1e-3);
      require_close_abs(out[200], double(g) * (1.0 - double(g) * double(g)), 1e-3);
    }
  }
}

TEST_CASE("comb: fractional Delay matches Lagrange-3 interpolation weights") {
  const Ids ids;
  constexpr int kFrames = 256;
  const float pitch = 69.0f;
  const double d = double(kSr) / double(pmo::math::note_to_freq(pitch));
  const double read_delay = d - 1.0;
  const double fl = std::floor(read_delay);
  const double f = read_delay - fl;
  const double w0 = -(f * (f - 1.0) * (f - 2.0)) / 6.0;
  const double w1 = ((f + 1.0) * (f - 1.0) * (f - 2.0)) / 2.0;
  const double w2 = -((f + 1.0) * f * (f - 2.0)) / 2.0;
  const double w3 = ((f + 1.0) * f * (f - 1.0)) / 6.0;
  const RigResult r = run_comb(ids, impulse_lanes(1, kFrames, 0, 1.0f),
                               const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, pitch),
                               const_lanes(1, kFrames, 0.0f), 1);
  const auto& out = r.outlets[size_t(ids.out)][0];
  const int base = int(fl) + 1;
  require_close_abs(out[size_t(base - 1)], w0, 1e-4);
  require_close_abs(out[size_t(base)], w1, 1e-4);
  require_close_abs(out[size_t(base + 1)], w2, 1e-4);
  require_close_abs(out[size_t(base + 2)], w3, 1e-4);
}

TEST_CASE("comb: delay clamps to 2 frames and buffer fits pitch 0 at Setup sample rate") {
  const Ids ids;

  SUBCASE("pitch 127 at 22050 Hz clamps D to 2") {
    constexpr int kFrames = 64;
    ModuleRig rig = ModuleRig::of<Comb>(RigConfig{.lanes = 4, .block = kBlock, .sample_rate = 22050.0f});
    rig.set_inlet(ids.in, impulse_lanes(4, kFrames, 0, 1.0f));
    rig.set_param(ids.model, const_lanes(4, kFrames, 0.0f));
    rig.set_param(ids.pitch, const_lanes(4, kFrames, 127.0f));
    rig.set_param(ids.feedback, const_lanes(4, kFrames, 0.0f));
    const RigResult r = rig.run(kFrames);
    CHECK(r.outlets[size_t(ids.out)][0][2] == 1.0f);
    CHECK(rig.max_silent_frames() == 4);
  }

  SUBCASE("pitch 0 at 48 kHz and 96 kHz fits buffer") {
    for (float sr : {48000.0f, 96000.0f}) {
      const double d = double(sr) / double(pmo::math::note_to_freq(0.0f));
      const int expected = int(std::ceil(d)) + 2;
      const int frames = ((expected + 64) + kBlock - 1) / kBlock * kBlock;
      ModuleRig rig = ModuleRig::of<Comb>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = sr});
      rig.set_inlet(ids.in, impulse_lanes(1, frames, 0, 1.0f));
      rig.set_param(ids.model, const_lanes(1, frames, 0.0f));
      rig.set_param(ids.pitch, const_lanes(1, frames, 0.0f));
      rig.set_param(ids.feedback, const_lanes(1, frames, 0.0f));
      const RigResult r = rig.run(frames);
      CAPTURE(sr);
      CHECK(rig.max_silent_frames() == expected);
      const int idx = int(std::floor(d));
      const float energy = std::fabs(r.outlets[size_t(ids.out)][0][size_t(idx)]) +
                           std::fabs(r.outlets[size_t(ids.out)][0][size_t(idx + 1)]);
      CHECK(energy > 0.8f);
    }
  }
}

TEST_CASE("comb: Comb ringing at feedback 0.98 is in tune within 3 cents from 55 to 1760 Hz") {
  const Ids ids;
  for (double f0 : {55.0, 110.0, 220.0, 440.0, 880.0, 1760.0}) {
    const double d = double(kSr) / f0;
    const size_t start = size_t(std::ceil(d)) + 4;
    const size_t win = size_t(std::llround(16.0 * d));
    const size_t hop = size_t(std::llround(40.0 * d));
    const int frames = int(((start + hop + win + 64) + kBlock - 1) / kBlock * kBlock);
    const RigResult r = run_comb(ids, impulse_lanes(1, frames, 0, 1.0f),
                                 const_lanes(1, frames, 1.0f),
                                 const_lanes(1, frames, note_for_hz(f0)),
                                 const_lanes(1, frames, 0.98f), 1);
    const double f_meas = estimate_freq_phase(r.outlets[size_t(ids.out)][0], start, win, hop, f0, kSr);
    const double cents = 1200.0 * std::log2(f_meas / f0);
    CAPTURE(f0);
    CAPTURE(f_meas);
    CAPTURE(cents);
    CHECK(std::fabs(cents) <= 3.0);
  }
}

TEST_CASE("comb: Allpass preserves noise energy within 0.2 dB") {
  const Ids ids;
  constexpr int kFrames = 48000 * 3;
  const LaneSignals in = lowpass_4k_noise(kFrames, 909);
  const double in_rms = rms_range(in[0], 48000, kFrames);
  for (float g : {-0.9f, -0.5f, 0.0f, 0.5f, 0.9f}) {
    const RigResult r = run_comb(ids, in, const_lanes(1, kFrames, 2.0f),
                                 const_lanes(1, kFrames, 69.0f), const_lanes(1, kFrames, g), 1);
    const double out_rms = rms_range(r.outlets[size_t(ids.out)][0], 48000, kFrames);
    const double diff_db = 20.0 * std::log10(out_rms / in_rms);
    CAPTURE(g);
    CAPTURE(diff_db);
    CHECK(std::fabs(diff_db) <= 0.2);
  }
}

TEST_CASE("comb: Comb keeps noise RMS close to double-precision integer-delay reference within 0.3 dB") {
  const Ids ids;
  constexpr int kFrames = 48000 * 3;
  const float pitch = note_for_hz(480.0);
  const double d_exact = double(kSr) / double(pmo::math::note_to_freq(pitch));
  const int d_int = int(std::llround(d_exact));
  REQUIRE(std::fabs(d_exact - double(d_int)) <= 0.001);
  const LaneSignals in = lowpass_4k_noise(kFrames, 919);
  for (float g : {0.8f, -0.8f}) {
    const double s = std::sqrt(1.0 - double(g) * double(g));
    std::vector<double> ref(size_t(kFrames), 0.0);
    for (int i = 0; i < kFrames; ++i) {
      const double delayed = i >= d_int ? ref[size_t(i - d_int)] : 0.0;
      ref[size_t(i)] = s * double(in[0][size_t(i)]) + double(g) * delayed;
    }
    double ref_sum = 0.0;
    for (int i = 48000; i < kFrames; ++i) ref_sum += ref[size_t(i)] * ref[size_t(i)];
    const double ref_rms = std::sqrt(ref_sum / double(kFrames - 48000));
    const RigResult r = run_comb(ids, in, const_lanes(1, kFrames, 1.0f),
                                 const_lanes(1, kFrames, pitch), const_lanes(1, kFrames, g), 1);
    const double out_rms = rms_range(r.outlets[size_t(ids.out)][0], 48000, kFrames);
    const double diff_db = 20.0 * std::log10(out_rms / ref_rms);
    CAPTURE(g);
    CAPTURE(diff_db);
    CHECK(std::fabs(diff_db) <= 0.3);
  }
}

TEST_CASE("comb: 60 s stability at both feedback ends with full-scale noise") {
  const Ids ids;
  constexpr int kFrames = 60 * 48000;
  const LaneSignals in = full_scale_lanes(4, kFrames, 555);
  const LaneSignals pitch = const_per_lane({0.0f, 45.0f, 69.0f, 120.0f}, kFrames);
  for (int m : {1, 2}) {
    for (float g : {-0.995f, 0.995f}) {
      const RigResult r = run_comb(ids, in, const_lanes(4, kFrames, float(m)),
                                   pitch, const_lanes(4, kFrames, g), 4);
      CAPTURE(m);
      CAPTURE(g);
      require_stable(r, 25.0);
    }
  }
}

TEST_CASE("comb: changing Model keeps the buffer and does not click louder than the signal") {
  const Ids ids;

  SUBCASE("buffer survives switch from Delay to Comb") {
    constexpr int kFrames = 512;
    LaneSignals model = const_lanes(1, kFrames, 0.0f);
    for (int i = 64; i < kFrames; ++i) model[0][size_t(i)] = 1.0f;
    const RigResult r = run_comb(ids, impulse_lanes(1, kFrames, 0, 1.0f), model,
                                 const_lanes(1, kFrames, note_for_hz(480.0)),
                                 const_lanes(1, kFrames, 0.7f), 1);
    CHECK(r.outlets[size_t(ids.out)][0][100] > 0.6f);
  }

  SUBCASE("Model switches on a continuous sine stay bounded in step size") {
    constexpr int kFrames = 2048;
    const LaneSignals in = sine_lanes(1, kFrames, 440.0, kSr, 0.5);
    LaneSignals model = const_lanes(1, kFrames, 0.0f);
    for (int i = 512; i < 1024; ++i) model[0][size_t(i)] = 1.0f;
    for (int i = 1024; i < 1536; ++i) model[0][size_t(i)] = 2.0f;
    for (int i = 1536; i < kFrames; ++i) model[0][size_t(i)] = 0.0f;
    const RigResult r = run_comb(ids, in, model, const_lanes(1, kFrames, 69.0f),
                                 const_lanes(1, kFrames, 0.6f), 1);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_finite_bounded(r, 1.5);
    for (size_t sw : {512u, 1024u, 1536u}) {
      const double jump = max_step(out, sw - 2, sw + 2);
      CAPTURE(sw);
      CAPTURE(jump);
      CHECK(jump <= 1.25);
    }
  }
}

TEST_CASE("comb: every Model change on a 0.5-amp sine stays within 1.5x steady step") {
  const Ids ids;
  constexpr int kSwitch = 48000;
  constexpr int kFrames = 96000;
  const LaneSignals in = sine_lanes(1, kFrames, 440.0, kSr, 0.5);
  const LaneSignals pitch = const_lanes(1, kFrames, 69.0f);
  for (float fb : {-0.995f, 0.5f, 0.995f}) {
    const LaneSignals fb_sig = const_lanes(1, kFrames, fb);
    for (int from = 0; from < 3; ++from) {
      for (int to = 0; to < 3; ++to) {
        if (from == to) continue;
        LaneSignals model = const_lanes(1, kFrames, float(from));
        for (int i = kSwitch; i < kFrames; ++i) model[0][size_t(i)] = float(to);
        const RigResult r = run_comb(ids, in, model, pitch, fb_sig, 1);
        const auto& out = r.outlets[size_t(ids.out)][0];
        const double before_step = max_step(out, size_t(kSwitch - 4096), size_t(kSwitch));
        const double after_step = max_step(out, size_t(kFrames - 4096), size_t(kFrames));
        double limit = 1.5 * std::max(before_step, after_step) + 0.5 / 240.0;
        if (to == 1 || to == 2) {
          constexpr int kRefFrames = 4800;
          LaneSignals faded_in(1, std::vector<float>(size_t(kRefFrames), 0.0f));
          for (int i = 0; i < kRefFrames; ++i) {
            const float ramp = i < 240 ? float(i + 1) / 240.0f : 1.0f;
            faded_in[0][size_t(i)] = in[0][size_t(kSwitch + 240 + i)] * ramp;
          }
          const RigResult r_ref = run_comb(ids, faded_in, const_lanes(1, kRefFrames, float(to)),
                                           const_lanes(1, kRefFrames, 69.0f),
                                           const_lanes(1, kRefFrames, fb), 1);
          const double ref_step =
              max_step(r_ref.outlets[size_t(ids.out)][0], 0, size_t(kRefFrames));
          if (ref_step > limit) limit = ref_step;
        }
        const double switch_step = max_step(out, size_t(kSwitch - 1), size_t(kSwitch + 2048));
        CAPTURE(fb);
        CAPTURE(from);
        CAPTURE(to);
        CAPTURE(before_step);
        CAPTURE(after_step);
        CAPTURE(switch_step);
        CHECK(switch_step <= limit);
      }
    }
  }
}

TEST_CASE("comb: Model changes at notes 100 and 127 including 2.5 ms reversal stay within 1.1x steady peak") {
  const Ids ids;
  constexpr int kBlk = 8;
  constexpr int kSwitch = 24000;
  constexpr int kSecond = kSwitch + 120;
  constexpr int kFrames = 48000;
  const LaneSignals signals[2] = {
      sine_lanes(1, kFrames, 440.0, kSr, 0.5),
      full_scale_lanes(1, kFrames, 8181),
  };
  for (int sig_idx = 0; sig_idx < 2; ++sig_idx) {
    const LaneSignals& in = signals[sig_idx];
    for (float note : {100.0f, 127.0f}) {
      const LaneSignals pitch = const_lanes(1, kFrames, note);
      for (float fb : {-0.995f, 0.5f, 0.995f}) {
        const LaneSignals fb_sig = const_lanes(1, kFrames, fb);
        double steady_peak[3] = {};
        for (int m = 0; m < 3; ++m) {
          const RigResult rs =
              run_comb(ids, in, const_lanes(1, kFrames, float(m)), pitch, fb_sig, 1, kBlk);
          steady_peak[m] = max_abs(rs.outlets[size_t(ids.out)][0], 0, size_t(kFrames));
        }
        for (int from = 0; from < 3; ++from) {
          for (int to = 0; to < 3; ++to) {
            if (from == to) continue;
            const double limit = 1.1 * std::max(steady_peak[from], steady_peak[to]);
            LaneSignals m_once = const_lanes(1, kFrames, float(from));
            for (int i = kSwitch; i < kFrames; ++i) m_once[0][size_t(i)] = float(to);
            const RigResult r1 = run_comb(ids, in, m_once, pitch, fb_sig, 1, kBlk);
            const double peak1 = max_abs(r1.outlets[size_t(ids.out)][0], size_t(kSwitch), size_t(kFrames));
            CAPTURE(sig_idx);
            CAPTURE(note);
            CAPTURE(fb);
            CAPTURE(from);
            CAPTURE(to);
            CAPTURE(peak1);
            CAPTURE(limit);
            CHECK(peak1 <= limit);

            LaneSignals m_back = m_once;
            for (int i = kSecond; i < kFrames; ++i) m_back[0][size_t(i)] = float(from);
            const RigResult r2 = run_comb(ids, in, m_back, pitch, fb_sig, 1, kBlk);
            const double peak2 = max_abs(r2.outlets[size_t(ids.out)][0], size_t(kSwitch), size_t(kFrames));
            CAPTURE(peak2);
            CHECK(peak2 <= limit);
          }
        }
      }
    }
  }
}

TEST_CASE("comb: max_silent_frames tracks largest current D rounded up plus 2") {
  const Ids ids;
  constexpr int kFrames = 64;
  ModuleRig rig = ModuleRig::of<Comb>(RigConfig{.lanes = 4, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, const_lanes(4, kFrames, 0.0f));
  rig.set_param(ids.model, const_lanes(4, kFrames, 1.0f));
  rig.set_param(ids.pitch, const_per_lane({81.0f, 57.0f, 69.0f, 93.0f}, kFrames));
  rig.set_param(ids.feedback, const_lanes(4, kFrames, 0.5f));
  rig.run(kFrames);
  const double d57 = double(kSr) / double(pmo::math::note_to_freq(57.0f));
  CHECK(rig.max_silent_frames() == int(std::ceil(d57)) + 2);

  rig.set_param(ids.pitch, const_per_lane({81.0f, 81.0f, 81.0f, 81.0f}, kFrames));
  rig.run(kFrames);
  const double d81 = double(kSr) / double(pmo::math::note_to_freq(81.0f));
  CHECK(rig.max_silent_frames() == int(std::ceil(d81)) + 2);
}

TEST_CASE("comb: audio-rate movement of Pitch and Feedback stays finite and bounded") {
  const Ids ids;
  constexpr int kFrames = 1024;
  const LaneSignals in = sine_lanes(1, kFrames, 330.0, kSr, 0.5);
  const LaneSignals pitch = sweep_lanes(1, kFrames, 45.0f, 93.0f);
  const LaneSignals fb = sweep_lanes(1, kFrames, -0.9f, 0.9f);
  for (int m : {0, 1, 2}) {
    const RigResult r = run_comb(ids, in, const_lanes(1, kFrames, float(m)), pitch, fb, 1);
    require_finite_bounded(r, 10.0);
  }
}

TEST_CASE("comb: bad samples on Inlet stay finite within 1e6 and recover after delay rings out") {
  const Ids ids;
  constexpr int kFrames = 4096;
  const float pitch = note_for_hz(480.0);
  for (int m : {0, 1, 2}) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      in[0][3584] = 1.0f;
      const RigResult r = run_comb(ids, in, const_lanes(1, kFrames, float(m)),
                                   const_lanes(1, kFrames, pitch),
                                   const_lanes(1, kFrames, 0.5f), 1);
      require_finite_bounded(r);
      const auto& out = r.outlets[size_t(ids.out)][0];
      CAPTURE(m);
      CHECK(std::fabs(double(out[3583])) < 1e-3);
      if (m == 0) {
        require_close_abs(out[3584 + 100], 1.0, 1e-3);
      } else if (m == 1) {
        const double s = std::sqrt(1.0 - 0.25);
        require_close_abs(out[3584], s, 1e-4);
        require_close_abs(out[3584 + 100], s * 0.5, 1e-3);
      } else {
        require_close_abs(out[3584], -0.5, 1e-4);
        require_close_abs(out[3584 + 100], 0.75, 1e-3);
      }
    }
  }
}

TEST_CASE("comb: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -1.0f, 1.0f, 5101);
    const LaneSignals pitch = random_lane_signals(lanes, kFrames, 36.0f, 96.0f, 5102);
    const LaneSignals fb = random_lane_signals(lanes, kFrames, -0.95f, 0.95f, 5103);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 3);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_comb<CombScalar>(ids, in, model, pitch, fb, lanes);
    const RigResult rv = run_comb<Comb>(ids, in, model, pitch, fb, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("comb: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(3, kFrames, -1.0f, 1.0f, 5201);
  const LaneSignals pitch = random_lane_signals(3, kFrames, 48.0f, 84.0f, 5202);
  const LaneSignals fb = random_lane_signals(3, kFrames, -0.9f, 0.9f, 5203);
  const LaneSignals model = const_per_lane({0, 1, 2}, kFrames);
  const RigResult r1 = run_comb(ids, in, model, pitch, fb, 3, 1);
  const RigResult r64 = run_comb(ids, in, model, pitch, fb, 3, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("comb: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Comb>();
}

TEST_CASE("comb: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Comb>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, full_scale_lanes(16, kFrames, 777));
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.pitch, const_lanes(16, kFrames, 69.0f));
  rig.set_param(ids.feedback, const_lanes(16, kFrames, 0.9f));
  check_bench_budget(rig, 1.0, "comb");
}
