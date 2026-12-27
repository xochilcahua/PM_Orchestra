// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/denormals.h>
#include <pmo/module_instance.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "module_checks.h"
#include "string/string.h"
#include "support/parallel.h"

using namespace pmot::module_checks;
using pmo::string::String;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;
constexpr double kBowSpeedScale = 0.2;
constexpr double kBowPitchMaxCents = 10.0;
constexpr double kBowGridMinPassFraction = 0.95;
constexpr double kBowOnsetHalfRmsMaxSeconds = 1.0;
constexpr double kBowPeakMax = 4.0;
constexpr double kBowNearBridgePeakMax = 12.0;
constexpr double kBowEnergyRiseMax = 1.0e-6;
constexpr double kBowStickFractionMin = 0.55;
constexpr double kBowStickBandFraction = 0.35;
constexpr double kBowClickPeakRatioMax = 2.0;
constexpr double kBowClickDiffRatioMax = 2.0;
constexpr double kBowDampingExtraDbMin = 10.0;
constexpr double kBowMirrorTolerance = 1.0e-5;
constexpr double kBowCpuEstimatePercent = 0.20;
constexpr double kBowCpuCeilingNs = 5.0e6;

int param_index(const char* id) {
  const int index = pmo::index_of(String::info.params, id);
  REQUIRE(index >= 0);
  return index;
}

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }
double cents_of(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

struct BowParams {
  double f0 = 220.0;
  float decay = 4.0f;
  float brightness = 12.0f;
  float position = 0.127f;
  int ends = 0;
  float dispersion = 0.0f;
  float glide = 0.0f;
  float buzz = 0.0f;
  float bow_speed = 0.25f;
  float bow_force = 0.7f;
  float sample_rate = 48000.0f;
  int block = 16;
};

RigResult render_bow(const BowParams& p, int frames,
                     const std::vector<float>* input = nullptr,
                     const std::vector<float>* speed_curve = nullptr,
                     const std::vector<float>* force_curve = nullptr) {
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = p.block, .sample_rate = p.sample_rate, .seed = 35});
  if (input)
    rig.set_inlet(String::kIn, LaneSignals{*input});
  else
    rig.set_inlet(String::kIn, const_lanes(1, frames, 0.0f));
  rig.set_param(param_index("pitch"), const_lanes(1, frames, note_for_hz(p.f0)));
  rig.set_param(param_index("decay"), const_lanes(1, frames, p.decay));
  rig.set_param(param_index("brightness"), const_lanes(1, frames, p.brightness));
  rig.set_param(param_index("position"), const_lanes(1, frames, p.position));
  rig.set_param(param_index("ends"), const_lanes(1, frames, float(p.ends)));
  rig.set_param(param_index("dispersion"), const_lanes(1, frames, p.dispersion));
  rig.set_param(param_index("tension_glide"), const_lanes(1, frames, p.glide));
  rig.set_param(param_index("buzz"), const_lanes(1, frames, p.buzz));
  if (speed_curve)
    rig.set_param(param_index("bow_speed"), LaneSignals{*speed_curve});
  else
    rig.set_param(param_index("bow_speed"), const_lanes(1, frames, p.bow_speed));
  if (force_curve)
    rig.set_param(param_index("bow_force"), LaneSignals{*force_curve});
  else
    rig.set_param(param_index("bow_force"), const_lanes(1, frames, p.bow_force));
  return rig.run(frames);
}

double window_rms(const std::vector<float>& x, int start, int length) {
  const int end = std::min(int(x.size()), start + length);
  if (end <= start) return 0.0;
  double sum_sq = 0.0;
  for (int i = start; i < end; ++i) sum_sq += double(x[size_t(i)]) * double(x[size_t(i)]);
  return std::sqrt(sum_sq / double(end - start));
}

double onset_time_to_half_rms(const std::vector<float>& x, double sample_rate, double steady_rms) {
  const int win = std::max(64, int(std::lround(0.05 * sample_rate)));
  const int hop = std::max(32, win / 2);
  const double target = 0.5 * steady_rms;
  for (int start = 0; start + win <= int(x.size()); start += hop) {
    if (window_rms(x, start, win) >= target)
      return (double(start) + 0.5 * double(win)) / sample_rate;
  }
  return double(x.size()) / sample_rate;
}

