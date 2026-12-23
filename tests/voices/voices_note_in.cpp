// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <pmo/registry.h>
#include <pmo/render/notes.h>

#include <array>
#include <cmath>
#include <span>
#include <vector>

using namespace voices_test;

namespace {

std::string render_pair(const Scratch& tmp, const std::string& outA, const std::string& outB,
                        const std::string& notesFile, const std::string& name, double seconds) {
  Build b(16, false);
  b.set("polyphony", 8).set("seed", 3).mod(1, "note_in").mod(2, "audio_out")
      .cable(1, outA.c_str(), 2, "left").cable(1, outB.c_str(), 2, "right");
  const std::string patch = tmp(name + ".json");
  const std::string out = tmp(name + ".wav");
  spit(patch, b.json());
  const std::string args = fq(patch) + " " + fq(fixture("cases/" + notesFile)) + " --seconds " +
                           std::to_string(seconds) + " --rate 48000 --out " + fq(out);
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", tmp(name + ".err")) == 0, slurp(tmp(name + ".err")));
  return out;
}

namespace note_in_test {

using namespace pmo;

struct CaptureFrame {
  std::array<float, 4> pressure{};
  std::array<float, 4> slide{};
  std::array<float, 4> pitch{};
  std::array<float, 4> pitch_bend{};
  std::array<float, 4> mod_wheel{};
  std::array<float, 4> expression{};
};

std::vector<CaptureFrame> captured;

struct CaptureProbe {
  enum In { kPressure, kSlide, kPitch, kPitchBend, kModWheel, kExpression };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"pressure", "Pressure"},
                                        {"slide", "Slide"},
                                        {"pitch", "Pitch"},
                                        {"pitch_bend", "Pitch Bend"},
                                        {"mod_wheel", "Mod Wheel"},
                                        {"expression", "Expression"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::span<const ParamInfo> params{};
  static constexpr ModuleInfo info = {"t64_capture", "Capture", inlets, outlets, params};
  void prepare(const Setup&) {}
  void reset(m4) {}
  void process(const GroupIo& io) {
    const f4* pressure = io.in(kPressure);
    const f4* slide = io.in(kSlide);
    const f4* pitch = io.in(kPitch);
    const f4* pitch_bend = io.in(kPitchBend);
    const f4* mod_wheel = io.in(kModWheel);
    const f4* expression = io.in(kExpression);
    f4* out = io.out(kOut);
    const size_t base = captured.size();
    captured.resize(base + size_t(io.frames));
    for (int i = 0; i < io.frames; ++i) {
      alignas(16) float p[4];
      alignas(16) float s[4];
      alignas(16) float f[4];
      alignas(16) float b[4];
      alignas(16) float m[4];
      alignas(16) float x[4];
      pressure[i].store(p);
      slide[i].store(s);
      pitch[i].store(f);
      pitch_bend[i].store(b);
      mod_wheel[i].store(m);
      expression[i].store(x);
      for (int l = 0; l < 4; ++l) {
        captured[base + size_t(i)].pressure[size_t(l)] = p[l];
        captured[base + size_t(i)].slide[size_t(l)] = s[l];
        captured[base + size_t(i)].pitch[size_t(l)] = f[l];
        captured[base + size_t(i)].pitch_bend[size_t(l)] = b[l];
        captured[base + size_t(i)].mod_wheel[size_t(l)] = m[l];
        captured[base + size_t(i)].expression[size_t(l)] = x[l];
      }
      out[i] = f4(0.0f);
    }
  }
};

PMO_MODULE(CaptureProbe);

Build capture_build(int block, int polyphony = 4, bool mono = false, bool legato = false,
                    double glide = 0.0, double bend_to_pitch = 1.0) {
  Build b(block, false);
  b.set("polyphony", polyphony).set("seed", 3);
  if (mono) b.set("mono", true).set("legato", legato).set("glide_time", glide);
  b.mod(1, "note_in", {{"bend_to_pitch", bend_to_pitch}})
      .mod(2, "t64_capture")
      .mod(3, "audio_out")
      .cable(1, "pressure", 2, "pressure")
      .cable(1, "slide", 2, "slide")
      .cable(1, "pitch", 2, "pitch")
      .cable(1, "pitch_bend", 2, "pitch_bend")
      .cable(1, "mod_wheel", 2, "mod_wheel")
      .cable(1, "expression", 2, "expression")
      .cable(2, "out", 3, "left")
      .cable(2, "out", 3, "right");
  return b;
}

struct EngineRun {
  t13::Stereo out;
  int latency = 0;
  double internal_rate = 48000.0;
};

EngineRun run_plain(const pmo::Patch& patch, int frames, std::vector<pmo::Event> events,
                    t13::NextSize sizes = t13::fixed(512)) {
  auto engine = t13::make_engine(patch);
  EngineRun result;
  result.latency = engine->latency();
  result.internal_rate = engine->internal_rate();
  t13::Options options;
  options.events = std::move(events);
  options.sizes = std::move(sizes);
  result.out = t13::run(*engine, size_t(frames), std::move(options));
  return result;
}

struct CaptureRun {
  std::vector<CaptureFrame> frames;
  int latency = 0;
  double internal_rate = 48000.0;
};

CaptureRun run_capture(const pmo::Patch& patch, int frames, std::vector<pmo::Event> events,
                       t13::NextSize sizes = t13::fixed(512)) {
  captured.clear();
  captured.reserve(size_t(frames) * 4);
  auto engine = t13::make_engine(patch);
  CaptureRun result;
  result.latency = engine->latency();
  result.internal_rate = engine->internal_rate();
  t13::Options options;
  options.events = std::move(events);
  options.sizes = std::move(sizes);
  t13::Stereo out = t13::run(*engine, size_t(frames), std::move(options));
  (void)out;
  result.frames = std::move(captured);
  captured.clear();
  return result;
}

pmo::Event note_on(int frame, int key, int channel = 0, int id = 1, float velocity = 0.8f) {
  pmo::Event e;
  e.kind = pmo::Event::NoteOn;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.velocity = velocity;
  return e;
}

pmo::Event note_off(int frame, int key, int channel = 0, int id = 1, float release = 0.5f) {
  pmo::Event e;
  e.kind = pmo::Event::NoteOff;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.release_velocity = release;
  return e;
}

pmo::Event choke(int frame, int key, int channel = 0, int id = -1) {
  pmo::Event e;
  e.kind = pmo::Event::NoteChoke;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  return e;
}

pmo::Event expression(int frame, int key, int which, float value, int channel = 0, int id = -1) {
  pmo::Event e;
  e.kind = pmo::Event::NoteExpression;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.index = which;
  e.value = value;
  return e;
}

pmo::Event sustain(int frame, int channel, bool on) {
  pmo::Event e;
  e.kind = pmo::Event::Sustain;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.value = on ? 1.0f : 0.0f;
  return e;
}

pmo::Event pitch_bend(int frame, float normalized, float semitones, int channel = 0, int key = -1,
                      int id = -1) {
  pmo::Event e;
  e.kind = pmo::Event::PitchBend;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.value = normalized;
  e.bend_semitones = semitones;
  return e;
}

pmo::Event mod_wheel(int frame, float value, int channel = 0, int key = -1, int id = -1) {
  pmo::Event e;
  e.kind = pmo::Event::ModWheel;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.value = value;
  return e;
}

pmo::Event expression_pedal(int frame, float value, int channel = 0, int key = -1, int id = -1) {
  pmo::Event e;
  e.kind = pmo::Event::Expression;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.value = value;
  return e;
}

double ramp_value(double from, double to, int start, int length, int sample) {
  if (sample < start) return from;
  const int k = sample - start;
  if (k >= length) return to;
  return from + (to - from) * double(k + 1) / double(length);
}

}

}

