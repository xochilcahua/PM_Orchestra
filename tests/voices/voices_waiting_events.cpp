// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/engine.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

using pmo::Json;

constexpr int kBlock = 16;
constexpr double kRate = 48000.0;

struct Heard {
  double first_sound = -1.0;
  double note_end = -1.0;
};

struct EndClock {
  double now = 0.0;
  double ended = -1.0;
};

Json module_json(int id, const char* type, Json params = Json::object()) {
  return Json{{"id", id}, {"type", type}, {"params", std::move(params)}};
}

Json cable_json(int from, const char* outlet, int to, const char* inlet) {
  return Json{{"from", {{"module", from}, {"outlet", outlet}}}, {"to", {{"module", to}, {"inlet", inlet}}}};
}

Json gain_cable(int from) {
  return Json{{"from", {{"module", from}, {"outlet", "out"}}}, {"to", {{"module", 5}, {"param", "gain"}}}};
}

Json voice_patch() {
  Json modules = Json::array({module_json(1, "note_in"), module_json(3, "envelope"), module_json(4, "analog_osc"),
                              module_json(5, "vca"), module_json(6, "voice_mix"), module_json(7, "audio_out")});
  Json cables = Json::array({cable_json(1, "pitch", 4, "pitch"), cable_json(4, "out", 5, "in"),
                             cable_json(5, "out", 6, "left"), cable_json(6, "left", 7, "left")});
  return Json{{"format", 1},
              {"settings", {{"polyphony", 8}, {"block_size", kBlock}}},
              {"modules", modules},
              {"cables", cables}};
}

Json with_envelope(Json patch, int from, const char* outlet) {
  patch["cables"].push_back(cable_json(from, outlet, 3, "gate"));
  patch["cables"].push_back(gain_cable(3));
  return patch;
}

Heard play_short_note(const Json& document, double seconds = 3.0) {
  pmo::Patch patch;
  const pmo::LoadResult loaded = pmo::load_patch(document.dump(), pmo::Registry::global(), patch);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), kRate);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  EndClock clock;
  engine.set_note_end_callback(&clock, [](void* context, const pmo::NoteEnd&) {
    auto* c = static_cast<EndClock*>(context);
    if (c->ended < 0.0) c->ended = c->now;
  });
  Heard heard;
  std::vector<float> zeros(size_t(kBlock), 0.0f), left(size_t(kBlock), 0.0f), right(size_t(kBlock), 0.0f);
  const float* in[2] = {zeros.data(), zeros.data()};
  float* out[2] = {left.data(), right.data()};
  const int off_block = int(0.01 * kRate) / kBlock;
  for (int b = 0; b < int(seconds * kRate) / kBlock; ++b) {
    clock.now = double(b * kBlock) / kRate;
    std::vector<pmo::Event> events;
    if (b == 0 || b == off_block) {
      pmo::Event e;
      e.kind = b == 0 ? pmo::Event::NoteOn : pmo::Event::NoteOff;
      e.key = 60;
      e.velocity = 0.8f;
      events.push_back(e);
    }
    engine.process(in, out, kBlock, pmo::Transport{}, events);
    if (heard.first_sound < 0.0 &&
        std::any_of(left.begin(), left.end(), [](float v) { return std::fabs(v) > 0.01f; }))
      heard.first_sound = clock.now;
  }
  heard.note_end = clock.ended;
  return heard;
}

void check_sounds_then_ends(const Heard& heard, double event_seconds) {
  CAPTURE(heard.first_sound);
  CAPTURE(heard.note_end);
  CHECK(heard.first_sound >= event_seconds - 0.001);
  CHECK(heard.first_sound < event_seconds + 0.05);
  CHECK(heard.note_end > heard.first_sound);
  CHECK(heard.note_end < event_seconds + 1.5);
}

}

TEST_CASE("waiting events: a short note through Gate Delay sounds when the late Gate comes, then its Voice ends") {
  for (double attack : {0.001, 0.02}) {
    Json patch = voice_patch();
    patch["modules"].push_back(module_json(2, "gate_delay", {{"time", 0.3}}));
    patch["modules"][1]["params"] = {{"attack", attack}, {"release", 0.05}};
    patch["cables"].push_back(cable_json(1, "gate", 2, "in"));
    CAPTURE(attack);
    check_sounds_then_ends(play_short_note(with_envelope(patch, 2, "out")), 0.3);
  }
}

TEST_CASE("waiting events: End of Gate Length starts its sound after a short note, then its Voice ends") {
  Json patch = voice_patch();
  patch["modules"].push_back(module_json(2, "gate_length", {{"length", 0.3}}));
  patch["modules"][1]["params"] = {{"attack", 0.001}, {"release", 0.05}};
  patch["cables"].push_back(cable_json(1, "gate", 2, "in"));
  check_sounds_then_ends(play_short_note(with_envelope(patch, 2, "end")), 0.3);
}

