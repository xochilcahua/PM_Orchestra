// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "../voices/rules_model.h"
#include "../../core/src/engine/notes.h"
#include <pmo/engine.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace {

using rules_model::Mode;
using rules_model::NoteKey;
using rules_model::Priority;

pmo::Notes::Mode to_note_mode(Mode mode) {
  if (mode == Mode::Poly) return pmo::Notes::Mode::Poly;
  if (mode == Mode::Mono) return pmo::Notes::Mode::Mono;
  return pmo::Notes::Mode::Legato;
}

pmo::Notes::Priority to_note_priority(Priority priority) {
  if (priority == Priority::Low) return pmo::Notes::Priority::Low;
  if (priority == Priority::High) return pmo::Notes::Priority::High;
  return pmo::Notes::Priority::Last;
}

pmo::Event note_on(int key, int id, float velocity = 0.8f, int channel = 0, float retune = 0.0f) {
  pmo::Event e;
  e.kind = pmo::Event::NoteOn;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.velocity = velocity;
  e.retune = retune;
  return e;
}

pmo::Event note_off(int key, int id, int channel = 0) {
  pmo::Event e;
  e.kind = pmo::Event::NoteOff;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  return e;
}

pmo::Event choke(int key, int id, int channel = 0) {
  pmo::Event e;
  e.kind = pmo::Event::NoteChoke;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  return e;
}

pmo::Event expression(int key, int id, int which, float value, int channel = 0) {
  pmo::Event e;
  e.kind = pmo::Event::NoteExpression;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.index = which;
  e.value = value;
  return e;
}

pmo::Event sustain(int channel, bool on) {
  pmo::Event e;
  e.kind = pmo::Event::Sustain;
  e.port = 0;
  e.channel = channel;
  e.value = on ? 1.0f : 0.0f;
  return e;
}

void apply_model(rules_model::Model& model, const pmo::Event& e) {
  switch (e.kind) {
    case pmo::Event::NoteOn:
      model.note_on(e.port, e.channel, e.key, e.note_id, e.velocity, e.retune, e.frame);
      break;
    case pmo::Event::NoteOff:
      model.note_off(e.port, e.channel, e.key, e.note_id, e.frame);
      break;
    case pmo::Event::NoteChoke:
      model.choke(e.port, e.channel, e.key, e.note_id, e.frame);
      break;
    case pmo::Event::NoteExpression:
      model.expression(e.port, e.channel, e.key, e.note_id, e.index, e.value, e.frame);
      break;
    case pmo::Event::Sustain:
      model.sustain(e.port, e.channel, e.value > 0.5f, e.frame);
      break;
    default:
      break;
  }
}

struct Rig {
  rules_model::Model model;
  pmo::Notes notes;
  Mode mode;
  Priority priority;
  int polyphony;
  std::map<NoteKey, int> ended;
  std::vector<pmo::Notes::Action> actions;

  Rig(Mode m, Priority p, int poly)
      : model(m, p, poly),
        notes(to_note_mode(m), to_note_priority(p)),
        mode(m),
        priority(p),
        polyphony(poly) {}

  void drain() {
    pmo::Notes::Action action;
    while (notes.next_action(action)) {
      actions.push_back(action);
      if (action.kind == pmo::Notes::ActionKind::NoteEnd)
        ++ended[NoteKey{action.port, action.channel, action.key, action.id}];
    }
  }

  void steal_before_poly_note_on() {
    if (mode != Mode::Poly || notes.active_count() < size_t(polyphony)) return;
    const pmo::Notes::Note* victim = nullptr;
    for (const pmo::Notes::Note& n : notes.notes()) {
      if (n.key_down) continue;
      if (victim == nullptr || n.order < victim->order) victim = &n;
    }
    if (victim == nullptr) {
      for (const pmo::Notes::Note& n : notes.notes())
        if (victim == nullptr || n.order < victim->order) victim = &n;
    }
    REQUIRE(victim != nullptr);
    const uint32_t token = victim->token;
    notes.voice_stolen(token);
    drain();
  }

