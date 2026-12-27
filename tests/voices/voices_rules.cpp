// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
#include "rules_model.h"

#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string_view>
#include <tuple>
#include <vector>

using t13::Build;
using rules_model::Mode;
using rules_model::Priority;

namespace t58 {

using namespace pmo;

struct LaneRecord {
  float pitch = 0.0f;
  float gate = 0.0f;
  float velocity = 0.0f;
  float pressure = 0.0f;
  float slide = 0.0f;
  int age = 0;
};

struct Observation {
  std::vector<LaneRecord> lanes;
  int resets = 0;
};

Observation* g_observation = nullptr;

struct Probe {
  enum In { kPitch, kGate, kVelocity, kPressure, kSlide };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"},
                                        {"gate", "Gate"},
                                        {"velocity", "Velocity"},
                                        {"pressure", "Pressure"},
                                        {"slide", "Slide"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr ModuleInfo info = {"t58_probe", "Rule Probe", inlets, outlets, {}};
  void prepare(const Setup&) {}
  void reset() {
    age_ = 0;
    level_ = 0.0f;
    if (g_observation != nullptr) ++g_observation->resets;
  }
  void process(const LaneIo& io) {
    ++age_;
    if (g_observation != nullptr) {
      const int n = io.frames - 1;
      g_observation->lanes.push_back({io.in(kPitch)[n], io.in(kGate)[n], io.in(kVelocity)[n],
                                      io.in(kPressure)[n], io.in(kSlide)[n], age_});
    }
    float* out = io.out(kOut);
    const float* gate = io.in(kGate);
    for (int i = 0; i < io.frames; ++i) {
      if (gate[i] > 0.5f)
        level_ = 1.0f;
      else
        level_ *= 0.995f;
      out[i] = level_;
    }
  }

 private:
  int age_ = 0;
  float level_ = 0.0f;
};

PMO_MODULE(Probe);

}

namespace {

using rules_model::Model;
using rules_model::NoteKey;
using rules_model::Sound;

const char* mode_name(Mode mode) {
  if (mode == Mode::Poly) return "poly";
  if (mode == Mode::Mono) return "mono";
  return "legato";
}

const char* priority_name(Priority priority) {
  if (priority == Priority::Low) return "low";
  if (priority == Priority::High) return "high";
  return "last";
}

std::string_view priority_text(Priority priority) { return priority_name(priority); }

Build rules_patch(Mode mode, Priority priority, int polyphony, int seed = 1,
                  double max_tail_seconds = 0.0) {
  Build b(16, false);
  b.set("polyphony", polyphony)
      .set("mono", mode != Mode::Poly)
      .set("legato", mode == Mode::Legato)
      .set("note_priority", std::string(priority_text(priority)))
      .set("seed", seed)
      .mod(1, "note_in")
      .mod(2, "t58_probe")
      .mod(3, "voice_mix", {{"max_tail", max_tail_seconds}})
      .mod(4, "audio_out")
      .cable(1, "pitch", 2, "pitch")
      .cable(1, "gate", 2, "gate")
      .cable(1, "velocity", 2, "velocity")
      .cable(1, "pressure", 2, "pressure")
      .cable(1, "slide", 2, "slide")
      .cable(2, "out", 3, "left")
      .cable(3, "left", 4, "left")
      .cable(3, "right", 4, "right");
  return b;
}

std::unique_ptr<pmo::Engine> make_engine(Mode mode, Priority priority, int polyphony, int seed,
                                         std::vector<pmo::NoteEnd>* ends,
                                         double max_tail_seconds = 0.0) {
  Build b = rules_patch(mode, priority, polyphony, seed, max_tail_seconds);
  auto engine = t13::make_engine(b.patch());
  engine->set_note_end_callback(ends, [](void* ctx, const pmo::NoteEnd& n) {
    static_cast<std::vector<pmo::NoteEnd>*>(ctx)->push_back(n);
  });
  return engine;
}

pmo::Event event_on(int frame, int port, int channel, int key, int id, float velocity,
                    float retune = 0.0f) {
  pmo::Event e;
  e.kind = pmo::Event::NoteOn;
  e.frame = frame;
  e.port = port;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.velocity = velocity;
  e.retune = retune;
  return e;
}

pmo::Event event_off(int frame, int port, int channel, int key, int id, float velocity = 0.5f) {
  pmo::Event e;
  e.kind = pmo::Event::NoteOff;
  e.frame = frame;
  e.port = port;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.release_velocity = velocity;
  return e;
}

pmo::Event event_choke(int frame, int port, int channel, int key, int id) {
  pmo::Event e;
  e.kind = pmo::Event::NoteChoke;
  e.frame = frame;
  e.port = port;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  return e;
}

pmo::Event event_expression(int frame, int port, int channel, int key, int id, int which,
                            float value) {
  pmo::Event e;
  e.kind = pmo::Event::NoteExpression;
  e.frame = frame;
  e.port = port;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.index = which;
  e.value = value;
  return e;
}

pmo::Event event_sustain(int frame, int channel, bool on) {
  pmo::Event e;
  e.kind = pmo::Event::Sustain;
  e.frame = frame;
  e.channel = channel;
  e.value = on ? 1.0f : 0.0f;
  return e;
}

std::map<NoteKey, int> end_counts(const std::vector<pmo::NoteEnd>& ends) {
  std::map<NoteKey, int> out;
  for (const pmo::NoteEnd& n : ends) ++out[NoteKey{n.port, n.channel, n.key, n.note_id}];
  return out;
}

std::string describe_event(const pmo::Event& e) {
  std::ostringstream o;
  o << "f=" << e.frame << " ";
  if (e.kind == pmo::Event::NoteOn)
    o << "on p=" << e.port << " ch=" << e.channel << " k=" << e.key << " id=" << e.note_id
      << " vel=" << e.velocity << " retune=" << e.retune;
  else if (e.kind == pmo::Event::NoteOff)
    o << "off p=" << e.port << " ch=" << e.channel << " k=" << e.key << " id=" << e.note_id;
  else if (e.kind == pmo::Event::NoteChoke)
    o << "choke p=" << e.port << " ch=" << e.channel << " k=" << e.key << " id=" << e.note_id;
  else if (e.kind == pmo::Event::NoteExpression)
    o << "expr p=" << e.port << " ch=" << e.channel << " k=" << e.key << " id=" << e.note_id
      << " which=" << e.index << " value=" << e.value;
  else if (e.kind == pmo::Event::Sustain)
    o << "sustain ch=" << e.channel << " value=" << e.value;
  else
    o << "other kind=" << int(e.kind);
  return o.str();
}

std::string describe_sequence(const std::vector<pmo::Event>& events) {
  std::ostringstream o;
  for (const pmo::Event& e : events) o << "  " << describe_event(e) << "\n";
  return o.str();
}

void apply_model(Model& model, const pmo::Event& e) {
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

using Score = std::vector<std::vector<pmo::Event>>;

int ending_blocks_for(double max_tail_seconds) {
  const int frames = int(std::llround(max_tail_seconds * 48000.0));
  return std::max(1, (frames + 15) / 16);
}

struct Rig {
  Model model;
  std::unique_ptr<pmo::PatchEditor> editor;
  std::unique_ptr<pmo::Engine> engine;
  std::vector<pmo::NoteEnd> ends;
  std::vector<float> in;
  std::vector<float> left;
  std::vector<float> right;
  Mode mode;
  Priority priority;
  int polyphony;
  int ending_blocks;
  std::array<bool, 16> sustain{};
  std::map<NoteKey, int> all_ended;
  size_t counted_ends = 0;

  Rig(Mode m, Priority p, int poly, double max_tail_seconds = 0.0)
      : model(m, p, poly, ending_blocks_for(max_tail_seconds)),
        editor(std::make_unique<pmo::PatchEditor>(
            rules_patch(m, p, poly, 1, max_tail_seconds).patch(), pmo::Registry::global(),
            48000.0)),
        ends(),
        in(16, 0.0f),
        left(16, 0.0f),
        right(16, 0.0f),
        mode(m),
        priority(p),
        polyphony(poly),
        ending_blocks(ending_blocks_for(max_tail_seconds)) {
    pmo::CompileResult compiled = editor->build();
    REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
    engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
    engine->set_note_end_callback(&ends, [](void* ctx, const pmo::NoteEnd& n) {
      static_cast<std::vector<pmo::NoteEnd>*>(ctx)->push_back(n);
    });
  }

  void account_ends() {
    for (size_t i = counted_ends; i < ends.size(); ++i)
      ++all_ended[NoteKey{ends[i].port, ends[i].channel, ends[i].key, ends[i].note_id}];
    counted_ends = ends.size();
  }

  t58::Observation step(const std::vector<pmo::Event>& events) {
    for (const pmo::Event& e : events) {
      apply_model(model, e);
      if (e.kind == pmo::Event::Sustain && e.channel >= 0 && e.channel < 16)
        sustain[size_t(e.channel)] = e.value > 0.5f;
    }
    model.block_end();
    t58::Observation obs;
    t58::g_observation = &obs;
    const float* ins[2] = {in.data(), in.data()};
    float* outs[2] = {left.data(), right.data()};
    const pmo::Transport transport{};
    engine->process(ins, outs, 16, transport, events);
    t58::g_observation = nullptr;
    account_ends();
    return obs;
  }

  void advance(int blocks) {
    const pmo::Transport transport{};
    const float* ins[2] = {in.data(), in.data()};
    float* outs[2] = {left.data(), right.data()};
    for (int b = 0; b < blocks; ++b) {
      model.block_end();
      t58::g_observation = nullptr;
      engine->process(ins, outs, 16, transport, {});
    }
    account_ends();
  }

  void switch_settings(Mode next_mode, Priority next_priority) {
    model.apply_settings(next_mode, next_priority);
    mode = next_mode;
    priority = next_priority;
    pmo::PatchSettings settings = editor->patch().settings;
    settings.mono = next_mode != Mode::Poly;
    settings.legato = next_mode == Mode::Legato;
    settings.note_priority = next_priority == Priority::Low
                                 ? pmo::NotePriority::Low
                                 : next_priority == Priority::High ? pmo::NotePriority::High
                                                                   : pmo::NotePriority::Last;
    REQUIRE(editor->set_settings(settings));
    REQUIRE(editor->flush(*engine));
  }
};

double peak_abs(const std::vector<float>& values) {
  double peak = 0.0;
  for (float v : values) peak = std::max(peak, double(std::fabs(double(v))));
  return peak;
}

std::vector<Sound> observed_sounds(const t58::Observation& obs) {
  std::vector<Sound> out;
  for (const t58::LaneRecord& l : obs.lanes)
    if (l.gate > 0.5f) out.push_back({l.pitch, l.velocity});
  std::sort(out.begin(), out.end());
  return out;
}

bool same_sounds(const std::vector<Sound>& a, const std::vector<Sound>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::fabs(a[i].pitch - b[i].pitch) > 1e-4f) return false;
    if (std::fabs(a[i].velocity - b[i].velocity) > 1e-4f) return false;
  }
  return true;
}

std::string sounds_text(const std::vector<Sound>& s) {
  std::ostringstream o;
  o << "[";
  for (size_t i = 0; i < s.size(); ++i) {
    if (i) o << ", ";
    o << "(" << s[i].pitch << "," << s[i].velocity << ")";
  }
  o << "]";
  return o.str();
}

std::string counts_text(const std::map<NoteKey, int>& c) {
  std::ostringstream o;
  o << "{";
  bool first = true;
  for (const auto& [k, n] : c) {
    if (!first) o << ", ";
    first = false;
    o << std::get<0>(k) << "/" << std::get<1>(k) << "/" << std::get<2>(k) << "/" << std::get<3>(k)
      << "=" << n;
  }
  o << "}";
  return o.str();
}

std::string compare_state(const Model& model, const t58::Observation& obs,
                          const std::vector<pmo::NoteEnd>& ends) {
  const std::vector<Sound> want = model.sounding_view();
  const std::vector<Sound> got = observed_sounds(obs);
  if (!same_sounds(want, got))
    return "sounding expected " + sounds_text(want) + " observed " + sounds_text(got);
  const std::map<NoteKey, int> want_ends = model.ended_counts();
  const std::map<NoteKey, int> got_ends = end_counts(ends);
  if (want_ends != got_ends)
    return "NOTE_END expected " + counts_text(want_ends) + " observed " + counts_text(got_ends);
  return {};
}

std::string compare_tail_state(const Model& model, const t58::Observation& obs,
                                const std::vector<pmo::NoteEnd>& ends) {
  const std::string base = compare_state(model, obs, ends);
  if (!base.empty()) return base;
  for (const t58::LaneRecord& lane : obs.lanes) {
    if (lane.gate != 0.0f && lane.gate != 1.0f)
      return "lane gate is neither 0 nor 1: " + std::to_string(lane.gate);
    if (!std::isfinite(lane.pitch) || !std::isfinite(lane.velocity))
      return "non-finite lane pitch or velocity";
  }
  std::ostringstream out;
  size_t gated = 0;
  for (const t58::LaneRecord& lane : obs.lanes)
    if (lane.gate > 0.5f) ++gated;
  if (gated != model.sounding_view().size())
    return "gated lane count " + std::to_string(gated) + " differs from model " +
           std::to_string(model.sounding_view().size());
  return {};
}

std::vector<rules_model::VoiceState> observed_voice_states(const t58::Observation& obs) {
  std::vector<rules_model::VoiceState> out;
  for (const t58::LaneRecord& lane : obs.lanes)
    out.push_back({lane.pitch, lane.gate, lane.velocity, lane.pressure, lane.slide});
  std::sort(out.begin(), out.end());
  return out;
}

std::string voice_states_text(const std::vector<rules_model::VoiceState>& states) {
  std::ostringstream o;
  o << "[";
  for (size_t i = 0; i < states.size(); ++i) {
    if (i != 0) o << ", ";
    o << "(" << states[i].pitch << "," << states[i].gate << "," << states[i].velocity << ","
      << states[i].pressure << "," << states[i].slide << ")";
  }
  o << "]";
  return o.str();
}

std::string compare_full_state(const Model& model, const t58::Observation& obs,
                               const std::vector<pmo::NoteEnd>& ends) {
  const std::string base = compare_tail_state(model, obs, ends);
  if (!base.empty()) return base;
  const std::vector<rules_model::VoiceState> want = model.voice_view();
  const std::vector<rules_model::VoiceState> got = observed_voice_states(obs);
  if (want.size() != got.size())
    return "active lane count expected " + std::to_string(want.size()) + " observed " +
           std::to_string(got.size()) + " expected " + voice_states_text(want) + " observed " +
           voice_states_text(got);
  for (size_t i = 0; i < want.size(); ++i) {
    if (std::fabs(want[i].pitch - got[i].pitch) > 1e-4f ||
        std::fabs(want[i].gate - got[i].gate) > 1e-6f ||
        std::fabs(want[i].velocity - got[i].velocity) > 1e-4f ||
        std::fabs(want[i].pressure - got[i].pressure) > 1e-4f ||
        std::fabs(want[i].slide - got[i].slide) > 1e-4f)
      return "active lanes expected " + voice_states_text(want) + " observed " +
             voice_states_text(got);
  }
  return {};
}

std::string run_score(Rig& rig, const Score& score, bool finish_empty = true,
                      int empty_lanes_after = -1) {
  std::ostringstream events_text;
  for (size_t block = 0; block < score.size(); ++block) {
    for (const pmo::Event& e : score[block]) events_text << "  " << describe_event(e) << "\n";
    const t58::Observation obs = rig.step(score[block]);
    std::string error = compare_state(rig.model, obs, rig.ends);
    if (!error.empty())
      return "block " + std::to_string(block) + ": " + error + "\nsequence up to here:\n" +
             events_text.str();
    if (int(block) == empty_lanes_after && !obs.lanes.empty())
      return "block " + std::to_string(block) + ": expected no active lanes\n" +
             events_text.str();
  }
  if (finish_empty) {
    const t58::Observation obs = rig.step({});
    std::string error = compare_state(rig.model, obs, rig.ends);
    if (!error.empty()) return "final empty block: " + error;
    if (!obs.lanes.empty())
      return "final empty block: expected no active lanes, got " +
             std::to_string(obs.lanes.size());
    if (rig.model.active_count() != 0)
      return "final empty block: model still has " + std::to_string(rig.model.active_count()) +
             " active notes";
  }
  return {};
}

void run_every_mode_and_priority(const std::string& name,
                                 const std::function<Score(Mode, Priority)>& build,
                                 int polyphony = 4, bool finish_empty = true,
                                 int empty_lanes_after = -1) {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      Rig rig(mode, priority, polyphony);
      const std::string error =
          run_score(rig, build(mode, priority), finish_empty, empty_lanes_after);
      const std::string context = name + " " + mode_name(mode) + " " + priority_name(priority) +
                                  " polyphony=" + std::to_string(polyphony);
      INFO(context);
      REQUIRE_MESSAGE(error.empty(), error);
    }
  }
}

}

