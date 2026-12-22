// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

using namespace voices_test;

namespace {
double db20(double x) { return 20.0 * std::log10(std::max(x, 1e-300)); }
}

TEST_CASE("voices: Voice Mix centre Pan is -3.01 dB on each side") {
  Scratch tmp;
  const std::string wav = render_case(tmp, "pan", 0.2, "pan.wav");
  const auto audio = read_audio(wav);
  const float left = audio.channels[0][100];
  const float right = audio.channels[1][100];
  const double dl = db20(double(left)), dr = db20(double(right));
  CAPTURE(left);
  CAPTURE(right);
  CAPTURE(dl);
  CAPTURE(dr);
  CHECK(std::abs(dl + 3.010299956639812) <= 0.01);
  CHECK(std::abs(dr + 3.010299956639812) <= 0.01);
  const auto j = analyze(tmp, wav);
  CHECK(j["channels"][0]["nan_count"] == 0);
  CHECK(j["channels"][1]["nan_count"] == 0);
}

TEST_CASE("voices: Voice Mix has stereo Left and Right Outlets and applies the Pan law per Voice") {
  Scratch tmp;
  const std::string wav = render_case(tmp, "pan_stereo", 0.2, "pan_stereo.wav");
  const auto audio = read_audio(wav);
  const double left = double(audio.channels[0][100]);
  const double right = double(audio.channels[1][100]);
  CAPTURE(left);
  CAPTURE(right);
  CHECK(std::abs(left - std::sqrt(0.5)) < 0.001);
  CHECK(std::abs(right - 0.5 * std::sqrt(0.5)) < 0.001);
  CHECK(std::abs(db20(left) + 3.010299956639812) <= 0.01);
  CHECK(std::abs(db20(right) + 9.030899869919436) <= 0.01);
}