using namespace note_in_test;

TEST_CASE("voices: Note In and Voice Mix have the required ports and Parameters") {
  const pmo::RegistryEntry* ni = pmo::Registry::global().find("note_in");
  REQUIRE(ni != nullptr);
  REQUIRE(ni->info->outlets.size() == 9);
  const char* oids[] = {"pitch", "gate", "velocity", "pressure", "slide", "release_velocity",
                        "pitch_bend", "mod_wheel", "expression"};
  for (size_t i = 0; i < 9; ++i) CHECK(std::string(ni->info->outlets[i].id) == oids[i]);
  const char* olabels[] = {"Pitch", "Gate", "Velocity", "Pressure", "Slide", "Release Velocity",
                           "Pitch Bend", "Mod Wheel", "Expression"};
  for (size_t i = 0; i < 9; ++i) CHECK(std::string(ni->info->outlets[i].label) == olabels[i]);
  REQUIRE(ni->info->params.size() == 1);
  CHECK(std::string(ni->info->params[0].id) == "bend_to_pitch");
  CHECK(std::string(ni->info->params[0].label) == "Bend to Pitch");
  CHECK(ni->info->params[0].unit == pmo::Unit::Choice);
  CHECK(ni->info->params[0].def == 1.0f);
  REQUIRE(ni->info->params[0].options.size() == 2);
  CHECK(std::string(ni->info->params[0].options[0]) == "Off");
  CHECK(std::string(ni->info->params[0].options[1]) == "On");
  const pmo::RegistryEntry* vm = pmo::Registry::global().find("voice_mix");
  REQUIRE(vm != nullptr);
  REQUIRE(vm->info->inlets.size() == 3);
  CHECK(std::string(vm->info->inlets[0].id) == "left");
  CHECK(std::string(vm->info->inlets[1].id) == "right");
  CHECK(std::string(vm->info->inlets[2].id) == "pan");
  REQUIRE(vm->info->outlets.size() == 2);
  CHECK(std::string(vm->info->outlets[0].id) == "left");
  CHECK(std::string(vm->info->outlets[1].id) == "right");
  REQUIRE(vm->info->params.size() == 1);
  CHECK(std::string(vm->info->params[0].id) == "max_tail");
  CHECK(vm->info->params[0].unit == pmo::Unit::Seconds);
  CHECK(vm->info->params[0].def == 20.0f);
}

TEST_CASE("voices: Note In Gate edges fall on the exact samples of note-on and note-off") {
  Scratch tmp;
  const std::string wav = render_pair(tmp, "gate", "gate", "gate.notes.txt", "gate", 0.01);
  const auto audio = read_audio(wav);
  for (size_t i = 0; i < audio.channels[0].size(); ++i) {
    const float want = (i >= 37 + 16 && i <= 165 + 16 - 1) ? 1.0f : 0.0f;
    CAPTURE(i);
    REQUIRE(audio.channels[0][i] == want);
  }
}

TEST_CASE("voices: Note In Pitch and Velocity outlets follow the note script and tuning expressions") {
  Scratch tmp;
  const std::string wav = render_pair(tmp, "pitch", "velocity", "outlets.notes.txt", "pitchvel", 0.02);
  const auto audio = read_audio(wav);
  const size_t L = 16;
  CHECK(audio.channels[0][L + 10] == 60.0f);
  CHECK(audio.channels[1][L + 10] == 0.8f);
  CHECK(audio.channels[0][L + 99] == 60.0f);
  CHECK(audio.channels[0][L + 100] == 62.5f);
  CHECK(audio.channels[0][L + 150] == 62.5f);
  CHECK(audio.channels[1][L + 150] == 0.8f);
  CHECK(audio.channels[0][L + 900] == 62.5f);
}

TEST_CASE("voices: Note In Pressure and Slide outlets ramp over 5 ms from note expressions") {
  Scratch tmp;
  const std::string wav = render_pair(tmp, "pressure", "slide", "outlets.notes.txt", "pressslide", 0.04);
  const auto audio = read_audio(wav);
  const size_t L = 16;
  const int ramp = 240;
  auto pressure = [&](int sample) {
    if (sample < 200) return 0.0;
    if (sample >= 200 + ramp) return 0.25;
    return 0.25 * double(sample - 200 + 1) / double(ramp);
  };
  auto slide = [&](int sample) {
    if (sample < 300) return 0.0;
    if (sample >= 300 + ramp) return 0.75;
    return 0.75 * double(sample - 300 + 1) / double(ramp);
  };
  CHECK(audio.channels[0][L + 199] == 0.0f);
  CHECK(audio.channels[1][L + 299] == 0.0f);
  for (int sample : {200, 201, 250, 300, 350, 400, 438, 439, 440, 500, 538, 539, 540, 700}) {
    CAPTURE(sample);
    REQUIRE(std::abs(double(audio.channels[0][L + size_t(sample)]) - pressure(sample)) < 1e-5);
    REQUIRE(std::abs(double(audio.channels[1][L + size_t(sample)]) - slide(sample)) < 1e-5);
  }
}