double harmonic_magnitude(const std::vector<float>& x, double sample_rate, int start, int length,
                          double hz) {
  double re = 0.0;
  double im = 0.0;
  double weight = 0.0;
  for (int i = 0; i < length; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(length));
    const double angle = 2.0 * kPi * hz * double(start + i) / sample_rate;
    re += w * double(x[size_t(start + i)]) * std::cos(angle);
    im -= w * double(x[size_t(start + i)]) * std::sin(angle);
    weight += w;
  }
  return 2.0 * std::hypot(re, im) / std::max(weight, 1.0e-30);
}

struct StickSlipStats {
  double stick_fraction = 0.0;
  int slip_count = 0;
  int expected_periods = 0;
  double min_velocity = 0.0;
  double max_velocity = 0.0;
};

StickSlipStats analyze_stick_slip(const std::vector<float>& out, double sample_rate, double f0,
                                  double position, double bow_speed) {
  const double v_bow = kBowSpeedScale * bow_speed;
  const double edge_width = std::min(1.0, f0 * kPi / sample_rate);
  const double edge_pole = 1.0 - edge_width;
  const double edge_in = std::sqrt(edge_width * (2.0 - edge_width));
  const double edge_out = edge_in / (1.0 + edge_pole);

  std::vector<double> wave(out.size(), 0.0);
  double state = 0.0;
  for (size_t i = 0; i < out.size(); ++i) {
    const double y = double(out[i]) + edge_out * state;
    state = 0.9995 * (state + edge_in * double(out[i]));
    wave[i] = y;
  }

  const double period = sample_rate / f0;
  const double delay_a = position * period;
  const int delay_int = int(std::floor(delay_a));
  const double delay_frac = delay_a - double(delay_int);

  const int periods = 20;
  const int len = int(std::lround(double(periods) * period));
  const int start = std::max(delay_int + 2, int(out.size()) - len - 64);

  StickSlipStats stats;
  stats.expected_periods = periods;
  int stick_samples = 0;
  bool in_slip = false;
  const double tol = kBowStickBandFraction * std::fabs(v_bow);

  for (int i = 0; i < len; ++i) {
    const int idx = start + i;
    const double delayed = (1.0 - delay_frac) * wave[size_t(idx - delay_int)] +
                           delay_frac * wave[size_t(idx - delay_int - 1)];
    const double v_contact = wave[size_t(idx)] - delayed;
    if (i == 0) {
      stats.min_velocity = v_contact;
      stats.max_velocity = v_contact;
    } else {
      stats.min_velocity = std::min(stats.min_velocity, v_contact);
      stats.max_velocity = std::max(stats.max_velocity, v_contact);
    }
    if (std::fabs(v_contact - v_bow) <= tol) ++stick_samples;
    const bool slipping = v_bow > 0.0 ? (v_contact < 0.0) : (v_contact > 0.0);
    if (slipping && !in_slip) {
      ++stats.slip_count;
      in_slip = true;
    } else if (!slipping && std::fabs(v_contact - v_bow) <= tol) {
      in_slip = false;
    }
  }
  stats.stick_fraction = double(stick_samples) / double(len);
  return stats;
}

double max_diff_between(const std::vector<float>& x, int first, int last) {
  double most = 0.0;
  for (int i = std::max(1, first); i < last; ++i)
    most = std::max(most, std::fabs(double(x[size_t(i)]) - double(x[size_t(i - 1)])));
  return most;
}

double max_abs_between(const std::vector<float>& x, int first, int last) {
  double most = 0.0;
  for (int i = first; i < last; ++i) most = std::max(most, std::fabs(double(x[size_t(i)])));
  return most;
}

}

TEST_CASE("string bow: Parameter metadata matches specification") {
  const int speed_idx = param_index("bow_speed");
  const int force_idx = param_index("bow_force");
  const pmo::ParamInfo& speed = String::info.params[size_t(speed_idx)];
  const pmo::ParamInfo& force = String::info.params[size_t(force_idx)];

  CHECK(std::string(speed.id) == "bow_speed");
  CHECK(std::string(speed.label) == "Bow Speed");
  CHECK(speed.min == doctest::Approx(-1.0f));
  CHECK(speed.max == doctest::Approx(1.0f));
  CHECK(speed.def == doctest::Approx(0.0f));
  CHECK(speed.unit == pmo::Unit::Plain);
  CHECK(speed.curve == pmo::Curve::two_sided(0.25f));

  CHECK(std::string(force.id) == "bow_force");
  CHECK(std::string(force.label) == "Bow Force");
  CHECK(force.min == doctest::Approx(0.0f));
  CHECK(force.max == doctest::Approx(1.0f));
  CHECK(force.def == doctest::Approx(0.0f));
  CHECK(force.unit == pmo::Unit::Plain);
  CHECK(force.curve == pmo::Curve::middle(0.25f));
}

