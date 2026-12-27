// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/module_instance.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "string/passive_delay.h"
#include "string/string.h"

using pmo::string::PassiveDelay;
using pmo::string::String;

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;
constexpr double kFs = 48000.0;
constexpr int kRate = 48000;
constexpr int kParamCount = int(String::info.params.size());

class HighPass4k {
 public:
  HighPass4k(double sample_rate, double cutoff_hz) {
    const double k = std::tan(kPi * cutoff_hz / sample_rate);
    const double k2 = k * k;
    for (size_t s = 0; s < kSections; ++s) {
      const double inv_q = 2.0 * std::sin(kPi * double(2 * s + 1) / double(4 * kSections));
      const double norm = 1.0 / (1.0 + inv_q * k + k2);
      Section& sec = sections_[s];
      sec.b0 = norm;
      sec.b1 = -2.0 * norm;
      sec.b2 = norm;
      sec.a1 = 2.0 * (k2 - 1.0) * norm;
      sec.a2 = (1.0 - inv_q * k + k2) * norm;
    }
  }

  double process(double x) {
    double v = x;
    for (Section& s : sections_) {
      const double y = s.b0 * v + s.z1;
      s.z1 = s.b1 * v - s.a1 * y + s.z2;
      s.z2 = s.b2 * v - s.a2 * y;
      v = y;
    }
    return v;
  }

 private:
  static constexpr size_t kSections = 4;
  struct Section {
    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;
    double z1 = 0.0;
    double z2 = 0.0;
  };
  std::array<Section, kSections> sections_{};
};

struct DirectString {
  String module;
  pmo::Rng rngs[pmo::kLanes];
  pmo::Transport transport{};
  bool connected[1] = {true};
  pmo::LaneBits steady[kParamCount] = {};
  float in[pmo::kMaxFrames] = {};
  float param[kParamCount][pmo::kMaxFrames] = {};
  float out[2][pmo::kMaxFrames] = {};
  bool fresh = true;

  void prepare(float sample_rate = 48000.0f) {
    module.prepare(pmo::Setup{sample_rate, 1});
    module.reset();
    fresh = true;
  }

  float tick(float input, const std::array<float, kParamCount>& values) {
    in[0] = input;
    for (int p = 0; p < kParamCount; ++p) param[p][0] = values[size_t(p)];
    pmo::GroupSignals signals{};
    signals.frames = 1;
    signals.connected = connected;
    signals.steady = steady;
    signals.rngs = rngs;
    signals.transport = &transport;
    pmo::LaneIo io(signals, 0, fresh, in, &param[0][0], &out[0][0], pmo::kMaxFrames);
    fresh = false;
    module.process(io);
    return out[size_t(String::kLeft)][0];
  }
};

std::vector<float> hann_burst(int frames, double peak = 0.73) {
  const int length = int(std::lround(0.002 * kFs));
  std::vector<float> x(size_t(frames), 0.0f);
  for (int i = 0; i < length && i < frames; ++i)
    x[size_t(i)] = float(peak * 0.5 * (1.0 - std::cos(2.0 * kPi * double(i) / double(length - 1))));
  return x;
}

struct Metrics {
  double worst_peak_db = -300.0;
  double min_ratio = 1.0;
  bool finite = true;
};

enum class ModKind { Still, Vibrato, Position };
enum class ExcKind { Hann, Impulse };

