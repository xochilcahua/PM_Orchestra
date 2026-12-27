// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <pmo/dsp/pan.h>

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

TEST_CASE("voices: Voice Mix sums all Lane Groups with Cable Amount, two Cables, and Pan amount") {
  auto held_notes = [](int poly) {
    std::vector<pmo::Event> events;
    for (int k = 0; k < poly; ++k) {
      pmo::Event e{};
      e.kind = pmo::Event::NoteOn;
      e.frame = 0;
      e.port = 0;
      e.channel = 0;
      e.key = 40 + k;
      e.note_id = k + 1;
      e.velocity = 0.015f * float(k + 1);
      events.push_back(e);
    }
    return events;
  };
  auto render_patch = [](const pmo::Patch& p, std::vector<pmo::Event> events) {
    auto engine = t13::make_engine(p, 48000.0);
    return t13::run(*engine, 64,
                    Options{.rate = 48000.0, .events = std::move(events), .sizes = t13::fixed(16)});
  };
  float center_l = 0.0f, center_r = 0.0f;
  pmo::dsp::equal_power_pan(0.0f, center_l, center_r);
  for (int poly : {8, 32}) {
    CAPTURE(poly);
    const auto events = held_notes(poly);
    double sum_vel = 0.0;
    double sum_pan_l = 0.0;
    double sum_pan_r = 0.0;
    const int split = 40 + poly / 2;
    for (int k = 0; k < poly; ++k) {
      const float vel = 0.015f * float(k + 1);
      sum_vel += double(vel);
      float gl = 0.0f, gr = 0.0f;
      pmo::dsp::equal_power_pan((40 + k) < split ? -0.5f : 0.5f, gl, gr);
      sum_pan_l += double(vel * gl);
      sum_pan_r += double(vel * gr);
    }

    const pmo::Patch amount_direct = Build(16, false)
                                         .set("polyphony", poly)
                                         .mod(1, "note_in")
                                         .mod(2, "voice_mix", {{"max_tail", 0.0}})
                                         .mod(3, "audio_out")
                                         .cable(1, "velocity", 2, "left", 0.5)
                                         .cable(2, "left", 3, "left")
                                         .cable(2, "right", 3, "right")
                                         .patch();
    const pmo::Patch amount_vca = Build(16, false)
                                      .set("polyphony", poly)
                                      .mod(1, "note_in")
                                      .mod(4, "vca", {{"gain", 0.5}})
                                      .mod(2, "voice_mix", {{"max_tail", 0.0}})
                                      .mod(3, "audio_out")
                                      .cable(1, "velocity", 4, "in")
                                      .cable(4, "out", 2, "left")
                                      .cable(2, "left", 3, "left")
                                      .cable(2, "right", 3, "right")
                                      .patch();
    const Stereo got_amount = render_patch(amount_direct, events);
    const Stereo want_amount = render_patch(amount_vca, events);
    CHECK(got_amount.l[32] == want_amount.l[32]);
    CHECK(got_amount.r[32] == want_amount.r[32]);
    CHECK(double(got_amount.l[32]) == doctest::Approx(sum_vel * 0.5 * double(center_l)).epsilon(1e-5));

    const pmo::Patch two_direct = Build(16, false)
                                      .set("polyphony", poly)
                                      .mod(1, "note_in")
                                      .mod(2, "voice_mix", {{"max_tail", 0.0}})
                                      .mod(3, "audio_out")
                                      .cable(1, "velocity", 2, "left", 1.0)
                                      .cable(1, "velocity", 2, "left", 0.5)
                                      .cable(2, "left", 3, "left")
                                      .cable(2, "right", 3, "right")
                                      .patch();
    const pmo::Patch two_mixer = Build(16, false)
                                     .set("polyphony", poly)
                                     .mod(1, "note_in")
                                     .mod(4, "vca", {{"gain", 0.5}})
                                     .mod(5, "mixer",
                                          {{"level1", 0.0},
                                           {"level2", 0.0},
                                           {"pan1", -1.0},
                                           {"pan2", -1.0},
                                           {"offset", 0.0}})
                                     .mod(2, "voice_mix", {{"max_tail", 0.0}})
                                     .mod(3, "audio_out")
                                     .cable(1, "velocity", 4, "in")
                                     .cable(1, "velocity", 5, "in1_l")
                                     .cable(4, "out", 5, "in2_l")
                                     .cable(5, "left", 2, "left")
                                     .cable(2, "left", 3, "left")
                                     .cable(2, "right", 3, "right")
                                     .patch();
    const Stereo got_two = render_patch(two_direct, events);
    const Stereo want_two = render_patch(two_mixer, events);
    CHECK(got_two.l[32] == doctest::Approx(want_two.l[32]).epsilon(1e-5));
    CHECK(got_two.r[32] == doctest::Approx(want_two.r[32]).epsilon(1e-5));
    CHECK(double(got_two.l[32]) == doctest::Approx(sum_vel * 1.5 * double(center_l)).epsilon(1e-5));

    const pmo::Patch pan_direct = Build(16, false)
                                      .set("polyphony", poly)
                                      .mod(1, "note_in")
                                      .mod(4, "t37_pan", {{"split", double(split)}})
                                      .mod(2, "voice_mix", {{"max_tail", 0.0}})
                                      .mod(3, "audio_out")
                                      .cable(1, "pitch", 4, "pitch")
                                      .cable(4, "out", 2, "pan", 0.5)
                                      .cable(1, "velocity", 2, "left")
                                      .cable(2, "left", 3, "left")
                                      .cable(2, "right", 3, "right")
                                      .patch();
    const pmo::Patch pan_vca = Build(16, false)
                                   .set("polyphony", poly)
                                   .mod(1, "note_in")
                                   .mod(4, "t37_pan", {{"split", double(split)}})
                                   .mod(5, "vca", {{"gain", 0.5}})
                                   .mod(2, "voice_mix", {{"max_tail", 0.0}})
                                   .mod(3, "audio_out")
                                   .cable(1, "pitch", 4, "pitch")
                                   .cable(4, "out", 5, "in")
                                   .cable(5, "out", 2, "pan")
                                   .cable(1, "velocity", 2, "left")
                                   .cable(2, "left", 3, "left")
                                   .cable(2, "right", 3, "right")
                                   .patch();
    const Stereo got_pan = render_patch(pan_direct, events);
    const Stereo want_pan = render_patch(pan_vca, events);
    CHECK(got_pan.l[32] == want_pan.l[32]);
    CHECK(got_pan.r[32] == want_pan.r[32]);
    CHECK(double(got_pan.l[32]) == doctest::Approx(sum_pan_l).epsilon(1e-5));
    CHECK(double(got_pan.r[32]) == doctest::Approx(sum_pan_r).epsilon(1e-5));
  }
}