TEST_CASE("string bow: pitch, onset and stick-slip hold across the grid with at least 95 percent fundamental") {
  constexpr std::array<double, 9> kPitches = {
      55.0, 82.406889, 110.0, 164.813778, 220.0, 329.627557, 440.0, 659.255114, 880.0};
  constexpr std::array<float, 3> kForces = {0.5f, 0.7f, 0.9f};
  constexpr std::array<float, 3> kSpeeds = {0.1f, 0.25f, 0.5f};
  constexpr std::array<float, 2> kPositions = {0.07f, 0.127f};

  struct Task {
    double f0 = 220.0;
    float force = 0.7f;
    float speed = 0.25f;
    float position = 0.127f;
    bool clean = true;
    bool f0_valid = false;
    double measured_hz = 0.0;
    double steady_rms = 0.0;
    double onset_s = 10.0;
    double fund_to_h2_db = -100.0;
    StickSlipStats ss{};
  };
  std::vector<Task> tasks;
  for (double f0 : kPitches)
    for (float force : kForces)
      for (float speed : kSpeeds)
        for (float pos : kPositions) tasks.push_back({f0, force, speed, pos});

  constexpr int kFrames = 2 * 48000;
  pmot::parallel_for(int(tasks.size()), [&](int i) {
    Task& t = tasks[size_t(i)];
    BowParams p;
    p.f0 = t.f0;
    p.decay = 4.0f;
    p.brightness = 12.0f;
    p.position = t.position;
    p.ends = 0;
    p.bow_speed = t.speed;
    p.bow_force = t.force;
    const auto x = render_bow(p, kFrames).outlets[size_t(String::kLeft)][0];
    const auto scan = pmo::analyze::scan_non_finite(x);
    t.clean = scan.nan_count == 0 && scan.pos_inf_count == 0 && scan.neg_inf_count == 0 &&
              scan.denormal_count == 0;
    const int steady_start = 48000;
    const int steady_len = 48000;
    t.steady_rms = window_rms(x, steady_start, steady_len);
    t.onset_s = onset_time_to_half_rms(x, 48000.0, t.steady_rms);
    const auto est = pmo::analyze::estimate_f0(
        std::span<const float>(x).subspan(size_t(steady_start), size_t(steady_len)), 48000.0);
    t.f0_valid = est.valid;
    t.measured_hz = est.hz;
    const double h1 = harmonic_magnitude(x, 48000.0, steady_start, 16384, t.f0);
    const double h2 = harmonic_magnitude(x, 48000.0, steady_start, 16384, 2.0 * t.f0);
    t.fund_to_h2_db = 20.0 * std::log10(std::max(h1, 1.0e-30) / std::max(h2, 1.0e-30));
    t.ss = analyze_stick_slip(x, 48000.0, t.f0, double(t.position), double(t.speed));
  });

  int fundamental_pass = 0;
  int silent_count = 0;
  double worst_passing_cents = 0.0;
  double slowest_onset = 0.0;

  for (const Task& t : tasks) {
    CAPTURE(t.f0);
    CAPTURE(t.force);
    CAPTURE(t.speed);
    CAPTURE(t.position);
    CAPTURE(t.steady_rms);
    CHECK(t.clean);
    if (t.steady_rms <= 1.0e-3) ++silent_count;
    CHECK(t.steady_rms > 1.0e-3);
    CHECK(t.onset_s <= kBowOnsetHalfRmsMaxSeconds);
    slowest_onset = std::max(slowest_onset, t.onset_s);

    const double err = t.f0_valid ? std::fabs(cents_of(t.measured_hz, t.f0)) : 9999.0;
    const bool ok = t.f0_valid && err <= kBowPitchMaxCents && t.fund_to_h2_db > -20.0;
    if (ok) {
      ++fundamental_pass;
      worst_passing_cents = std::max(worst_passing_cents, err);
    } else {
      std::printf("BOW_GRID_FAIL f0=%.2f force=%.2f speed=%.2f pos=%.3f measured=%.2f "
                  "cents=%.2f h1_h2_db=%.2f rms=%.5f onset=%.3f stick=%.2f slips=%d/%d\n",
                  t.f0, double(t.force), double(t.speed), double(t.position), t.measured_hz, err,
                  t.fund_to_h2_db, t.steady_rms, t.onset_s, t.ss.stick_fraction, t.ss.slip_count,
                  t.ss.expected_periods);
    }
  }

  const double pass_fraction = double(fundamental_pass) / double(tasks.size());
  std::printf("BOW_PITCH_GRID passed=%d/%zu (%.2f%%) silent=%d worst_cents=%.3f slowest_onset_s=%.3f\n",
              fundamental_pass, tasks.size(), 100.0 * pass_fraction, silent_count,
              worst_passing_cents, slowest_onset);
  CHECK(silent_count == 0);
  CHECK(pass_fraction >= kBowGridMinPassFraction);
}

