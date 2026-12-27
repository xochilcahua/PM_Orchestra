// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/engine.h>
#include <pmo/module.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

struct Tally {
  long broken = 0;
  long claimed = 0;
  long missed = 0;
  long changed = 0;
};

Tally g_tally;

constexpr int kProbeParams = 3;

struct ProbeInfo {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ParamInfo params[] = {{"a", "A", -1.0f, 1.0f, 0.5f},
                                              {"b", "B", 0.0f, 1.0f, 0.0f},
                                              {"jump", "Jump", 0.0f, 100.0f, 7.0f, pmo::Unit::Plain, {},
                                               pmo::Curve::linear(), false, true}};
};

struct LaneMemory {
  std::array<float, kProbeParams> last{};
  bool known = false;

  template <class Read>
  void observe(int frames, const std::array<bool, kProbeParams>& steady, bool count_missed, Read read) {
    for (int p = 0; p < kProbeParams; ++p) {
      bool same = known;
      for (int i = 0; same && i < frames; ++i) same = read(p, i) == last[size_t(p)];
      if (steady[size_t(p)]) {
        ++g_tally.claimed;
        if (!same) ++g_tally.broken;
      } else if (same) {
        if (count_missed) ++g_tally.missed;
      } else {
        ++g_tally.changed;
      }
      last[size_t(p)] = read(p, frames - 1);
    }
    known = true;
  }
};

struct ScalarProbe : ProbeInfo {
  static constexpr pmo::ModuleInfo info = {"steady_probe", "Steady Probe", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() { memory_.known = false; }
  void process(const pmo::LaneIo& io) {
    memory_.observe(io.frames, {io.steady(0), io.steady(1), io.steady(2)}, true,
                    [&](int p, int i) { return io.param(p)[i]; });
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.param(0)[i];
  }
  LaneMemory memory_;
};

struct GroupProbe : ProbeInfo {
  static constexpr pmo::ModuleInfo info = {"steady_probe4", "Steady Probe 4", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset(pmo::m4 lanes) {
    for (int l = 0; l < pmo::kLanes; ++l)
      if (lanes[l]) memory_[size_t(l)].known = false;
  }
  void process(const pmo::GroupIo& io) {
    for (int l = 0; l < pmo::kLanes; ++l)
      memory_[size_t(l)].observe(io.frames, {io.steady(0), io.steady(1), io.steady(2)}, false,
                                 [&](int p, int i) { return io.param(p)[i][l]; });
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = io.param(0)[i];
  }
  std::array<LaneMemory, pmo::kLanes> memory_;
};

const pmo::Registry& registry() {
  static const pmo::Registry r = [] {
    pmo::Registry made = pmo::Registry::global();
    made.add(pmo::entry_of<ScalarProbe>());
    made.add(pmo::entry_of<GroupProbe>());
    return made;
  }();
  return r;
}

enum Id : uint32_t { kNotes = 1, kVoiceProbe, kVoiceProbe4, kMix, kMasterProbe, kMasterProbe4, kLfo, kOut };
constexpr uint32_t kProbes[] = {kVoiceProbe, kVoiceProbe4, kMasterProbe, kMasterProbe4};
constexpr const char* kParamIds[] = {"a", "b", "jump"};

pmo::PatchCable cable(uint32_t from, const char* outlet, uint32_t to, const char* inlet, const char* param,
                      double amount) {
  pmo::PatchCable c;
  c.from.module = from;
  c.from.outlet = outlet;
  c.to.module = to;
  if (inlet) c.to.inlet = inlet;
  if (param) c.to.param = param;
  c.amount = amount;
  return c;
}

pmo::Patch probe_patch(int block) {
  pmo::Patch patch;
  patch.settings.block_size = block;
  patch.settings.polyphony = 6;
  patch.settings.safety_limiter = false;
  const std::pair<uint32_t, const char*> modules[] = {
      {kNotes, "note_in"},      {kVoiceProbe, "steady_probe"},   {kVoiceProbe4, "steady_probe4"},
      {kMix, "voice_mix"},      {kMasterProbe, "steady_probe"},  {kMasterProbe4, "steady_probe4"},
      {kLfo, "lfo"},            {kOut, "audio_out"}};
  for (const auto& [id, type] : modules) {
    pmo::PatchModule m;
    m.id = id;
    m.type = type;
    patch.modules.push_back(m);
  }
  patch.cables = {cable(kNotes, "gate", kVoiceProbe, "in", nullptr, 1.0),
                  cable(kNotes, "gate", kVoiceProbe4, "in", nullptr, 1.0),
                  cable(kVoiceProbe, "out", kMix, "left", nullptr, 1.0),
                  cable(kVoiceProbe4, "out", kMix, "right", nullptr, 1.0),
                  cable(kMix, "left", kMasterProbe, "in", nullptr, 1.0),
                  cable(kMix, "right", kMasterProbe4, "in", nullptr, 1.0),
                  cable(kMasterProbe, "out", kOut, "left", nullptr, 1.0),
                  cable(kMasterProbe4, "out", kOut, "right", nullptr, 1.0)};
  return patch;
}

struct Run {
  explicit Run(int block, uint64_t seed)
      : block_(block), rng_(seed), editor_(probe_patch(block), registry(), 48000.0) {
    pmo::CompileResult built = editor_.build();
    REQUIRE_MESSAGE(built.schedule != nullptr, built.error);
    engine_ = std::make_unique<pmo::Engine>(std::move(built.schedule));
  }