  void event(const pmo::Event& e) {
    if (e.kind == pmo::Event::NoteOn) steal_before_poly_note_on();
    switch (e.kind) {
      case pmo::Event::NoteOn:
        notes.note_on(e.port, e.channel, e.key, e.note_id, e.velocity, e.retune);
        break;
      case pmo::Event::NoteOff:
        notes.note_off(e.port, e.channel, e.key, e.note_id);
        break;
      case pmo::Event::NoteChoke:
        notes.choke(e.port, e.channel, e.key, e.note_id);
        break;
      case pmo::Event::NoteExpression:
        notes.expression(e.port, e.channel, e.key, e.note_id, e.index, e.value);
        break;
      case pmo::Event::Sustain:
        notes.sustain(e.port, e.channel, e.value > 0.5f);
        break;
      default:
        break;
    }
    drain();
  }

  void end_block() {
    const std::vector<uint32_t> ending = [&]() {
      std::vector<uint32_t> out;
      for (const pmo::Notes::Note& n : notes.notes())
        if (n.ending) out.push_back(n.token);
      return out;
    }();
    for (uint32_t token : ending) {
      notes.voice_ended(token);
      drain();
    }
  }

  void step(const std::vector<pmo::Event>& events) {
    for (const pmo::Event& e : events) {
      event(e);
      apply_model(model, e);
    }
    model.block_end();
    end_block();
    std::array<pmo::Notes::Sound, pmo::Notes::kMaxNotes> buffer{};
    const size_t count = notes.sounding(buffer.data(), buffer.size());
    std::vector<rules_model::Sound> got;
    for (size_t i = 0; i < count; ++i) got.push_back({buffer[i].pitch, buffer[i].velocity});
    std::sort(got.begin(), got.end());
    const std::vector<rules_model::Sound> want = model.sounding_view();
    REQUIRE(got.size() == want.size());
    for (size_t i = 0; i < want.size(); ++i) {
      CAPTURE(i);
      CHECK(got[i].pitch == doctest::Approx(want[i].pitch).epsilon(1e-5));
      CHECK(got[i].velocity == doctest::Approx(want[i].velocity).epsilon(1e-5));
    }
    CHECK(ended == model.ended_counts());
  }
};

bool has_action(const std::vector<pmo::Notes::Action>& actions, pmo::Notes::ActionKind kind,
                uint32_t token) {
  for (const pmo::Notes::Action& a : actions)
    if (a.kind == kind && a.token == token) return true;
  return false;
}

}

TEST_CASE("notes: exact rules sequences match the reference model") {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      CAPTURE(int(mode));
      CAPTURE(int(priority));
      {
        Rig rig(mode, priority, 2);
        rig.step({note_on(60, 1, 0.8f)});
        rig.step({note_off(60, 1), choke(60, 1)});
      }
      {
        Rig rig(mode, priority, 2);
        rig.step({sustain(0, true), note_on(60, 1, 0.8f)});
        rig.step({note_off(60, 1)});
        rig.step({choke(60, 1)});
        rig.step({sustain(0, false)});
      }
      {
        Rig rig(mode, priority, 2);
        rig.step({note_on(60, 1, 0.6f)});
        rig.step({note_on(60, 2, 0.7f)});
        rig.step({note_off(60, 1)});
        rig.step({note_off(60, 2)});
      }
      {
        Rig rig(mode, priority, 2);
        rig.step({note_on(60, 1, 0.8f)});
        rig.step({note_on(64, 2, 0.5f)});
        rig.step({choke(60, 1)});
        rig.step({note_off(64, 2)});
      }
    }
  }
}

