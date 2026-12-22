// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"

#include <pmo/analyze/measure.h>

#include <nlohmann/json.hpp>

using namespace t13;

namespace {
constexpr long kLatency = 16;
constexpr long kRate = 48000;
std::string fixture(const std::string& name) { return std::string(PMO_REAL_FIXTURES) + "/" + name; }
int cli(const std::string& args) { return std::system(args.c_str()); }
pmo::analyze::Audio render_file(const Scratch& tmp, const std::string& patch_path,
                                const std::string& out, const std::string& seconds, int tempo,
                                double rate = 48000.0, const std::string& extra = "") {
  std::string args = quoted(PMO_RENDER_EXE) + " " + quoted(patch_path) + " --seconds " + seconds +
                     " --rate " + std::to_string(int(rate)) + " --tempo " + std::to_string(tempo) +
                     " --out " + quoted(tmp(out));
  if (!extra.empty()) args += " " + extra;
  REQUIRE(cli(args) == 0);
  return read_audio(tmp(out));
}
pmo::analyze::Audio render(const Scratch& tmp, const std::string& patch, const std::string& out,
                           const std::string& seconds, int tempo) {
  return render_file(tmp, fixture(patch), out, seconds, tempo);
}
double mean_square(const std::vector<float>& x, size_t from, size_t n) {
  double s = 0;
  for (size_t i = 0; i < n; ++i) s += double(x.at(from + i)) * double(x.at(from + i));
  return s / double(n);
}
double correlation(const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t n) {
  double ma = 0, mb = 0;
  for (size_t i = 0; i < n; ++i) {
    ma += a.at(from + i);
    mb += b.at(from + i);
  }
  ma /= double(n);
  mb /= double(n);
  double sab = 0, saa = 0, sbb = 0;
  for (size_t i = 0; i < n; ++i) {
    const double da = double(a.at(from + i)) - ma;
    const double db = double(b.at(from + i)) - mb;
    sab += da * db;
    saa += da * da;
    sbb += db * db;
  }
  return sab / std::sqrt(saa * sbb);
}
double max_abs(const std::vector<float>& x, size_t from, size_t n) {
  double m = 0;
  for (size_t i = 0; i < n; ++i) m = std::max(m, double(std::abs(x.at(from + i))));
  return m;
}
long first_above(const std::vector<float>& x, size_t from, size_t to, float threshold) {
  for (size_t i = from; i < to && i < x.size(); ++i)
    if (std::abs(x[i]) > threshold) return long(i);
  return -1;
}
}

TEST_CASE("engine.real_modules: noise through a Square-modulated vca follows the Cable Amount") {
  Scratch tmp;
  const auto out = render(tmp, "a_noise_vca_lfo.json", "a.wav", "2", 120);
  REQUIRE(out.sample_rate == 48000.0);
  REQUIRE(out.channels[0].size() == size_t(2 * kRate));
  CHECK(first_difference(out.channels[0], out.channels[1]) == -1);
  const long half = kRate / 4;
  const size_t margin = 480;
  double on_ms = 0, off_ms = 0;
  size_t on_n = 0, off_n = 0;
  for (long h = 0; h < 8; ++h) {
    const size_t from = size_t(kLatency + h * half) + margin;
    const size_t n = size_t(half) - 2 * margin;
    const double ms = mean_square(out.channels[0], from, n);
    if (h % 2 == 0) {
      on_ms += ms * double(n);
      on_n += n;
    } else {
      off_ms += ms * double(n);
      off_n += n;
    }
  }
  const double on_rms = std::sqrt(on_ms / double(on_n));
  const double off_rms = std::sqrt(off_ms / double(off_n));
  const double noise_rms = 0.75 / std::sqrt(3.0);
  CHECK(on_rms / noise_rms == doctest::Approx(0.75).epsilon(0.05));
  CHECK(off_rms / noise_rms == doctest::Approx(0.25).epsilon(0.05));
  CHECK(off_rms / on_rms == doctest::Approx(1.0 / 3.0).epsilon(0.05));
}

TEST_CASE("engine.real_modules: a tempo-free Square gate drives the envelope within 1 ms plus latency") {
  Scratch tmp;
  const auto out = render(tmp, "b_envelope_gate.json", "b.wav", "2.5", 120);
  REQUIRE(out.channels[0].size() == size_t(120000));
  const auto& x = out.channels[0];
  for (long edge_s : {0L, 1L, 2L}) {
    const long expected = edge_s * kRate + kLatency;
    const long onset = first_above(x, size_t(std::max(0L, expected - 48)), size_t(expected + 49), 0.02f);
    REQUIRE(onset >= 0);
    CHECK(std::abs(onset - expected) <= 48);
  }
  const double noise_rms = 0.75 / std::sqrt(3.0);
  for (long fall_s2 : {1L, 3L}) {
    const long fall = fall_s2 * kRate / 2 + kLatency;
    const size_t silent_from = size_t(fall + 2400 + 480);
    CHECK(max_abs(x, silent_from, 4800) == 0.0);
    const double mid_rms = rms(x, size_t(fall + 960), 480);
    const double sustain_rms = rms(x, size_t(fall - 2880), 480);
    CHECK(sustain_rms / noise_rms == doctest::Approx(1.0).epsilon(0.1));
    CHECK(mid_rms / sustain_rms > 0.35);
    CHECK(mid_rms / sustain_rms < 0.65);
  }
}

