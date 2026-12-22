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

std::string polyphony_patch(const Scratch& tmp, const std::string& name, int polyphony) {
  nlohmann::json j = nlohmann::json::parse(slurp(fixture("cases/fx_nan.json")));
  j["settings"]["polyphony"] = polyphony;
  const std::string path = tmp(name + ".json");
  spit(path, j.dump(2));
  return path;
}

Build nan_inject_patch(float nan_key) {
  Build b(16, false);
  b.set("polyphony", 8).set("seed", 3)
      .mod(1, "note_in").mod(2, "t37_osc", {{"level", 0.5}})
      .mod(3, "t37_nan", {{"key", nan_key}, {"at", 0.1}})
      .mod(4, "t37_pan", {{"split", 62.0}})
      .mod(5, "voice_mix").mod(6, "audio_out")
      .cable(1, "pitch", 2, "pitch")
      .cable(2, "out", 3, "in")
      .cable(1, "pitch", 3, "pitch")
      .cable(1, "pitch", 4, "pitch")
      .cable(3, "out", 5, "left")
      .cable(4, "out", 5, "pan")
      .cable(5, "left", 6, "left")
      .cable(5, "right", 6, "right");
  return b;
}

}

TEST_CASE("voices cpu: a mid-block Note In reset keeps the main render bit-identical") {
  Scratch tmp;
  const std::string notes = fixture("cases/fx_nan.notes.txt");
  for (int polyphony : {8, 16}) {
    const std::string patch = polyphony_patch(tmp, "fx_nan_" + std::to_string(polyphony), polyphony);
    const std::string expected = "c69945a1ee0987254107dbbb92f301e533ef78063b6f1bc024ce86707e381f00";
    for (const char* host : {"1", "37", "512", "random"}) {
      CAPTURE(polyphony);
      CAPTURE(host);
      const std::string h = render_sha(tmp, "fx_nan_" + std::to_string(polyphony) + "_" + host,
                                       patch, notes, 0.25,
                                       std::string("--seed 9 --host-buffer ") + host);
      MESSAGE("fx_nan polyphony " << polyphony << " host " << host << " SHA-256 " << h);
      CHECK(h == expected);
    }
  }
}

TEST_CASE("voices cpu: a NaN in one Voice leaves every other Voice bit-identical") {
  Scratch tmp;
  const std::string notes = write_notes(
      tmp, "other_voice",
      "0 note_on 60 0.8\n0 note_on 64 0.8\n0 note_on 68 0.8\n0 note_on 72 0.8\n0 note_on 76 0.8\n");
  const std::string bad_patch = write_patch(tmp, "bad", nan_inject_patch(60.0f));
  const std::string clean_patch = write_patch(tmp, "clean", nan_inject_patch(127.0f));
  const std::string bad_out = tmp("bad.wav");
  const std::string clean_out = tmp("clean.wav");
  const std::string bad_err = tmp("bad.err");
  REQUIRE_MESSAGE(run_render_test(fq(bad_patch) + " " + fq(notes) +
                                      " --seconds 0.25 --rate 48000 --out " + fq(bad_out),
                                  "/dev/null", bad_err) == 0,
                  slurp(bad_err));
  REQUIRE_MESSAGE(run_render_test(fq(clean_patch) + " " + fq(notes) +
                                      " --seconds 0.25 --rate 48000 --out " + fq(clean_out),
                                  "/dev/null", tmp("clean.err")) == 0,
                  slurp(tmp("clean.err")));
  CHECK(slurp(bad_err).find("voice guard") != std::string::npos);
  const auto bad = read_audio(bad_out);
  const auto clean = read_audio(clean_out);
  REQUIRE(bad.channels[1].size() == clean.channels[1].size());
  CHECK(first_difference(bad.channels[1], clean.channels[1]) == -1);
}

TEST_CASE("voices cpu: Note In outlets of a guarded Lane are cleared before the next block") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 8).set("seed", 3)
      .mod(1, "note_in").mod(2, "t37_nan", {{"key", 60.0}, {"at", 0.1}})
      .mod(3, "t37_note_in_probe").mod(4, "voice_mix").mod(5, "audio_out")
      .cable(1, "pitch", 2, "in")
      .cable(1, "pitch", 2, "pitch")
      .cable(1, "pitch", 3, "in")
      .cable(2, "out", 4, "left")
      .cable(3, "out", 4, "right")
      .cable(4, "left", 5, "left")
      .cable(4, "right", 5, "right");
  const std::string patch = write_patch(tmp, "note_in_probe", b);
  const std::string notes = write_notes(
      tmp, "note_in_probe",
      "0 note_on 60 0.8\n0 note_on 64 0.8\n0 note_on 68 0.8\n0 note_on 72 0.8\n0 note_on 76 0.8\n");
  const std::string h = render_sha(tmp, "note_in_probe", patch, notes, 0.25, "--seed 9");
  MESSAGE("note in probe SHA-256 " << h);
  CHECK(h == "b3fe4b173c8f24af26d4beaad3510a35938d7620be9a87b388e4778818cff9dc");
}

TEST_CASE("voices cpu: a moving once-per-Patch Pan changes output across frames") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 4).set("seed", 17)
      .mod(1, "note_in").mod(2, "t37_osc", {{"level", 1.0}})
      .mod(3, "voice_mix").mod(4, "audio_out")
      .cable(1, "velocity", 3, "left")
      .cable(1, "gate", 3, "right")
      .cable(2, "out", 3, "pan")
      .cable(2, "out", 4, "right")
      .cable(3, "left", 4, "left")
      .cable(3, "right", 4, "right");
  const std::string patch = write_patch(tmp, "shared_pan", b);
  const std::string notes = write_notes(tmp, "shared_pan", "0 note_on 60 0.8\n");
  const std::string h = render_sha(tmp, "shared_pan", patch, notes, 0.05);
  MESSAGE("shared moving pan SHA-256 " << h);
  CHECK(h == "64fb6c1ca5d04283241da512de62f9337f19439208729fa4845ecb722154c607");
}