TEST_CASE("rules: exact second-audit choke after off, also with pedal down") {
  run_every_mode_and_priority("choke after off", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.8f)},
                 {event_off(0, 0, 0, 60, 1), event_choke(5, 0, 0, 60, 1)}};
  }, 2, true, 1);
  run_every_mode_and_priority("choke after pedal-held off", [](Mode, Priority) {
    return Score{{event_sustain(0, 0, true), event_on(0, 0, 0, 60, 1, 0.8f)},
                 {event_off(0, 0, 0, 60, 1)},
                 {event_choke(0, 0, 0, 60, 1)},
                 {event_sustain(0, 0, false)}};
  }, 2);
}

TEST_CASE("rules: exact overlapping same-key ids in legato and mono") {
  run_every_mode_and_priority("overlap off first id", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.6f)},
                 {event_on(0, 0, 0, 60, 2, 0.7f)},
                 {event_off(0, 0, 0, 60, 1)},
                 {event_off(0, 0, 0, 60, 2)}};
  }, 2);
  run_every_mode_and_priority("overlap off second id", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.6f)},
                 {event_on(0, 0, 0, 60, 2, 0.7f)},
                 {event_off(0, 0, 0, 60, 2)},
                 {event_off(0, 0, 0, 60, 1)}};
  }, 2);
}

