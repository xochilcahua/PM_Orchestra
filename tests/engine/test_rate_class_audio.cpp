// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"

#include <complex>
using namespace t13;

namespace {
constexpr const char* kClasses[] = {"eco", "normal", "high"};

std::vector<float> cli_render(const Build& b, double host, const char* cls, double seconds) {
  Scratch tmp;
  spit(tmp("p.json"), b.json());
  const std::string cmd = quoted(PMO_RENDER_TEST_EXE) + " " + quoted(tmp("p.json")) + " --rate " + std::to_string(int(host)) + " --rate-class " + cls +
                          " --seconds " + std::to_string(seconds) + " --out " + quoted(tmp("o.wav")) + " > /dev/null";
  REQUIRE(std::system(cmd.c_str()) == 0);
  return read_audio(tmp("o.wav")).channels[0];
}

std::complex<double> phasor(const std::vector<float>& x, double hz, double rate, size_t from, size_t n) {
  std::complex<double> s = 0;
  for (size_t i = 0; i < n; ++i)
    s += (0.5 - 0.5 * std::cos(2 * kPi * (double(i) + 0.5) / double(n))) * double(x.at(from + i)) * std::polar(1.0, -2 * kPi * hz * double(from + i) / rate);
  return s;
}
double cents_off(const std::vector<float>& x, double hz, double rate) {
  const size_t n = size_t(rate / 4), a = n, b = 5 * n;
  const double turned = std::arg(phasor(x, hz, rate, b, n) / phasor(x, hz, rate, a, n));
  return 1200.0 * std::log2(1.0 + turned / (2 * kPi * double(b - a) / rate) / hz);
}

std::vector<float> tone(double hz, double host, const char* cls, size_t frames) {
  const pmo::Patch p = Build().set("rate_class", cls).mod(1, "t13_sine", {{"note", 69 + 12 * std::log2(hz / 440)}}).mod(2, "audio_out").cable(1, "out", 2, "left").patch();
  return render(p, frames, {.rate = host}).l;
}
double level_db(const std::vector<float>& x, double hz, double host) { return db(amplitude_at(x, hz, host, 4000, 40000) / 0.5); }
}

TEST_CASE("rate_class: note 69 is 440 Hz within 0.01 cent in every class") {
  for (double host : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0})
    for (const char* cls : kClasses) {
      CAPTURE(host);
      CAPTURE(cls);
      const auto x = cli_render(Build().mod(1, "t13_sine").mod(2, "audio_out").cable(1, "out", 2, "left"), host, cls, 2.0);
      CHECK(rms(x, x.size() / 2, 10000) == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.01));
      CHECK(std::abs(cents_off(x, 440.0, host)) <= 0.01);
    }
}

TEST_CASE("rate_class: a Resonator's T60 agrees within 0.5 % across classes") {
  for (double host : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0}) {
    double t60[3];
    for (int c = 0; c < 3; ++c) {
      const auto x = cli_render(Build().mod(1, "t13_impulse").mod(2, "t13_ring", {{"t60", 1.5}}).mod(3, "audio_out").cable(1, "out", 2, "in")
                                    .cable(2, "out", 3, "left"), host, kClasses[c], 1.5);
      const size_t n = size_t(host / 10), a = n, b = 11 * n;
      t60[c] = 3.0 * double(b - a) / host / std::log10(std::abs(phasor(x, 440, host, a, n)) / std::abs(phasor(x, 440, host, b, n)));
      CAPTURE(host);
      CAPTURE(kClasses[c]);
      CHECK(std::abs(t60[c] / 1.5 - 1) <= 0.005);
    }
    CHECK(*std::max_element(t60, t60 + 3) / *std::min_element(t60, t60 + 3) <= 1.005);
  }
}

TEST_CASE("rate_class: the 2:1 stage down from 96 kHz is flat to 20 kHz and stops 28 kHz and above") {
  for (double hz : {20.0, 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 20000.0}) {
    CAPTURE(hz);
    CHECK(std::abs(level_db(tone(hz, 48000, "high", 50000), hz, 48000)) <= 0.1);
  }
  for (double hz : {28000.0, 28500.0, 30000.0, 33000.0, 36500.0, 40000.0, 44000.0, 47000.0}) {
    CAPTURE(hz);
    const auto x = tone(hz, 48000, "high", 50000);
    CHECK(db(rms(x, 4000, 40000) * std::sqrt(2.0) / 0.5) <= -100.0);
  }
}

TEST_CASE("rate_class: the 2:1 stage up to 96 kHz is flat to 20 kHz and leaves no image") {
  for (double hz : {20.0, 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 20000.0}) {
    CAPTURE(hz);
    const auto x = tone(hz, 96000, "normal", 50000);
    CHECK(std::abs(level_db(x, hz, 96000)) <= 0.1);
    CHECK(level_db(x, 48000 - hz, 96000) <= -100.0);
  }
}

TEST_CASE("rate_class: the stage delays by 2.0 samples for most of the band and at most 7.3 at 20 kHz") {
  const auto h = render(Build().set("rate_class", "high").mod(1, "t13_impulse", {{"at", 0}}).mod(2, "audio_out").cable(1, "out", 2, "left").patch(), 8000).l;
  auto delay = [&](double hz) {
    std::complex<double> s = 0, m = 0;
    for (size_t i = 0; i < h.size(); ++i) {
      const auto e = double(h[i]) * std::polar(1.0, -2 * kPi * hz * double(i) / 48000);
      s += e;
      m += double(i) * e;
    }
    return (m / s).real() - 8.0;
  };
  for (double hz : {20.0, 500.0, 1000.0, 4000.0}) CHECK(std::abs(delay(hz) - 2.0) <= 0.1);
  for (double hz = 100; hz <= 20000; hz += 100) {
    CAPTURE(hz);
    REQUIRE(delay(hz) <= (hz <= 10000 ? 2.55 : 7.3));
  }
}

TEST_CASE("rate_class: a 30 kHz tone in the high class is at least 100 dB below full scale at 48 kHz") {
  const auto x = cli_render(Build().mod(1, "t13_sine", {{"note", 69 + 12 * std::log2(30000.0 / 440)}, {"amp", 1}}).mod(2, "audio_out")
                                .cable(1, "out", 2, "left"), 48000, "high", 1.0);
  CHECK(db(rms(x, 4000, 40000) * std::sqrt(2.0)) <= -100.0);
  const auto audible = cli_render(Build().mod(1, "t13_sine", {{"amp", 1}}).mod(2, "audio_out").cable(1, "out", 2, "left"), 48000, "high", 1.0);
  CHECK(std::abs(db(rms(audible, 4000, 40000) * std::sqrt(2.0))) < 0.1);
}
