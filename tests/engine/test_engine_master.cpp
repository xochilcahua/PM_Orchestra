// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
using namespace t13;

namespace {
double db_gain(double db) { return std::pow(10.0, db / 20.0); }
double peak(const std::vector<float>& x) {
  double p = 0.0;
  for (float v : x) p = std::max(p, std::abs(double(v)));
  return p;
}
}

TEST_CASE("audio out: Master is a Decibels Parameter from -60 to +6 dB with default 0") {
  const pmo::RegistryEntry* entry = pmo::Registry::global().find("audio_out");
  REQUIRE(entry != nullptr);
  const pmo::ModuleInfo& info = *entry->info;
  REQUIRE(info.params.size() == 1);
  const pmo::ParamInfo& master = info.params[0];
  CHECK(std::string(master.id) == "gain");
  CHECK(std::string(master.label) == "Master");
  CHECK(master.unit == pmo::Unit::Decibels);
  CHECK(master.min == -60.0f);
  CHECK(master.max == 6.0f);
  CHECK(master.def == 0.0f);
  CHECK(master.curve == pmo::Curve::middle(-12.0f));
}

TEST_CASE("audio out: Master scales the summed input in decibels on both channels") {
  constexpr float kInput = 0.25f;
  for (double db : {6.0, 0.0, -6.0, -20.0, -59.9}) {
    CAPTURE(db);
    const pmo::Patch p = Build(16)
                             .mod(1, "t13_const", {{"value", kInput}})
                             .mod(2, "audio_out", {{"gain", db}})
                             .cable(1, "out", 2, "left")
                             .cable(1, "out", 2, "right")
                             .patch();
    const Stereo out = render(p, 512);
    const double want = double(kInput) * db_gain(db);
    for (size_t i = 16; i < out.l.size(); ++i) {
      REQUIRE(std::abs(double(out.l[i]) - want) <= 1e-6 * std::max(1.0, want));
      REQUIRE(std::abs(double(out.r[i]) - want) <= 1e-6 * std::max(1.0, want));
    }
  }
}

TEST_CASE("audio out: Master at its minimum is exact silence, limiter on or off") {
  for (bool limiter : {false, true}) {
    CAPTURE(limiter);
    const pmo::Patch p = Build(16, limiter)
                             .mod(1, "t13_sine", {{"amp", 0.9f}})
                             .mod(2, "audio_out", {{"gain", -60.0}})
                             .cable(1, "out", 2, "left")
                             .cable(1, "out", 2, "right")
                             .patch();
    const Stereo out = render(p, 4096);
    CHECK(silent(out.l));
    CHECK(silent(out.r));
  }
}

TEST_CASE("audio out: Master changes follow the 5 ms ramp without a zipper") {
  for (int block : {1, 16, 64}) {
    CAPTURE(block);
    constexpr float kInput = 0.25f;
    const int n = 100;
    const pmo::Patch p = Build(block)
                             .mod(1, "t13_const", {{"value", kInput}})
                             .mod(9, "audio_out")
                             .cable(1, "out", 9, "left")
                             .cable(1, "out", 9, "right")
                             .patch();
    Stereo out = render(p, 2048 + size_t(block), {.events = {param_event(n, 9, 0, -60.0f)}});
    out.l.erase(out.l.begin(), out.l.begin() + block);
    out.r.erase(out.r.begin(), out.r.begin() + block);
    for (int i = 0; i < n; ++i) {
      REQUIRE(out.l[size_t(i)] == kInput);
      REQUIRE(out.r[size_t(i)] == kInput);
    }
    for (int i = 0; i < 240; ++i) {
      const double db = -60.0 * double(i + 1) / 240.0;
      const double want = i == 239 ? 0.0 : double(kInput) * db_gain(db);
      CAPTURE(i);
      REQUIRE(std::abs(double(out.l[size_t(n + i)]) - want) <= 1e-5);
      REQUIRE(std::abs(double(out.r[size_t(n + i)]) - want) <= 1e-5);
    }
    for (int i = n + 1; i < n + 240; ++i) {
      CAPTURE(i);
      CHECK(std::abs(double(out.l[size_t(i)]) - double(out.l[size_t(i - 1)])) <= 0.01);
    }
    CHECK(std::abs(double(out.l[size_t(n)]) - double(out.l[size_t(n - 1)])) <= 0.01);
    for (size_t i = size_t(n + 240); i < out.l.size(); ++i) {
      REQUIRE(out.l[i] == 0.0f);
      REQUIRE(out.r[i] == 0.0f);
    }
  }
}

TEST_CASE("audio out: Master is applied before the Safety Limiter") {
  const auto patch = [](bool limiter) {
    return Build(16, limiter)
        .mod(1, "t13_sine", {{"amp", 0.8f}})
        .mod(2, "audio_out", {{"gain", 6.0}})
        .cable(1, "out", 2, "left")
        .cable(1, "out", 2, "right")
        .patch();
  };
  const Stereo raw = render(patch(false), 4096);
  CHECK(peak(raw.l) > 1.5);
  const Stereo limited = render(patch(true), 4096);
  CHECK(peak(limited.l) <= 1.0);
  CHECK(peak(limited.r) <= 1.0);
  CHECK(peak(limited.l) > 0.9);
  for (float v : limited.l) CHECK(std::isfinite(v));
  for (float v : limited.r) CHECK(std::isfinite(v));
}
