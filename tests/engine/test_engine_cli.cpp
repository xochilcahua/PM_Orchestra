// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"

#include <regex>
using namespace t13;

namespace {
int cli(const std::string& exe, const std::string& args, const std::string& out = "/dev/null", const std::string& err = "/dev/null") {
  return std::system((quoted(exe) + " " + args + " > " + quoted(out) + " 2> " + quoted(err)).c_str());
}
Build noise_patch() { return Build().set("seed", 5).mod(1, "t13_noise").mod(2, "audio_out").cable(1, "out", 2, "left"); }
}

TEST_CASE("engine: pmo-render passes a WAV through Audio In and Audio Out") {
  Scratch tmp;
  const size_t in_frames = 24000;
  pmo::analyze::Audio in;
  in.sample_rate = 48000;
  in.channels = {expected_noise(1, 1, 0.5f, in_frames), expected_noise(1, 2, 0.5f, in_frames)};
  REQUIRE(pmo::analyze::write_wav(tmp("in.wav"), in, pmo::analyze::WavFormat::Float32));
  spit(tmp("p.json"), Build().mod(1, "audio_in").mod(2, "audio_out").cable(1, "left", 2, "left").cable(1, "right", 2, "right").json());
  spit(tmp("notes.txt"), "");
  REQUIRE(cli(PMO_RENDER_EXE, quoted(tmp("p.json")) + " --in " + quoted(tmp("in.wav")) +
                                  " --seconds 10 --rate 48000 --seed 1 --tempo 120 --out " + quoted(tmp("out.wav"))) == 0);
  const auto out = read_audio(tmp("out.wav"));
  CHECK(out.sample_rate == 48000.0);
  REQUIRE(out.channels[0].size() == 480000);
  for (size_t c : {size_t(0), size_t(1)}) {
    std::vector<float> want(480000);
    std::copy(in.channels[c].begin(), in.channels[c].end(), want.begin() + 16);
    CHECK(first_difference(out.channels[c], want) == -1);
  }
  CHECK(cli(PMO_RENDER_EXE, quoted(tmp("p.json")) + " " + quoted(tmp("notes.txt")) + " --seconds 0.1 --out " + quoted(tmp("n.wav"))) == 0);
  CHECK(read_audio(tmp("n.wav")).channels[0].size() == 4800);
}

TEST_CASE("engine: a seeded render is the same file every time, and another seed another file") {
  Scratch tmp;
  spit(tmp("p.json"), noise_patch().json());
  auto render_seed = [&](const std::string& name, const std::string& seed) {
    REQUIRE(cli(PMO_RENDER_TEST_EXE, quoted(tmp("p.json")) + " --seconds 1 --rate 48000 " + seed + " --out " + quoted(tmp(name))) == 0);
    return slurp(tmp(name));
  };
  const std::string one = render_seed("1.wav", "--seed 1");
  REQUIRE(one.size() > 48000 * 2 * 4);
  CHECK(one == render_seed("1b.wav", "--seed 1"));
  CHECK(one == render_seed("1c.wav", "--seed 1"));
  CHECK_FALSE(one == render_seed("2.wav", "--seed 2"));
  CHECK(first_difference(read_audio(tmp("1.wav")).channels[0], expected_noise(1, 1, 1.0f, 40000), 16) == -1);
  render_seed("own.wav", "");
  CHECK(first_difference(read_audio(tmp("own.wav")).channels[0], expected_noise(5, 1, 1.0f, 40000), 16) == -1);
}

TEST_CASE("engine: --tempo and --rate reach the Modules") {
  Scratch tmp;
  spit(tmp("p.json"), Build().mod(1, "t13_beat").mod(2, "audio_out").cable(1, "beat", 2, "left").cable(1, "tempo", 2, "right").json());
  REQUIRE(cli(PMO_RENDER_TEST_EXE, quoted(tmp("p.json")) + " --seconds 1 --rate 44100 --tempo 150 --out " + quoted(tmp("o.wav"))) == 0);
  const auto out = read_audio(tmp("o.wav"));
  CHECK(out.sample_rate == 44100.0);
  REQUIRE(out.channels[0].size() == 44100);
  CHECK(out.channels[1][1000] == 150.0f);
  CHECK(out.channels[0][16] == 0.0f);
  CHECK(out.channels[0][44000 + 15] == doctest::Approx(43984 * 2.5 / 44100).epsilon(1e-5));
}

TEST_CASE("engine: --bench prints the CPU time per second of audio") {
  Scratch tmp;
  spit(tmp("p.json"), noise_patch().json());
  REQUIRE(cli(PMO_RENDER_TEST_EXE, quoted(tmp("p.json")) + " --seconds 10 --bench", tmp("bench.txt")) == 0);
  const std::string text = slurp(tmp("bench.txt"));
  INFO(text);
  std::smatch m;
  REQUIRE(std::regex_search(text, m, std::regex("bench: ([0-9.eE+-]+) s CPU per second of audio")));
  CHECK(std::stod(m[1]) > 0.0);
  CHECK(std::stod(m[1]) < 1.0);
}

TEST_CASE("engine: pmo-render reports errors on standard error and fails") {
  Scratch tmp;
  spit(tmp("bad.json"), R"({"format": 1, "modules": [{"id": 1, "type": "no_such_module"}]})");
  CHECK(cli(PMO_RENDER_EXE, quoted(tmp("bad.json")) + " --seconds 1 --out " + quoted(tmp("o.wav")), "/dev/null", tmp("err.txt")) != 0);
  CHECK(slurp(tmp("err.txt")).find("no_such_module") != std::string::npos);
  CHECK(cli(PMO_RENDER_EXE, quoted(tmp("missing.json")) + " --seconds 1 --out " + quoted(tmp("o.wav")), "/dev/null", tmp("err2.txt")) != 0);
  CHECK_FALSE(slurp(tmp("err2.txt")).empty());
  CHECK_FALSE(std::filesystem::exists(tmp("o.wav")));
}