TEST_CASE("rules: exact choke removes only its note and returns to the held note") {
  run_every_mode_and_priority("choke 60 then off 64", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.8f)},
                 {event_on(0, 0, 0, 64, 2, 0.5f)},
                 {event_choke(0, 0, 0, 60, 1)},
                 {event_off(0, 0, 0, 64, 2)}};
  }, 2);
  run_every_mode_and_priority("low priority choke 64 then off 60", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.8f)},
                 {event_on(0, 0, 0, 64, 2, 0.5f)},
                 {event_choke(0, 0, 0, 64, 2)},
                 {event_off(0, 0, 0, 60, 1)}};
  }, 2);
  run_every_mode_and_priority("choke 64 back to 60 velocity", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.25f)},
                 {event_on(0, 0, 0, 64, 2, 0.75f)},
                 {event_choke(0, 0, 0, 64, 2)},
                 {event_off(0, 0, 0, 60, 1)}};
  }, 2);
  run_every_mode_and_priority("choke legato note clears held state", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.8f)},
                 {event_choke(0, 0, 0, 60, 1)},
                 {event_on(0, 0, 0, 64, 2, 0.5f)},
                 {event_off(0, 0, 0, 64, 2)}};
  }, 2);
}

TEST_CASE("rules: exact finding four malformed off and later correct offs") {
  run_every_mode_and_priority("finding four", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 42, 3, 0.8f)},
                 {event_on(0, 0, 0, 40, 4, 0.5f)},
                 {event_off(0, 0, 0, 42, 4)},
                 {event_off(0, 0, 0, 42, 3)},
                 {event_off(0, 0, 0, 40, 4)}};
  }, 2);
}

TEST_CASE("rules: exact wildcards and all-notes-off") {
  run_every_mode_and_priority("wildcard off id", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.8f)},
                 {event_on(0, 0, 0, 64, 2, 0.6f)},
                 {event_off(0, 0, -1, -1, 1)},
                 {event_off(0, 0, 0, 64, 2)}};
  }, 2);
  run_every_mode_and_priority("all notes off two keys", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.8f), event_on(0, 0, 0, 64, 2, 0.6f)},
                 {event_off(0, -1, -1, -1, -1)}};
  }, 2);
  run_every_mode_and_priority("wildcard choke and off", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.8f)},
                 {event_choke(0, 0, 0, -1, 1)},
                 {event_off(0, 0, 0, 60, 1)}};
  }, 2);
  run_every_mode_and_priority("wildcard choke all fields", [](Mode, Priority) {
    return Score{{event_on(0, 0, 0, 60, 1, 0.8f), event_on(0, 0, 0, 64, 2, 0.6f)},
                 {event_choke(0, -1, -1, -1, -1)}};
  }, 2);
}

TEST_CASE("rules: exact pedal fallback sequence") {
  run_every_mode_and_priority("pedal fallback", [](Mode, Priority) {
    return Score{{event_sustain(0, 0, true)},
                 {event_on(0, 0, 0, 60, 1, 0.8f)},
                 {event_off(0, 0, 0, 60, 1)},
                 {event_on(0, 0, 0, 64, 2, 0.5f)},
                 {event_sustain(0, 0, false)},
                 {event_off(0, 0, 0, 64, 2)}};
  }, 2);
}

TEST_CASE("rules: exact first-audit priority rejection sequences at 254 to 600 notes") {
  const int lengths[] = {254, 255, 256, 257, 600};
  for (int n : lengths) {
    run_every_mode_and_priority("priority rejection n=" + std::to_string(n), [n](Mode, Priority) {
      Score score;
      score.push_back({event_on(0, 0, 0, 36, 1, 0.8f)});
      for (int i = 0; i < n; ++i) {
        const int key = 37 + (i % 90);
        const int id = 2 + i;
        score.push_back({event_on(0, 0, 0, key, id, 0.6f)});
        score.push_back({event_off(0, 0, 0, key, id)});
      }
      score.push_back({event_off(0, 0, 0, 36, 1)});
      return score;
    }, 2);
  }
}

TEST_CASE("rules: exact first-audit detached overlapped and held-key sequences at 254 to 600 notes") {
  const int lengths[] = {254, 255, 256, 257, 600};
  const int keys[] = {52, 55, 60, 64};
  for (int scenario = 0; scenario < 3; ++scenario) {
    for (int n : lengths) {
      run_every_mode_and_priority(
          std::string("audit long scenario ") + std::to_string(scenario) + " n=" + std::to_string(n),
          [scenario, n, &keys](Mode, Priority) {
            Score score;
            if (scenario == 0) {
              for (int i = 0; i < n; ++i) {
                const int key = keys[i % 4];
                const int id = 1 + i;
                score.push_back({event_on(0, 0, 0, key, id, 0.6f)});
                score.push_back({event_off(0, 0, 0, key, id)});
              }
            } else if (scenario == 1) {
              std::vector<pmo::Event> offs;
              for (int i = 0; i < n; ++i) {
                const int key = keys[i % 4];
                const int id = 1 + i;
                score.push_back({event_on(0, 0, 0, key, id, 0.6f)});
                offs.push_back(event_off(0, 0, 0, key, id));
              }
              for (int i = n - 1; i >= 0; --i) score.push_back({offs[size_t(i)]});
            } else {
              std::vector<pmo::Event> offs;
              for (int i = 0; i < n; ++i) {
                const int channel = (i / 128) % 16;
                const int key = i % 128;
                const int id = 1 + i;
                score.push_back({event_on(0, 0, channel, key, id, 0.6f)});
                offs.push_back(event_off(0, 0, channel, key, id));
              }
              for (int i = n - 1; i >= 0; --i) score.push_back({offs[size_t(i)]});
            }
            return score;
          }, 2);
    }
  }
}

