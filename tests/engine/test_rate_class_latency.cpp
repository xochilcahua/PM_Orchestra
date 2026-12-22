// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"

#include <cstdio>
using namespace t13;

namespace {
constexpr double kHosts[] = {44100, 48000, 88200, 96000, 176400, 192000};
constexpr const char* kClasses[] = {"eco", "normal", "high"};

int octaves(double host, int cls) { return cls - 1 - (host > 150000 ? 2 : host > 70000 ? 1 : 0); }
double ratio(double host, int cls) { return std::exp2(octaves(host, cls)); }

int expected_latency(double host, int cls, int block) {
  const int k = octaves(host, cls);
  if (k > 0) return std::max(block / 2, 1) + 2;
  int latency = block << -k;
  for (int stage = 1; stage <= -k; ++stage) latency += 2 << stage;
  return latency;
}

double stage_delay() {
  double d = 0;
  for (double a : {0.036681502163648017, 0.2746317593794541, 0.56109896978791948, 0.769741833862266, 0.8922608180038789, 0.962094548378084})
    d += (1 - a) / (1 + a);
  return d;
}
double expected_in_lag(double host, int cls) {
  const int k = octaves(host, cls);
  if (k > 0) return k * stage_delay();
  double lag = 0;
  for (int stage = 1; stage <= -k; ++stage) lag += stage_delay() * std::exp2(stage);
  return lag;
}

constexpr int kCenter = 4096;
Build from_inside(int block, int cls, double host, const char* type, const char* param) {
  return Build(block).set("rate_class", kClasses[cls]).mod(1, type, {{param, kCenter * ratio(host, cls)}}).mod(2, "audio_out").cable(1, "out", 2, "left");
}
double pulse_delay(int block, int cls, double host) {
  return centroid(render(from_inside(block, cls, host, "t13_pulse", "center").patch(), 12000, {.rate = host}).l) - kCenter;
}
double audio_in_delay(int block, int cls, double host) {
  Stereo in;
  for (int i = 0; i < 12000; ++i) {
    const double t = (i - kCenter) / (host * 0.0005);
    in.l.push_back(float(0.5 * std::exp(-0.5 * t * t)));
  }
  const pmo::Patch p = Build(block).set("rate_class", kClasses[cls]).mod(1, "audio_in").mod(2, "audio_out").cable(1, "left", 2, "left").patch();
  return centroid(render(p, 12000, {.rate = host, .in = in}).l) - kCenter;
}
double impulse_peak(int block, int cls, double host) {
  const auto x = render(from_inside(block, cls, host, "t13_impulse", "at").patch(), 12000, {.rate = host}).l;
  const long top = std::max_element(x.begin(), x.end(), [](float a, float b) { return std::abs(a) < std::abs(b); }) - x.begin();
  double best = 0, at = 0;
  for (int s = -100; s <= 100; ++s) {
    const double t = double(top) + s / 100.0;
    double v = 0;
    for (long k = top - 100; k <= top + 100; ++k) {
      const double d = kPi * (t - double(k));
      v += x[size_t(k)] * (std::abs(d) < 1e-9 ? 1.0 : std::sin(d) / d);
    }
    if (std::abs(v) > best) { best = std::abs(v); at = t; }
  }
  return at - kCenter;
}
}

TEST_CASE("rate_class: the internal rate per class and host rate") {
  const double table[6][3] = {{0.5, 1, 2}, {0.5, 1, 2}, {0.25, 0.5, 1}, {0.25, 0.5, 1}, {0.125, 0.25, 0.5}, {0.125, 0.25, 0.5}};
  for (int h = 0; h < 6; ++h)
    for (int c = 0; c < 3; ++c) {
      CAPTURE(kHosts[h]);
      CAPTURE(kClasses[c]);
      const pmo::Patch p = Build().set("rate_class", kClasses[c]).mod(1, "t13_loaded").data(1).mod(2, "audio_out")
                               .cable(1, "rate", 2, "left").cable(1, "load_rate", 2, "right").patch();
      CHECK(make_engine(p, kHosts[h])->internal_rate() == kHosts[h] * table[h][c]);
      const Stereo out = render(p, 6000, {.rate = kHosts[h]});
      CHECK(out.l[5900] == doctest::Approx(kHosts[h] * table[h][c]).epsilon(1e-5));
      CHECK(out.r[5900] == doctest::Approx(kHosts[h] * table[h][c]).epsilon(1e-5));
    }
}