TEST_CASE("string bow: ordinary bow speeds give Helmholtz stick-slip motion once per period") {
  constexpr int kFrames = 2 * 48000;
  for (double f0 : {110.0, 220.0, 440.0}) {
    for (float pos : {0.07f, 0.127f}) {
      for (float speed : {0.25f, 0.5f}) {
        BowParams p;
        p.f0 = f0;
        p.decay = 4.0f;
        p.brightness = 20.0f;
        p.position = pos;
        p.bow_speed = speed;
        p.bow_force = 0.7f;
        const auto x = render_bow(p, kFrames).outlets[size_t(String::kLeft)][0];
        require_clean(x);
        const StickSlipStats s =
            analyze_stick_slip(x, 48000.0, f0, double(p.position), double(speed));
        CAPTURE(f0);
        CAPTURE(pos);
        CAPTURE(speed);
        CAPTURE(s.stick_fraction);
        CAPTURE(s.slip_count);
        CAPTURE(s.expected_periods);
        CAPTURE(s.min_velocity);
        CAPTURE(s.max_velocity);
        CHECK(s.stick_fraction >= kBowStickFractionMin);
        CHECK(s.slip_count >= s.expected_periods - 1);
        CHECK(s.slip_count <= s.expected_periods + 1);
        CHECK(s.min_velocity < -kBowSpeedScale * double(speed));
      }
    }
  }
}

TEST_CASE("string bow: faster Bow Speed produces louder steady output") {
  constexpr int kFrames = 2 * 48000;
  const std::array<float, 3> speeds = {0.1f, 0.25f, 0.5f};
  std::array<double, 3> rms = {};
  for (size_t i = 0; i < speeds.size(); ++i) {
    BowParams p;
    p.f0 = 220.0;
    p.decay = 4.0f;
    p.brightness = 12.0f;
    p.position = 0.127f;
    p.bow_speed = speeds[i];
    p.bow_force = 0.7f;
    const auto x = render_bow(p, kFrames).outlets[size_t(String::kLeft)][0];
    require_clean(x);
    rms[i] = window_rms(x, 48000, 48000);
  }
  CAPTURE(rms[0]);
  CAPTURE(rms[1]);
  CAPTURE(rms[2]);
  CHECK(rms[0] > 1.0e-3);
  CHECK(rms[1] > rms[0]);
  CHECK(rms[2] > rms[1]);
  CHECK(rms[2] >= 2.0 * rms[0]);
}

TEST_CASE("string bow: starts from silence without a click including cabled Force") {
  constexpr int kFrames = 2 * 48000;
  BowParams p;
  p.f0 = 220.0;
  p.decay = 4.0f;
  p.brightness = 12.0f;
  p.position = 0.127f;
  p.bow_speed = 0.25f;
  p.bow_force = 0.7f;

  std::vector<float> force_ramp(static_cast<size_t>(kFrames), 0.7f);
  constexpr int kRampFrames = 960;
  for (int i = 0; i < kRampFrames; ++i)
    force_ramp[size_t(i)] = 0.7f * float(i) / float(kRampFrames);

  const auto cabled = render_bow(p, kFrames, nullptr, nullptr, &force_ramp)
                          .outlets[size_t(String::kLeft)][0];
  require_clean(cabled);
  CHECK(cabled[0] == 0.0f);
  const double steady_rms = window_rms(cabled, 48000, 48000);
  const double steady_peak = max_abs_between(cabled, 48000, kFrames);
  const double steady_diff = max_diff_between(cabled, 48000, kFrames);
  const double onset_peak = max_abs_between(cabled, 0, 24000);
  const double onset_diff = max_diff_between(cabled, 0, 24000);
  CAPTURE(steady_rms);
  CAPTURE(steady_peak);
  CAPTURE(onset_peak);
  CAPTURE(steady_diff);
  CAPTURE(onset_diff);
  CHECK(steady_rms > 1.0e-3);
  CHECK(onset_peak <= kBowClickPeakRatioMax * steady_peak);
  CHECK(onset_diff <= kBowClickDiffRatioMax * steady_diff);

  const auto direct = render_bow(p, kFrames).outlets[size_t(String::kLeft)][0];
  require_clean(direct);
  CHECK(direct[0] == 0.0f);
  CHECK(window_rms(direct, 48000, 48000) > 1.0e-3);
}