TEST_CASE("rules: exact 2048 and 2049 notes held at once") {
  const int counts[] = {2048, 2049};
  for (int count : counts) {
    run_every_mode_and_priority(
        "held at once n=" + std::to_string(count),
        [count](Mode, Priority) {
          Score score;
          for (int i = 0; i < count; ++i) {
            const int channel = i < 2048 ? (i / 128) % 16 : 0;
            const int key = i < 2048 ? i % 128 : 0;
            score.push_back({event_on(0, 0, channel, key, i + 1, 0.5f)});
          }
          for (int i = count; i > 0; --i) {
            const int index = i - 1;
            const int channel = index < 2048 ? (index / 128) % 16 : 0;
            const int key = index < 2048 ? index % 128 : 0;
            score.push_back({event_off(0, 0, channel, key, index + 1)});
          }
          return score;
        },
        128);
  }
}

TEST_CASE("rules: large pedal drain above 256 notes") {
  const int counts[] = {257, 600};
  for (int count : counts) {
    run_every_mode_and_priority(
        "pedal drain n=" + std::to_string(count),
        [count](Mode, Priority) {
          Score score;
          score.push_back({event_sustain(0, 0, true)});
          for (int i = 0; i < count; ++i) {
            const int key = i % 128;
            const int id = i + 1;
            const float velocity = 0.2f + 0.6f * float(i % 5) / 4.0f;
            score.push_back({event_on(0, 0, 0, key, id, velocity)});
          }
          for (int i = 0; i < count; ++i) {
            const int key = i % 128;
            const int id = i + 1;
            score.push_back({event_off(0, 0, 0, key, id)});
          }
          score.push_back({event_sustain(0, 0, false)});
          for (int i = 0; i < 20; ++i) {
            const int key = 36 + i;
            const int id = 10000 + i;
            score.push_back({event_on(0, 0, 0, key, id, 0.8f)});
            score.push_back({event_off(0, 0, 0, key, id)});
          }
          return score;
        },
        128);
  }
}

TEST_CASE("rules: large random chokes wildcards priorities") {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  const int keys[] = {36, 48, 60, 60, 64, 72};
  const int polyphony = 128;
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      const uint32_t seed = 0x1A2B3C4Du ^ (uint32_t(mode_name(mode)[0]) << 16) ^
                            (uint32_t(priority_name(priority)[0]) << 24);
      std::mt19937 rng(seed);
      Rig rig(mode, priority, polyphony);
      std::vector<pmo::Event> log;
      int next_id = 1;
      int step_index = 0;
      auto step = [&](const pmo::Event& e) {
        log.push_back(e);
        const t58::Observation obs = rig.step({e});
        const std::string error = compare_state(rig.model, obs, rig.ends);
        if (!error.empty()) {
          std::ostringstream out;
          out << "seed=" << seed << " mode=" << mode_name(mode)
              << " priority=" << priority_name(priority) << " polyphony=" << polyphony
              << " step=" << step_index << " error=" << error << "\nrecent events:\n";
          const size_t first = log.size() > 24 ? log.size() - 24 : 0;
          for (size_t i = first; i < log.size(); ++i)
            out << "  " << (step_index - int(log.size() - i)) << ": "
                << describe_event(log[i]) << "\n";
          FAIL(out.str());
        }
        ++step_index;
      };
      auto on_note = [&](int port, int channel, int key) {
        step(event_on(0, port, channel, key, next_id++, 0.2f + 0.6f * float(rng() % 101) / 100.0f));
      };
      for (int i = 0; i < 520; ++i)
        on_note(int(i % 2), int((i / 2) % 4), keys[rng() % 6]);
      step(event_choke(0, 0, 0, -1, -1));
      step(event_choke(0, -1, 1, -1, -1));
      step(event_choke(0, 1, -1, -1, -1));
      for (int ch = 0; ch < 4; ++ch) step(event_sustain(0, ch, true));
      step(event_off(0, -1, -1, -1, -1));
      for (int ch = 0; ch < 4; ++ch) step(event_sustain(0, ch, false));
      step(event_sustain(0, 0, false));
      step(event_off(0, -1, -1, -1, -1));
      if (rig.model.active_count() != 0) FAIL("model still has notes after first drain");

      for (int i = 0; i < 2049; ++i)
        on_note(int(rng() % 2), int(rng() % 4), keys[rng() % 6]);
      if (mode != Mode::Poly) REQUIRE(rig.model.active_count() == 2049);
      step(event_choke(0, 0, 0, -1, -1));
      step(event_choke(0, 1, -1, -1, -1));
      step(event_choke(0, -1, -1, -1, -1));
      if (rig.model.active_count() != 0) FAIL("model still has notes after wildcard choke");

      for (int i = 0; i < 300; ++i)
        on_note(int(i % 2), int(i % 4), keys[rng() % 6]);
      for (int ch = 0; ch < 4; ++ch) step(event_sustain(0, ch, true));
      step(event_off(0, 0, 1, 60, -1));
      step(event_off(0, 0, 2, -1, -1));
      step(event_off(0, -1, 3, -1, -1));
      step(event_off(0, 1, -1, -1, -1));
      step(event_off(0, -1, -1, -1, -1));
      for (int ch = 0; ch < 4; ++ch) step(event_sustain(0, ch, false));
      step(event_off(0, -1, -1, -1, -1));
      if (rig.model.active_count() != 0) FAIL("model still has notes after second drain");

      for (int i = 0; i < 20; ++i) {
        const int key = 40 + i;
        const int id = next_id++;
        step(event_on(0, int(i % 2), int(i % 4), key, id, 0.7f));
        step(event_off(0, int(i % 2), int(i % 4), key, id));
      }
      const t58::Observation final_obs = rig.step({});
      const std::string final_error = compare_state(rig.model, final_obs, rig.ends);
      if (!final_error.empty()) FAIL(final_error);
      if (!final_obs.lanes.empty()) FAIL("active lanes after large random stream");
      if (rig.model.active_count() != 0) FAIL("model active notes after large random stream");
    }
  }
}

TEST_CASE("rules: exact pedal lift releases with tail in poly mono and legato") {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      Rig rig(mode, priority, 2, 0.01);
      t58::Observation obs = rig.step({event_sustain(0, 0, true), event_on(0, 0, 0, 60, 1, 0.8f)});
      std::string error = compare_state(rig.model, obs, rig.ends);
      const std::string context = std::string(mode_name(mode)) + " " + priority_name(priority);
      INFO(context);
      REQUIRE_MESSAGE(error.empty(), error);
      obs = rig.step({event_off(0, 0, 0, 60, 1)});
      error = compare_state(rig.model, obs, rig.ends);
      REQUIRE_MESSAGE(error.empty(), error);
      const std::vector<Sound> held = rig.model.sounding_view();
      REQUIRE(held.size() == 1);
      REQUIRE(rig.ends.empty());

      obs = rig.step({event_sustain(0, 0, false)});
      error = compare_state(rig.model, obs, rig.ends);
      REQUIRE_MESSAGE(error.empty(), error);
      CHECK(rig.ends.empty());
      REQUIRE(obs.lanes.size() == 1);
      const double first_peak = peak_abs(rig.left);
      CHECK(first_peak > 0.2);
      double previous = first_peak;
      bool decayed = false;
      for (int block = 1; block < 30; ++block) {
        obs = rig.step({});
        error = compare_state(rig.model, obs, rig.ends);
        REQUIRE_MESSAGE(error.empty(), error);
        const double peak = peak_abs(rig.left);
        if (block < 29) {
          CHECK(rig.ends.empty());
          CHECK(peak <= previous + 1e-6);
          if (peak < first_peak * 0.8) decayed = true;
        } else {
          CHECK(end_counts(rig.ends).at(NoteKey{0, 0, 60, 1}) == 1);
        }
        previous = peak;
      }
      CHECK(decayed);
      for (int block = 0; block < 80; ++block) {
        obs = rig.step({});
        error = compare_state(rig.model, obs, rig.ends);
        REQUIRE_MESSAGE(error.empty(), error);
        if (block > 0) CHECK(obs.lanes.empty());
      }
      CHECK(peak_abs(rig.left) < 1e-3);
      CHECK(rig.model.active_count() == 0);
      REQUIRE(rig.ends.size() == 1);
    }
  }
}

