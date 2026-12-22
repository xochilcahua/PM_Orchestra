// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
constexpr size_t kFrames = 48000, kCalm = 10000;

bool finite(const std::vector<float>& x) { return std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v); }); }

void check_recovers(const std::vector<float>& x) {
  CHECK(finite(x));
  CHECK(*std::max_element(x.begin(), x.begin() + kCalm) > 1e37f);
  CHECK(amplitude_at(x, 440.0, 48000.0, 24000, 20000) == doctest::Approx(0.5).epsilon(0.01));
  CHECK(rms(x, 24000, 20000) == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.01));
}
}

TEST_CASE("rate_class: an output converter that overflows recovers, with the limiter off") {
  for (const char* rate_class : {"eco", "high"}) {
    CAPTURE(rate_class);
    Build b = Build().set("rate_class", rate_class).mod(1, "t13_noise", {{"level", 1000}}).mod(90, "t13_sine").mod(99, "audio_out");
    uint32_t last = 1;
    for (uint32_t id = 2; id <= 12; ++id, ++last) b.mod(id, "t13_gain", {{"gain", 1000}}).cable(last, "out", id, "in");
    b.mod(13, "t13_gain", {{"gain", 300}}).cable(last, "out", 13, "in").cable(13, "out", 99, "left").cable(90, "out", 99, "left");
    check_recovers(render(b.patch(), kFrames, {.events = {param_event(int(kCalm), 13, 0, 0.0f)}}).l);
  }
}

TEST_CASE("rate_class: an input converter that overflows recovers") {
  for (const char* rate_class : {"eco", "high"}) {
    CAPTURE(rate_class);
    Stereo in;
    in.l = expected_noise(5, 1, 3e38f, kCalm);
    for (size_t i = kCalm; i < kFrames; ++i) in.l.push_back(float(0.5 * std::sin(2 * kPi * 440.0 * double(i) / 48000.0)));
    const pmo::Patch p = Build().set("rate_class", rate_class).mod(1, "audio_in").mod(2, "audio_out").cable(1, "left", 2, "left").patch();
    check_recovers(render(p, kFrames, {.in = in}).l);
  }
}