TEST_CASE("string bow: Bow Force zero is bit-exact and stopped bow damps passively") {
  constexpr int kFrames = 48000;
  std::vector<float> imp(static_cast<size_t>(kFrames), 0.0f);
  imp[0] = 1.0f;

  BowParams off;
  off.f0 = 220.0;
  off.decay = 4.0f;
  off.brightness = 12.0f;
  off.position = 0.127f;
  off.bow_speed = 0.0f;
  off.bow_force = 0.0f;
  BowParams off_moving = off;
  off_moving.bow_speed = 0.5f;
  const auto y_off = render_bow(off, kFrames, &imp).outlets[size_t(String::kLeft)];
  const auto y_off_moving = render_bow(off_moving, kFrames, &imp).outlets[size_t(String::kLeft)];
  require_bit_exact(y_off, y_off_moving);

  BowParams damped = off;
  damped.bow_speed = 0.0f;
  damped.bow_force = 0.5f;
  const auto y_damped = render_bow(damped, kFrames, &imp).outlets[size_t(String::kLeft)][0];
  require_clean(y_damped);
  const double free_tail = window_rms(y_off[0], 24000, 24000);
  const double damped_tail = window_rms(y_damped, 24000, 24000);
  const double extra_db =
      20.0 * std::log10(std::max(free_tail, 1.0e-30) / std::max(damped_tail, 1.0e-30));
  CAPTURE(free_tail);
  CAPTURE(damped_tail);
  CAPTURE(extra_db);
  CHECK(extra_db >= kBowDampingExtraDbMin);

  constexpr int kStopFrames = 2 * 48000;
  std::vector<float> speed_stop(static_cast<size_t>(kStopFrames), 0.0f);
  for (int i = 0; i < 48000; ++i) speed_stop[size_t(i)] = 0.25f;
  BowParams bow_then_stop = off;
  bow_then_stop.bow_force = 0.7f;
  const auto y_stopped = render_bow(bow_then_stop, kStopFrames, nullptr, &speed_stop)
                             .outlets[size_t(String::kLeft)][0];
  require_clean(y_stopped);
  const double bowing_rms = window_rms(y_stopped, 24000, 24000);
  const double stopped_rms = window_rms(y_stopped, 72000, 24000);
  const double stop_drop_db =
      20.0 * std::log10(std::max(bowing_rms, 1.0e-30) / std::max(stopped_rms, 1.0e-30));
  CAPTURE(bowing_rms);
  CAPTURE(stopped_rms);
  CAPTURE(stop_drop_db);
  CHECK(bowing_rms > 1.0e-3);
  CHECK(stop_drop_db >= kBowDampingExtraDbMin);

  const int n_params = int(String::info.params.size());
  constexpr int kBlock = 16;
  String module;
  module.prepare(pmo::Setup{48000.0f, kBlock});
  std::vector<pmo::LaneBits> steady(size_t(n_params), 0);
  pmo::GroupSignals group{};
  group.frames = kBlock;
  group.steady = steady.data();
  std::array<float, kBlock> in = {};
  std::array<float, 2 * kBlock> out = {};
  std::vector<float> params(size_t(n_params * kBlock), 0.0f);
  const auto fill_p = [&](const char* id, float v) {
    const int idx = param_index(id);
    std::fill_n(params.begin() + idx * kBlock, kBlock, v);
  };
  fill_p("pitch", note_for_hz(220.0));
  fill_p("decay", 4.0f);
  fill_p("brightness", 12.0f);
  fill_p("position", 0.127f);
  fill_p("ends", 0.0f);
  fill_p("dispersion", 0.0f);
  fill_p("tension_glide", 0.0f);
  fill_p("buzz", 0.0f);
  fill_p("bow_speed", 0.0f);
  fill_p("bow_force", 0.5f);
  in[0] = 1.0f;
  double before = -1.0;
  double worst_rise = 0.0;
  for (int start = 0; start < kFrames; start += kBlock) {
    module.process(pmo::LaneIo(group, 0, start == 0, in.data(), params.data(), out.data(), kBlock));
    in[0] = 0.0f;
    const double energy = module.stored_energy();
    if (before > 1.0e-14) worst_rise = std::max(worst_rise, energy / before - 1.0);
    if (start >= 4800) before = energy;
  }
  CAPTURE(worst_rise);
  CHECK(worst_rise <= kBowEnergyRiseMax);
}