TEST_CASE("rules: legato moves without retriggering and mono retriggers") {
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  for (Priority priority : priorities) {
    const int first = priority == Priority::Low ? 64 : 60;
    const int second = priority == Priority::Low ? 60 : 64;
    Rig legato(Mode::Legato, priority, 2);
    t58::Observation o1 = legato.step({event_on(0, 0, 0, first, 1, 0.5f)});
    t58::Observation o2 = legato.step({event_on(0, 0, 0, second, 2, 0.7f)});
    t58::Observation o3 = legato.step({event_choke(0, 0, 0, second, 2)});
    INFO("legato priority " << priority_name(priority));
    REQUIRE(o1.lanes.size() == 1);
    REQUIRE(o2.lanes.size() == 1);
    REQUIRE(o3.lanes.size() == 1);
    CHECK(o2.lanes[0].age > o1.lanes[0].age);
    CHECK(o3.lanes[0].age > o2.lanes[0].age);
    const std::string lerr = compare_state(legato.model, o3, legato.ends);
    REQUIRE_MESSAGE(lerr.empty(), lerr);

    Rig mono(Mode::Mono, priority, 2);
    t58::Observation m1 = mono.step({event_on(0, 0, 0, first, 1, 0.5f)});
    t58::Observation m2 = mono.step({event_on(0, 0, 0, second, 2, 0.7f)});
    t58::Observation m3 = mono.step({event_choke(0, 0, 0, second, 2)});
    INFO("mono priority " << priority_name(priority));
    REQUIRE(m1.lanes.size() == 1);
    REQUIRE(m2.lanes.size() == 1);
    REQUIRE(m3.lanes.size() == 1);
    CHECK(m2.lanes[0].age == 1);
    CHECK(m3.lanes[0].age == 1);
    const std::string merr = compare_state(mono.model, m3, mono.ends);
    REQUIRE_MESSAGE(merr.empty(), merr);
  }
}

TEST_CASE("rules: note expression reaches a releasing and a pedal-held note") {
  Rig rig(Mode::Poly, Priority::Last, 2);
  t58::Observation obs = rig.step({event_on(0, 0, 0, 60, 1, 0.8f)});
  obs = rig.step({event_off(0, 0, 0, 60, 1), event_expression(5, 0, 0, 60, 1, 1, 2.0f)});
  bool saw_pitch = false;
  for (const t58::LaneRecord& lane : obs.lanes)
    if (lane.gate <= 0.5f && std::fabs(lane.pitch - 62.0f) < 1e-3f) saw_pitch = true;
  const std::string error = compare_state(rig.model, obs, rig.ends);
  CHECK_MESSAGE(error.empty(), error);
  CHECK(saw_pitch);

  Rig pedal(Mode::Poly, Priority::Last, 2);
  pedal.step({event_sustain(0, 0, true), event_on(0, 0, 0, 60, 1, 0.8f)});
  pedal.step({event_off(0, 0, 0, 60, 1)});
  const t58::Observation p = pedal.step({event_expression(0, 0, 0, 60, 1, 1, 2.0f)});
  const std::vector<Sound> want{{62.0f, 0.8f}};
  CHECK(same_sounds(observed_sounds(p), want));
  const std::string perr = compare_state(pedal.model, p, pedal.ends);
  REQUIRE_MESSAGE(perr.empty(), perr);
}

TEST_CASE("rules: each priority chooses the expected note in a scripted overlapping sequence") {
  const Mode modes[] = {Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      CAPTURE(mode_name(mode));
      CAPTURE(priority_name(priority));
      Rig rig(mode, priority, 4);
      rig.step({event_on(0, 0, 0, 60, 1, 0.5f)});
      rig.step({event_on(0, 0, 0, 64, 2, 0.6f)});
      rig.step({event_on(0, 0, 0, 67, 3, 0.7f)});
      rig.step({event_off(0, 0, 0, 67, 3)});
      const t58::Observation obs = rig.step({event_on(0, 0, 0, 62, 4, 0.8f)});
      const float want_pitch = priority == Priority::Low ? 60.0f
                               : priority == Priority::High ? 64.0f
                                                           : 62.0f;
      const float want_velocity = priority == Priority::Low ? 0.5f
                                  : priority == Priority::High ? 0.6f
                                                              : 0.8f;
      const std::vector<Sound> want{{want_pitch, want_velocity}};
      CHECK(same_sounds(observed_sounds(obs), want));
      const std::string error = compare_state(rig.model, obs, rig.ends);
      REQUIRE_MESSAGE(error.empty(), error);
    }
  }
}

