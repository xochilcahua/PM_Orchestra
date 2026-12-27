// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

using namespace voices_test;

TEST_CASE("voices: the Voice Guard catches a NaN phase through pmo::math sin") {
  Scratch tmp;
  const std::string faulty = render_case(tmp, "nan_phase", 0.5, "phase.wav", "", "nan.notes.txt", "phase.err");
  CHECK(slurp(tmp("phase.err")).find("voice guard") != std::string::npos);
  const auto a = read_audio(faulty);
  CHECK(all_finite(a.channels[0]));
  CHECK(all_finite(a.channels[1]));
  const auto j = analyze(tmp, faulty);
  CHECK(j["channels"][0]["nan_count"] == 0);
  CHECK(j["channels"][0]["pos_inf_count"] == 0);
  CHECK(j["channels"][0]["neg_inf_count"] == 0);
  CHECK(j["channels"][1]["nan_count"] == 0);
  CHECK(j["channels"][1]["pos_inf_count"] == 0);
  CHECK(j["channels"][1]["neg_inf_count"] == 0);
}

TEST_CASE("voices: the Voice Guard silences a NaN Voice, resets its Lane and reports it") {
  Scratch tmp;
  const std::string faulty = render_case(tmp, "nan", 0.5, "fault.wav", "", "nan.notes.txt", "fault.err");
  const std::string ref = render_case(tmp, "nan", 0.5, "ref.wav", "", "nan_without.notes.txt", "ref.err");
  const std::string fresh = render_case(tmp, "nan", 0.5, "fresh.wav", "", "nan_fresh.notes.txt", "fresh.err");
  const std::string fault_err = slurp(tmp("fault.err"));
  const std::string ref_err = slurp(tmp("ref.err"));
  CHECK(fault_err.find("voice guard") != std::string::npos);
  CHECK(ref_err.find("voice guard") == std::string::npos);

  const auto a = read_audio(faulty);
  const auto b = read_audio(ref);
  const auto c = read_audio(fresh);
  REQUIRE(a.channels[0].size() == b.channels[0].size());
  REQUIRE(a.channels[0].size() == c.channels[0].size());
  CHECK(all_finite(a.channels[0]));
  CHECK(all_finite(a.channels[1]));
  CHECK(first_difference(a.channels[1], b.channels[1]) == -1);
  CHECK(rms_range(a.channels[0], 1016, 240) > 0.1);
  CHECK(max_abs_range(a.channels[0], 4832, 6016 - 4832) == 0.0);
  for (size_t i = 6016; i < a.channels[0].size(); ++i) {
    CAPTURE(i);
    REQUIRE(a.channels[0][i] == c.channels[0][i]);
  }
  const auto j = analyze(tmp, faulty);
  CHECK(j["channels"][0]["nan_count"] == 0);
  CHECK(j["channels"][0]["pos_inf_count"] == 0);
  CHECK(j["channels"][0]["neg_inf_count"] == 0);
  CHECK(j["channels"][1]["nan_count"] == 0);
  CHECK(j["channels"][1]["pos_inf_count"] == 0);
  CHECK(j["channels"][1]["neg_inf_count"] == 0);
}

TEST_CASE("voices: Voice Guard in Mono keeps Sum buffer NaN out of the fallback note") {
  const pmo::Patch patch = Build(16, false)
                               .set("polyphony", 1)
                               .set("mono", true)
                               .mod(1, "note_in")
                               .mod(2, "t37_nan", {{"key", 64.0}, {"at", 0.0}})
                               .mod(3, "voice_mix", {{"max_tail", 0.0}})
                               .mod(4, "audio_out")
                               .cable(1, "velocity", 2, "in")
                               .cable(1, "pitch", 2, "pitch")
                               .cable(2, "out", 3, "left", 0.5)
                               .cable(3, "left", 4, "left")
                               .cable(3, "right", 4, "right")
                               .patch();
  auto engine = t13::make_engine(patch, 48000.0);
  std::vector<int> ended_keys;
  engine->set_note_end_callback(&ended_keys, [](void* ctx, const pmo::NoteEnd& note) {
    static_cast<std::vector<int>*>(ctx)->push_back(note.key);
  });
  pmo::Event hold_60{};
  hold_60.kind = pmo::Event::NoteOn;
  hold_60.frame = 0;
  hold_60.port = 0;
  hold_60.channel = 0;
  hold_60.key = 60;
  hold_60.note_id = 1;
  hold_60.velocity = 0.5f;
  pmo::Event bad_64 = hold_60;
  bad_64.frame = 32;
  bad_64.key = 64;
  bad_64.note_id = 2;
  bad_64.velocity = 0.8f;
  const Stereo out = t13::run(*engine, 160,
                              Options{.rate = 48000.0,
                                      .events = {hold_60, bad_64},
                                      .sizes = t13::fixed(16)});
  CHECK(all_finite(out.l));
  CHECK(all_finite(out.r));
  CHECK(engine->voice_guard_events() == 1);
  CHECK(ended_keys == std::vector<int>{64});
  CHECK(out.l[140] > 0.1f);
}
