// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <set>
#include <sstream>

using namespace voices_test;

namespace {

std::set<int> parse_ids(const std::string& line, const std::string& prefix) {
  std::set<int> ids;
  if (!line.starts_with(prefix)) return ids;
  std::istringstream in(line.substr(prefix.size()));
  int id = 0;
  while (in >> id) ids.insert(id);
  return ids;
}

struct Sets {
  std::set<int> per_voice, once;
};

Sets read_dump(const std::string& text) {
  Sets s;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (line.starts_with("per-voice:")) s.per_voice = parse_ids(line, "per-voice:");
    if (line.starts_with("once-per-patch:")) s.once = parse_ids(line, "once-per-patch:");
  }
  return s;
}

Sets read_expected(const std::string& path) {
  const std::string text = slurp(path);
  REQUIRE(!text.empty());
  return read_dump(text);
}

}

TEST_CASE("voices: per-Voice inference matches the eight stored fixture sets") {
  const char* names[] = {"01_no_note_in", "02_chain", "03_voice_noise", "04_shared_lfo",
                         "05_fed_by_voice_mix", "06_fed_by_audio_in", "07_feedback_boundary",
                         "08_two_voice_mix"};
  for (const char* name : names) {
    CAPTURE(name);
    Scratch tmp;
    const std::string patch = fixture(std::string("inference/") + name + ".json");
    const std::string out = tmp("dump.txt");
    const std::string err = tmp("dump.err");
    const int rc = run_render_test(fq(patch) + " --dump-schedule", out, err);
    REQUIRE_MESSAGE(rc == 0, slurp(err));
    const Sets got = read_dump(slurp(out));
    const Sets want = read_expected(fixture(std::string("inference/") + name + ".expected"));
    CHECK(got.per_voice == want.per_voice);
    CHECK(got.once == want.once);
    for (int id : got.per_voice) CHECK(got.once.count(id) == 0);
  }
}

TEST_CASE("voices: a shared LFO is processed once per block and keeps running with no Voice") {
  Scratch tmp;
  const std::string patch = fixture("inference/04_shared_lfo.json");
  const std::string notes = tmp("empty.notes");
  spit(notes, "");
  const std::string out = tmp("lfo.wav");
  const std::string args = fq(patch) + " " + fq(notes) + " --seconds 0.05 --rate 48000 --out " + fq(out);
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp("lfo.err")) == 0, slurp(tmp("lfo.err")));
  const auto audio = read_audio(out);
  constexpr int kBlock = 16;
  constexpr int kLatency = 16;
  for (int b = 0; b < 100; ++b) {
    const size_t start = size_t(kLatency + b * kBlock);
    REQUIRE(start + kBlock <= audio.channels[1].size());
    for (int i = 0; i < kBlock; ++i) {
      CAPTURE(b);
      CAPTURE(i);
      REQUIRE(audio.channels[1][start + size_t(i)] == float(b + 1));
    }
  }
}

TEST_CASE("voices: a shared LFO keeps its call count when Voices sound") {
  Scratch tmp;
  const std::string patch = fixture("inference/04_shared_lfo.json");
  const std::string notes = tmp("notes.notes");
  spit(notes, "0 note_on 60 0.8\n0 note_on 64 0.8\n0 note_on 67 0.8\n");
  const std::string out = tmp("lfo_notes.wav");
  const std::string args = fq(patch) + " " + fq(notes) + " --seconds 0.02 --rate 48000 --out " + fq(out);
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp("lfo_notes.err")) == 0,
                  slurp(tmp("lfo_notes.err")));
  const auto audio = read_audio(out);
  for (int b = 0; b < 20; ++b) {
    const size_t start = size_t(16 + b * 16);
    REQUIRE(start + 16 <= audio.channels[1].size());
    for (int i = 0; i < 16; ++i) {
      CAPTURE(b);
      CAPTURE(i);
      REQUIRE(audio.channels[1][start + size_t(i)] == float(b + 1));
    }
  }
}

TEST_CASE("voices: automatic summing is the exact sum over active Voices") {
  Scratch tmp;
  const std::string out = render_case(tmp, "auto_sum", 0.01, "auto_sum.wav");
  const auto audio = read_audio(out);
  const float a = 0.1f, b = 0.2f, c = 0.3f;
  const float expected = (a + b) + c;
  for (size_t i = 16; i < 200; ++i) {
    CAPTURE(i);
    REQUIRE(audio.channels[0][i] == expected);
    REQUIRE(audio.channels[1][i] == expected);
  }
}