TEST_CASE("rules: randomised model comparison after every event") {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  const int polyphonies[] = {2, 3, 4, 8};
  const uint32_t seeds[] = {0x58u, 0x1234u, 0xC0FFEEu, 0x5EEDu};
  const int keys[] = {36, 40, 43, 48, 52, 55, 60, 64, 67, 72};
  constexpr int kEvents = 260;

  auto first_failure = [&](Mode mode, Priority priority, int polyphony,
                           const std::vector<pmo::Event>& events) -> std::string {
    Rig rig(mode, priority, polyphony);
    for (const pmo::Event& e : events) {
      const t58::Observation obs = rig.step({e});
      const std::string error = compare_state(rig.model, obs, rig.ends);
      if (!error.empty()) return error;
    }
    return {};
  };
  auto sequence_fails = [&](Mode mode, Priority priority, int polyphony,
                            const std::vector<pmo::Event>& events) {
    return !first_failure(mode, priority, polyphony, events).empty();
  };

  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      for (int seed_index = 0; seed_index < 4; ++seed_index) {
        const uint32_t seed = seeds[seed_index];
        const int polyphony = polyphonies[seed_index];
        const bool all_ids_absent = seed_index == 3;
        std::mt19937 rng(seed ^ (uint32_t(mode_name(mode)[0]) << 16) ^
                         (uint32_t(priority_name(priority)[0]) << 24) ^
                         (uint32_t(seed_index) * 2654435761u));
        Rig rig(mode, priority, polyphony);
        std::vector<pmo::Event> events;
        int next_id = 1;
        auto pick_id = [&]() -> int {
          if (all_ids_absent || rng() % 4 == 0) return -1;
          return next_id++;
        };
        auto active_note = [&]() -> const rules_model::Note* {
          std::vector<const rules_model::Note*> active;
          for (const auto& n : rig.model.notes())
            if (!n.ended) active.push_back(&n);
          if (active.empty()) return nullptr;
          return active[rng() % active.size()];
        };
        auto fail = [&](const std::string& error, const std::vector<pmo::Event>& prefix) {
          std::vector<pmo::Event> shorter = prefix;
          bool changed = true;
          while (changed) {
            changed = false;
            for (size_t i = 0; i < shorter.size(); ++i) {
              std::vector<pmo::Event> candidate = shorter;
              candidate.erase(candidate.begin() + long(i));
              if (candidate.empty()) continue;
              if (sequence_fails(mode, priority, polyphony, candidate)) {
                shorter = std::move(candidate);
                changed = true;
                break;
              }
            }
          }
          const std::string short_error = first_failure(mode, priority, polyphony, shorter);
          std::ostringstream msg;
          msg << "seed=" << seed << " mode=" << mode_name(mode)
              << " priority=" << priority_name(priority) << " polyphony=" << polyphony
              << "\n" << (short_error.empty() ? error : short_error)
              << "\nshortest failing sequence:\n" << describe_sequence(shorter);
          INFO(msg.str());
          FAIL("engine and reference model disagree");
        };
        for (int i = 0; i < kEvents; ++i) {
          pmo::Event e;
          const uint32_t roll = rng() % 100;
          if (roll < 34) {
            const int note_id = pick_id();
            const float velocity = 0.1f + 0.9f * float(rng() % 101) / 100.0f;
            const float retune = (rng() % 8 == 0) ? float(int(rng() % 5) - 2) : 0.0f;
            e = event_on(0, 0, int(rng() % 4), keys[rng() % 10], note_id, velocity, retune);
          } else if (roll < 58) {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              e = event_on(0, 0, int(rng() % 4), keys[rng() % 10], pick_id(), 0.7f);
            } else {
              const int mode_roll = int(rng() % 5);
              if (mode_roll == 0)
                e = event_off(0, 0, -1, -1, n->id);
              else if (mode_roll == 1)
                e = event_off(0, 0, n->channel, n->key, -1);
              else if (mode_roll == 2)
                e = event_off(0, 0, n->channel, n->key, n->id + 1000);
              else
                e = event_off(0, 0, n->channel, n->key, n->id);
            }
          } else if (roll < 76) {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              e = event_choke(0, 0, int(rng() % 4), keys[rng() % 10], 1 + int(rng() % 1000));
            } else {
              const int mode_roll = int(rng() % 5);
              if (mode_roll == 0)
                e = event_choke(0, 0, n->channel, n->key, -1);
              else if (mode_roll == 1)
                e = event_choke(0, 0, -1, -1, n->id);
              else if (mode_roll == 2)
                e = event_choke(0, 0, n->channel, n->key, n->id + 1000);
              else
                e = event_choke(0, 0, n->channel, n->key, n->id);
            }
          } else if (roll < 88) {
            const rules_model::Note* n = active_note();
            if (n == nullptr)
              e = event_sustain(0, int(rng() % 4), rng() % 2 == 0);
            else
              e = event_sustain(0, n->channel, rng() % 2 == 0);
          } else {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              e = event_on(0, 0, int(rng() % 4), keys[rng() % 10], pick_id(), 0.7f);
            } else {
              const int which = 1 + int(rng() % 3);
              const float value =
                  which == 1 ? float(int(rng() % 9) - 4) * 0.5f
                             : float(rng() % 101) / 100.0f;
              e = event_expression(0, 0, n->channel, n->key,
                                   (rng() % 4 == 0) ? -1 : n->id, which, value);
            }
          }
          events.push_back(e);
          const t58::Observation obs = rig.step({e});
          const std::string error = compare_state(rig.model, obs, rig.ends);
          if (!error.empty()) fail(error, events);
        }
        std::vector<rules_model::Note> cleanup_notes;
        for (const auto& note : rig.model.notes())
          if (!note.ended) cleanup_notes.push_back(note);
        for (const rules_model::Note& n : cleanup_notes) {
          const pmo::Event off = event_off(0, 0, n.channel, n.key, n.id);
          events.push_back(off);
          const t58::Observation obs = rig.step({off});
          const std::string error = compare_state(rig.model, obs, rig.ends);
          if (!error.empty()) fail(error, events);
        }
        for (int ch = 0; ch < 16; ++ch) {
          const pmo::Event pedal = event_sustain(0, ch, false);
          events.push_back(pedal);
          const t58::Observation obs = rig.step({pedal});
          const std::string error = compare_state(rig.model, obs, rig.ends);
          if (!error.empty()) fail(error, events);
        }
        const t58::Observation final_obs = rig.step({});
        const std::string final_error = compare_state(rig.model, final_obs, rig.ends);
        if (!final_error.empty()) fail(final_error, events);
        if (!final_obs.lanes.empty()) fail("active lanes after all keys and pedal up", events);
        if (rig.model.active_count() != 0) fail("active model notes after all keys and pedal up", events);
        if (rig.model.ended_counts() != rig.all_ended)
          fail("host note NOTE_END counts do not match note-ons", events);
      }
    }
  }
}

TEST_CASE("rules: randomised live mode and priority switches match the model") {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  const int polyphonies[] = {2, 3, 4};
  const uint32_t seeds[] = {0x58u, 0x1234u, 0xC0FFEEu};
  const int keys[] = {36, 40, 43, 48, 52, 55, 60, 64, 67, 72};
  constexpr int kEvents = 140;
  struct Step {
    bool is_switch = false;
    Mode mode = Mode::Poly;
    Priority priority = Priority::Last;
    pmo::Event event;
  };
  auto event_text = [](const pmo::Event& e) {
    std::ostringstream out;
    out << describe_event(e);
    return out.str();
  };
  for (Mode start_mode : modes) {
    for (Priority start_priority : priorities) {
      for (int seed_index = 0; seed_index < 3; ++seed_index) {
        const int polyphony = polyphonies[seed_index];
        const uint32_t seed = seeds[seed_index];
        std::mt19937 rng(seed ^ (uint32_t(mode_name(start_mode)[0]) << 16) ^
                         (uint32_t(priority_name(start_priority)[0]) << 24) ^
                         (uint32_t(seed_index) * 2654435761u));
        Rig rig(start_mode, start_priority, polyphony);
        std::vector<Step> steps;
        std::map<NoteKey, int> started;
        int next_id = 1;
        auto pick_id = [&]() -> int { return (rng() % 4) == 0 ? -1 : next_id++; };
        auto active_note = [&]() -> const rules_model::Note* {
          std::vector<const rules_model::Note*> active;
          for (const auto& n : rig.model.notes())
            if (!n.ended) active.push_back(&n);
          if (active.empty()) return nullptr;
          return active[rng() % active.size()];
        };
        auto fail = [&](const std::string& error, int failed_index) {
          std::ostringstream out;
          out << "seed=" << seed << " mode=" << mode_name(start_mode)
              << " priority=" << priority_name(start_priority) << " polyphony=" << polyphony
              << " step=" << failed_index << " error=" << error << "\nsequence:\n";
          for (size_t i = 0; i < steps.size(); ++i) {
            out << "  " << i << ": ";
            if (steps[i].is_switch)
              out << "switch mode=" << mode_name(steps[i].mode)
                  << " priority=" << priority_name(steps[i].priority) << "\n";
            else
              out << event_text(steps[i].event) << "\n";
          }
          FAIL(out.str());
        };
        for (int i = 0; i < kEvents; ++i) {
          Step step;
          if ((rng() % 10) == 0) {
            step.is_switch = true;
            step.mode = modes[rng() % 3];
            step.priority = priorities[rng() % 3];
            steps.push_back(step);
            rig.switch_settings(step.mode, step.priority);
            const t58::Observation obs = rig.step({});
            const std::string error = compare_state(rig.model, obs, rig.ends);
            if (!error.empty()) fail(error, i);
            continue;
          }
          const uint32_t roll = rng() % 100;
          if (roll < 34) {
            const int note_id = pick_id();
            const int channel = int(rng() % 4);
            const int key = keys[rng() % 10];
            const float velocity = 0.1f + 0.9f * float(rng() % 101) / 100.0f;
            const float retune = (rng() % 8 == 0) ? float(int(rng() % 5) - 2) : 0.0f;
            step.event = event_on(0, 0, channel, key, note_id, velocity, retune);
            ++started[NoteKey{0, channel, key, note_id}];
          } else if (roll < 58) {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              step.event = event_on(0, 0, int(rng() % 4), keys[rng() % 10], pick_id(), 0.7f);
              ++started[NoteKey{0, step.event.channel, step.event.key, step.event.note_id}];
            } else {
              const int choice = int(rng() % 5);
              if (choice == 0)
                step.event = event_off(0, 0, -1, -1, n->id);
              else if (choice == 1)
                step.event = event_off(0, 0, n->channel, n->key, -1);
              else if (choice == 2)
                step.event = event_off(0, 0, n->channel, n->key, n->id + 1000);
              else
                step.event = event_off(0, 0, n->channel, n->key, n->id);
            }
          } else if (roll < 76) {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              step.event = event_choke(0, 0, int(rng() % 4), keys[rng() % 10], 1 + int(rng() % 1000));
            } else {
              const int choice = int(rng() % 5);
              if (choice == 0)
                step.event = event_choke(0, 0, n->channel, n->key, -1);
              else if (choice == 1)
                step.event = event_choke(0, 0, -1, -1, n->id);
              else if (choice == 2)
                step.event = event_choke(0, 0, n->channel, n->key, n->id + 1000);
              else
                step.event = event_choke(0, 0, n->channel, n->key, n->id);
            }
          } else if (roll < 88) {
            step.event = event_sustain(0, int(rng() % 4), (rng() % 2) == 0);
          } else {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              step.event = event_on(0, 0, int(rng() % 4), keys[rng() % 10], pick_id(), 0.7f);
              ++started[NoteKey{0, step.event.channel, step.event.key, step.event.note_id}];
            } else {
              const int which = 1 + int(rng() % 3);
              const float value = which == 1 ? float(int(rng() % 9) - 4) * 0.5f
                                              : float(rng() % 101) / 100.0f;
              step.event = event_expression(0, 0, n->channel, n->key,
                                            (rng() % 4 == 0) ? -1 : n->id, which, value);
            }
          }
          steps.push_back(step);
          const t58::Observation obs = rig.step({step.event});
          const std::string error = compare_state(rig.model, obs, rig.ends);
          if (!error.empty()) fail(error, i);
        }
        std::vector<rules_model::Note> cleanup_notes;
        for (const auto& note : rig.model.notes())
          if (!note.ended) cleanup_notes.push_back(note);
        int index = int(steps.size());
        for (const rules_model::Note& n : cleanup_notes) {
          Step step;
          step.event = event_off(0, 0, n.channel, n.key, n.id);
          steps.push_back(step);
          const t58::Observation obs = rig.step({step.event});
          const std::string error = compare_state(rig.model, obs, rig.ends);
          if (!error.empty()) fail(error, index);
          ++index;
        }
        for (int ch = 0; ch < 16; ++ch) {
          Step step;
          step.event = event_sustain(0, ch, false);
          steps.push_back(step);
          const t58::Observation obs = rig.step({step.event});
          const std::string error = compare_state(rig.model, obs, rig.ends);
          if (!error.empty()) fail(error, index);
          ++index;
        }
        const t58::Observation final_obs = rig.step({});
        const std::string final_error = compare_state(rig.model, final_obs, rig.ends);
        if (!final_error.empty()) fail(final_error, index);
        if (!final_obs.lanes.empty()) fail("active lanes after all keys and pedal up", index);
        if (rig.model.active_count() != 0) fail("active model notes after cleanup", index);
        if (rig.all_ended != started) fail("NOTE_END counts do not match note-ons", index);
      }
    }
  }
}