TEST_CASE("notes: exact wildcard and pedal sequences match the reference model") {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      {
        Rig rig(mode, priority, 2);
        rig.step({note_on(60, 1, 0.8f), note_on(64, 2, 0.6f)});
        rig.step({note_off(-1, -1)});
      }
      {
        Rig rig(mode, priority, 2);
        rig.step({note_on(60, 1, 0.8f), note_on(64, 2, 0.6f)});
        rig.step({choke(-1, -1)});
      }
      {
        Rig rig(mode, priority, 2);
        rig.step({sustain(0, true), note_on(60, 1, 0.8f)});
        rig.step({note_off(60, 1)});
        rig.step({note_on(64, 2, 0.5f)});
        rig.step({sustain(0, false)});
        rig.step({note_off(64, 2)});
      }
      {
        Rig rig(mode, priority, 2);
        rig.step({note_on(60, 1, 0.8f)});
        rig.step({expression(60, 1, 1, 2.0f)});
        rig.step({note_off(60, 1), expression(60, 1, 2, 0.25f)});
      }
    }
  }
}

TEST_CASE("notes: actions describe Voice changes, endings, steals and mode changes") {
  using Kind = pmo::Notes::ActionKind;
  {
    Rig rig(Mode::Mono, Priority::Last, 4);
    rig.event(note_on(60, 1, 0.8f));
    REQUIRE(rig.actions.size() == 1);
    CHECK(rig.actions[0].kind == Kind::StartVoice);
    const uint32_t first = rig.actions[0].token;
    rig.actions.clear();
    rig.event(note_on(64, 2, 0.5f));
    REQUIRE(rig.actions.size() == 1);
    CHECK(rig.actions[0].kind == Kind::RetriggerVoice);
    const uint32_t second = rig.actions[0].token;
    CHECK(second != first);
    rig.actions.clear();
    rig.event(choke(64, 2));
    bool retrigger_first = false;
    bool end_second = false;
    for (const auto& a : rig.actions) {
      if (a.kind == Kind::RetriggerVoice && a.token == first) retrigger_first = true;
      if (a.kind == Kind::NoteEnd && a.token == second) end_second = true;
    }
    CHECK(retrigger_first);
    CHECK(end_second);
    rig.actions.clear();
    rig.event(note_off(60, 1));
    CHECK(std::any_of(rig.actions.begin(), rig.actions.end(), [&](const auto& a) {
      return a.kind == Kind::ReleaseVoice && a.token == first;
    }));
    rig.actions.clear();
    rig.notes.voice_ended(first);
    rig.drain();
    CHECK(std::any_of(rig.actions.begin(), rig.actions.end(), [&](const auto& a) {
      return a.kind == Kind::NoteEnd && a.token == first && a.key == 60;
    }));
  }
  {
    Rig rig(Mode::Legato, Priority::Last, 4);
    rig.event(note_on(60, 1, 0.8f));
    const uint32_t first = rig.actions.back().token;
    rig.actions.clear();
    rig.event(note_on(64, 2, 0.5f));
    REQUIRE(rig.actions.size() == 1);
    CHECK(rig.actions[0].kind == Kind::MoveVoice);
    const uint32_t second = rig.actions[0].token;
    CHECK(second != first);
  }
  {
    Rig rig(Mode::Poly, Priority::Last, 4);
    rig.event(note_on(60, 1, 0.8f));
    const uint32_t first = rig.actions.back().token;
    rig.actions.clear();
    rig.event(choke(60, 1));
    CHECK(has_action(rig.actions, Kind::EndVoice, first));
    CHECK(has_action(rig.actions, Kind::NoteEnd, first));
  }
  {
    Rig rig(Mode::Poly, Priority::Last, 4);
    rig.event(note_on(60, 1, 0.8f));
    const uint32_t first = rig.actions.back().token;
    rig.actions.clear();
    rig.notes.voice_stolen(first);
    rig.drain();
    REQUIRE(rig.actions.size() == 1);
    CHECK(rig.actions[0].kind == Kind::NoteEnd);
    CHECK(rig.actions[0].token == first);
  }
  {
    Rig rig(Mode::Poly, Priority::Low, 4);
    rig.event(note_on(60, 1, 0.8f));
    const uint32_t first = rig.actions.back().token;
    rig.actions.clear();
    rig.event(note_on(64, 2, 0.5f));
    const uint32_t second = rig.actions.back().token;
    rig.actions.clear();
    rig.notes.set_mode(pmo::Notes::Mode::Legato);
    rig.drain();
    CHECK(has_action(rig.actions, Kind::EndVoice, second));
    CHECK_FALSE(has_action(rig.actions, Kind::EndVoice, first));
    std::array<pmo::Notes::Sound, pmo::Notes::kMaxNotes> out{};
    CHECK(rig.notes.sounding(out.data(), out.size()) == 1);
    CHECK(out[0].pitch == doctest::Approx(60.0f));
    rig.actions.clear();
    rig.notes.set_mode(pmo::Notes::Mode::Poly);
    rig.drain();
    CHECK(has_action(rig.actions, Kind::StartVoice, second));
    CHECK(rig.notes.sounding(out.data(), out.size()) == 2);
  }
  {
    Rig rig(Mode::Legato, Priority::Last, 4);
    rig.event(note_on(60, 1, 0.8f));
    const uint32_t first = rig.actions.back().token;
    rig.actions.clear();
    rig.event(note_on(64, 2, 0.5f));
    const uint32_t second = rig.actions.back().token;
    rig.actions.clear();
    rig.notes.set_priority(pmo::Notes::Priority::Low);
    rig.drain();
    CHECK(has_action(rig.actions, Kind::MoveVoice, first));
    CHECK_FALSE(has_action(rig.actions, Kind::MoveVoice, second));
  }
}

