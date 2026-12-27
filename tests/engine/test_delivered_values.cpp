// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/engine.h>
#include <pmo/module.h>
#include <pmo/param_map.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

constexpr int kVoices = 4;

struct Recording {
  const pmo::RegistryEntry* watched = nullptr;
  int param = 0;
  int lanes = 0;
  std::array<std::vector<float>, kVoices> values;
};

Recording g_recording;

class Recorder final : public pmo::ModuleInstance {
 public:
  explicit Recorder(int lanes) : watched_(g_recording.watched->make(lanes)) { g_recording.lanes = lanes; }
  void prepare(const pmo::Setup& setup) override { watched_->prepare(setup); }
  void reset(int group, pmo::LaneBits lanes) override { watched_->reset(group, lanes); }
  int max_silent_frames(int lane) const override { return watched_->max_silent_frames(lane); }
  void process(int group, pmo::LaneBits active, const pmo::GroupSignals& signals) override {
    for (int i = 0; i < signals.frames; ++i)
      for (int l = 0; l < kVoices; ++l)
        g_recording.values[size_t(l)].push_back(signals.params[g_recording.param][i][l]);
    watched_->process(group, active, signals);
  }

 private:
  std::unique_ptr<pmo::ModuleInstance> watched_;
};

std::unique_ptr<pmo::ModuleInstance> make_recorder(int lanes) { return std::make_unique<Recorder>(lanes); }

enum Id : uint32_t { kNotes = 1, kTested, kOut };
enum class Route { Event, Slot, VoiceSlot, LiveEdit, Swap, Load };
constexpr Route kRoutes[] = {Route::Event, Route::Slot, Route::VoiceSlot, Route::LiveEdit, Route::Swap, Route::Load};
constexpr const char* kRouteNames[] = {"event", "slot", "one Voice's slot", "live edit", "swap", "state load"};

struct Subject {
  const pmo::RegistryEntry* entry = nullptr;
  int param = 0;
  bool per_voice = false;
  int block = 16;

  const pmo::ParamInfo& info() const { return entry->info->params[size_t(param)]; }
  std::string name() const {
    return std::string(entry->info->type) + "." + info().id + (per_voice ? " per Voice" : " once per Patch") +
           " block " + std::to_string(block);
  }
};

pmo::PatchCable cable(uint32_t from, const char* outlet, uint32_t to) {
  pmo::PatchCable made;
  made.from.module = from;
  made.from.outlet = outlet;
  made.to.module = to;
  return made;
}

pmo::Patch patch_for(const Subject& s, float value) {
  pmo::Patch patch;
  patch.settings.block_size = s.block;
  patch.settings.polyphony = kVoices;
  patch.settings.safety_limiter = false;
  const char* types[] = {"note_in", s.entry->info->type, "audio_out"};
  patch.modules.resize(3);
  for (uint32_t i = 0; i < 3; ++i) {
    patch.modules[i].id = i + 1;
    patch.modules[i].type = types[i];
  }
  patch.modules[1].params[s.info().id] = double(value);
  if (s.per_voice) {
    pmo::PatchCable gate = cable(kNotes, "gate", kTested);
    if (!s.entry->info->inlets.empty()) {
      gate.to.inlet = s.entry->info->inlets[0].id;
    } else {
      const auto& params = s.entry->info->params;
      const auto takes_cables = std::find_if(params.begin(), params.end(), [&](const pmo::ParamInfo& p) {
        return p.unit != pmo::Unit::Choice && &p != &s.info();
      });
      REQUIRE(takes_cables != params.end());
      gate.to.param = takes_cables->id;
      gate.amount = 0.0;
    }
    patch.cables.push_back(gate);
  }
  pmo::PatchCable out = cable(kTested, s.entry->info->outlets[0].id, kOut);
  out.to.inlet = "left";
  patch.cables.push_back(out);
  pmo::ExposedControl control;
  control.module = kTested;
  control.param = s.info().id;
  control.slot = 0;
  patch.exposed.push_back(control);
  return patch;
}

