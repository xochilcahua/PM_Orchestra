// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <pmo/render/notes.h>

#include <string>
#include <vector>

using namespace voices_test;

namespace {

constexpr int kLatency = 16;

std::string run_host(const Scratch& tmp, const std::string& name, const std::string& patch,
                     const std::string& notes, const std::string& buffer) {
  const std::string out = tmp(name + "_" + buffer + "_host.wav");
  const std::string err = tmp(name + "_" + buffer + "_host.err");
  const std::string cmd = fq(PMO_TESTHOST_EXE) + " --clap " + fq(PMO_CLAP_ASSET) + " " +
                          fq(patch) + " " + fq(notes) + " --seconds 0.02 --rate 48000 --host-buffer " +
                          buffer + " --out " + fq(out) + " > /dev/null 2> " + fq(err);
  REQUIRE_MESSAGE(std::system(cmd.c_str()) == 0, slurp(err));
  return out;
}

std::string run_render(const Scratch& tmp, const std::string& name, const std::string& patch,
                       const std::string& notes, const std::string& buffer) {
  const std::string out = tmp(name + "_" + buffer + "_render.wav");
  const std::string err = tmp(name + "_" + buffer + "_render.err");
  const std::string args = fq(patch) + " " + fq(notes) +
                           " --seconds 0.02 --rate 48000 --host-buffer " + buffer +
                           " --out " + fq(out);
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", err) == 0, slurp(err));
  return out;
}

void check_same_everywhere(const Scratch& tmp, const std::string& name, const std::string& patch_json,
                           const std::string& notes_text) {
  const std::string patch = tmp(name + ".json");
  const std::string notes = tmp(name + ".notes.txt");
  spit(patch, patch_json);
  spit(notes, notes_text);
  std::string reference;
  for (const char* buffer : {"1", "17", "512", "random"}) {
    const std::string rendered = slurp(run_render(tmp, name, patch, notes, buffer));
    const std::string hosted = slurp(run_host(tmp, name, patch, notes, buffer));
    CHECK(rendered.size() > 44);
    CHECK(hosted == rendered);
    if (reference.empty())
      reference = rendered;
    else
      CHECK(rendered == reference);
  }
}

Build controller_patch(int block, const char* left, const char* right, double bend_to_pitch = 1.0) {
  Build b(block, false);
  b.set("polyphony", 4).set("seed", 3);
  b.mod(1, "note_in", {{"bend_to_pitch", bend_to_pitch}}).mod(2, "audio_out");
  b.cable(1, left, 2, "left").cable(1, right, 2, "right");
  return b;
}

}

TEST_CASE("controllers: the note script parses CC 1, CC 11, CC 121 and pitch bend into controller events") {
  const auto events = pmo::render::parse_notes(
      "0 midi 176 1 64\n"
      "0 midi 176 11 32\n"
      "0 midi 224 127 127\n"
      "10 midi 144 60 100\n"
      "20 midi 176 121 0\n");
  bool mod = false, expr = false, bend = false, reset = false;
  for (const pmo::Event& e : events) {
    if (e.kind == pmo::Event::ModWheel) {
      mod = true;
      CHECK(e.channel == 0);
      CHECK(e.key == -1);
      CHECK(e.note_id == -1);
      if (std::abs(double(e.value) - 64.0 / 127.0) < 1e-6 && e.frame == 0) mod = true;
    } else if (e.kind == pmo::Event::Expression) {
      expr = true;
      CHECK(e.channel == 0);
      if (std::abs(double(e.value) - 32.0 / 127.0) < 1e-6 && e.frame == 0) expr = true;
    } else if (e.kind == pmo::Event::PitchBend) {
      bend = true;
      CHECK(e.channel == 0);
      if (std::abs(double(e.value) - 8191.0 / 8192.0) < 1e-6) bend = true;
      if (e.frame == 0)
        CHECK(std::abs(double(e.bend_semitones) - 2.0 * 8191.0 / 8192.0) < 1e-5);
    } else if (e.frame == 20 && e.kind == pmo::Event::Expression && e.value == 1.0f) {
      reset = true;
    }
  }
  CHECK(mod);
  CHECK(expr);
  CHECK(bend);
  bool rest_bend = false, rest_mod = false, rest_expr = false;
  for (const pmo::Event& e : events) {
    if (e.frame != 20) continue;
    if (e.kind == pmo::Event::PitchBend && e.value == 0.0f && e.bend_semitones == 0.0f)
      rest_bend = true;
    if (e.kind == pmo::Event::ModWheel && e.value == 0.0f) rest_mod = true;
    if (e.kind == pmo::Event::Expression && e.value == 1.0f) rest_expr = true;
  }
  CHECK(rest_bend);
  CHECK(rest_mod);
  CHECK(rest_expr);
  (void)reset;
}

