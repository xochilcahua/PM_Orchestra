// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

using namespace voices_test;

TEST_CASE("voices: a ringing Resonator keeps its Voice until its boundary is quiet for 50 ms") {
  Scratch tmp;
  const std::string wav = render_case(tmp, "ring", 15.2, "ring.wav");
  const auto audio = read_audio(wav);
  constexpr size_t kLatency = 16;
  constexpr size_t kBlock = 16;
  constexpr size_t kExpected = size_t(15.05 * 48000.0);
  const size_t last = last_nonzero(audio.channels[0]);
  REQUIRE(last != size_t(-1));
  const double duration = double(last + 1) - double(kLatency);
  CAPTURE(duration);
  CAPTURE(kExpected);
  CHECK(std::abs(long(duration) - long(kExpected)) <= long(kBlock));
  CHECK(rms_range(audio.channels[0], kLatency + size_t(5.0 * 48000.0), 2400) > 0.003);
  CHECK(all_finite(audio.channels[0]));
  CHECK(all_finite(audio.channels[1]));
  const auto j = analyze(tmp, wav, "--f0 440");
  CHECK(j["channels"][0]["nan_count"] == 0);
  CHECK(j["channels"][0]["pos_inf_count"] == 0);
  CHECK(j["channels"][0]["neg_inf_count"] == 0);
}

TEST_CASE("voices: max_silent_frames keeps an echo Voice across 300 ms silent gaps") {
  Scratch tmp;
  const std::string wav = render_case(tmp, "echo", 1.0, "echo.wav");
  const auto audio = read_audio(wav);
  constexpr size_t kLatency = 16;
  const size_t delay = size_t(0.3 * 48000.0);
  for (int repeat = 0; repeat < 4; ++repeat) {
    CAPTURE(repeat);
    const size_t at = kLatency + size_t(repeat) * delay;
    CHECK(rms_range(audio.channels[0], at, 240) > 0.1);
    if (repeat < 3) CHECK(max_abs_range(audio.channels[0], at + 7200, 2400) == 0.0);
  }
  const auto j = analyze(tmp, wav);
  CHECK(j["channels"][0]["nan_count"] == 0);
  CHECK(j["channels"][0]["pos_inf_count"] == 0);
  CHECK(j["channels"][0]["neg_inf_count"] == 0);
}

TEST_CASE("voices: Max Tail 1 s stops a drone at note-off plus 1 s with the click correction") {
  Scratch tmp;
  const std::string wav = render_case(tmp, "max_tail_1s", 2.0, "max_tail_1s.wav", "", "max_tail.notes.txt");
  const std::string ref = render_case(tmp, "max_tail_1s", 2.0, "max_tail_1s_ref.wav", "", "max_tail_ref.notes.txt");
  const auto audio = read_audio(wav);
  const auto reference = read_audio(ref);
  constexpr size_t kLatency = 16;
  constexpr size_t kBlock = 16;
  constexpr size_t kStop = 24000 + 48000;
  const long diff = first_difference(audio.channels[0], reference.channels[0]);
  REQUIRE(diff >= 0);
  const long stop = diff - long(kLatency);
  CAPTURE(stop);
  CHECK(std::abs(stop - long(kStop)) <= long(kBlock));
  CHECK(rms_range(audio.channels[0], kLatency + 24000, 2400) > 0.1);
  CHECK(max_abs_range(audio.channels[0], kStop + kLatency + 2400, 2400) < 1e-6);
  const double band_db = high_band_energy_db(audio.channels[0], 48000.0, 5000.0);
  CAPTURE(band_db);
  CHECK(band_db <= -85.0);
}

TEST_CASE("voices: the default 20 s Max Tail stops a drone at note-off plus 20 s with the click correction") {
  Scratch tmp;
  const std::string wav = render_case(tmp, "max_tail_default", 20.6, "max_tail_default.wav",
                                      "", "max_tail.notes.txt");
  const std::string ref = render_case(tmp, "max_tail_default", 20.6, "max_tail_default_ref.wav",
                                      "", "max_tail_ref.notes.txt");
  const auto audio = read_audio(wav);
  const auto reference = read_audio(ref);
  constexpr size_t kLatency = 16;
  constexpr size_t kBlock = 16;
  constexpr size_t kStop = 24000 + 20 * 48000;
  const long diff = first_difference(audio.channels[0], reference.channels[0]);
  REQUIRE(diff >= 0);
  const long stop = diff - long(kLatency);
  CAPTURE(stop);
  CHECK(std::abs(stop - long(kStop)) <= long(kBlock));
  CHECK(rms_range(audio.channels[0], kLatency + size_t(10.0 * 48000.0), 2400) > 0.1);
  CHECK(max_abs_range(audio.channels[0], kStop + kLatency + 2400, 1000) < 1e-6);
  const double band_db = high_band_energy_db(audio.channels[0], 48000.0, 5000.0);
  CAPTURE(band_db);
  CHECK(band_db <= -85.0);
}

TEST_CASE("voices: a ringing real Modal keeps its Voice until silent") {
  Scratch tmp;
  const std::string wav = render_case(tmp, "ring_modal", 2.0, "ring_modal.wav");
  const auto audio = read_audio(wav);
  constexpr size_t kLatency = 16;
  const size_t last = last_nonzero(audio.channels[0]);
  REQUIRE(last != size_t(-1));
  const double duration = double(last + 1) - double(kLatency);
  CAPTURE(duration);
  CHECK(duration > 0.5 * 48000.0);
  CHECK(duration < 1.0 * 48000.0);
  CHECK(rms_range(audio.channels[0], kLatency + size_t(0.2 * 48000.0), 2400) > 1e-4);
  CHECK(max_abs_range(audio.channels[0], kLatency + size_t(1.0 * 48000.0), 4800) < 1e-6);
  CHECK(all_finite(audio.channels[0]));
  CHECK(all_finite(audio.channels[1]));
  const auto j = analyze(tmp, wav);
  CHECK(j["channels"][0]["nan_count"] == 0);
  CHECK(j["channels"][0]["pos_inf_count"] == 0);
  CHECK(j["channels"][0]["neg_inf_count"] == 0);
}