pmo::Event note(pmo::Event::Kind kind, int frame, int key) {
  pmo::Event e;
  e.kind = kind;
  e.frame = frame;
  e.key = key;
  e.note_id = key;
  e.velocity = 1.0f;
  return e;
}

class Player {
 public:
  Player(const Subject& subject, float value) : s_(subject) {
    g_recording = {};
    g_recording.watched = subject.entry;
    g_recording.param = subject.param;
    pmo::RegistryEntry recorded = *subject.entry;
    recorded.make = make_recorder;
    for (const pmo::RegistryEntry& e : pmo::Registry::global().entries())
      registry_.add(e.info == subject.entry->info ? recorded : e);
    editor_ = std::make_unique<pmo::PatchEditor>(patch_for(subject, value), registry_, 48000.0);
    pmo::CompileResult built = editor_->build();
    REQUIRE_MESSAGE(built.schedule != nullptr, built.error);
    REQUIRE_MESSAGE(g_recording.lanes == (subject.per_voice ? kVoices : 1), subject.name());
    engine_ = std::make_unique<pmo::Engine>(std::move(built.schedule));
  }

  void play_notes(int count = kVoices) {
    std::vector<pmo::Event> events;
    for (int n = 0; n < count; ++n) events.push_back(note(pmo::Event::NoteOn, 0, 60 + n));
    run(4, events);
    for (auto& lane : g_recording.values) lane.clear();
  }

  void run(int blocks, const std::vector<pmo::Event>& events) {
    const size_t frames = size_t(blocks * s_.block);
    std::vector<float> silence(frames), left(frames), right(frames);
    const float* in[2] = {silence.data(), silence.data()};
    float* out[2] = {left.data(), right.data()};
    engine_->process(in, out, int(frames), pmo::Transport{}, events);
    editor_->idle(*engine_);
  }

  pmo::Event change(Route route, float value, int frame) const {
    pmo::Event e;
    e.frame = frame;
    if (route == Route::Event) {
      e.kind = pmo::Event::Param;
      e.module = kTested;
      e.index = s_.param;
      e.value = value;
      return e;
    }
    e.index = 0;
    e.value = pmo::slot_from_param(s_.info(), value);
    e.kind = pmo::Event::Slot;
    if (route == Route::VoiceSlot) {
      e.kind = pmo::Event::ParamMod;
      e.value -= pmo::slot_from_param(s_.info(), start_);
      e.key = 61;
      e.note_id = 61;
    }
    return e;
  }

  void change_now(Route route, float value) {
    if (route == Route::LiveEdit) REQUIRE(engine_->post_param(kTested, s_.param, value));
    if (route == Route::Swap) {
      REQUIRE(editor_->set_parameter(kTested, s_.info().id, double(value)));
      REQUIRE(editor_->flush(*engine_));
    }
    if (route == Route::Load) {
      pmo::CompileResult loaded = pmo::compile(patch_for(s_, value), registry_, 48000.0);
      REQUIRE_MESSAGE(loaded.schedule != nullptr, loaded.error);
      REQUIRE(engine_->post_schedule(std::move(loaded.schedule)));
    }
  }

  void starts_at(float value) { start_ = value; }

 private:
  Subject s_;
  float start_ = 0.0f;
  pmo::Registry registry_;
  std::unique_ptr<pmo::PatchEditor> editor_;
  std::unique_ptr<pmo::Engine> engine_;
};

bool uses_events(Route route) { return route == Route::Event || route == Route::Slot || route == Route::VoiceSlot; }

int lanes_of(const Subject& s) { return s.per_voice ? kVoices : 1; }