TEST_CASE("controllers: note script MIDI CC 1, CC 11 and CC 121 ramp Pitch Bend, Mod Wheel and Expression") {
  Scratch tmp;
  const std::string patch = tmp("controllers_mod_expr.json");
  spit(patch, controller_patch(16, "mod_wheel", "expression").json());
  const std::string notes = tmp("controllers_mod_expr.notes.txt");
  spit(notes,
       "0 midi 176 1 0\n"
       "0 midi 176 11 127\n"
       "0 midi 144 60 100\n"
       "100 midi 176 1 127\n"
       "400 midi 176 11 0\n"
       "700 midi 176 121 0\n"
       "900 midi 128 60 64\n");
  const std::string out = tmp("controllers_mod_expr.wav");
  const std::string err = tmp("controllers_mod_expr.err");
  REQUIRE_MESSAGE(run_render_test(fq(patch) + " " + fq(notes) +
                                      " --seconds 0.02 --rate 48000 --out " + fq(out),
                                  "/dev/null", err) == 0,
                  slurp(err));
  const auto audio = read_audio(out);
  const int L = kLatency;
  auto val = [&](int channel, int sample) { return double(audio.channels[size_t(channel)][size_t(L + sample)]); };
  auto ramp = [](double from, double to, int start, int sample) {
    if (sample < start) return from;
    if (sample >= start + 240) return to;
    return from + (to - from) * double(sample - start + 1) / 240.0;
  };
  CHECK(val(0, 0) == 0.0);
  CHECK(val(1, 0) == 1.0);
  for (int n : {100, 101, 220, 339}) {
    CAPTURE(n);
    CHECK(std::abs(val(0, n) - ramp(0.0, 1.0, 100, n)) < 2e-5);
    CHECK(std::abs(val(1, n) - 1.0) < 2e-5);
  }
  for (int n : {400, 401, 520, 639}) {
    CAPTURE(n);
    CHECK(std::abs(val(0, n) - 1.0) < 2e-5);
    CHECK(std::abs(val(1, n) - ramp(1.0, 0.0, 400, n)) < 2e-5);
  }
  for (int n : {700, 701, 820, 939}) {
    CAPTURE(n);
    CHECK(std::abs(val(0, n) - ramp(1.0, 0.0, 700, n)) < 2e-5);
    CHECK(std::abs(val(1, n) - ramp(0.0, 1.0, 700, n)) < 2e-5);
  }
  {
    const std::string p = tmp("controllers_bend_off.json");
    spit(p, controller_patch(16, "pitch_bend", "pitch", 0.0).json());
    const std::string nt = tmp("controllers_bend_off.notes.txt");
    spit(nt,
         "0 midi 144 60 100\n"
         "100 midi 224 127 127\n"
         "350 midi 176 121 0\n"
         "450 midi 128 60 64\n");
    const std::string o = tmp("controllers_bend_off.wav");
    const std::string e = tmp("controllers_bend_off.err");
    REQUIRE_MESSAGE(run_render_test(fq(p) + " " + fq(nt) +
                                        " --seconds 0.02 --rate 48000 --out " + fq(o),
                                    "/dev/null", e) == 0,
                    slurp(e));
    const auto a = read_audio(o);
    const double max_bend = 8191.0 / 8192.0;
    auto b = [&](int sample) { return double(a.channels[0][size_t(L + sample)]); };
    auto pitch = [&](int sample) { return double(a.channels[1][size_t(L + sample)]); };
    CHECK(b(99) == 0.0);
    CHECK(std::abs(b(100) - max_bend / 240.0) < 2e-5);
    CHECK(std::abs(b(339) - max_bend) < 1e-5);
    for (int n : {100, 150, 339, 349, 350, 589, 650}) CHECK(pitch(n) == 60.0);
    CHECK(std::abs(b(350) - (max_bend - max_bend / 240.0)) < 2e-5);
    CHECK(std::abs(b(589)) < 1e-5);
  }
  {
    const std::string p = tmp("controllers_bend_on.json");
    spit(p, controller_patch(16, "pitch_bend", "pitch", 1.0).json());
    const std::string nt = tmp("controllers_bend_on.notes.txt");
    spit(nt,
         "0 midi 144 60 100\n"
         "100 midi 224 127 127\n"
         "350 midi 176 121 0\n"
         "450 midi 128 60 64\n");
    const std::string o = tmp("controllers_bend_on.wav");
    const std::string e = tmp("controllers_bend_on.err");
    REQUIRE_MESSAGE(run_render_test(fq(p) + " " + fq(nt) +
                                        " --seconds 0.02 --rate 48000 --out " + fq(o),
                                    "/dev/null", e) == 0,
                    slurp(e));
    const auto a = read_audio(o);
    const double max_bend = 8191.0 / 8192.0;
    auto pitch = [&](int sample) { return double(a.channels[1][size_t(L + sample)]); };
    CHECK(std::abs(pitch(99) - 60.0) < 1e-5);
    CHECK(std::abs(pitch(100) - (60.0 + 2.0 * max_bend)) < 1e-5);
    CHECK(std::abs(pitch(349) - (60.0 + 2.0 * max_bend)) < 1e-5);
    CHECK(std::abs(pitch(350) - 60.0) < 1e-5);
  }
}

