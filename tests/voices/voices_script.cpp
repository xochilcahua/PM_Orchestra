// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

using namespace voices_test;

namespace {
int render_notes(const Scratch& tmp, const std::string& patch, const std::string& notesText,
                 const std::string& name, std::string* errOut = nullptr) {
  const std::string notes = tmp(name + ".notes.txt");
  const std::string out = tmp(name + ".wav");
  const std::string err = tmp(name + ".err");
  spit(notes, notesText);
  const std::string args = fq(patch) + " " + fq(notes) + " --seconds 0.02 --rate 48000 --out " + fq(out);
  const int rc = run_render_test(args, "/dev/null", err);
  if (errOut != nullptr) *errOut = slurp(err);
  return rc;
}
}

TEST_CASE("voices: the note script parses comments, blanks and MIDI lines and rejects bad input") {
  Scratch tmp;
  const std::string patch = fixture("cases/pan.json");
  std::string err;
  CHECK(render_notes(tmp, patch, "# a comment\n\n0 note_on 60 0.8\n10 note_off 60 0.5\n", "ok", &err) == 0);
  CHECK(render_notes(tmp, patch, "0 note_on 60 0.8\n10 midi 144 60 100\n", "midi", &err) == 0);
  CHECK(render_notes(tmp, patch, "0 note_on 60 0.8\n10 mpe 225 127 127\n", "mpe", &err) == 0);
  CHECK(render_notes(tmp, patch, "0 midi 144 60 100\n", "midi_only", &err) == 0);
  CHECK(render_notes(tmp, patch, "0 midi 1 2 3\n", "badstatus", &err) != 0);
  CHECK(render_notes(tmp, patch, "0 midi 144 60\n", "shortmidi", &err) != 0);
  CHECK(render_notes(tmp, patch, "0 note_on 60 0.8\n10 slot 0 0.5\n", "slot", &err) == 0);
  CHECK(render_notes(tmp, patch, "0 note_on 60 0.8\n10 mod 0 0.1 id=10\n", "mod", &err) == 0);
  CHECK(render_notes(tmp, patch, "0 note_on 60 0.8\n10 mod 0 0.1 port=-1 channel=-1 key=-1 id=-1\n", "modw", &err) == 0);
  CHECK(render_notes(tmp, patch, "0 note_on 200 0.8\n", "badkey", &err) != 0);
  CHECK(render_notes(tmp, patch, "0 note_on 60 2.0\n", "badvel", &err) != 0);
  CHECK(render_notes(tmp, patch, "10 note_off 60 0.5\n", "offwithouton", &err) == 0);
}

TEST_CASE("voices: MIDI script lines apply in sample order and mpe resets ranges at its own time") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 4)
      .set("seed", 3)
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "pitch", 2, "left");
  const std::string patch = tmp("midi_order.json");
  spit(patch, b.json());
  {
    const std::string notes = tmp("midi_order.notes.txt");
    const std::string out = tmp("midi_order.wav");
    spit(notes,
         "200 midi 176 101 0\n"
         "201 midi 176 100 0\n"
         "202 midi 176 6 12\n"
         "100 midi 224 0 0\n"
         "100 midi 144 60 100\n");
    const std::string args = fq(patch) + " " + fq(notes) +
                             " --seconds 0.02 --rate 48000 --out " + fq(out);
    REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp("midi_order.err")) == 0,
                    slurp(tmp("midi_order.err")));
    const auto audio = read_audio(out);
    CHECK(std::abs(double(audio.channels[0][16 + 101]) - 58.0) < 1e-5);
    CHECK(std::abs(double(audio.channels[0][16 + 201]) - 58.0) < 1e-5);
    CHECK(std::abs(double(audio.channels[0][16 + 202]) - 48.0) < 1e-5);
  }
  {
    const std::string notes = tmp("mpe_time.notes.txt");
    const std::string out = tmp("mpe_time.wav");
    spit(notes,
         "100 mpe 208 0 0\n"
         "0 midi 176 101 0\n"
         "0 midi 176 100 0\n"
         "0 midi 176 6 12\n"
         "0 midi 224 0 0\n"
         "0 midi 144 60 100\n");
    const std::string args = fq(patch) + " " + fq(notes) +
                             " --seconds 0.02 --rate 48000 --out " + fq(out);
    REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp("mpe_time.err")) == 0,
                    slurp(tmp("mpe_time.err")));
    const auto audio = read_audio(out);
    CHECK(std::abs(double(audio.channels[0][16 + 50]) - 48.0) < 1e-5);
    CHECK(std::abs(double(audio.channels[0][16 + 100]) - 58.0) < 1e-5);
    CHECK(std::abs(double(audio.channels[0][16 + 150]) - 58.0) < 1e-5);
  }
}