Metrics measure_case(double note, double brightness, ModKind kind, ExcKind exc) {
  constexpr int kStart = kRate / 2;
  constexpr int kMeasure = 6 * kRate;
  constexpr int kFrames = kStart + kMeasure;
  constexpr int kWindow = kRate / 20;

  const pmo::DenormalGuard guard;
  DirectString ds;
  ds.prepare(float(kFs));
  std::vector<float> burst;
  if (exc == ExcKind::Hann) {
    burst = hann_burst(kFrames);
  } else {
    burst.assign(size_t(kFrames), 0.0f);
    burst[0] = 1.0f;
  }
  HighPass4k hp(kFs, 4000.0);

  Metrics m;
  double win_sum_sq = 0.0;
  double win_hp_peak = 0.0;
  int win_count = 0;

  for (int i = 0; i < kFrames; ++i) {
    const double t = double(i) / kFs;
    double pitch = note;
    double pos = 0.2;
    if (kind == ModKind::Vibrato)
      pitch = note + 0.5 * std::sin(2.0 * kPi * 5.5 * t);
    else if (kind == ModKind::Position)
      pos = 0.25 + 0.15 * std::sin(2.0 * kPi * 1.0 * t);

    const std::array<float, kParamCount> params = {
        float(pitch), 8.0f, float(brightness), float(pos), 0.0f, 0.0f, 0.0f};
    const float y = ds.tick(burst[size_t(i)], params);
    if (!std::isfinite(y)) {
      m.finite = false;
      return m;
    }
    const double yd = double(y);
    const double yh = hp.process(yd);
    if (i >= kStart) {
      m.min_ratio = std::min(m.min_ratio, ds.module.min_read_ratio());
      win_sum_sq += yd * yd;
      win_hp_peak = std::max(win_hp_peak, std::fabs(yh));
      if (++win_count == kWindow) {
        const double rms = std::sqrt(win_sum_sq / double(kWindow));
        const double db = 20.0 * std::log10(std::max(win_hp_peak, 1.0e-30) / std::max(rms, 1.0e-30));
        m.worst_peak_db = std::max(m.worst_peak_db, db);
        win_sum_sq = 0.0;
        win_hp_peak = 0.0;
        win_count = 0;
      }
    }
  }
  return m;
}

double base_limit_db(double brightness, ModKind kind) {
  if (kind == ModKind::Position) return brightness <= 30.0 ? -65.0 : -56.0;
  if (brightness <= 8.0) return -80.0;
  if (brightness <= 30.0) return -75.0;
  return -68.0;
}

}

TEST_CASE("string ticks: vibrato and position sweeps keep peak above 4 kHz low and cut no sample") {
  for (ExcKind exc : {ExcKind::Hann, ExcKind::Impulse}) {
    for (double note : {28.0, 40.0, 57.0}) {
      for (double brightness : {8.0, 30.0, 100.0}) {
        const Metrics still = measure_case(note, brightness, ModKind::Still, exc);
        REQUIRE(still.finite);
        for (ModKind kind : {ModKind::Vibrato, ModKind::Position}) {
          const double allowed = std::max(base_limit_db(brightness, kind), still.worst_peak_db + 6.0);
          const Metrics m = measure_case(note, brightness, kind, exc);
          CAPTURE(exc == ExcKind::Hann ? "hann" : "impulse");
          CAPTURE(note);
          CAPTURE(brightness);
          CAPTURE(kind == ModKind::Vibrato ? "vibrato" : "position");
          CAPTURE(still.worst_peak_db);
          CAPTURE(m.worst_peak_db);
          CAPTURE(allowed);
          CAPTURE(m.min_ratio);
          CHECK(m.finite);
          CHECK(m.worst_peak_db <= allowed);
          CHECK(m.min_ratio == 1.0);
        }
      }
    }
  }
}

TEST_CASE("string ticks: a still string never trims over a full decay") {
  const pmo::DenormalGuard guard;
  constexpr int kWindow = 2048;
  constexpr int kMinChecked = kRate / 4;
  constexpr double kFloor = 1.0e-12;
  for (double hz : {55.0, 110.0, 220.0, 440.0, 880.0, 1760.0}) {
    const float note = float(69.0 + 12.0 * std::log2(hz / 440.0));
    for (float decay : {0.5f, 8.0f}) {
      for (float brightness : {8.0f, 100.0f}) {
        const int frames = int(std::ceil(double(decay) * kFs));
        DirectString ds;
        ds.prepare(float(kFs));
        const std::vector<float> burst = hann_burst(frames);
        const std::array<float, kParamCount> params = {
            note, decay, brightness, 0.25f, 0.0f, 0.0f, 0.0f};
        int cuts = 0;
        int checked = 0;
        int last_above = -kWindow - 1;
        double min_ratio = 1.0;
        double below_peak = 0.0;
        for (int i = 0; i < frames; ++i) {
          const float y = ds.tick(burst[size_t(i)], params);
          REQUIRE(std::isfinite(y));
          const double mag = std::fabs(double(y));
          if (mag > kFloor) last_above = i;
          if (i - last_above < kWindow) {
            ++checked;
            const double r = ds.module.min_read_ratio();
            if (r != 1.0) {
              ++cuts;
              min_ratio = std::min(min_ratio, r);
            }
          } else {
            below_peak = std::max(below_peak, mag);
          }
        }
        CAPTURE(hz);
        CAPTURE(decay);
        CAPTURE(brightness);
        CAPTURE(checked);
        CAPTURE(min_ratio);
        CAPTURE(below_peak);
        CHECK(checked >= kMinChecked);
        CHECK(cuts == 0);
        CHECK(below_peak <= kFloor);
      }
    }
  }
}

