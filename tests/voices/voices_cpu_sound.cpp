// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

using namespace voices_test;

namespace {

std::string render_sha(const Scratch& tmp, const std::string& tag, const std::string& patch,
                       const std::string& notes, double seconds, const std::string& extra = "") {
  const std::string out = tmp(tag + ".wav");
  const std::string err = tmp(tag + ".err");
  std::string args = fq(patch) + " " + fq(notes) + " --seconds " + std::to_string(seconds) +
                     " --rate 48000 --out " + fq(out);
  if (!extra.empty()) args += " " + extra;
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", err) == 0, slurp(err));
  return sha256_hex(slurp(out));
}

std::string write_patch(const Scratch& tmp, const std::string& name, const Build& b) {
  const std::string path = tmp(name + ".json");
  spit(path, b.json());
  return path;
}

std::string write_notes(const Scratch& tmp, const std::string& name, const std::string& text) {
  const std::string path = tmp(name + ".notes.txt");
  spit(path, text);
  return path;
}

}

TEST_CASE("voices cpu: the determinism Patch keeps its golden SHA-256") {
  Scratch tmp;
  const std::string h = render_sha(tmp, "det", fixture("cases/determinism.json"),
                                   fixture("cases/determinism.notes.txt"), 0.5,
                                   "--seed 9 --host-buffer 512");
  MESSAGE("determinism SHA-256 " << h);
  CHECK(h == "44d02a258f914324c26e18b5cee85c562e1d233cd47c6fd81924a1869176842d");
}

TEST_CASE("voices cpu: the cpu Patch keeps its golden SHA-256") {
  Scratch tmp;
  const std::string h = render_sha(tmp, "cpu", fixture("cases/cpu.json"),
                                   fixture("cases/cpu.notes.txt"), 0.5);
  MESSAGE("cpu SHA-256 " << h);
  CHECK(h == "eee384c435778b9d1267d824a7f681f4f387d4ac0e95884b50e18c1feb7b7f57");
}

TEST_CASE("voices cpu: a moving per-Voice Pan keeps its golden SHA-256") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 8).set("seed", 5)
      .mod(1, "note_in").mod(2, "t37_osc", {{"level", 0.5}}).mod(3, "voice_mix")
      .mod(4, "audio_out")
      .cable(1, "pitch", 2, "pitch")
      .cable(1, "velocity", 3, "left")
      .cable(1, "gate", 3, "right")
      .cable(2, "out", 3, "pan")
      .cable(3, "left", 4, "left")
      .cable(3, "right", 4, "right");
  const std::string patch = write_patch(tmp, "moving_pan", b);
  const std::string notes = write_notes(tmp, "moving_pan",
                                        "0 note_on 60 0.8\n33 note_on 64 0.5\n700 note_off 60 0.3\n");
  const std::string h = render_sha(tmp, "moving_pan", patch, notes, 0.05);
  MESSAGE("moving pan SHA-256 " << h);
  CHECK(h == "cf4e64b23fbea9f0400925897bdf1ad850b006307bdec9c74ab11df5d404cfde");
}

TEST_CASE("voices cpu: automatic summing into Audio Out keeps its golden SHA-256") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 8).set("seed", 7)
      .mod(1, "note_in").mod(2, "audio_out")
      .cable(1, "pitch", 2, "left")
      .cable(1, "velocity", 2, "right");
  const std::string patch = write_patch(tmp, "auto_sum", b);
  const std::string notes = write_notes(tmp, "auto_sum",
                                        "0 note_on 48 0.8\n9 note_on 55 0.4\n500 expr 48 tuning 0.25\n");
  const std::string h = render_sha(tmp, "auto_sum", patch, notes, 0.05);
  MESSAGE("auto sum SHA-256 " << h);
  CHECK(h == "a09b2f694664141cf65f3dc819d7ada7bf5c43fb14eb7b5bb85d6738ca01d9fa");
}

TEST_CASE("voices cpu: a constant once-per-Patch Pan keeps its golden SHA-256") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 8).set("seed", 11)
      .mod(1, "note_in").mod(2, "t13_const", {{"value", 0.25}}).mod(3, "voice_mix")
      .mod(4, "audio_out")
      .cable(1, "pitch", 3, "left")
      .cable(1, "velocity", 3, "right")
      .cable(2, "out", 3, "pan")
      .cable(3, "left", 4, "left")
      .cable(3, "right", 4, "right");
  const std::string patch = write_patch(tmp, "const_pan", b);
  const std::string notes = write_notes(tmp, "const_pan",
                                        "0 note_on 50 0.8\n5 note_on 53 0.5\n400 note_off 50 0.3\n");
  const std::string h = render_sha(tmp, "const_pan", patch, notes, 0.05);
  MESSAGE("const pan SHA-256 " << h);
  CHECK(h == "fafefef163e06d992dd9ee972d7965e0ae4a4e56727b261dac54f973a0d0d636");
}

TEST_CASE("voices cpu: a clamped per-Voice Pan keeps its golden SHA-256") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 8).set("seed", 13)
      .mod(1, "note_in").mod(2, "t37_pan").mod(3, "voice_mix").mod(4, "audio_out")
      .cable(1, "pitch", 2, "pitch")
      .cable(1, "velocity", 3, "left")
      .cable(1, "gate", 3, "right")
      .cable(2, "out", 3, "pan")
      .cable(3, "left", 4, "left")
      .cable(3, "right", 4, "right");
  const std::string patch = write_patch(tmp, "clamped_pan", b);
  const std::string notes = write_notes(tmp, "clamped_pan",
                                        "0 note_on 48 0.8\n3 note_on 72 0.4\n300 note_off 48 0.3\n");
  const std::string h = render_sha(tmp, "clamped_pan", patch, notes, 0.05);
  MESSAGE("clamped pan SHA-256 " << h);
  CHECK(h == "c549f9eb0a97cb64c59ade1dae962e13714781e061d0a13af335eb677b4b7b9f");
}