TEST_CASE("voices: MIDI script lines apply RPN 6 and release velocity") {
  Scratch tmp;
  {
    Build b(16, false);
    b.set("polyphony", 4)
        .set("seed", 3)
        .mod(1, "note_in")
        .mod(2, "audio_out")
        .cable(1, "pitch", 2, "left");
    const std::string patch = tmp("rpn6.json");
    const std::string notes = tmp("rpn6.notes.txt");
    const std::string out = tmp("rpn6.wav");
    spit(patch, b.json());
    spit(notes,
         "0 mpe 176 101 0\n"
         "0 mpe 176 100 6\n"
         "0 mpe 176 6 2\n"
         "10 mpe 227 0 0\n"
         "100 mpe 147 60 100\n");
    const std::string args = fq(patch) + " " + fq(notes) +
                             " --seconds 0.02 --rate 48000 --out " + fq(out);
    REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp("rpn6.err")) == 0,
                    slurp(tmp("rpn6.err")));
    const auto audio = read_audio(out);
    CHECK(std::abs(double(audio.channels[0][16 + 100]) - 58.0) < 1e-5);
  }
  {
    Build b(16, false);
    b.set("polyphony", 4)
        .set("seed", 3)
        .mod(1, "note_in")
        .mod(2, "audio_out")
        .cable(1, "release_velocity", 2, "left")
        .cable(1, "gate", 2, "right");
    const std::string patch = tmp("midi_release.json");
    const std::string notes = tmp("midi_release.notes.txt");
    const std::string out = tmp("midi_release.wav");
    spit(patch, b.json());
    spit(notes,
         "0 midi 144 60 100\n"
         "100 midi 128 60 64\n");
    const std::string args = fq(patch) + " " + fq(notes) +
                             " --seconds 0.02 --rate 48000 --out " + fq(out);
    REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp("midi_release.err")) == 0,
                    slurp(tmp("midi_release.err")));
    const auto audio = read_audio(out);
    CHECK(audio.channels[0][16 + 99] == 0.0f);
    CHECK(std::abs(double(audio.channels[0][16 + 100]) - 64.0 / 127.0) < 1e-5);
    CHECK(audio.channels[1][16 + 99] == 1.0f);
    CHECK(audio.channels[1][16 + 100] == 0.0f);
  }
}

TEST_CASE("voices: MIDI and MPE script lines apply saved bend and pressure from the first sample") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 4)
      .set("seed", 3)
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "pitch", 2, "left")
      .cable(1, "pressure", 2, "right");
  const std::string patch = tmp("mpe_midi.json");
  const std::string notes = tmp("mpe_midi.notes.txt");
  const std::string out = tmp("mpe_midi.wav");
  spit(patch, b.json());
  spit(notes,
       "0 mpe 225 127 127\n"
       "0 mpe 209 64 0\n"
       "100 mpe 145 60 100\n");
  const std::string args = fq(patch) + " " + fq(notes) + " --seconds 0.02 --rate 48000 --out " + fq(out);
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp("mpe_midi.err")) == 0,
                  slurp(tmp("mpe_midi.err")));
  const auto audio = read_audio(out);
  const double pitch = 60.0 + 48.0 * 8191.0 / 8192.0;
  CHECK(std::abs(double(audio.channels[0][16 + 100]) - pitch) < 1e-5);
  CHECK(std::abs(double(audio.channels[0][16 + 101]) - pitch) < 1e-5);
  CHECK(std::abs(double(audio.channels[1][16 + 100]) - 64.0 / 127.0) < 1e-5);
}