TEST_CASE("notes: fixed random streams match the reference model") {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  const int polyphonies[] = {2, 3, 4, 8};
  const uint32_t seeds[] = {0x58u, 0x1234u, 0xC0FFEEu};
  const int keys[] = {36, 40, 43, 48, 52, 55, 60, 64, 67, 72};
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      for (int seed_index = 0; seed_index < 3; ++seed_index) {
        Rig rig(mode, priority, polyphonies[seed_index]);
        std::mt19937 rng(seeds[seed_index] ^ (uint32_t(seed_index) << 24) ^
                         (uint32_t(int(mode)) << 8) ^ uint32_t(int(priority)));
        int next_id = 1;
        auto pick_id = [&]() { return (rng() % 4) == 0 ? -1 : next_id++; };
        for (int i = 0; i < 300; ++i) {
          const int roll = int(rng() % 100);
          pmo::Event e;
          if (roll < 34) {
            e = note_on(keys[rng() % 10], pick_id(), 0.1f + float(rng() % 100) / 100.0f,
                        int(rng() % 3), (rng() % 8) == 0 ? float(int(rng() % 5) - 2) : 0.0f);
          } else if (roll < 58) {
            const auto& ns = rig.notes.notes();
            if (ns.empty()) {
              e = note_on(keys[rng() % 10], pick_id(), 0.7f);
            } else {
              const auto& n = ns[rng() % ns.size()];
              const int choice = int(rng() % 5);
              if (choice == 0) e = note_off(-1, -1);
              else if (choice == 1) e = note_off(n.key, -1, n.channel);
              else if (choice == 2) e = note_off(n.key, n.id + 1000, n.channel);
              else e = note_off(n.key, n.id, n.channel);
            }
          } else if (roll < 76) {
            const auto& ns = rig.notes.notes();
            if (ns.empty()) {
              e = choke(keys[rng() % 10], int(rng() % 1000));
            } else {
              const auto& n = ns[rng() % ns.size()];
              const int choice = int(rng() % 5);
              if (choice == 0) e = choke(n.key, -1, n.channel);
              else if (choice == 1) e = choke(-1, n.id);
              else if (choice == 2) e = choke(n.key, n.id + 1000, n.channel);
              else e = choke(n.key, n.id, n.channel);
            }
          } else if (roll < 88) {
            e = sustain(int(rng() % 4), (rng() % 2) == 0);
          } else {
            const auto& ns = rig.notes.notes();
            if (ns.empty()) {
              e = note_on(keys[rng() % 10], pick_id(), 0.7f);
            } else {
              const auto& n = ns[rng() % ns.size()];
              const int which = 1 + int(rng() % 3);
              const float value = which == 1 ? float(int(rng() % 9) - 4) * 0.5f
                                              : float(rng() % 100) / 100.0f;
              e = expression(n.key, (rng() % 4) == 0 ? -1 : n.id, which, value, n.channel);
            }
          }
          rig.step({e});
        }
        std::vector<pmo::Event> finish;
        for (const pmo::Notes::Note& n : rig.notes.notes())
          finish.push_back(note_off(n.key, n.id, n.channel));
        if (!finish.empty()) rig.step(finish);
        for (int ch = 0; ch < 4; ++ch) rig.step({sustain(ch, false)});
        CHECK(rig.notes.active_count() == 0);
        std::array<pmo::Notes::Sound, pmo::Notes::kMaxNotes> out{};
        CHECK(rig.notes.sounding(out.data(), out.size()) == 0);
        CHECK(rig.ended == rig.model.ended_counts());
      }
    }
  }
}