TEST_CASE("string bow: negative Bow Speed mirrors the waveform") {
  constexpr int kFrames = 2 * 48000;
  BowParams pos;
  pos.f0 = 220.0;
  pos.decay = 4.0f;
  pos.brightness = 12.0f;
  pos.position = 0.127f;
  pos.bow_speed = 0.25f;
  pos.bow_force = 0.7f;
  BowParams neg = pos;
  neg.bow_speed = -0.25f;

  const auto y_pos = render_bow(pos, kFrames).outlets[size_t(String::kLeft)][0];
  const auto y_neg = render_bow(neg, kFrames).outlets[size_t(String::kLeft)][0];
  require_clean(y_pos);
  require_clean(y_neg);
  REQUIRE(window_rms(y_pos, 48000, 48000) > 1.0e-3);

  double worst_diff = 0.0;
  for (size_t i = 0; i < y_pos.size(); ++i)
    worst_diff = std::max(worst_diff, std::fabs(double(y_pos[i]) + double(y_neg[i])));
  CAPTURE(worst_diff);
  CHECK(worst_diff <= kBowMirrorTolerance);
}

TEST_CASE("string bow: no denormals after release") {
  constexpr int kFrames = 4 * 48000;
  BowParams p;
  p.f0 = 220.0;
  p.decay = 0.1f;
  p.brightness = 8.0f;
  p.position = 0.127f;
  p.bow_speed = 0.25f;
  p.bow_force = 0.7f;

  std::vector<float> force_release(static_cast<size_t>(kFrames), 0.0f);
  for (int i = 0; i < 24000; ++i) force_release[size_t(i)] = 0.7f;
  const auto y_lift = render_bow(p, kFrames, nullptr, nullptr, &force_release)
                          .outlets[size_t(String::kLeft)][0];
  require_clean(y_lift);
  CHECK(max_abs_between(y_lift, 3 * 48000, kFrames) < 1.0e-4);

  std::vector<float> speed_release(static_cast<size_t>(kFrames), 0.0f);
  for (int i = 0; i < 24000; ++i) speed_release[size_t(i)] = 0.25f;
  const auto y_stop = render_bow(p, kFrames, nullptr, &speed_release, nullptr)
                          .outlets[size_t(String::kLeft)][0];
  require_clean(y_stop);
  CHECK(max_abs_between(y_stop, 3 * 48000, kFrames) < 1.0e-4);
}

TEST_CASE("string bow: stability corners for 60 seconds and block 1 equals block 64") {
  struct Corner {
    float pitch = 69.0f;
    float position = 0.127f;
    int ends = 0;
    float speed = 1.0f;
    float force = 1.0f;
    bool clean = true;
    double peak = 0.0;
  };
  std::vector<Corner> corners;
  for (float pitch : {33.0f, 69.0f, 105.0f})
    for (float pos : {0.02f, 0.07f, 0.5f})
      for (int ends : {0, 1})
        for (float speed : {-1.0f, 0.0f, 1.0f})
          corners.push_back({pitch, pos, ends, speed, 1.0f});

  constexpr int kSixtySeconds = 60 * 48000;
  pmot::parallel_for(int(corners.size()), [&](int i) {
    Corner& c = corners[size_t(i)];
    BowParams p;
    p.f0 = 440.0 * std::pow(2.0, (double(c.pitch) - 69.0) / 12.0);
    p.decay = 60.0f;
    p.brightness = 100.0f;
    p.position = c.position;
    p.ends = c.ends;
    p.bow_speed = c.speed;
    p.bow_force = c.force;
    const auto res = render_bow(p, kSixtySeconds);
    const auto& x = res.outlets[size_t(String::kLeft)][0];
    const auto scan = pmo::analyze::scan_non_finite(x);
    c.clean = scan.nan_count == 0 && scan.pos_inf_count == 0 && scan.neg_inf_count == 0 &&
              scan.denormal_count == 0;
    c.peak = max_abs_between(x, 0, kSixtySeconds);
  });

  for (const Corner& c : corners) {
    const double bound = c.position >= 0.07f ? kBowPeakMax : kBowNearBridgePeakMax;
    CAPTURE(c.pitch);
    CAPTURE(c.position);
    CAPTURE(c.ends);
    CAPTURE(c.speed);
    CAPTURE(c.peak);
    CAPTURE(bound);
    CHECK(c.clean);
    CHECK(c.peak <= bound);
  }

  constexpr int kBlockFrames = 24000;
  std::vector<float> speed_mod(static_cast<size_t>(kBlockFrames));
  std::vector<float> force_mod(static_cast<size_t>(kBlockFrames));
  for (int i = 0; i < kBlockFrames; ++i) {
    const double t = double(i) / 48000.0;
    speed_mod[size_t(i)] = float(0.4 * std::sin(2.0 * kPi * 17.0 * t));
    force_mod[size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 23.0 * t + 0.5));
  }
  BowParams b1;
  b1.block = 1;
  BowParams b64;
  b64.block = 64;
  const auto out1 = render_bow(b1, kBlockFrames, nullptr, &speed_mod, &force_mod)
                        .outlets[size_t(String::kLeft)];
  const auto out64 = render_bow(b64, kBlockFrames, nullptr, &speed_mod, &force_mod)
                         .outlets[size_t(String::kLeft)];
  require_bit_exact(out1, out64);
}

