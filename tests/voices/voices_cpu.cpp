// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <regex>

using namespace voices_test;

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_VOICES_TIMING_SANITIZED 1
#endif
#endif
#ifdef __SANITIZE_ADDRESS__
#define PMO_VOICES_TIMING_SANITIZED 1
#endif

TEST_CASE("voices: Note In, Voice Mix and boundary operations cost at most 0.1 percent of a core per Voice") {
  Scratch tmp;
  const std::string patch = fixture("cases/cpu.json");
  const std::string notes = fixture("cases/cpu.notes.txt");
  double best = 1e9;
  for (int run = 0; run < 3; ++run) {
    const std::string out = tmp("bench" + std::to_string(run) + ".txt");
    const std::string err = tmp("bench" + std::to_string(run) + ".err");
    const std::string args = fq(patch) + " " + fq(notes) +
                             " --seconds 2 --rate 48000 --bench --out " + fq(tmp("bench.wav"));
    REQUIRE_MESSAGE(run_render_test(args, out, err) == 0, slurp(err));
    const std::string text = slurp(out);
    std::smatch m;
    REQUIRE_MESSAGE(std::regex_search(text, m, std::regex("bench: ([0-9.eE+-]+) s CPU per second of audio")),
                    text);
    const double seconds = std::stod(m[1]);
    CHECK(seconds > 0.0);
    best = std::min(best, seconds);
  }
  const double percent_per_voice = best / 16.0 * 100.0;
  MESSAGE("bench " << best << " s CPU per second of audio, " << percent_per_voice << " percent per Voice");
#ifndef PMO_VOICES_TIMING_SANITIZED
  CHECK(best <= 0.016);
#endif
}