TEST_CASE("waiting events: Segments that starts with a silent stretch sounds after a short note, then its Voice ends") {
  Json patch = voice_patch();
  Json segments = module_json(2, "segments", {{"model", 0}});
  segments["data"] = {{"points", Json::array({{{"time", 0.0}, {"level", 0.0}, {"shape", 0.0}},
                                              {{"time", 0.3}, {"level", 0.0}, {"shape", 0.0}},
                                              {{"time", 0.01}, {"level", 1.0}, {"shape", 0.0}},
                                              {{"time", 0.1}, {"level", 0.0}, {"shape", 0.0}}})},
                      {"sustain", 2},
                      {"loop_start", 0},
                      {"loop_end", 2}};
  patch["modules"].push_back(segments);
  patch["cables"].push_back(cable_json(1, "gate", 2, "gate"));
  patch["cables"].push_back(gain_cable(2));
  check_sounds_then_ends(play_short_note(patch), 0.3);
}

TEST_CASE("waiting events: events from a free-running Clock do not keep silent Voices") {
  Json patch = voice_patch();
  patch["modules"][1]["params"] = {{"attack", 0.001}, {"release", 0.05}};
  patch["modules"].push_back(module_json(8, "clock", {{"sync", 0}, {"rate", 20.0}}));
  patch["modules"].push_back(module_json(2, "gate_delay", {{"time", 1.0}}));
  patch["cables"].push_back(cable_json(8, "out", 2, "in"));
  patch["cables"].push_back(cable_json(2, "out", 4, "sync"));
  const Heard heard = play_short_note(with_envelope(patch, 1, "gate"));
  CAPTURE(heard.note_end);
  CHECK(heard.first_sound >= 0.0);
  CHECK(heard.note_end > 0.0);
  CHECK(heard.note_end < 0.8);
}

namespace {

struct Played {
  int block = 0;
  int key = 60;
  bool on = true;
};

struct KeyEnds {
  int block = 0;
  std::vector<int> ended = std::vector<int>(128, -1);
};

std::vector<float> play(const Json& document, const std::vector<Played>& notes, int blocks, KeyEnds* ends = nullptr) {
  pmo::Patch patch;
  REQUIRE(pmo::load_patch(document.dump(), pmo::Registry::global(), patch).ok);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), kRate);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  KeyEnds unused;
  KeyEnds* clock = ends != nullptr ? ends : &unused;
  engine.set_note_end_callback(clock, [](void* context, const pmo::NoteEnd& end) {
    auto* c = static_cast<KeyEnds*>(context);
    c->ended[size_t(end.key)] = c->block;
  });
  std::vector<float> zeros(size_t(kBlock), 0.0f), left(size_t(kBlock), 0.0f), right(size_t(kBlock), 0.0f), all;
  const float* in[2] = {zeros.data(), zeros.data()};
  float* out[2] = {left.data(), right.data()};
  for (int b = 0; b < blocks; ++b) {
    clock->block = b;
    std::vector<pmo::Event> events;
    for (const Played& note : notes)
      if (note.block == b) {
        pmo::Event e;
        e.kind = note.on ? pmo::Event::NoteOn : pmo::Event::NoteOff;
        e.key = note.key;
        e.velocity = 0.8f;
        events.push_back(e);
      }
    engine.process(in, out, kBlock, pmo::Transport{}, events);
    all.insert(all.end(), left.begin(), left.end());
  }
  return all;
}

Json with_unheard_segments(Json patch) {
  Json segments = module_json(2, "segments", {{"model", 0}});
  segments["data"] = {{"points", Json::array({{{"time", 0.0}, {"level", 0.0}, {"shape", 0.0}},
                                              {{"time", 8.0}, {"level", 1.0}, {"shape", 0.0}}})},
                      {"sustain", 0},
                      {"loop_start", 0},
                      {"loop_end", 1}};
  patch["modules"].push_back(segments);
  patch["cables"].push_back(cable_json(1, "gate", 2, "gate"));
  return patch;
}

}

TEST_CASE("waiting events: an event that is still to come changes no sample when its Voice is stolen or cut by Max Tail") {
  for (const bool stolen : {true, false}) {
    CAPTURE(stolen);
    Json patch = voice_patch();
    patch["settings"]["polyphony"] = stolen ? 1 : 8;
    patch["modules"][1]["params"] = {{"attack", 0.01}, {"release", 10.0}};
    patch["modules"][4]["params"] = {{"max_tail", stolen ? 20.0 : 0.5}};
    patch = with_envelope(patch, 1, "gate");
    std::vector<Played> notes = {{0, 45, true}, {1000, 45, false}};
    if (stolen) notes.push_back({2003, 52, true});
    const std::vector<float> plain = play(patch, notes, 4000);
    const std::vector<float> waiting = play(with_unheard_segments(patch), notes, 4000);
    CHECK(*std::max_element(plain.begin() + 1500 * kBlock, plain.end()) > 0.01f);
    CHECK(plain == waiting);
  }
}