  int below(int n) { return int(rng_() % uint64_t(n)); }
  double unit() { return double(rng_() >> 11) / double(1ull << 53); }
  uint32_t probe() { return kProbes[size_t(below(4))]; }
  double value_for(int p) { return below(3) == 0 ? 0.0 : (p == 2 ? double(below(100)) : unit()); }

  void edit() {
    const size_t fixed = 8;
    const size_t cables = editor_.patch().cables.size();
    const int p = below(kProbeParams);
    switch (below(6)) {
      case 0:
      case 1:
        editor_.set_parameter(probe(), kParamIds[p], value_for(p));
        break;
      case 2: {
        const uint32_t to = probe();
        const bool voice = to == kVoiceProbe || to == kVoiceProbe4;
        const bool notes = voice && below(2) == 0;
        editor_.add_cable(cable(notes ? kNotes : kLfo, notes ? "velocity" : "out", to, nullptr, kParamIds[p],
                                below(3) == 0 ? 0.0 : 2.0 * unit() - 1.0));
        break;
      }
      case 3:
        if (cables > fixed) editor_.delete_cable(fixed + size_t(below(int(cables - fixed))));
        break;
      case 4:
        if (cables > fixed)
          editor_.set_cable_amount(fixed + size_t(below(int(cables - fixed))), below(3) == 0 ? 0.0 : unit());
        break;
      default:
        editor_.set_parameter(kLfo, "rate", 0.01 + 40.0 * unit());
        break;
    }
    editor_.flush(*engine_);
  }

  pmo::Event event(int frames) {
    pmo::Event e;
    e.frame = below(frames);
    e.key = 60 + below(8);
    e.note_id = e.key;
    switch (below(5)) {
      case 0:
        e.kind = pmo::Event::NoteOn;
        e.velocity = float(unit());
        break;
      case 1:
        e.kind = below(2) == 0 ? pmo::Event::NoteOff : pmo::Event::NoteChoke;
        break;
      case 2:
        e.kind = pmo::Event::NoteExpression;
        e.index = 1;
        e.value = float(unit());
        break;
      default:
        e.kind = pmo::Event::Param;
        e.module = probe();
        e.index = below(kProbeParams);
        e.value = float(value_for(e.index));
        break;
    }
    return e;
  }

  void step() {
    for (int n = below(4); n > 0; --n) edit();
    if (below(4) == 0) engine_->post_param(probe(), below(kProbeParams), float(unit()));
    const int frames = below(5) == 0 ? 0 : 1 + below(3 * block_ + 20);
    std::vector<pmo::Event> events;
    if (frames > 0)
      for (int n = below(4); n > 0; --n) events.push_back(event(frames));
    std::stable_sort(events.begin(), events.end(),
                     [](const pmo::Event& a, const pmo::Event& b) { return a.frame < b.frame; });
    std::vector<float> silence(size_t(frames) + 1), left(size_t(frames) + 1), right(size_t(frames) + 1);
    const float* in[2] = {silence.data(), silence.data()};
    float* out[2] = {left.data(), right.data()};
    engine_->process(in, out, frames, pmo::Transport{}, events);
    editor_.idle(*engine_);
  }

  int block_;
  std::mt19937_64 rng_;
  pmo::PatchEditor editor_;
  std::unique_ptr<pmo::Engine> engine_;
};

}

TEST_CASE("steady: a Lane is steady only when every frame equals the value it was last given") {
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    g_tally = {};
    for (uint64_t seed = 1; seed <= 60; ++seed) {
      Run run(block, seed * 7919 + uint64_t(block));
      for (int i = 0; i < 80; ++i) run.step();
    }
    CAPTURE(block);
    CHECK(g_tally.broken == 0);
    CHECK(g_tally.claimed > 5000);
    CHECK(g_tally.changed > 1000);
    CHECK(double(g_tally.missed) < 0.01 * double(g_tally.claimed));
    MESSAGE("block " << block << " claimed " << g_tally.claimed << " changed " << g_tally.changed << " missed "
                     << g_tally.missed << " broken " << g_tally.broken);
  }
}

TEST_CASE("steady: an edit that leaves a Parameter alone keeps it steady") {
  for (int block : {1, 16, 64}) {
    pmo::PatchEditor editor(probe_patch(block), registry(), 48000.0);
    pmo::CompileResult built = editor.build();
    REQUIRE_MESSAGE(built.schedule != nullptr, built.error);
    pmo::Engine engine(std::move(built.schedule));
    std::vector<float> zero(256), left(256), right(256);
    const float* in[2] = {zero.data(), zero.data()};
    float* out[2] = {left.data(), right.data()};
    engine.process(in, out, 256, pmo::Transport{}, {});
    for (int edit = 0; edit < 10; ++edit) {
      REQUIRE(editor.set_parameter(kLfo, "rate", 1.0 + edit));
      REQUIRE(editor.flush(engine));
      g_tally = {};
      engine.process(in, out, 256, pmo::Transport{}, {});
      CAPTURE(block);
      CHECK(g_tally.broken == 0);
      CHECK(g_tally.missed == 0);
      CHECK(g_tally.changed == 0);
      CHECK(g_tally.claimed > 0);
    }
  }
}