TEST_CASE("controllers: MIDI, CLAP host and note script agree bit for bit at every host buffer") {
  Scratch tmp;
  const std::string mod_patch = controller_patch(16, "mod_wheel", "expression").json();
  const std::string mod_notes =
      "0 midi 176 1 0\n"
      "0 midi 176 11 127\n"
      "0 midi 144 60 100\n"
      "100 midi 176 1 127\n"
      "150 midi 176 11 0\n"
      "350 midi 176 121 0\n"
      "450 midi 128 60 64\n";
  check_same_everywhere(tmp, "controllers_mod_expr", mod_patch, mod_notes);
  check_same_everywhere(tmp, "controllers_bend", controller_patch(16, "pitch_bend", "pitch", 0.0).json(),
                        "0 midi 144 60 100\n"
                        "100 midi 224 127 127\n"
                        "350 midi 176 121 0\n"
                        "450 midi 128 60 64\n");
  check_same_everywhere(tmp, "controllers_mpe",
                        controller_patch(16, "pitch_bend", "mod_wheel", 0.0).json(),
                        "0 mpe 176 1 64\n"
                        "0 mpe 176 11 64\n"
                        "0 mpe 145 60 100\n"
                        "0 mpe 146 64 100\n"
                        "100 mpe 224 127 127\n"
                        "200 mpe 176 121 0\n"
                        "300 mpe 129 60 64\n"
                        "300 mpe 130 64 64\n");
}