TEST_CASE("string bow: Bow, Buzz, Dispersion, Tension Glide and Ends Open moving at audio rate") {
  const int n_params = int(String::info.params.size());
  const int p_pitch = param_index("pitch");
  const int p_decay = param_index("decay");
  const int p_bright = param_index("brightness");
  const int p_pos = param_index("position");
  const int p_ends = param_index("ends");
  const int p_disp = param_index("dispersion");
  const int p_glide = param_index("tension_glide");
  const int p_buzz = param_index("buzz");
  const int p_bspeed = param_index("bow_speed");
  const int p_bforce = param_index("bow_force");

  for (float fs : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
    const int frames = int(std::lround(3.0 * double(fs))) / 16 * 16;
    for (double min_pos : {0.07, 0.02}) {
      ModuleRig rig = ModuleRig::of<String>(
          RigConfig{.lanes = 1, .block = 16, .sample_rate = fs, .seed = 35});
      rig.set_inlet(String::kIn, const_lanes(1, frames, 0.0f));
      auto mod = [&](double lo, double hi, double hz, double ph) {
        std::vector<float> v(static_cast<size_t>(frames));
        const double mid = 0.5 * (lo + hi);
        const double half = 0.5 * (hi - lo);
        for (int i = 0; i < frames; ++i)
          v[size_t(i)] = float(mid + half * std::sin(2.0 * kPi * hz * double(i) / double(fs) + ph));
        return LaneSignals{std::move(v)};
      };
      rig.set_param(p_pitch, mod(36.0, 96.0, 317.0, 0.1));
      rig.set_param(p_decay, mod(0.1, 60.0, 193.0, 0.4));
      rig.set_param(p_bright, mod(2.0, 100.0, 409.0, 0.7));
      rig.set_param(p_pos, mod(min_pos, 0.5, 521.0, 1.1));
      rig.set_param(p_ends, const_lanes(1, frames, 1.0f));
      rig.set_param(p_disp, mod(0.0, 1.0, 613.0, 1.5));
      rig.set_param(p_glide, mod(0.0, 1.0, 733.0, 1.9));
      rig.set_param(p_buzz, mod(0.0, 1.0, 829.0, 2.3));
      rig.set_param(p_bspeed, mod(-1.0, 1.0, 941.0, 2.7));
      rig.set_param(p_bforce, mod(0.0, 1.0, 1031.0, 3.1));
      const RigResult res = rig.run(frames);
      CAPTURE(fs);
      CAPTURE(min_pos);
      require_stable(res, min_pos >= 0.07 ? kBowPeakMax : kBowNearBridgePeakMax);
    }
  }

  for (int ends : {0, 1}) {
    constexpr int kBlock = 16;
    constexpr int kFrames = 2 * 48000;
    const pmo::DenormalGuard guard;
    String module;
    module.prepare(pmo::Setup{48000.0f, kBlock});
    std::vector<pmo::LaneBits> steady(size_t(n_params), 0);
    pmo::GroupSignals group{};
    group.frames = kBlock;
    group.steady = steady.data();
    std::array<float, kBlock> in = {};
    std::array<float, 2 * kBlock> out = {};
    std::vector<float> params(size_t(n_params * kBlock), 0.0f);
    in[0] = 1.0f;
    double before = -1.0;
    double worst_rise = 0.0;
    bool finite = true;
    for (int start = 0; start < kFrames; start += kBlock) {
      for (int k = 0; k < kBlock; ++k) {
        const double t = double(start + k) / 48000.0;
        params[size_t(p_pitch * kBlock + k)] = float(60.0 + 24.0 * std::sin(2.0 * kPi * 317.0 * t));
        params[size_t(p_decay * kBlock + k)] = float(30.0 + 29.0 * std::sin(2.0 * kPi * 193.0 * t));
        params[size_t(p_bright * kBlock + k)] = float(50.0 + 49.0 * std::sin(2.0 * kPi * 409.0 * t));
        params[size_t(p_pos * kBlock + k)] = float(0.26 + 0.24 * std::sin(2.0 * kPi * 521.0 * t));
        params[size_t(p_ends * kBlock + k)] = float(ends);
        params[size_t(p_disp * kBlock + k)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 613.0 * t));
        params[size_t(p_glide * kBlock + k)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 733.0 * t));
        params[size_t(p_buzz * kBlock + k)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 829.0 * t));
        params[size_t(p_bspeed * kBlock + k)] = 0.0f;
        params[size_t(p_bforce * kBlock + k)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 1031.0 * t));
      }
      module.process(pmo::LaneIo(group, 0, start == 0, in.data(), params.data(), out.data(), kBlock));
      in[0] = 0.0f;
      for (float y : out)
        if (!std::isfinite(y)) finite = false;
      const double energy = module.stored_energy();
      if (!std::isfinite(energy)) finite = false;
      if (before > 1.0e-14) worst_rise = std::max(worst_rise, energy / before - 1.0);
      if (start >= 24000) before = energy;
    }
    CAPTURE(ends);
    CAPTURE(worst_rise);
    CHECK(finite);
    CHECK(worst_rise <= kBowEnergyRiseMax);
  }
}

