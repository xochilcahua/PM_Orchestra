// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/wav.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "support/process.h"
#include "support/synth.h"

using namespace pmo::analyze;

namespace {
std::string slurp(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
int run(const std::string& args) {
  return pmo_test::run_process(pmo_test::split_args(std::string("\"") + PMO_ANALYZE_EXE + "\" " + args));
}
}

TEST_CASE("pmo-analyze writes JSON and a spectrogram PNG, deterministically") {
  const double sr = 48000.0;
  std::vector<float> x(1000, 0.0f);
  auto s = pmot::render({{440.0, 0.5, 0.0}, {1320.0, 0.05, 0.5, 1.0}}, sr, 2.0);
  x.insert(x.end(), s.begin(), s.end());
  Audio a; a.sample_rate = sr; a.channels = {x};
  const std::string wav = pmot::tmp_path("cli_in.wav");
  REQUIRE(write_wav(wav, a, WavFormat::Float32));

  const std::string j1 = pmot::tmp_path("cli_1.json"), j2 = pmot::tmp_path("cli_2.json");
  const std::string p1 = pmot::tmp_path("cli_1.png"), p2 = pmot::tmp_path("cli_2.png");
  REQUIRE(run("\"" + wav + "\" --json \"" + j1 + "\" --spectrogram \"" + p1 + "\"") == 0);
  REQUIRE(run("\"" + wav + "\" --json \"" + j2 + "\" --spectrogram \"" + p2 + "\"") == 0);

  const std::string json = slurp(j1);
  REQUIRE_FALSE(json.empty());
  for (const char* key : {"sample_rate", "num_channels", "num_frames", "channels", "rms", "peak", "dc_mean",
                          "nan_count", "pos_inf_count", "neg_inf_count", "denormal_count", "first_nan",
                          "first_pos_inf", "first_neg_inf", "first_denormal", "silent", "onset_sample",
                          "f0_hz", "alias_db", "peaks", "freq_hz", "level_db", "t60_s"})
    CHECK_MESSAGE(json.find(std::string("\"") + key + "\"") != std::string::npos, "missing JSON key ", key);

  CHECK(json == slurp(j2));
  const std::string png = slurp(p1);
  REQUIRE(png.size() > 8);
  CHECK(png.substr(1, 3) == "PNG");
  CHECK(png == slurp(p2));
}

TEST_CASE("pmo-analyze works without --spectrogram and without --json") {
  Audio a; a.sample_rate = 96000.0; a.channels = {pmot::sine(440.0, 0.5, 96000.0, 0.5)};
  const std::string wav = pmot::tmp_path("cli_in2.wav");
  REQUIRE(write_wav(wav, a, WavFormat::Pcm24));
  CHECK(run("\"" + wav + "\"") == 0);
  const std::string j = pmot::tmp_path("cli_only.json");
  CHECK(run("\"" + wav + "\" --json \"" + j + "\"") == 0);
  CHECK_FALSE(slurp(j).empty());
}

TEST_CASE("pmo-analyze reports stereo files per channel") {
  Audio a; a.sample_rate = 48000.0;
  a.channels = {pmot::sine(440.0, 0.5, 48000.0, 1.0), pmot::sine(880.0, 0.25, 48000.0, 1.0)};
  const std::string wav = pmot::tmp_path("cli_st.wav");
  REQUIRE(write_wav(wav, a, WavFormat::Pcm16));
  const std::string j = pmot::tmp_path("cli_st.json");
  REQUIRE(run("\"" + wav + "\" --json \"" + j + "\"") == 0);
  const std::string json = slurp(j);
  size_t count = 0;
  for (size_t pos = 0; (pos = json.find("\"rms\"", pos)) != std::string::npos; ++pos) ++count;
  CHECK(count == 2);
}

TEST_CASE("pmo-analyze exits non-zero on a missing file and on no arguments") {
  CHECK(run("\"" + pmot::tmp_path("nope.wav") + "\"") != 0);
  CHECK(run("") != 0);
}