TEST_CASE("voices: Note In Release Velocity falls at the note-off sample and Gate falls with it") {
  Scratch tmp;
  const std::string wav = render_pair(tmp, "release_velocity", "gate", "outlets.notes.txt", "release", 0.02);
  const auto audio = read_audio(wav);
  const size_t L = 16;
  CHECK(audio.channels[0][L + 399] == 0.0f);
  CHECK(audio.channels[0][L + 400] == 0.5f);
  CHECK(audio.channels[0][L + 404] == 0.5f);
  CHECK(audio.channels[1][L + 399] == 1.0f);
  CHECK(audio.channels[1][L + 400] == 0.0f);
}

TEST_CASE("voices: Note In Pressure and Slide ramp independently at every block size and host buffer") {
  using namespace note_in_test;
  const int frames = 768;
  const std::vector<pmo::Event> events{
      note_on(0, 60), expression(100, 60, 2, 0.8f), expression(100, 60, 3, 0.9f),
      expression(200, 60, 2, 0.2f), expression(300, 60, 3, 0.3f)};
  auto expected_pressure = [](int n) {
    if (n < 100) return 0.0;
    if (n < 200) return ramp_value(0.0, 0.8, 100, 240, n);
    const double from = ramp_value(0.0, 0.8, 100, 240, 199);
    return ramp_value(from, 0.2, 200, 240, n);
  };
  auto expected_slide = [](int n) {
    if (n < 100) return 0.0;
    if (n < 300) return ramp_value(0.0, 0.9, 100, 240, n);
    const double from = ramp_value(0.0, 0.9, 100, 240, 299);
    return ramp_value(from, 0.3, 300, 240, n);
  };
  std::vector<CaptureFrame> reference;
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const CaptureRun run = run_capture(capture_build(block).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(run.internal_rate == 48000.0);
    for (int n = 0; n < frames; ++n) {
      CAPTURE(n);
      REQUIRE(std::abs(double(run.frames[size_t(n)].pressure[0]) - expected_pressure(n)) < 2e-5);
      REQUIRE(std::abs(double(run.frames[size_t(n)].slide[0]) - expected_slide(n)) < 2e-5);
    }
    if (reference.empty()) {
      reference = run.frames;
    } else {
      for (int n = 0; n < frames; ++n) {
        CAPTURE(n);
        REQUIRE(run.frames[size_t(n)].pressure[0] == reference[size_t(n)].pressure[0]);
        REQUIRE(run.frames[size_t(n)].slide[0] == reference[size_t(n)].slide[0]);
      }
    }
  }
  for (int buffer : {1, 7, 16, 17, 512}) {
    CAPTURE(buffer);
    const CaptureRun run =
        run_capture(capture_build(16).patch(), frames, events, t13::fixed(buffer));
    REQUIRE(run.frames.size() == size_t(frames));
    for (int n = 0; n < frames; ++n) {
      CAPTURE(n);
      REQUIRE(run.frames[size_t(n)].pressure[0] == reference[size_t(n)].pressure[0]);
      REQUIRE(run.frames[size_t(n)].slide[0] == reference[size_t(n)].slide[0]);
    }
  }
  {
    const CaptureRun run = run_capture(capture_build(16).patch(), frames, events,
                                       t13::random_sizes(7, 23));
    REQUIRE(run.frames.size() == size_t(frames));
    for (int n = 0; n < frames; ++n) {
      CAPTURE(n);
      REQUIRE(run.frames[size_t(n)].pressure[0] == reference[size_t(n)].pressure[0]);
      REQUIRE(run.frames[size_t(n)].slide[0] == reference[size_t(n)].slide[0]);
    }
  }
}

TEST_CASE("voices: Note In first values come from the same block before or at the note-on frame") {
  using namespace note_in_test;
  const int frames = 1024;
  const std::vector<pmo::Event> events{
      expression(2, 60, 2, 0.25f), expression(2, 60, 1, 1.0f), expression(5, 60, 3, 0.5f),
      note_on(5, 60, 0, 1), expression(68, 64, 2, 0.35f), note_on(70, 64, 0, 2),
      note_on(80, 67, 0, 3), expression(80, 67, 2, 0.45f),
      note_on(80, 72, 0, 4), expression(88, 72, 2, 0.6f)};
  const CaptureRun run = run_capture(capture_build(16).patch(), frames, events);
  REQUIRE(run.frames.size() == size_t(frames));
  CHECK(std::abs(double(run.frames[5].pressure[0]) - 0.25) < 1e-6);
  CHECK(std::abs(double(run.frames[5].slide[0]) - 0.5) < 1e-6);
  CHECK(std::abs(double(run.frames[5].pitch[0]) - 61.0) < 1e-6);
  for (int n : {6, 20, 64, 150}) {
    CAPTURE(n);
    CHECK(std::abs(double(run.frames[size_t(n)].pressure[0]) - 0.25) < 1e-6);
    CHECK(std::abs(double(run.frames[size_t(n)].slide[0]) - 0.5) < 1e-6);
  }
  CHECK(std::abs(double(run.frames[70].pressure[1]) - 0.35) < 1e-6);
  CHECK(std::abs(double(run.frames[80].pressure[2]) - 0.45) < 1e-6);
  CHECK(std::abs(double(run.frames[88].pressure[3]) - 0.6 / 240.0) < 1e-6);
  CHECK(std::abs(double(run.frames[89].pressure[3]) - 2.0 * 0.6 / 240.0) < 1e-6);
  CHECK(std::abs(double(run.frames[327].pressure[3]) - 0.6) < 1e-6);
  CHECK(std::abs(double(run.frames[328].pressure[3]) - 0.6) < 1e-6);
}