TEST_CASE("rules: a new mono or legato note steals a releasing lane and always sounds") {
  const Mode modes[] = {Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  const int polyphonies[] = {1, 2, 4};
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      for (int polyphony : polyphonies) {
        CAPTURE(int(mode));
        CAPTURE(int(priority));
        CAPTURE(polyphony);
        Rig rig(mode, priority, polyphony, 1.0);
        auto step = [&](const std::vector<pmo::Event>& events) {
          const t58::Observation obs = rig.step(events);
          const std::string error = compare_tail_state(rig.model, obs, rig.ends);
          INFO(error);
          REQUIRE_MESSAGE(error.empty(), error);
        };
        step({event_on(0, 0, 0, 60, 1, 0.8f)});
        step({event_off(0, 0, 0, 60, 1)});
        step({event_on(0, 0, 0, 62, 2, 0.7f)});
        step({event_off(0, 0, 0, 62, 2)});
        const std::vector<Sound> before = rig.model.sounding_view();
        step({event_on(0, 0, 0, 64, 3, 0.6f)});
        const std::vector<Sound> after = rig.model.sounding_view();
        REQUIRE(before.empty());
        REQUIRE(after == std::vector<Sound>{{64.0f, 0.6f}});
        step({event_off(0, 0, 0, 64, 3)});
        rig.advance(9000);
        step({});
        REQUIRE(rig.model.active_count() == 0);
        const std::map<NoteKey, int> want{
            {NoteKey{0, 0, 60, 1}, 1},
            {NoteKey{0, 0, 62, 2}, 1},
            {NoteKey{0, 0, 64, 3}, 1},
        };
        CHECK(end_counts(rig.ends) == want);
      }
    }
  }
}

