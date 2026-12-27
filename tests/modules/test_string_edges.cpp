// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/module_instance.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "string/string.h"

using pmo::string::String;

namespace {

constexpr int kParamCount = int(String::info.params.size());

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

  void prepare(float sample_rate) {
    module.prepare(pmo::Setup{sample_rate, 1});
    reset();
  }

  void reset() {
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

}

TEST_CASE("string edges: 0.01-semitone pitch sweep across 8 to 768 kHz stays finite and resets cleanly") {
  const pmo::DenormalGuard guard;
  constexpr std::array<float, 7> kRates = {8000.0f, 11025.0f, 12000.0f, 16000.0f,
                                           48000.0f, 192000.0f, 768000.0f};
  constexpr std::array<float, 3> kDispersions = {0.0f, 0.5f, 1.0f};
  for (float fs : kRates) {
    DirectString ds;
    ds.prepare(fs);
    for (int ends : {0, 1}) {
      for (float dispersion : kDispersions) {
        ds.reset();
        bool finite = true;
        for (int step = 0; step <= 12700; ++step) {
          const float pitch = float(step) * 0.01f;
          const std::array<float, kParamCount> params = {
              pitch, 2.0f, 100.0f, 0.25f, float(ends), dispersion, 0.0f};
          const float y = ds.tick(step == 0 ? 1.0f : 0.0f, params);
          if (!std::isfinite(y) || !std::isfinite(ds.out[size_t(String::kRight)][0])) {
            finite = false;
            CAPTURE(fs);
            CAPTURE(ends);
            CAPTURE(dispersion);
            CAPTURE(pitch);
            break;
          }
        }
        CAPTURE(fs);
        CAPTURE(ends);
        CAPTURE(dispersion);
        CHECK(finite);

        ds.reset();
        const int check_frames = std::max(256, int(0.02f * fs));
        double peak = 0.0;
        bool reset_finite = true;
        const std::array<float, kParamCount> note60 = {
            60.0f, 2.0f, 100.0f, 0.25f, float(ends), dispersion, 0.0f};
        for (int i = 0; i < check_frames; ++i) {
          const float y = ds.tick(i == 0 ? 1.0f : 0.0f, note60);
          if (!std::isfinite(y)) {
            reset_finite = false;
            break;
          }
          peak = std::max(peak, std::fabs(double(y)));
        }
        CHECK(reset_finite);
        CHECK(peak > 0.05);
      }
    }
  }
}

TEST_CASE("string edges: 48 kHz quarter-sample-rate Pitch with Dispersion matches its neighbours") {
  constexpr float kFs = 48000.0f;
  const auto gain_at = [&](float pitch) {
    const pmo::f4 f0 = pmo::math::note_to_freq(pmo::f4(pitch));
    const auto loop = pmo::string::tune_string(kFs, f0, pmo::f4(100.0f), false);
    const pmo::f4 room = loop.loop_delay - pmo::f4(2.0f);
    const auto ring = pmo::string::tune_dispersion(loop.theta, loop.trip, pmo::f4(0.5f),
                                                   room - pmo::f4(2.0f));
    const pmo::f4 g = pmo::string::loop_gain(loop, kFs, pmo::f4(2.0f),
                                             loop.trip + ring.group_delay - ring.phase_delay);
    return g[0];
  };
  const float low = gain_at(126.22f);
  const float mid = gain_at(126.23266f);
  const float high = gain_at(126.24f);
  CAPTURE(low);
  CAPTURE(mid);
  CAPTURE(high);
  CHECK(std::isfinite(mid));
  CHECK(mid > 0.9f);
  CHECK(std::fabs(mid - low) < 0.05f);
  CHECK(std::fabs(mid - high) < 0.05f);

  const auto tail_rms = [&](float pitch) {
    const pmo::DenormalGuard guard;
    DirectString ds;
    ds.prepare(kFs);
    const std::array<float, kParamCount> params = {pitch, 2.0f, 100.0f, 0.25f, 0.0f, 0.5f, 0.0f};
    double sum_sq = 0.0;
    for (int i = 0; i < 4800; ++i) {
      const float y = ds.tick(i == 0 ? 1.0f : 0.0f, params);
      REQUIRE(std::isfinite(y));
      if (i >= 480) sum_sq += double(y) * double(y);
    }
    return std::sqrt(sum_sq / 4320.0);
  };
  const double r_low = tail_rms(126.22f);
  const double r_mid = tail_rms(126.23266f);
  const double r_high = tail_rms(126.24f);
  CAPTURE(r_low);
  CAPTURE(r_mid);
  CAPTURE(r_high);
  CHECK(r_mid > 0.25 * std::min(r_low, r_high));
}

TEST_CASE("string edges: skipped Dispersion and Tension Glide restart cleanly without a click") {
  const pmo::DenormalGuard guard;
  constexpr float kFs = 48000.0f;
  constexpr int kStep = 4800;
  constexpr int kFrames = 9600;
  for (int which = 0; which < 2; ++which) {
    DirectString ds;
    ds.prepare(kFs);
    double max_before = 0.0;
    double max_after = 0.0;
    float prev = 0.0f;
    for (int i = 0; i < kFrames; ++i) {
      const float d = which == 0 && i >= kStep ? 0.5f : 0.0f;
      const float g = which == 1 && i >= kStep ? 1.0f : 0.0f;
      const std::array<float, kParamCount> params = {57.0f, 2.0f, 16.0f, 0.25f, 0.0f, d, g};
      const float y = ds.tick(i == 0 ? 1.0f : 0.0f, params);
      REQUIRE(std::isfinite(y));
      if (i > kStep - 1200 && i < kStep) max_before = std::max(max_before, std::fabs(double(y - prev)));
      if (i >= kStep) max_after = std::max(max_after, std::fabs(double(y - prev)));
      prev = y;
    }
    CAPTURE(which);
    CAPTURE(max_before);
    CAPTURE(max_after);
    CHECK(max_after <= 2.0 * max_before);
  }
}