void check_step(const Subject& s, Route route, float from, float to, int offset) {
  Player player(s, from);
  player.starts_at(from);
  player.play_notes();
  int switch_frame = 0;
  if (uses_events(route)) {
    const int at = 2 * s.block + offset;
    switch_frame = s.info().jump ? at : (at + s.block - 1) / s.block * s.block;
    player.run(4 + 256 / s.block, {player.change(route, to, at)});
  } else {
    player.change_now(route, to);
    player.run(4 + 256 / s.block, {});
  }
  int changed = 0, wrong = 0;
  for (int l = 0; l < lanes_of(s); ++l) {
    const std::vector<float>& got = g_recording.values[size_t(l)];
    REQUIRE_MESSAGE(!got.empty(), s.name());
    const bool changes = got.back() != from;
    changed += changes;
    for (int i = 0; i < int(got.size()); ++i) wrong += got[size_t(i)] != (changes && i >= switch_frame ? to : from);
  }
  const std::string what = s.name() + " by " + kRouteNames[size_t(route)] + " at frame " + std::to_string(offset);
  CHECK_MESSAGE(wrong == 0, what);
  CHECK_MESSAGE(changed == (route == Route::VoiceSlot ? 1 : lanes_of(s)), what);
}

void check_random_changes(const Subject& s, uint64_t seed) {
  std::mt19937_64 random(seed);
  const auto below = [&](int n) { return int(random() % uint64_t(n)); };
  const auto automated = [&] { return float(below(10 * int(s.info().max) + 1)) * 0.1f; };
  Player player(s, 0.0f);
  player.play_notes();
  int broken = 0;
  for (int step = 0; step < 60; ++step) {
    const float value = float(below(int(s.info().max) + 1));
    const Route route = kRoutes[size_t(below(6))];
    std::vector<pmo::Event> events;
    if (!uses_events(route)) player.change_now(route, route == Route::LiveEdit ? automated() : value);
    for (int n = below(3); n > 0; --n)
      events.push_back(player.change(below(2) == 0 ? Route::Event : Route::Slot, automated(), below(3 * s.block)));
    if (below(3) == 0) events.push_back(note(pmo::Event::NoteChoke, below(3 * s.block), 60 + below(6)));
    if (below(2) == 0) events.push_back(note(pmo::Event::NoteOn, below(3 * s.block), 60 + below(6)));
    std::stable_sort(events.begin(), events.end(),
                     [](const pmo::Event& a, const pmo::Event& b) { return a.frame < b.frame; });
    for (auto& lane : g_recording.values) lane.clear();
    player.run(3, events);
    for (int l = 0; l < lanes_of(s); ++l) {
      const std::vector<float>& got = g_recording.values[size_t(l)];
      for (size_t i = 0; i < got.size(); ++i)
        broken += got[i] != std::floor(got[i]) || got[i] != got[i - i % size_t(s.block)];
    }
  }
  CHECK_MESSAGE(broken == 0, s.name());
}

template <class Visit>
int for_each_subject(bool (*wanted)(const pmo::ParamInfo&), Visit visit) {
  int visited = 0;
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries()) {
    const std::string type = entry.info->type;
    const bool rendered_by_the_engine = type == "note_in" || type == "cc_in";
    if (rendered_by_the_engine || entry.info->outlets.empty()) continue;
    for (int p = 0; p < int(entry.info->params.size()); ++p) {
      const pmo::ParamInfo& info = entry.info->params[size_t(p)];
      if (!wanted(info) || info.structural) continue;
      ++visited;
      const bool mixes_voices = std::string(entry.info->type) == "voice_mix";
      for (const bool per_voice : {false, true})
        for (const int block : {1, 16, 64})
          if (!per_voice || !mixes_voices) visit(Subject{&entry, p, per_voice, block});
    }
  }
  return visited;
}

bool is_choice(const pmo::ParamInfo& p) { return p.unit == pmo::Unit::Choice; }
bool is_jump(const pmo::ParamInfo& p) { return p.jump; }
bool is_smooth(const pmo::ParamInfo& p) { return p.unit != pmo::Unit::Choice && !p.jump; }

void check_resting_slot(const Subject& s) {
  if (s.info().curve.kind == pmo::Curve::Kind::Linear) return;
  for (const float share : {0.013f, 0.25f, 0.61f, 0.97f}) {
    const float stored = s.info().min + share * (s.info().max - s.info().min);
    Player player(s, stored);
    player.play_notes();
    player.run(4, {});
    int wrong = 0;
    for (int l = 0; l < lanes_of(s); ++l)
      for (const float v : g_recording.values[size_t(l)]) wrong += v != stored;
    CHECK_MESSAGE(wrong == 0, s.name());
  }
}