TEST_CASE("rules: a note without a Voice sends NOTE_END in its ending block") {
  const Mode modes[] = {Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  const int polyphonies[] = {1, 2, 4};
  for (Mode mode : modes) {
    for (Priority priority : priorities) {
      for (int polyphony : polyphonies) {
        CAPTURE(int(mode));
        CAPTURE(int(priority));
        CAPTURE(polyphony);
        Rig rig(mode, priority, polyphony, 20.0);
        auto step = [&](const std::vector<pmo::Event>& events) {
          const t58::Observation obs = rig.step(events);
          const std::string error = compare_tail_state(rig.model, obs, rig.ends);
          INFO(error);
          REQUIRE_MESSAGE(error.empty(), error);
        };
        step({event_on(0, 0, 0, 60, 1, 0.8f)});
        step({event_on(0, 0, 0, 64, 2, 0.7f)});
        step({event_off(0, 0, 0, 64, 2)});
        const std::map<NoteKey, int> after_off = end_counts(rig.ends);
        CHECK(after_off == std::map<NoteKey, int>{{NoteKey{0, 0, 64, 2}, 1}});
        rig.advance(3000);
        step({});
        CHECK(end_counts(rig.ends) == std::map<NoteKey, int>{{NoteKey{0, 0, 64, 2}, 1}});
        CHECK(rig.model.active_count() == 1);
        CHECK(same_sounds(observed_sounds(rig.step({})), std::vector<Sound>{{60.0f, 0.8f}}));
      }
    }
  }
}

TEST_CASE("rules: tails random") {
  const Mode modes[] = {Mode::Poly, Mode::Mono, Mode::Legato};
  const Priority priorities[] = {Priority::Last, Priority::Low, Priority::High};
  const int polyphonies[] = {1, 2, 3, 4};
  const double tails[] = {0.05, 0.10, 0.15, 0.20, 0.25};
  const int keys[] = {36, 40, 43, 48, 52, 55, 60, 64, 67, 72};
  constexpr int kSeedsPerChunk = 30;
  constexpr int kChunks = 20;
  constexpr int kEvents = 300;
  auto run_chunk = [&](int chunk) {
    for (int offset = 0; offset < kSeedsPerChunk; ++offset) {
      const int seed_index = chunk * kSeedsPerChunk + offset;
      const uint64_t seed = 0x7A11F00DULL + uint64_t(seed_index);
      std::mt19937_64 rng(seed);
      const Mode start_mode = modes[rng() % 3];
      const Priority start_priority = priorities[rng() % 3];
      const int polyphony = polyphonies[rng() % 4];
      const double max_tail = tails[rng() % 5];
      Rig rig(start_mode, start_priority, polyphony, max_tail);
      const bool all_ids_absent = (rng() % 5) == 0;
      int next_id = 1;
      auto pick_id = [&]() -> int {
        if (all_ids_absent || rng() % 4 == 0) return -1;
        return next_id++;
      };
      std::map<NoteKey, int> started;
      std::vector<std::string> log;
      log.reserve(size_t(kEvents + 64));
      auto fail = [&](const std::string& error, const std::string& step_text,
                      const std::string& step_desc) {
        std::ostringstream out;
        out << "seed=" << seed << " mode=" << mode_name(start_mode)
            << " priority=" << priority_name(start_priority) << " polyphony=" << polyphony
            << " max_tail=" << max_tail << " step=" << step_text
            << " error=" << error << "\n" << step_desc << "\nlog:\n";
        for (const std::string& line : log) out << "  " << line << "\n";
        FAIL(out.str());
      };
      auto active_note = [&]() -> const rules_model::Note* {
        std::vector<const rules_model::Note*> active;
        for (const rules_model::Note& n : rig.model.notes())
          if (!n.ended) active.push_back(&n);
        if (active.empty()) return nullptr;
        return active[rng() % active.size()];
      };
      auto step_event = [&](const pmo::Event& e) {
        const std::string desc = describe_event(e);
        log.push_back(desc);
        const t58::Observation obs = rig.step({e});
        const std::string error = compare_full_state(rig.model, obs, rig.ends);
        if (!error.empty()) fail(error, std::to_string(log.size()), desc);
      };
      auto step_block = [&](std::vector<pmo::Event> events) {
        std::stable_sort(events.begin(), events.end(),
                         [](const pmo::Event& a, const pmo::Event& b) { return a.frame < b.frame; });
        std::string desc;
        for (const pmo::Event& e : events) {
          const std::string line = describe_event(e);
          log.push_back(line);
          if (!desc.empty()) desc += "\n";
          desc += line;
        }
        if (events.empty()) return;
        const t58::Observation obs = rig.step(events);
        const std::string error = compare_full_state(rig.model, obs, rig.ends);
        if (!error.empty()) fail(error, std::to_string(log.size()), desc);
      };
      int produced = 0;
      while (produced < kEvents) {
        if (rng() % 10 == 0) {
          const Mode next_mode = modes[rng() % 3];
          const Priority next_priority = priorities[rng() % 3];
          std::ostringstream desc;
          desc << "switch mode=" << mode_name(next_mode)
               << " priority=" << priority_name(next_priority);
          log.push_back(desc.str());
          rig.switch_settings(next_mode, next_priority);
          const t58::Observation obs = rig.step({});
          const std::string error = compare_full_state(rig.model, obs, rig.ends);
          if (!error.empty()) fail(error, std::to_string(log.size()), desc.str());
          continue;
        }
        const int count = std::min(1 + int(rng() % 4), kEvents - produced);
        std::vector<pmo::Event> group;
        group.reserve(size_t(count));
        for (int j = 0; j < count; ++j) {
          pmo::Event e;
          const uint32_t roll = uint32_t(rng() % 100);
          if (roll < 30) {
            const int channel = int(rng() % 4);
            const int key = keys[rng() % 10];
            const int id = pick_id();
            const float velocity = 0.1f + 0.9f * float(rng() % 101) / 100.0f;
            const float retune = (rng() % 8 == 0) ? float(int(rng() % 5) - 2) : 0.0f;
            e = event_on(0, 0, channel, key, id, velocity, retune);
            ++started[NoteKey{0, channel, key, id}];
          } else if (roll < 55) {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              e = event_off(0, 0, int(rng() % 4), keys[rng() % 10], pick_id());
            } else {
              switch (rng() % 8) {
                case 0: e = event_off(0, 0, n->channel, n->key, n->id); break;
                case 1: e = event_off(0, 0, n->channel, n->key, -1); break;
                case 2: e = event_off(0, 0, n->channel, -1, n->id); break;
                case 3: e = event_off(0, 0, -1, n->key, n->id); break;
                case 4: e = event_off(0, 0, -1, -1, n->id); break;
                case 5: e = event_off(0, -1, -1, -1, -1); break;
                case 6: e = event_off(0, 0, n->channel, n->key, n->id + 1000); break;
                default: e = event_off(0, 0, -1, n->key, -1); break;
              }
            }
          } else if (roll < 70) {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              e = event_choke(0, 0, int(rng() % 4), keys[rng() % 10], 1 + int(rng() % 1000));
            } else {
              switch (rng() % 7) {
                case 0: e = event_choke(0, 0, n->channel, n->key, n->id); break;
                case 1: e = event_choke(0, 0, n->channel, n->key, -1); break;
                case 2: e = event_choke(0, 0, n->channel, -1, n->id); break;
                case 3: e = event_choke(0, 0, -1, -1, n->id); break;
                case 4: e = event_choke(0, -1, -1, -1, -1); break;
                case 5: e = event_choke(0, 0, n->channel, n->key, n->id + 1000); break;
                default: e = event_choke(0, 0, -1, n->key, -1); break;
              }
            }
          } else if (roll < 85) {
            e = event_sustain(0, int(rng() % 4), (rng() % 2) == 0);
          } else {
            const rules_model::Note* n = active_note();
            if (n == nullptr) {
              e = event_on(0, 0, int(rng() % 4), keys[rng() % 10], pick_id(), 0.7f);
              const int channel = e.channel;
              const int key = e.key;
              const int id = e.note_id;
              ++started[NoteKey{0, channel, key, id}];
            } else {
              const int which = 1 + int(rng() % 3);
              const float value = which == 1 ? float(int(rng() % 9) - 4) * 0.5f
                                              : float(rng() % 101) / 100.0f;
              const int channel = (rng() % 6 == 0) ? -1 : n->channel;
              const int key = (rng() % 6 == 0) ? -1 : n->key;
              const int id = (rng() % 4 == 0) ? -1 : n->id;
              e = event_expression(0, 0, channel, key, id, which, value);
            }
          }
          e.frame = int(rng() % 16);
          group.push_back(e);
          ++produced;
        }
        step_block(std::move(group));
      }
      std::vector<rules_model::Note> active;
      for (const rules_model::Note& n : rig.model.notes())
        if (!n.ended) active.push_back(n);
      for (const rules_model::Note& n : active)
        if (n.key_down) step_event(event_off(0, 0, n.channel, n.key, n.id));
      for (int channel = 0; channel < 4; ++channel)
        step_event(event_sustain(0, channel, false));
      rig.advance(rig.ending_blocks + 8);
      const t58::Observation final_obs = rig.step({});
      const std::string final_error = compare_tail_state(rig.model, final_obs, rig.ends);
      if (!final_error.empty()) fail(final_error, "final", "");
      if (!final_obs.lanes.empty()) fail("active lanes after all tails", "final", "");
      if (rig.model.active_count() != 0) fail("active model notes after all tails", "final", "");
      if (rig.all_ended != started) fail("NOTE_END counts do not match note-ons", "final", "");
    }
  };
  int chunk = -1;
  if (const char* env = std::getenv("PMO_TAILS_CHUNK")) chunk = std::atoi(env);
  if (chunk < 0) {
    for (int c = 0; c < kChunks; ++c) run_chunk(c);
  } else {
    run_chunk(chunk);
  }
}

TEST_CASE("rules: cost per event with 1, 128 and 2048 notes held") {
  const int counts[] = {1, 128, 2048};
  const Mode modes[] = {Mode::Mono, Mode::Legato};
  for (Mode mode : modes) {
    for (int held_count : counts) {
      std::vector<pmo::NoteEnd> ends;
      auto engine = make_engine(mode, Priority::Last, 128, 1, &ends);
      std::vector<pmo::Event> setup;
      for (int i = 0; i < held_count; ++i) {
        const int channel = (i / 128) % 16;
        const int key = i % 128;
        setup.push_back(event_on(0, 0, channel, key, i + 1, 0.5f));
      }
      std::vector<float> in(16, 0.0f), left(16, 0.0f), right(16, 0.0f);
      const float* ins[2] = {in.data(), in.data()};
      float* outs[2] = {left.data(), right.data()};
      const pmo::Transport transport{};
      engine->process(ins, outs, 16, transport, setup);
      std::vector<pmo::Event> one;
      one.push_back(event_expression(0, 0, 0, 0, 1, 1, 0.5f));
      const int iterations = 200;
      const auto start = std::chrono::steady_clock::now();
      for (int i = 0; i < iterations; ++i) engine->process(ins, outs, 16, transport, one);
      const auto stop = std::chrono::steady_clock::now();
      const double ns =
          double(std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count()) /
          double(iterations);
      MESSAGE("cost mode=" << mode_name(mode) << " held=" << held_count << " ns_per_event=" << ns);
      CHECK(ns > 0.0);
      CHECK(ns < 1e9);
      std::vector<pmo::Event> release;
      for (int i = 0; i < held_count; ++i) {
        const int channel = (i / 128) % 16;
        const int key = i % 128;
        release.push_back(event_off(0, 0, channel, key, i + 1));
      }
      std::vector<pmo::Event> none;
      engine->process(ins, outs, 16, transport, release);
      engine->process(ins, outs, 16, transport, none);
      const std::map<NoteKey, int> ended = end_counts(ends);
      INFO("mode=" << mode_name(mode) << " held=" << held_count);
      REQUIRE(ended.size() == size_t(held_count));
      for (const auto& [key, count] : ended) {
        (void)key;
        CHECK(count == 1);
      }
    }
  }
}