TEST_CASE("rate_class: the reported latency is the measured one, for every block size, class and host rate") {
  CHECK(expected_latency(48000, 1, 16) == 16);
  CHECK(expected_latency(48000, 2, 16) == 10);
  CHECK(expected_latency(48000, 0, 16) == 36);
  CHECK(expected_latency(96000, 1, 16) == 36);
  CHECK(expected_latency(48000, 2, 1) == 3);

  std::FILE* f = nullptr;
  if (const char* dir = std::getenv("PMO_EVIDENCE_DIR")) f = std::fopen((std::string(dir) + "/latency.txt").c_str(), "wb");
  if (f) std::fprintf(f, "Host samples. low-frequency: centre of a band-limited pulse made in the Patch. in lag: extra lag through\n"
                         "Audio In, not reported. impulse peak: for information.\n\n"
                         "%8s %7s %6s %9s %14s %7s %16s %13s\n", "host", "class", "block", "reported", "low-frequency", "in lag", "expected in lag", "impulse peak");
  for (double host : kHosts)
    for (int cls = 0; cls < 3; ++cls)
      for (int block : kBlocks) {
        CAPTURE(host);
        CAPTURE(kClasses[cls]);
        CAPTURE(block);
        const pmo::Patch p = from_inside(block, cls, host, "t13_pulse", "center").patch();
        const int reported = make_engine(p, host)->latency();
        const double measured = pulse_delay(block, cls, host), lag = audio_in_delay(block, cls, host) - measured;
        CHECK(reported == expected_latency(host, cls, block));
        CHECK(std::abs(measured - reported) <= 1.0);
        CHECK(std::abs(lag - expected_in_lag(host, cls)) <= 1.0);
        if (f) std::fprintf(f, "%8.0f %7s %6d %9d %14.2f %7.2f %16.2f %13.2f\n", host, kClasses[cls], block, reported, measured, lag,
                            expected_in_lag(host, cls), impulse_peak(block, cls, host));
      }
  if (f) std::fclose(f);
}

TEST_CASE("rate_class: a Feedback Cable costs one internal block in every class") {
  for (int cls = 0; cls < 3; ++cls)
    for (int block : kBlocks) {
      CAPTURE(kClasses[cls]);
      CAPTURE(block);
      double at[2];
      for (int on = 0; on < 2; ++on) {
        const Build b = Build(block).set("rate_class", kClasses[cls]).mod(1, "t13_pulse", {{"center", kCenter * ratio(48000, cls)}})
                            .mod(2, "t13_gain").mod(3, "t13_gain", {{"gain", 0.5 * on}}).mod(4, "audio_out").cable(1, "out", 2, "in")
                            .cable(2, "out", 3, "in").cable(3, "out", 2, "in").cable(2, "out", 4, "left");
        at[on] = centroid(render(b.patch(), 12000).l);
      }
      CHECK(std::abs((at[1] - at[0]) - block / ratio(48000, cls)) < 0.05);
    }
}

TEST_CASE("rate_class: output does not depend on the host's buffer sizes in any class") {
  constexpr size_t frames = 96000;
  const Stereo in{expected_noise(8, 1, 0.5f, frames), expected_noise(8, 2, 0.5f, frames)};
  std::vector<pmo::Event> events;
  for (int at = 3; at < int(frames); at += 1777) events.push_back(param_event(at, 2, 0, float(at % 5) * 0.2f));
  for (double host : {48000.0, 192000.0})
    for (int cls = 0; cls < 3; ++cls)
      for (int block : {1, 16, 64}) {
        CAPTURE(host);
        CAPTURE(kClasses[cls]);
        CAPTURE(block);
        const pmo::Patch p = Build(block).set("rate_class", kClasses[cls]).mod(1, "audio_in").mod(2, "t13_gain").mod(3, "t13_onepole", {{"coef", 0.5}})
                                 .mod(4, "t13_gain", {{"gain", -0.6}}).mod(5, "audio_out").mod(6, "t13_noise", {{"level", 0.1}})
                                 .cable(1, "left", 2, "in").cable(2, "out", 3, "in").cable(3, "out", 4, "in").cable(4, "out", 2, "in")
                                 .cable(6, "out", 3, "in").cable(3, "out", 5, "left").cable(1, "right", 5, "right").patch();
        const Stereo ref = render(p, frames, {.rate = host, .events = events, .in = in, .sizes = fixed(512)});
        REQUIRE(rms(ref.l, 1000, 90000) > 0.01);
        for (NextSize sizes : {fixed(1), fixed(17), random_sizes(4, 900)}) {
          const Stereo out = render(p, frames, {.rate = host, .events = events, .in = in, .sizes = sizes});
          CHECK(first_difference(out.l, ref.l) == -1);
          CHECK(first_difference(out.r, ref.r) == -1);
        }
      }
}

TEST_CASE("rate_class: events keep their place in time, and a ramp its 5 ms") {
  for (double host : {48000.0, 192000.0})
    for (int cls = 0; cls < 3; ++cls)
      for (int block : {1, 16, 64})
        for (int n : {8000, 8013}) {
          CAPTURE(host);
          CAPTURE(kClasses[cls]);
          CAPTURE(block);
          CAPTURE(n);
          const pmo::Patch p = Build(block).set("rate_class", kClasses[cls]).mod(1, "t13_const").mod(2, "audio_out").cable(1, "out", 2, "left").patch();
          const int latency = make_engine(p, host)->latency();
          const auto x = render(p, 16000, {.rate = host, .events = {param_event(n, 1, 0, 1.0f)}}).l;
          auto crossing = [&](float v) { return double(std::find_if(x.begin(), x.end(), [&](float s) { return s >= v; }) - x.begin()); };
          const double step = 1.0 / ratio(host, cls);
          CHECK(std::abs(crossing(0.5f) - (n + latency + 0.0025 * host)) <= 2.0 + 1.5 * step);
          CHECK(std::abs((crossing(0.75f) - crossing(0.25f)) - 0.0025 * host) <= 2.0 + step);
        }
}