TEST_CASE("controllers: MPE manager CC 1, CC 11, pitch bend and CC 121 reach every note of the zone") {
  Scratch tmp;
  const std::string patch = tmp("mpe_manager.json");
  spit(patch, controller_patch(16, "mod_wheel", "expression", 0.0).json());
  const std::string notes = tmp("mpe_manager.notes.txt");
  spit(notes,
       "0 mpe 176 1 64\n"
       "0 mpe 176 11 64\n"
       "0 mpe 145 60 100\n"
       "0 mpe 146 64 100\n"
       "150 mpe 176 1 0\n"
       "450 mpe 176 121 0\n"
       "800 mpe 129 60 64\n"
       "800 mpe 130 64 64\n");
  const std::string out = tmp("mpe_manager.wav");
  const std::string err = tmp("mpe_manager.err");
  REQUIRE_MESSAGE(run_render_test(fq(patch) + " " + fq(notes) +
                                      " --seconds 0.02 --rate 48000 --out " + fq(out),
                                  "/dev/null", err) == 0,
                  slurp(err));
  const auto audio = read_audio(out);
  const int L = kLatency;
  const double value = 64.0 / 127.0;
  auto left = [&](int n) { return double(audio.channels[0][size_t(L + n)]); };
  auto right = [&](int n) { return double(audio.channels[1][size_t(L + n)]); };
  CHECK(std::abs(left(0) - 2.0 * value) < 1e-5);
  CHECK(std::abs(right(0) - 2.0 * value) < 1e-5);
  CHECK(std::abs(left(100) - 2.0 * value) < 1e-5);
  CHECK(std::abs(left(390)) < 1e-5);
  CHECK(std::abs(left(500)) < 1e-5);
  CHECK(std::abs(right(100) - 2.0 * value) < 1e-5);
  CHECK(std::abs(right(449) - 2.0 * value) < 1e-5);
  CHECK(std::abs(right(450) - (2.0 * value + (2.0 - 2.0 * value) / 240.0)) < 2e-5);
  CHECK(std::abs(right(690) - 2.0) < 1e-5);
  {
    const std::string p = tmp("mpe_bend.json");
    spit(p, controller_patch(16, "pitch_bend", "pitch", 0.0).json());
    const std::string nt = tmp("mpe_bend.notes.txt");
    spit(nt,
         "0 mpe 145 60 100\n"
         "0 mpe 146 64 100\n"
         "100 mpe 224 127 127\n"
         "350 mpe 176 121 0\n"
         "500 mpe 129 60 64\n"
         "500 mpe 130 64 64\n");
    const std::string o = tmp("mpe_bend.wav");
    const std::string e = tmp("mpe_bend.err");
    REQUIRE_MESSAGE(run_render_test(fq(p) + " " + fq(nt) +
                                        " --seconds 0.02 --rate 48000 --out " + fq(o),
                                    "/dev/null", e) == 0,
                    slurp(e));
    const auto a = read_audio(o);
    const double max_bend = 8191.0 / 8192.0;
    auto bend = [&](int n) { return double(a.channels[0][size_t(L + n)]); };
    auto pitch = [&](int n) { return double(a.channels[1][size_t(L + n)]); };
    CHECK(bend(99) == 0.0);
    CHECK(std::abs(bend(100) - 2.0 * max_bend / 240.0) < 2e-5);
    CHECK(std::abs(bend(339) - 2.0 * max_bend) < 1e-4);
    CHECK(std::abs(pitch(339) - 124.0) < 1e-4);
    CHECK(std::abs(bend(589)) < 1e-5);
    CHECK(std::abs(pitch(589) - 124.0) < 1e-4);
  }
}

TEST_CASE("controllers: an old Patch with raw MIDI bend, RPN, pressure and CC 74 sounds bit-identical") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 4).set("seed", 3);
  b.mod(1, "note_in").mod(2, "audio_out");
  b.cable(1, "pitch", 2, "left").cable(1, "pressure", 2, "right");
  const std::string patch = tmp("legacy.json");
  const std::string notes = tmp("legacy.notes.txt");
  const std::string out = tmp("legacy.wav");
  const std::string err = tmp("legacy.err");
  spit(patch, b.json());
  spit(notes,
       "0 midi 176 101 0\n"
       "0 midi 176 100 0\n"
       "0 midi 176 6 12\n"
       "0 midi 224 0 64\n"
       "100 midi 144 60 100\n"
       "110 midi 208 32 0\n"
       "300 midi 224 127 127\n"
       "400 midi 176 74 64\n"
       "500 midi 128 60 64\n");
  REQUIRE_MESSAGE(run_render_test(fq(patch) + " " + fq(notes) +
                                      " --seconds 0.02 --rate 48000 --out " + fq(out),
                                  "/dev/null", err) == 0,
                  slurp(err));
  CHECK(sha256_hex(slurp(out)) == "896d6c51319aeb76fcf281d2b6cf7424a0f42ea2ec0f122ae638e1c649f13fe7");
}