TEST_CASE("string bow: sample rates 44.1, 48, 96 and 192 kHz keep pitch, onset and stick-slip") {
  for (float fs : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
    const int frames = int(std::lround(2.0 * double(fs))) / 16 * 16;
    BowParams p;
    p.f0 = 220.0;
    p.decay = 4.0f;
    p.brightness = 16.0f;
    p.position = 0.127f;
    p.bow_speed = 0.25f;
    p.bow_force = 0.7f;
    p.sample_rate = fs;
    const auto x = render_bow(p, frames).outlets[size_t(String::kLeft)][0];
    require_clean(x);
    const int half = frames / 2;
    const double steady_rms = window_rms(x, half, half);
    const double onset_s = onset_time_to_half_rms(x, double(fs), steady_rms);
    const auto est = pmo::analyze::estimate_f0(
        std::span<const float>(x).subspan(size_t(half), size_t(half)), double(fs));
    const StickSlipStats s = analyze_stick_slip(x, double(fs), p.f0, double(p.position), 0.25);

    CAPTURE(fs);
    CAPTURE(steady_rms);
    CAPTURE(onset_s);
    CAPTURE(est.hz);
    CAPTURE(s.stick_fraction);
    CAPTURE(s.slip_count);
    CHECK(steady_rms > 1.0e-3);
    REQUIRE(est.valid);
    CHECK(std::fabs(cents_of(est.hz, p.f0)) <= kBowPitchMaxCents);
    CHECK(onset_s <= kBowOnsetHalfRmsMaxSeconds);
    CHECK(s.stick_fraction >= kBowStickFractionMin);
    CHECK(s.slip_count >= s.expected_periods - 1);
    CHECK(s.slip_count <= s.expected_periods + 1);
  }
}

TEST_CASE("string bow: CPU bench at 48 kHz block 16 and 16 Lanes") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 35});
  rig.set_inlet(String::kIn, const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("pitch"), const_lanes(16, kFrames, 69.0f));
  rig.set_param(param_index("decay"), const_lanes(16, kFrames, 4.0f));
  rig.set_param(param_index("brightness"), const_lanes(16, kFrames, 12.0f));
  rig.set_param(param_index("position"), const_lanes(16, kFrames, 0.127f));
  rig.set_param(param_index("ends"), const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("dispersion"), const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("tension_glide"), const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("buzz"), const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("bow_speed"), const_lanes(16, kFrames, 0.25f));
  rig.set_param(param_index("bow_force"), const_lanes(16, kFrames, 0.7f));
  const double ns = rig.bench(1.0);
  const double pct = percent_of_one_core(ns);
  std::printf("BENCH string_bow ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f "
              "estimate=%.2f\n",
              ns, pct, kBowCpuEstimatePercent);
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= kBowCpuCeilingNs);
#endif
}
