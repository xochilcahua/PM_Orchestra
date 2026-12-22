// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <pmo/rng.h>

#include <string>
#include <vector>

using namespace voices_test;

namespace {

std::string render_json(const Scratch& tmp, const std::string& patchJson, const std::string& notesText,
                        double seconds, const std::string& name) {
  const std::string patch = tmp(name + ".json");
  const std::string notes = tmp(name + ".notes.txt");
  const std::string out = tmp(name + ".wav");
  spit(patch, patchJson);
  spit(notes, notesText);
  const std::string args = fq(patch) + " " + fq(notes) + " --seconds " + std::to_string(seconds) +
                           " --rate 48000 --out " + fq(out);
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp(name + ".err")) == 0, slurp(tmp(name + ".err")));
  return out;
}

float tag_value(uint64_t seed, uint32_t id, int lane) {
  pmo::Rng rng(seed, id, uint32_t(lane));
  return 0.25f + 0.5f * rng.uniform();
}

float lane_sum(const std::vector<float>& tags, std::initializer_list<int> lanes) {
  float s = 0.0f;
  for (int l : lanes) s += tags[size_t(l)];
  return s;
}

}

TEST_CASE("voices: a new Voice takes the lowest free Lane and sounding Lanes never move") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 4).set("seed", 5).mod(1, "note_in").mod(2, "t37_tag").mod(3, "audio_out")
      .cable(1, "gate", 2, "gate")
      .cable(2, "out", 3, "left");
  const std::string notes =
      "0 note_on 60 0.8\n"
      "0 note_on 64 0.8\n"
      "0 note_on 67 0.8\n"
      "1000 note_off 60 0.5\n"
      "4000 note_on 72 0.8\n";
  const std::string wav = render_json(tmp, b.json(), notes, 0.15, "lanes");
  const auto audio = read_audio(wav);
  std::vector<float> tags(4);
  for (int l = 0; l < 4; ++l) tags[size_t(l)] = tag_value(5, 2, l);
  const float three = lane_sum(tags, {0, 1, 2});
  const float two = lane_sum(tags, {1, 2});
  CHECK(three == (tags[0] + tags[1] + tags[2]));
  CHECK(two == (tags[1] + tags[2]));
  CHECK(three != two);
  CHECK(three != lane_sum(tags, {0, 1}));
  CHECK(three != lane_sum(tags, {0, 2}));
  for (size_t i = 16 + 100; i < 16 + 900; ++i) {
    CAPTURE(i);
    REQUIRE(audio.channels[0][i] == three);
  }
  for (size_t i = 16 + 1600; i < 16 + 3900; ++i) {
    CAPTURE(i);
    REQUIRE(audio.channels[0][i] == two);
  }
  for (size_t i = 16 + 4200; i < 16 + 6500; ++i) {
    CAPTURE(i);
    REQUIRE(audio.channels[0][i] == three);
  }
}

TEST_CASE("voices: Polyphony 1, 4, 16 and 128 render and 128 notes give 128 Voices") {
  for (int p : {1, 4, 16, 128}) {
    CAPTURE(p);
    Scratch tmp;
    Build b(16, false);
    b.set("polyphony", p).set("seed", 9).mod(1, "note_in").mod(2, "audio_out")
        .cable(1, "gate", 2, "left");
    std::string notes;
    for (int i = 0; i < p; ++i) notes += "0 note_on " + std::to_string(i) + " 0.8\n";
    const std::string wav = render_json(tmp, b.json(), notes, 0.02, "poly" + std::to_string(p));
    const auto audio = read_audio(wav);
    REQUIRE(audio.channels[0].size() > 200);
    CHECK(audio.channels[0][100] == float(p));
    CHECK(all_finite(audio.channels[0]));
    const auto j = analyze(tmp, wav);
    CHECK(j["channels"][0]["nan_count"] == 0);
  }
  {
    Scratch tmp;
    Build b(16, false);
    b.set("polyphony", 4).set("seed", 9).mod(1, "note_in").mod(2, "audio_out")
        .cable(1, "gate", 2, "left");
    std::string notes;
    for (int i = 0; i < 6; ++i) notes += "0 note_on " + std::to_string(40 + i) + " 0.8\n";
    const std::string wav = render_json(tmp, b.json(), notes, 0.02, "poly4steal");
    const auto audio = read_audio(wav);
    CHECK(audio.channels[0][100] == 4.0f);
  }
}