TEST_CASE("waiting events: events from a Clock that the note resets do not keep silent Voices") {
  Json patch = voice_patch();
  patch["modules"][1]["params"] = {{"attack", 0.001}, {"release", 0.05}};
  patch["modules"].push_back(module_json(8, "clock", {{"sync", 0}, {"rate", 20.0}}));
  patch["modules"].push_back(module_json(2, "gate_delay", {{"time", 1.0}}));
  patch["cables"].push_back(cable_json(1, "gate", 8, "reset"));
  patch["cables"].push_back(cable_json(8, "out", 2, "in"));
  patch["cables"].push_back(cable_json(2, "out", 4, "sync"));
  const Heard heard = play_short_note(with_envelope(patch, 1, "gate"));
  CAPTURE(heard.note_end);
  CHECK(heard.first_sound >= 0.0);
  CHECK(heard.note_end > 0.0);
  CHECK(heard.note_end < 0.8);
}

TEST_CASE("waiting events: a held note's waiting event keeps no other Voice of its Group") {
  Json patch = voice_patch();
  patch["modules"][1]["params"] = {{"attack", 0.001}, {"release", 0.05}};
  patch = with_unheard_segments(with_envelope(patch, 1, "gate"));
  Json& segments = patch["modules"].back();
  segments["params"]["model"] = 2;
  segments["data"]["points"] = Json::array({{{"time", 0.0}, {"level", 0.0}, {"shape", 0.0}},
                                            {{"time", 0.01}, {"level", 1.0}, {"shape", 0.0}},
                                            {{"time", 0.01}, {"level", 0.0}, {"shape", 0.0}}});
  KeyEnds ends;
  play(patch, {{0, 48, true}, {10, 60, true}, {100, 60, false}}, 6000, &ends);
  CHECK(ends.ended[60] > 100);
  CHECK(ends.ended[60] < 1500);
  CHECK(ends.ended[48] < 0);
}

TEST_CASE("waiting events: a Clock behind a Module that the note resets does not keep silent Voices") {
  for (const std::string type : {"rhythm", "divider"}) {
    CAPTURE(type);
    Json patch = voice_patch();
    patch["modules"][1]["params"] = {{"attack", 0.001}, {"release", 0.05}};
    patch["modules"].push_back(module_json(8, "clock", {{"sync", 0}, {"rate", 16.0}}));
    patch["modules"].push_back(type == "rhythm" ? module_json(2, "rhythm")
                                                : module_json(2, "divider", {{"model", 1}, {"amount", 4}}));
    patch["modules"].push_back(module_json(9, "gate_length", {{"length", 0.3}}));
    patch["cables"].push_back(cable_json(1, "gate", 2, "reset"));
    patch["cables"].push_back(cable_json(8, "out", 2, "clock"));
    patch["cables"].push_back(cable_json(2, "out", 9, "in"));
    patch["cables"].push_back(cable_json(9, "out", 4, "sync"));
    const Heard heard = play_short_note(with_envelope(patch, 1, "gate"));
    CHECK(heard.first_sound >= 0.0);
    CHECK(heard.note_end > 0.0);
    CHECK(heard.note_end < 0.8);
  }
}

TEST_CASE("waiting events: a Module that runs by itself at Velocity does not silence a short note through Segments") {
  for (const std::string type : {"none", "random", "lfo", "noise"}) {
    CAPTURE(type);
    Json patch = voice_patch();
    Json segments = module_json(2, "segments", {{"model", 0}, {"velocity_amount", 0.3}});
    segments["data"] = {{"points", Json::array({{{"time", 0.0}, {"level", 0.0}, {"shape", 0.0}},
                                                {{"time", 0.3}, {"level", 0.0}, {"shape", 0.0}},
                                                {{"time", 0.01}, {"level", 1.0}, {"shape", 0.0}},
                                                {{"time", 0.1}, {"level", 0.0}, {"shape", 0.0}}})},
                        {"sustain", 2},
                        {"loop_start", 0},
                        {"loop_end", 2}};
    patch["modules"].push_back(segments);
    patch["cables"].push_back(cable_json(1, "gate", 2, "gate"));
    patch["cables"].push_back(gain_cable(2));
    if (type != "none") {
      patch["modules"].push_back(module_json(8, type.c_str()));
      patch["cables"].push_back(cable_json(8, "out", 2, "velocity"));
    }
    check_sounds_then_ends(play_short_note(patch), 0.3);
  }
}
