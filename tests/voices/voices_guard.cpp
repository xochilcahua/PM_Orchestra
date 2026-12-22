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