TEST_CASE("notes: pedal state and lift are kept per port and channel") {
  pmo::Notes notes(pmo::Notes::Mode::Poly, pmo::Notes::Priority::Last);
  notes.sustain(0, 0, true);
  notes.sustain(1, 0, true);
  notes.note_on(0, 0, 60, 1, 0.8f);
  notes.note_off(0, 0, 60, 1, 0.5f);
  notes.note_on(1, 0, 64, 2, 0.7f);
  notes.note_off(1, 0, 64, 2, 0.5f);
  std::array<pmo::Notes::Sound, 4> sounds{};
  CHECK(notes.sounding(sounds.data(), sounds.size()) == 2);
  notes.sustain(0, 0, false);
  const size_t after_port0 = notes.sounding(sounds.data(), sounds.size());
  REQUIRE(after_port0 == 1);
  CHECK(sounds[0].pitch == 64.0f);
  CHECK(sounds[0].velocity == 0.7f);
  notes.sustain(1, 0, false);
  CHECK(notes.sounding(sounds.data(), sounds.size()) == 0);
}

TEST_CASE("notes: beyond 2048 held notes evicts the oldest with a NOTE_END") {
  pmo::Notes notes(pmo::Notes::Mode::Mono, pmo::Notes::Priority::Last);
  std::array<uint32_t, 2050> tokens{};
  pmo::Notes::Action action;
  auto drain = [&]() {
    std::vector<pmo::Notes::Action> out;
    while (notes.next_action(action)) out.push_back(action);
    return out;
  };
  for (size_t i = 0; i < pmo::Notes::kMaxNotes; ++i) {
    notes.note_on(0, 0, 36 + (i % 90), i + 1, 0.5f);
    const auto acts = drain();
    REQUIRE(!acts.empty());
    tokens[i] = acts.front().token;
  }
  CHECK(notes.active_count() == pmo::Notes::kMaxNotes);
  notes.note_on(0, 0, 60, 9999, 0.5f);
  const auto acts = drain();
  CHECK(std::any_of(acts.begin(), acts.end(), [&](const pmo::Notes::Action& a) {
    return a.kind == pmo::Notes::ActionKind::NoteEnd && a.token == tokens[0];
  }));
  CHECK(notes.active_count() == pmo::Notes::kMaxNotes);
  CHECK_FALSE(notes.voice_stolen(999999u));
}