TEST_CASE("voices: new notes start at their own Pressure and Slide after reuse, retrigger, legato and choke") {
  using namespace note_in_test;
  {
    const int frames = 768;
    const std::vector<pmo::Event> events{
        note_on(0, 60, 0, 1), note_on(0, 127, 0, 999), expression(16, 60, 2, 0.9f),
        expression(16, 60, 3, 0.8f), choke(64, 60), note_on(80, 64, 0, 2),
        expression(80, 64, 2, 0.2f), expression(80, 64, 3, 0.3f)};
    const CaptureRun run = run_capture(capture_build(16).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(std::abs(double(run.frames[80].pressure[0]) - 0.2) < 1e-6);
    CHECK(std::abs(double(run.frames[80].slide[0]) - 0.3) < 1e-6);
    for (int n : {81, 120, 200, 400}) {
      CAPTURE(n);
      CHECK(std::abs(double(run.frames[size_t(n)].pressure[0]) - 0.2) < 1e-6);
      CHECK(std::abs(double(run.frames[size_t(n)].slide[0]) - 0.3) < 1e-6);
    }
  }
  for (bool legato : {false, true}) {
    CAPTURE(legato);
    const int frames = 768;
    const std::vector<pmo::Event> events{
        note_on(0, 60, 0, 1), expression(10, 60, 2, 0.8f), expression(10, 60, 3, 0.6f),
        note_on(304, 64, 0, 2)};
    const CaptureRun run =
        run_capture(capture_build(16, 4, true, legato).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(std::abs(double(run.frames[303].pressure[0]) - 0.8) < 1e-4);
    CHECK(std::abs(double(run.frames[303].slide[0]) - 0.6) < 1e-4);
    CHECK(run.frames[304].pressure[0] == 0.0f);
    CHECK(run.frames[304].slide[0] == 0.0f);
    CHECK(run.frames[305].pressure[0] == 0.0f);
    CHECK(run.frames[305].slide[0] == 0.0f);
  }
  {
    const int frames = 768;
    const std::vector<pmo::Event> events{
        note_on(0, 60, 0, 1), expression(10, 60, 2, 0.7f), expression(10, 60, 3, 0.6f),
        note_on(100, 64, 0, 2), note_off(400, 64, 0, 2)};
    const CaptureRun run = run_capture(capture_build(16, 4, true, true).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(std::abs(double(run.frames[399].pressure[0]) - 0.0) < 1e-3);
    CHECK(std::abs(double(run.frames[400].pressure[0]) - 0.7) < 1e-5);
    CHECK(std::abs(double(run.frames[400].slide[0]) - 0.6) < 1e-5);
    CHECK(std::abs(double(run.frames[401].pressure[0]) - 0.7) < 1e-5);
    CHECK(std::abs(double(run.frames[401].slide[0]) - 0.6) < 1e-5);
  }
  {
    const int frames = 1280;
    const std::vector<pmo::Event> events{
        note_on(0, 60, 0, 1), expression(10, 60, 2, 0.8f), note_on(100, 64, 0, 2),
        expression(100, 64, 2, 0.3f), expression(100, 64, 3, 0.2f)};
    const CaptureRun run =
        run_capture(capture_build(16, 4, true, true, 0.02).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(std::abs(double(run.frames[100].pressure[0]) - 0.3) < 1e-6);
    CHECK(std::abs(double(run.frames[100].slide[0]) - 0.2) < 1e-6);
    CHECK(double(run.frames[100].pitch[0]) == 60.0);
    CHECK(double(run.frames[500].pitch[0]) > 60.0);
    CHECK(double(run.frames[500].pitch[0]) < 64.0);
    CHECK(std::abs(double(run.frames[1060].pitch[0]) - 64.0) < 1e-4);
  }
}

TEST_CASE("voices: Note In sustains, chokes and steals with independent controller ramps") {
  using namespace note_in_test;
  {
    const int frames = 768;
    const std::vector<pmo::Event> events{
        note_on(0, 60, 0, 1), sustain(16, 0, true), expression(20, 60, 2, 0.8f),
        note_off(64, 60, 0, 1), sustain(500, 0, false)};
    const CaptureRun run = run_capture(capture_build(16).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(std::abs(double(run.frames[259].pressure[0]) - 0.8) < 1e-5);
    CHECK(std::abs(double(run.frames[400].pressure[0]) - 0.8) < 1e-5);
    CHECK(std::abs(double(run.frames[499].pressure[0]) - 0.8) < 1e-5);
  }
  {
    const int frames = 768;
    const std::vector<pmo::Event> events{
        note_on(0, 60, 0, 1), note_on(16, 64, 0, 2), expression(20, 60, 2, 0.8f),
        expression(50, 64, 2, 0.5f), choke(300, 60), note_on(316, 67, 0, 3),
        expression(316, 67, 2, 0.2f), expression(316, 67, 3, 0.25f)};
    const CaptureRun run = run_capture(capture_build(16).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(std::abs(double(run.frames[287].pressure[0]) - 0.8) < 1e-4);
    CHECK(std::abs(double(run.frames[316].pressure[0]) - 0.2) < 1e-5);
    CHECK(std::abs(double(run.frames[316].slide[0]) - 0.25) < 1e-5);
    CHECK(std::abs(double(run.frames[316].pressure[1]) - 0.5) < 1e-4);
    CHECK(std::abs(double(run.frames[400].pressure[1]) - 0.5) < 1e-5);
  }
  {
    const int frames = 512;
    const std::vector<pmo::Event> events{
        note_on(0, 60, 0, 1), note_on(0, 64, 0, 2), expression(10, 60, 2, 0.9f),
        expression(10, 60, 3, 0.7f), expression(10, 64, 2, 0.5f), expression(10, 64, 3, 0.4f),
        note_on(300, 67, 0, 3), expression(300, 67, 2, 0.2f), expression(300, 67, 3, 0.1f)};
    const CaptureRun run = run_capture(capture_build(16, 2).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(std::abs(double(run.frames[300].pressure[0]) - 0.2) < 1e-5);
    CHECK(std::abs(double(run.frames[300].slide[0]) - 0.1) < 1e-5);
    CHECK(std::abs(double(run.frames[300].pressure[1]) - 0.5) < 1e-4);
    CHECK(std::abs(double(run.frames[300].slide[1]) - 0.4) < 1e-4);
  }
}

TEST_CASE("voices: 128 notes ramp Pressure independently") {
  Build b(16, false);
  b.set("polyphony", 128).set("seed", 3).mod(1, "note_in").mod(2, "audio_out")
      .cable(1, "pressure", 2, "left")
      .cable(1, "pressure", 2, "right");
  std::vector<pmo::Event> events;
  for (int key = 0; key < 128; ++key) events.push_back(note_on(0, key, 0, key + 1));
  events.push_back(expression(100, 0, 2, 1.0f));
  events.push_back(expression(200, 127, 2, 1.0f));
  const int frames = 512;
  const auto run = run_plain(b.patch(), frames, events);
  REQUIRE(run.out.l.size() == size_t(frames));
  const int at = run.latency;
  CHECK(std::abs(double(run.out.l[size_t(at)]) - 0.0) < 1e-6);
  CHECK(std::abs(double(run.out.l[size_t(at + 150)]) - 51.0 / 240.0) < 1e-4);
  CHECK(std::abs(double(run.out.l[size_t(at + 300)]) - (201.0 + 101.0) / 240.0) < 1e-4);
  CHECK(std::abs(double(run.out.l[size_t(at + 450)]) - 2.0) < 1e-4);
  CHECK(run.out.l[size_t(at + 300)] == run.out.r[size_t(at + 300)]);
}

TEST_CASE("voices: Note In controller ramps make a downstream Parameter steady flag truthful") {
  using namespace note_in_test;
  Build b(16, false);
  b.set("polyphony", 4).set("seed", 3)
      .mod(1, "note_in").mod(2, "t13_probe").mod(3, "audio_out")
      .mod_cable(1, "pressure", 2, "value")
      .cable(2, "value", 3, "left")
      .cable(2, "value_steady", 3, "right");
  const int frames = 640;
  const std::vector<pmo::Event> events{note_on(0, 60), expression(100, 60, 2, 0.5f)};
  const auto run = run_plain(b.patch(), frames, events);
  const int at = run.latency;
  CHECK(std::abs(double(run.out.l[size_t(at + 200)]) - (0.25 + 0.5 * 101.0 / 240.0)) < 1e-4);
  CHECK(run.out.r[size_t(at + 200)] == 0.0f);
  CHECK(run.out.r[size_t(at + 220)] == 0.0f);
  CHECK(std::abs(double(run.out.l[size_t(at + 400)]) - 0.75) < 1e-6);
  CHECK(run.out.r[size_t(at + 400)] == 1.0f);
  CHECK(run.out.r[size_t(at + 500)] == 1.0f);
}

TEST_CASE("voices: Note In Pitch bend 7 and 14 bit steps at 5 and 10 ms stay under 4 cents with zero delay") {
  using namespace note_in_test;
  const int frames = 48256;
  for (int spacing : {240, 480}) {
    for (int bits : {7, 14}) {
      CAPTURE(spacing);
      CAPTURE(bits);
      const int levels = (1 << bits) - 1;
      const int updates = 48000 / spacing;
      std::vector<pmo::Event> events{note_on(0, 60, 0, 1)};
      std::vector<double> targets;
      for (int k = 1; k <= updates; ++k) {
        const int frame = k * spacing;
        const double wanted = 2.0 * double(k) / double(updates);
        const int quantized = int(std::llround(wanted / 2.0 * double(levels)));
        const double value = 2.0 * double(quantized) / double(levels);
        events.push_back(expression(frame, 60, 1, float(value), 0, 1));
        targets.push_back(value);
      }
      const CaptureRun run = run_capture(capture_build(16).patch(), frames, events);
      REQUIRE(run.frames.size() == size_t(frames));
      size_t next = 0;
      double current = 0.0;
      double previous_pitch = 60.0;
      double max_step_cents = 0.0;
      int mismatches = 0;
      int max_delay = 0;
      for (int n = 0; n < frames; ++n) {
        while (next < targets.size() && int(next + 1) * spacing <= n) {
          max_step_cents = std::max(max_step_cents,
                                    std::abs(double(run.frames[size_t(n)].pitch[0]) - previous_pitch) * 100.0);
          current = targets[next];
          ++next;
          max_delay = std::max(max_delay, n - (int(next) * spacing));
        }
        previous_pitch = double(run.frames[size_t(n)].pitch[0]);
        if (std::abs(double(run.frames[size_t(n)].pitch[0]) - (60.0 + current)) > 1e-4) ++mismatches;
      }
      MESSAGE("pitch bend bits=" << bits << " spacing_ms=" << spacing * 1000 / 48000
                                 << " measured_max_step_cents=" << max_step_cents
                                 << " max_delay_samples=" << max_delay);
      CHECK(mismatches == 0);
      CHECK(max_step_cents <= 4.0);
      CHECK(max_delay == 0);
    }
  }
  {
    const std::vector<pmo::Event> events{
        note_on(0, 60, 0, 1), expression(50, 60, 1, 2.0f), note_on(100, 64, 0, 2),
        expression(100, 64, 1, 7.0f)};
    const CaptureRun run = run_capture(capture_build(16).patch(), 512, events);
    REQUIRE(run.frames.size() == 512);
    CHECK(double(run.frames[49].pitch[0]) == 60.0);
    CHECK(double(run.frames[50].pitch[0]) == 62.0);
    CHECK(double(run.frames[100].pitch[1]) == 71.0);
    CHECK(double(run.frames[101].pitch[1]) == 71.0);
    MESSAGE("Note Pitch and Tuning jump on their own frames: key 60 to 62 at frame 50, new key 64 plus first Tuning 7 to 71 at frame 100");
  }
}

TEST_CASE("voices: Note In Pitch Bend, Mod Wheel and Expression rest and new notes start at present values") {
  using namespace note_in_test;
  const int frames = 768;
  std::vector<pmo::Event> events{
      note_on(0, 60, 0, 1),
      pitch_bend(100, 0.4f, 0.8f, 0, -1, -1),
      mod_wheel(100, 0.5f),
      expression_pedal(100, 0.25f),
      note_on(200, 64, 0, 2)};
  CaptureRun run = run_capture(capture_build(16).patch(), frames, events);
  REQUIRE(run.frames.size() == size_t(frames));
  for (int n : {0, 1, 99}) {
    CAPTURE(n);
    CHECK(run.frames[size_t(n)].pitch_bend[0] == 0.0f);
    CHECK(run.frames[size_t(n)].mod_wheel[0] == 0.0f);
    CHECK(run.frames[size_t(n)].expression[0] == 1.0f);
  }
  CHECK(std::abs(double(run.frames[200].pitch_bend[1]) - 0.4) < 1e-6);
  CHECK(std::abs(double(run.frames[200].mod_wheel[1]) - 0.5) < 1e-6);
  CHECK(std::abs(double(run.frames[200].expression[1]) - 0.25) < 1e-6);
  for (int n : {201, 240, 400, 700}) {
    CAPTURE(n);
    CHECK(std::abs(double(run.frames[size_t(n)].pitch_bend[1]) - 0.4) < 1e-6);
    CHECK(std::abs(double(run.frames[size_t(n)].mod_wheel[1]) - 0.5) < 1e-6);
    CHECK(std::abs(double(run.frames[size_t(n)].expression[1]) - 0.25) < 1e-6);
  }
  CHECK(std::abs(double(run.frames[340].pitch_bend[0]) - 0.4) < 1e-5);
  {
    const CaptureRun fresh = run_capture(capture_build(16).patch(), 64, {note_on(0, 60, 0, 1)});
    REQUIRE(fresh.frames.size() == 64);
    CHECK(fresh.frames[0].pitch_bend[0] == 0.0f);
    CHECK(fresh.frames[0].mod_wheel[0] == 0.0f);
    CHECK(fresh.frames[0].expression[0] == 1.0f);
  }
}

TEST_CASE("voices: Pitch Bend, Mod Wheel and Expression ramp over 5 ms at every block size and host buffer") {
  using namespace note_in_test;
  const int frames = 768;
  const std::vector<pmo::Event> events{
      note_on(0, 60, 0, 1), pitch_bend(100, 0.8f, 1.6f), mod_wheel(150, 0.75f),
      expression_pedal(200, 0.25f), mod_wheel(500, 0.1f)};
  auto expected_bend = [](int n) { return n < 100 ? 0.0 : ramp_value(0.0, 0.8, 100, 240, n); };
  auto expected_mod = [](int n) {
    if (n < 150) return 0.0;
    if (n < 500) return ramp_value(0.0, 0.75, 150, 240, n);
    const double from = ramp_value(0.0, 0.75, 150, 240, 499);
    return ramp_value(from, 0.1, 500, 240, n);
  };
  auto expected_expression = [](int n) {
    return n < 200 ? 1.0 : ramp_value(1.0, 0.25, 200, 240, n);
  };
  std::vector<CaptureFrame> reference;
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const CaptureRun run = run_capture(capture_build(block).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(run.internal_rate == 48000.0);
    for (int n = 0; n < frames; ++n) {
      CAPTURE(n);
      REQUIRE(std::abs(double(run.frames[size_t(n)].pitch_bend[0]) - expected_bend(n)) < 2e-5);
      REQUIRE(std::abs(double(run.frames[size_t(n)].mod_wheel[0]) - expected_mod(n)) < 2e-5);
      REQUIRE(std::abs(double(run.frames[size_t(n)].expression[0]) - expected_expression(n)) < 2e-5);
    }
    if (reference.empty()) {
      reference = run.frames;
    } else {
      for (int n = 0; n < frames; ++n) {
        CAPTURE(n);
        REQUIRE(run.frames[size_t(n)].pitch_bend[0] == reference[size_t(n)].pitch_bend[0]);
        REQUIRE(run.frames[size_t(n)].mod_wheel[0] == reference[size_t(n)].mod_wheel[0]);
        REQUIRE(run.frames[size_t(n)].expression[0] == reference[size_t(n)].expression[0]);
      }
    }
  }
  for (int buffer : {1, 7, 16, 17, 512}) {
    CAPTURE(buffer);
    const CaptureRun run = run_capture(capture_build(16).patch(), frames, events, t13::fixed(buffer));
    REQUIRE(run.frames.size() == size_t(frames));
    for (int n = 0; n < frames; ++n) {
      CAPTURE(n);
      REQUIRE(run.frames[size_t(n)].pitch_bend[0] == reference[size_t(n)].pitch_bend[0]);
      REQUIRE(run.frames[size_t(n)].mod_wheel[0] == reference[size_t(n)].mod_wheel[0]);
      REQUIRE(run.frames[size_t(n)].expression[0] == reference[size_t(n)].expression[0]);
    }
  }
  {
    const CaptureRun run = run_capture(capture_build(16).patch(), frames, events,
                                       t13::random_sizes(7, 23));
    REQUIRE(run.frames.size() == size_t(frames));
    for (int n = 0; n < frames; ++n) {
      CAPTURE(n);
      REQUIRE(run.frames[size_t(n)].pitch_bend[0] == reference[size_t(n)].pitch_bend[0]);
      REQUIRE(run.frames[size_t(n)].mod_wheel[0] == reference[size_t(n)].mod_wheel[0]);
      REQUIRE(run.frames[size_t(n)].expression[0] == reference[size_t(n)].expression[0]);
    }
  }
}

TEST_CASE("voices: Pitch Bend, Mod Wheel and Expression follow the note's own channel") {
  using namespace note_in_test;
  const int frames = 512;
  std::vector<pmo::Event> events{
      note_on(0, 60, 0, 1), note_on(0, 64, 1, 2),
      pitch_bend(100, 0.5f, 1.0f, 1),
      mod_wheel(100, 0.8f, 1),
      expression_pedal(100, 0.25f, 0)};
  const CaptureRun run = run_capture(capture_build(16).patch(), frames, events);
  REQUIRE(run.frames.size() == size_t(frames));
  for (int n : {0, 99}) {
    CAPTURE(n);
    CHECK(run.frames[size_t(n)].pitch_bend[0] == 0.0f);
    CHECK(run.frames[size_t(n)].pitch_bend[1] == 0.0f);
    CHECK(run.frames[size_t(n)].mod_wheel[0] == 0.0f);
    CHECK(run.frames[size_t(n)].mod_wheel[1] == 0.0f);
    CHECK(run.frames[size_t(n)].expression[0] == 1.0f);
    CHECK(run.frames[size_t(n)].expression[1] == 1.0f);
  }
  for (int n : {100, 340, 400}) {
    CAPTURE(n);
    CHECK(run.frames[size_t(n)].pitch_bend[0] == 0.0f);
    CHECK(std::abs(double(run.frames[size_t(n)].pitch_bend[1]) - (n == 100 ? 0.5 / 240.0 : 0.5)) <
          2e-5);
    CHECK(run.frames[size_t(n)].mod_wheel[0] == 0.0f);
    CHECK(std::abs(double(run.frames[size_t(n)].mod_wheel[1]) - (n == 100 ? 0.8 / 240.0 : 0.8)) <
          2e-5);
    CHECK(std::abs(double(run.frames[size_t(n)].expression[0]) -
                   (n == 100 ? 1.0 - 0.75 / 240.0 : 0.25)) < 2e-5);
    CHECK(run.frames[size_t(n)].expression[1] == 1.0f);
  }
}

TEST_CASE("voices: Bend to Pitch Off ignores Pitch Bend, keeps CLAP Tuning and drives the Pitch Bend Outlet") {
  using namespace note_in_test;
  const int frames = 640;
  const std::vector<pmo::Event> events{
      note_on(0, 60, 0, 1), expression(50, 60, 1, 2.5f), pitch_bend(100, 0.5f, 1.0f, 0, 60, 1)};
  {
    const CaptureRun off = run_capture(capture_build(16, 4, false, false, 0.0, 0.0).patch(),
                                       frames, events);
    REQUIRE(off.frames.size() == size_t(frames));
    CHECK(std::abs(double(off.frames[49].pitch[0]) - 60.0) < 1e-5);
    CHECK(std::abs(double(off.frames[50].pitch[0]) - 62.5) < 1e-5);
    CHECK(std::abs(double(off.frames[150].pitch[0]) - 62.5) < 1e-5);
    CHECK(std::abs(double(off.frames[500].pitch[0]) - 62.5) < 1e-5);
    CHECK(off.frames[99].pitch_bend[0] == 0.0f);
    CHECK(std::abs(double(off.frames[100].pitch_bend[0]) - 0.5 / 240.0) < 1e-6);
    CHECK(std::abs(double(off.frames[340].pitch_bend[0]) - 0.5) < 1e-5);
  }
  {
    const CaptureRun on = run_capture(capture_build(16, 4, false, false, 0.0, 1.0).patch(),
                                      frames, events);
    REQUIRE(on.frames.size() == size_t(frames));
    CHECK(std::abs(double(on.frames[49].pitch[0]) - 60.0) < 1e-5);
    CHECK(std::abs(double(on.frames[50].pitch[0]) - 62.5) < 1e-5);
    CHECK(std::abs(double(on.frames[99].pitch[0]) - 62.5) < 1e-5);
    CHECK(std::abs(double(on.frames[100].pitch[0]) - 63.5) < 1e-5);
    CHECK(std::abs(double(on.frames[500].pitch[0]) - 63.5) < 1e-5);
    CHECK(std::abs(double(on.frames[340].pitch_bend[0]) - 0.5) < 1e-5);
  }
}

TEST_CASE("voices: a Pitch Bend Cable bends an oscillator's Pitch by Cable Amount within 1 cent") {
  using namespace note_in_test;
  auto measure = [&](double amount, double bend, bool through_gain) {
    Build b(16, false);
    b.set("polyphony", 1).set("seed", 3);
    b.mod(1, "note_in", {{"bend_to_pitch", 0.0}}).mod(2, "t37_osc", {{"level", 0.5}});
    b.cable(1, "pitch", 2, "pitch");
    if (through_gain) {
      b.mod(3, "t13_gain", {{"gain", 0.5}});
      b.cable(1, "pitch_bend", 3, "in");
      b.cable(3, "out", 2, "pitch", amount);
      b.mod(4, "audio_out");
      b.cable(2, "out", 4, "left").cable(2, "out", 4, "right");
    } else {
      b.cable(1, "pitch_bend", 2, "pitch", amount);
      b.mod(3, "audio_out");
      b.cable(2, "out", 3, "left").cable(2, "out", 3, "right");
    }
    const int frames = 8448;
    const std::vector<pmo::Event> events{
        note_on(100, 60, 0, 1),
        pitch_bend(1000, float(bend), float(2.0 * bend), 0, -1, -1)};
    const EngineRun run = run_plain(b.patch(), frames, events, t13::fixed(512));
    const int at = run.latency;
    const int start = at + 4096;
    const int window = 4096;
    std::vector<double> crossings;
    for (int k = start; k + 1 < start + window && k + 1 < int(run.out.l.size()); ++k) {
      const double x0 = run.out.l[size_t(k)];
      const double x1 = run.out.l[size_t(k + 1)];
      if (x0 <= 0.0 && x1 > 0.0) {
        const double frac = x0 == x1 ? 0.0 : x0 / (x0 - x1);
        crossings.push_back(double(k) + frac);
      }
    }
    REQUIRE(crossings.size() >= 8);
    const double measured =
        double(crossings.size() - 1) / (crossings.back() - crossings.front()) * 48000.0;
    const double expected_pitch = 60.0 + (through_gain ? amount * 0.5 : amount) * bend;
    const double expected = 440.0 * std::pow(2.0, (expected_pitch - 69.0) / 12.0);
    return 1200.0 * std::log2(measured / expected);
  };
  MESSAGE("Pitch Bend cable cents: amount 2 up " << measure(2.0, 1.0, false)
                                                 << ", down " << measure(2.0, -1.0, false)
                                                 << ", amount 12 up " << measure(12.0, 1.0, false)
                                                 << ", down " << measure(12.0, -1.0, false)
                                                 << ", gain path " << measure(4.0, 1.0, true));
  CHECK(std::abs(measure(2.0, 1.0, false)) <= 1.0);
  CHECK(std::abs(measure(2.0, -1.0, false)) <= 1.0);
  CHECK(std::abs(measure(12.0, 1.0, false)) <= 1.0);
  CHECK(std::abs(measure(12.0, -1.0, false)) <= 1.0);
  CHECK(std::abs(measure(4.0, 1.0, true)) <= 1.0);
}

TEST_CASE("voices: Reset All Controllers puts Pitch Bend, Mod Wheel and Expression at rest") {
  using namespace note_in_test;
  const int frames = 1024;
  const std::vector<pmo::Event> events{
      note_on(0, 60, 0, 1),
      pitch_bend(50, 0.8f, 1.6f),
      mod_wheel(50, 0.8f),
      expression_pedal(50, 0.2f),
      pitch_bend(400, 0.0f, 0.0f),
      mod_wheel(400, 0.0f),
      expression_pedal(400, 1.0f)};
  const CaptureRun run = run_capture(capture_build(16).patch(), frames, events);
  REQUIRE(run.frames.size() == size_t(frames));
  CHECK(std::abs(double(run.frames[399].pitch_bend[0]) - 0.8) < 1e-4);
  CHECK(std::abs(double(run.frames[399].mod_wheel[0]) - 0.8) < 1e-4);
  CHECK(std::abs(double(run.frames[399].expression[0]) - 0.2) < 1e-4);
  CHECK(std::abs(double(run.frames[640].pitch_bend[0])) < 1e-5);
  CHECK(std::abs(double(run.frames[640].mod_wheel[0])) < 1e-5);
  CHECK(std::abs(double(run.frames[640].expression[0]) - 1.0) < 1e-5);
  const double expr_from = ramp_value(1.0, 0.2, 50, 240, 399);
  CHECK(std::abs(double(run.frames[400].expression[0]) -
                 ramp_value(expr_from, 1.0, 400, 240, 400)) < 2e-5);
}

TEST_CASE("voices: Note In Pitch Bend, Mod Wheel and Expression ramp independently through note reuse") {
  using namespace note_in_test;
  const int frames = 768;
  const std::vector<pmo::Event> events{
      note_on(0, 60, 0, 1), mod_wheel(20, 0.8f), note_on(300, 64, 0, 2), mod_wheel(300, 0.2f)};
  const CaptureRun run = run_capture(capture_build(16, 2).patch(), frames, events);
  REQUIRE(run.frames.size() == size_t(frames));
  CHECK(std::abs(double(run.frames[299].mod_wheel[0]) - 0.8) < 1e-4);
  CHECK(std::abs(double(run.frames[300].mod_wheel[0]) - (0.8 - 0.6 / 240.0)) < 2e-5);
  CHECK(std::abs(double(run.frames[300].mod_wheel[1]) - 0.2) < 1e-5);
  CHECK(std::abs(double(run.frames[540].mod_wheel[0]) - 0.2) < 1e-5);
  CHECK(std::abs(double(run.frames[540].mod_wheel[1]) - 0.2) < 1e-5);
}

TEST_CASE("voices: parsed MIDI controller script ramps bit-identically at every block size") {
  using namespace note_in_test;
  const std::string script =
      "0 midi 144 60 100\n"
      "100 midi 176 1 64\n"
      "200 midi 176 11 32\n"
      "300 midi 224 127 127\n"
      "600 midi 176 121 0\n"
      "700 midi 128 60 64\n";
  const std::vector<pmo::Event> events = pmo::render::parse_notes(script);
  const int frames = 1024;
  std::vector<CaptureFrame> reference;
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const CaptureRun run =
        run_capture(capture_build(block, 4, false, false, 0.0, 0.0).patch(), frames, events);
    REQUIRE(run.frames.size() == size_t(frames));
    CHECK(std::abs(double(run.frames[100].mod_wheel[0]) - (64.0 / 127.0) / 240.0) < 2e-5);
    CHECK(std::abs(double(run.frames[340].mod_wheel[0]) - 64.0 / 127.0) < 1e-5);
    CHECK(std::abs(double(run.frames[440].expression[0]) - 32.0 / 127.0) < 1e-5);
    CHECK(std::abs(double(run.frames[540].pitch_bend[0]) - 8191.0 / 8192.0) < 1e-5);
    CHECK(std::abs(double(run.frames[640].pitch_bend[0]) -
                   (8191.0 / 8192.0) * (199.0 / 240.0)) < 1e-4);
    CHECK(std::abs(double(run.frames[840].pitch_bend[0])) < 1e-5);
    CHECK(std::abs(double(run.frames[840].mod_wheel[0])) < 1e-5);
    CHECK(std::abs(double(run.frames[840].expression[0]) - 1.0) < 1e-5);
    if (reference.empty()) {
      reference = run.frames;
    } else {
      for (int n = 0; n < frames; ++n) {
        CAPTURE(n);
        REQUIRE(run.frames[size_t(n)].pitch_bend[0] == reference[size_t(n)].pitch_bend[0]);
        REQUIRE(run.frames[size_t(n)].mod_wheel[0] == reference[size_t(n)].mod_wheel[0]);
        REQUIRE(run.frames[size_t(n)].expression[0] == reference[size_t(n)].expression[0]);
      }
    }
  }
}

TEST_CASE("voices: a 127-step Pressure swell over 1 s on a 1 kHz sine is at least 30 dB cleaner") {
  using namespace note_in_test;
  constexpr int kRate = 48000;
  constexpr int kSamples = 48000;
  const double note = 69.0 + 12.0 * std::log2(1000.0 / 440.0);
  Build b(16, false);
  b.set("polyphony", 1).set("seed", 3)
      .mod(1, "note_in").mod(2, "t13_sine", {{"note", note}, {"amp", 0.5}})
      .mod(3, "vca", {{"gain", 0.0}}).mod(4, "audio_out")
      .mod_cable(1, "pressure", 3, "gain")
      .cable(2, "out", 3, "in")
      .cable(3, "out", 4, "left")
      .cable(3, "out", 4, "right");
  const pmo::Patch patch = b.patch();
  const int frames = kSamples + 256;
  const auto control = run_plain(patch, frames,
                                 {note_on(0, 60, 0, 1), expression(0, 60, 2, 1.0f, 0, 1)});
  const int ramp = int(std::llround(0.005 * control.internal_rate));
  CHECK(ramp == 240);
  std::vector<int> step_frames;
  std::vector<double> step_values;
  std::vector<pmo::Event> swell{note_on(0, 60, 0, 1)};
  for (int k = 1; k <= 127; ++k) {
    const int frame = std::min(kSamples - 1, int(std::llround(double(k) * kSamples / 127.0)));
    step_frames.push_back(frame);
    step_values.push_back(double(k) / 127.0);
    swell.push_back(expression(frame, 60, 2, float(step_values.back()), 0, 1));
  }
  const auto actual = run_plain(patch, frames, swell);
  REQUIRE(control.out.l.size() == size_t(frames));
  REQUIRE(actual.out.l.size() == size_t(frames));
  std::vector<float> reference(size_t{kSamples});
  std::vector<float> measured(size_t{kSamples});
  int step = 0;
  double gain = 0.0;
  for (int n = 0; n < kSamples; ++n) {
    while (step < int(step_frames.size()) && step_frames[size_t(step)] <= n) {
      gain = step_values[size_t(step)];
      ++step;
    }
    const double sine = double(control.out.l[size_t(control.latency + n)]);
    reference[size_t(n)] = float(sine * gain);
    measured[size_t(n)] = actual.out.l[size_t(actual.latency + n)];
  }
  const double zipper_before = high_band_energy_db(reference, double(kRate), 5000.0);
  const double zipper_after = high_band_energy_db(measured, double(kRate), 5000.0);
  MESSAGE("zipper high-band energy before " << zipper_before << " dB after " << zipper_after << " dB");
  CHECK(zipper_after <= zipper_before - 30.0);
}