TEST_CASE("string ticks: a loud past cannot pay for a quiet burst five seconds later") {
  const pmo::DenormalGuard guard;
  constexpr int kWait = 5 * kRate;
  constexpr int kTail = kRate / 2;
  constexpr int kTotal = kWait + kTail;
  const std::vector<float> burst_len = hann_burst(int(std::lround(0.002 * kFs)), 1.0);

  auto run_string_case = [&](float first_peak) {
    DirectString ds;
    ds.prepare(float(kFs));
    double tail_peak = 0.0;
    double tail_sum_sq = 0.0;
    for (int i = 0; i < kTotal; ++i) {
      const double t = double(i) / kFs;
      float x = 0.0f;
      if (i < int(burst_len.size())) x = first_peak * burst_len[size_t(i)];
      if (i >= kWait && i < kWait + int(burst_len.size()))
        x = 0.001f * burst_len[size_t(i - kWait)];
      const float pitch = float(57.0 + 2.0 * std::sin(2.0 * kPi * 317.0 * t));
      const float pos = float(0.25 + 0.1 * std::sin(2.0 * kPi * 409.0 * t));
      const std::array<float, kParamCount> params = {pitch, 0.2f, 100.0f, pos, 0.0f, 0.0f, 0.0f};
      const float y = ds.tick(x, params);
      REQUIRE(std::isfinite(y));
      if (i >= kWait) {
        tail_peak = std::max(tail_peak, std::fabs(double(y)));
        tail_sum_sq += double(y) * double(y);
      }
    }
    return std::array<double, 2>{tail_peak, std::sqrt(tail_sum_sq / double(kTail))};
  };

  const auto quiet_only = run_string_case(0.0f);
  const auto loud_past = run_string_case(1000.0f);
  CAPTURE(quiet_only[0]);
  CAPTURE(loud_past[0]);
  CAPTURE(quiet_only[1]);
  CAPTURE(loud_past[1]);
  CHECK(loud_past[0] <= quiet_only[0] * 1.001 + 1.0e-7);
  CHECK(loud_past[1] <= quiet_only[1] * 1.001 + 1.0e-7);

  PassiveDelay delay_loud;
  PassiveDelay delay_quiet;
  delay_loud.prepare(128);
  delay_quiet.prepare(128);
  for (int i = 0; i < kWait; ++i) {
    const double t = double(i) / kFs;
    const double target = 40.0 + 15.0 * std::sin(2.0 * kPi * 317.0 * t);
    (void)delay_loud.read(target);
    (void)delay_quiet.read(target);
    const float x = i < int(burst_len.size()) ? 1000.0f * burst_len[size_t(i)] : 0.0f;
    delay_loud.push(x);
    delay_quiet.push(0.0f);
  }
  CAPTURE(delay_loud.stored_energy());
  CHECK(delay_loud.stored_energy() <= 1.0e-12);

  double worst_diff = 0.0;
  for (int i = 0; i < kTail; ++i) {
    const double t = double(kWait + i) / kFs;
    const double target = 40.0 + 15.0 * std::sin(2.0 * kPi * 317.0 * t);
    const float a = delay_loud.read(target);
    const float b = delay_quiet.read(target);
    worst_diff = std::max(worst_diff, std::fabs(double(a) - double(b)));
    const float x = i < int(burst_len.size()) ? 0.001f * burst_len[size_t(i)] : 0.0f;
    delay_loud.push(x);
    delay_quiet.push(x);
  }
  CAPTURE(worst_diff);
  CHECK(worst_diff <= 1.0e-6);
}