TEST_CASE("engine.real_modules: two differently seeded noise Modules stay uncorrelated through a hard-panned mixer") {
  Scratch tmp;
  const auto out = render(tmp, "c_mixer_pan.json", "c.wav", "2", 120);
  REQUIRE(out.channels[0].size() == size_t(2 * kRate));
  const size_t from = 1000;
  const size_t n = out.channels[0].size() - from;
  const double noise_rms = 0.75 / std::sqrt(3.0);
  const double left_rms = rms(out.channels[0], from, n);
  const double right_rms = rms(out.channels[1], from, n);
  CHECK(left_rms / noise_rms == doctest::Approx(1.0).epsilon(0.03));
  CHECK(right_rms / noise_rms == doctest::Approx(std::pow(10.0, -6.0 / 20.0)).epsilon(0.03));
  CHECK(std::abs(correlation(out.channels[0], out.channels[1], from, n)) < 0.05);
  CHECK(pmo::analyze::measure_levels(out.channels[0]).peak <= 0.76);
  CHECK(pmo::analyze::measure_levels(out.channels[1]).peak <= 0.38);
}

TEST_CASE("engine.real_modules: a tempo-synced 1/4 LFO has a one-beat period at 120 and 93 bpm") {
  Scratch tmp;
  for (auto [tempo, seconds, tag] : std::vector<std::tuple<int, const char*, const char*>>{{120, "4", "d120.wav"},
                                                                                          {93, "4", "d93.wav"}}) {
    const auto out = render(tmp, "d_tempo_lfo.json", tag, seconds, tempo);
    const auto& x = out.channels[0];
    REQUIRE(x.size() == size_t(4 * kRate));
    std::vector<long> rising;
    for (size_t i = 1; i < x.size(); ++i)
      if (x[i - 1] < 0.0f && x[i] > 0.0f) rising.push_back(long(i));
    REQUIRE(rising.size() >= 4);
    const double period = double(rising.back() - rising.front()) / double(rising.size() - 1);
    const double expected = double(kRate) * 60.0 / double(tempo);
    INFO("tempo " << tempo << " period " << period << " expected " << expected);
    CHECK(std::abs(period - expected) <= 1.0);
    const double peak = pmo::analyze::measure_levels(x).peak;
    CHECK(peak > 0.3);
    CHECK(peak < 0.4);
  }
}

TEST_CASE("engine.real_modules: real Patches render finite and unclipped across block sizes, rate classes and host rates") {
  Scratch tmp;
  const std::vector<const char*> patches = {"a_noise_vca_lfo.json", "b_envelope_gate.json",
                                            "c_mixer_pan.json", "d_tempo_lfo.json",
                                            "e_osc_filter_delay.json", "f_modal_chain.json"};
  const int blocks[] = {1, 4, 16, 64};
  const char* classes[] = {"eco", "normal", "high"};
  const double rates[] = {44100.0, 48000.0, 96000.0};
  int index = 0;
  for (const char* patch : patches) {
    const nlohmann::json base = nlohmann::json::parse(slurp(fixture(patch)));
    for (int block : blocks) {
      for (const char* cls : classes) {
        for (double rate : rates) {
          CAPTURE(std::string(patch));
          CAPTURE(block);
          CAPTURE(std::string(cls));
          CAPTURE(rate);
          nlohmann::json j = base;
          j["settings"]["block_size"] = block;
          j["settings"]["rate_class"] = cls;
          j["settings"]["safety_limiter"] = true;
          const std::string path = tmp("s" + std::to_string(index) + ".json");
          const std::string out_name = "s" + std::to_string(index) + ".wav";
          const std::string out2_name = "s" + std::to_string(index) + "b.wav";
          spit(path, j.dump());
          const auto out = render_file(tmp, path, out_name, "0.25", 120, rate);
          render_file(tmp, path, out2_name, "0.25", 120, rate);
          CHECK(slurp(tmp(out_name)) == slurp(tmp(out2_name)));
          REQUIRE(out.sample_rate == rate);
          REQUIRE(out.channels.size() == 2);
          double peak = 0.0;
          double energy = 0.0;
          for (const auto& channel : out.channels) {
            REQUIRE(channel.size() == size_t(0.25 * rate));
            const auto scan = pmo::analyze::scan_non_finite(channel);
            CHECK(scan.nan_count == 0);
            CHECK(scan.pos_inf_count == 0);
            CHECK(scan.neg_inf_count == 0);
            for (float x : channel) {
              peak = std::max(peak, double(std::abs(x)));
              energy += double(x) * double(x);
            }
          }
          CHECK(peak > 0.0);
          CHECK(peak <= 1.0);
          CHECK(energy > 0.0);
          ++index;
        }
      }
    }
  }
}

TEST_CASE("engine.real_modules: every Patch renders bit-identically twice, finite and unclipped") {
  Scratch tmp;
  const std::vector<std::tuple<const char*, const char*, int>> cases = {
      {"a_noise_vca_lfo.json", "2", 120}, {"b_envelope_gate.json", "2.5", 120}, {"c_mixer_pan.json", "2", 120},
      {"d_tempo_lfo.json", "4", 120}, {"d_tempo_lfo.json", "4", 93}};
  int index = 0;
  for (auto [patch, seconds, tempo] : cases) {
    const std::string first_name = "e" + std::to_string(index) + "a.wav";
    const auto first = render(tmp, patch, first_name, seconds, tempo);
    const std::string second_name = "e" + std::to_string(index) + "b.wav";
    render(tmp, patch, second_name, seconds, tempo);
    CHECK(slurp(tmp(first_name)) == slurp(tmp(second_name)));
    for (const auto& channel : first.channels) {
      const auto scan = pmo::analyze::scan_non_finite(channel);
      CHECK(scan.nan_count == 0);
      CHECK(scan.pos_inf_count == 0);
      CHECK(scan.neg_inf_count == 0);
      CHECK(pmo::analyze::measure_levels(channel).peak <= 1.0);
    }
    ++index;
  }
}