void check_slot_sweep(const Subject& s) {
  constexpr int kSteps = 400;
  Player player(s, s.info().min);
  player.play_notes();
  std::vector<pmo::Event> events;
  for (int i = 0; i <= 2 * kSteps; ++i) {
    pmo::Event e;
    e.kind = pmo::Event::Slot;
    e.frame = i * 16;
    e.value = float(i <= kSteps ? i : 2 * kSteps - i) / float(kSteps);
    events.push_back(e);
  }
  player.run((2 * kSteps * 16 + 512) / s.block, events);
  const float range = s.info().max - s.info().min;
  for (int l = 0; l < lanes_of(s); ++l) {
    const std::vector<float>& got = g_recording.values[size_t(l)];
    float low = s.info().max, high = s.info().min, jump = 0.0f;
    bool finite = true;
    for (size_t i = 0; i < got.size(); ++i) {
      finite = finite && std::isfinite(got[i]);
      low = std::min(low, got[i]);
      high = std::max(high, got[i]);
      if (i > 0) jump = std::max(jump, std::fabs(got[i] - got[i - 1]));
    }
    CHECK_MESSAGE(finite, s.name());
    CHECK_MESSAGE(low == s.info().min, s.name());
    CHECK_MESSAGE(high <= s.info().max, s.name());
    CHECK_MESSAGE(high > s.info().max - 0.35f * range, s.name());
    CHECK_MESSAGE(jump <= range / 240.0f, s.name());
    CHECK_MESSAGE(got.back() == s.info().min, s.name());
  }
}

void check_every_route(const Subject& s) {
  for (const auto& [from, to] : {std::pair{s.info().min, s.info().max}, std::pair{s.info().max, s.info().min}})
    for (const Route route : kRoutes) {
      if (route == Route::VoiceSlot && !s.per_voice) continue;
      check_step(s, route, from, to, 0);
      if (!uses_events(route) || s.block == 1) continue;
      check_step(s, route, from, to, 5);
      check_step(s, route, from, to, s.block - 1);
    }
}

}

TEST_CASE("delivered values: a Choice jumps at a block start, whichever way it changes") {
  const int checked = for_each_subject(is_choice, check_every_route);
  CHECK(checked > 0);
  MESSAGE("checked ", checked, " Choices");
}

TEST_CASE("delivered values: a jump Parameter jumps at its own frame, whichever way it changes") {
  const int checked = for_each_subject(is_jump, check_every_route);
  CHECK(checked > 0);
  MESSAGE("checked ", checked, " jump Parameters");
}

TEST_CASE("delivered values: a Choice is whole and constant within a block under random changes") {
  uint64_t seed = 1;
  for_each_subject(is_choice, [&](const Subject& s) { check_random_changes(s, ++seed); });
}

TEST_CASE("delivered values: a Voice plays the stored value while its Control Slot rests") {
  CHECK(for_each_subject(is_smooth, check_resting_slot) > 100);
}

TEST_CASE("delivered values: a Control Slot swept over its whole travel never makes a Parameter jump") {
  CHECK(for_each_subject(is_smooth, check_slot_sweep) > 100);
}

TEST_CASE("delivered values: a new Voice does not take a Choice that was waiting for the Voice before it") {
  const pmo::RegistryEntry* modal = pmo::Registry::global().find("modal");
  REQUIRE(modal != nullptr);
  const Subject s{modal, pmo::index_of(modal->info->params, "modes"), true, 16};
  Player player(s, 3.0f);
  player.starts_at(3.0f);
  player.play_notes();
  player.run(4, {player.change(Route::VoiceSlot, 40.0f, 5), note(pmo::Event::NoteChoke, 6, 61),
                 note(pmo::Event::NoteOn, 7, 70)});
  for (const std::vector<float>& lane : g_recording.values)
    CHECK(std::all_of(lane.begin(), lane.end(), [](float v) { return v == 3.0f; }));
}
