// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "modal/modal.h"

namespace {

using pmo::modal::Bank;
using pmo::modal::Modal;

constexpr int kParams = int(Modal::info.params.size());
constexpr int kStride = 64;
constexpr int kLongestSettle = 240 + 4 + 64;

using Values = std::array<float, kParams>;
using TablePtr = std::shared_ptr<const pmo::modetable::Table>;

struct Random {
  std::mt19937_64 engine;
  explicit Random(uint64_t seed) : engine(seed) {}
  int below(int n) { return int(engine() % uint64_t(n)); }
  double unit() { return double(engine() >> 11) / double(1ull << 53); }
  double between(double lo, double hi) { return lo + (hi - lo) * unit(); }
};

const std::vector<pmo::Json>& table_sources() {
  static const std::vector<pmo::Json> all = [] {
    const char* text[] = {
        R"({"format":1,"shape":"sin","modes":[{"ratio":1,"gain":1,"t60":1},{"ratio":2.01,"gain":0.8,"t60":0.9},
            {"ratio":3.03,"gain":0.7,"t60":0.8},{"ratio":4.07,"gain":0.6,"t60":0.7},{"ratio":5.1,"gain":0.5,"t60":0.6}]})",
        R"({"format":1,"shape":"sin","modes":[{"ratio":1,"gain":1,"t60":1},{"ratio":2.01,"gain":0.8,"t60":0.9},
            {"ratio":3.03,"gain":0.7,"t60":0.8}],"table_b":{"format":1,"shape":"cos","modes":[{"ratio":1.5,"gain":0.9,"t60":0.8},
            {"ratio":2.51,"gain":0.75,"t60":0.75},{"ratio":3.52,"gain":0.65,"t60":0.7},{"ratio":4.53,"gain":0.55,"t60":0.65}]}})",
        R"({"format":1,"shape":"cos","modes":[{"ratio":1,"gain":0.6,"t60":0.5},{"ratio":1.41,"gain":0.8,"t60":0.9}],
            "table_b":{"format":1,"shape":"none","modes":[{"ratio":1.2,"gain":0.9,"t60":0.8}]}})"};
    std::vector<pmo::Json> out;
    for (const char* t : text) out.push_back(pmo::Json::parse(t));
    return out;
  }();
  return all;
}

float random_value(Random& r, int param) {
  const pmo::ParamInfo& info = Modal::info.params[size_t(param)];
  if (param == Modal::kModes) return float(r.below(9));
  if (r.below(8) == 0) return r.below(2) == 0 ? info.min : info.max;
  if (r.below(8) == 0) return 0.0f < info.min ? info.min : 0.0f;
  if (param == Modal::kPitch) return float(r.between(30.0, 90.0));
  if (param == Modal::kDecay) return float(r.between(0.05, 4.0));
  return float(r.between(info.min, info.max));
}

struct Driver {
  explicit Driver(int block) : block_(block), rows_(size_t(kParams) * kStride), in_(kStride), out_(2 * kStride) {
    modal_.prepare(pmo::Setup{48000.0f, block});
    modal_.reset();
  }

  void reset() {
    modal_.reset();
    fresh_ = true;
  }

  void process(const std::vector<Values>& frames, const pmo::modetable::Table* table,
               const std::vector<float>& input) {
    pmo::LaneBits steady[kParams];
    for (int p = 0; p < kParams; ++p) {
      bool same = !fresh_;
      for (int i = 0; i < block_; ++i) {
        const float v = frames[size_t(i)][size_t(p)];
        rows_[size_t(p) * kStride + size_t(i)] = v;
        same = same && v == last_[size_t(p)];
      }
      steady[p] = same ? pmo::kAllLanes : pmo::LaneBits(0);
    }
    last_ = frames[size_t(block_ - 1)];
    std::copy(input.begin(), input.begin() + block_, in_.begin());
    const bool connected[1] = {true};
    pmo::GroupSignals signals;
    signals.frames = block_;
    signals.connected = connected;
    signals.steady = steady;
    signals.data = table;
    modal_.process(pmo::LaneIo(signals, 0, fresh_, in_.data(), rows_.data(), out_.data(), kStride));
    fresh_ = false;
  }

  float out(int side, int frame) const { return out_[size_t(side) * kStride + size_t(frame)]; }

  int block_;
  Modal modal_;
  bool fresh_ = true;
  Values last_{};
  std::vector<float> rows_, in_, out_;
};

bool same_targets(const Bank& a, const Bank& b) {
  return a.target_g == b.target_g && a.target_r == b.target_r && a.target_h == b.target_h &&
         a.target_left == b.target_left && a.target_right == b.target_right &&
         a.target_contact == b.target_contact;
}

bool on_target(const Bank& b) {
  return b.g == b.target_g && b.r == b.target_r && b.h == b.target_h && b.left == b.target_left &&
         b.right == b.target_right && b.contact == b.target_contact;
}

struct Oracle {
  Values values{};
  const pmo::modetable::Table* table = nullptr;
  std::unique_ptr<Driver> driver;

  const Modal& at(const Values& v, const pmo::modetable::Table* t) {
    if (driver && v == values && t == table) return driver->modal_;
    if (!driver) driver = std::make_unique<Driver>(1);
    driver->reset();
    driver->process({v}, t, {0.0f});
    values = v;
    table = t;
    return driver->modal_;
  }
};

struct Stream {
  double value = 0.0, from = 0.0, to = 0.0;
  int left = 0;
  double depth = 0.0, rate = 0.0, phase = 0.0;

  float next(const pmo::ParamInfo& info) {
    if (left > 0) {
      --left;
      value = left == 0 ? to : from + (to - from) * double(240 - left) / 240.0;
    }
    double v = value;
    if (depth != 0.0) {
      phase += rate / 48000.0;
      v += depth * std::sin(6.283185307179586 * phase);
    }
    return std::clamp(float(v), info.min, info.max);
  }
};

struct Moment {
  Values values;
  const pmo::modetable::Table* table;
};

struct Sequence {
  Sequence(uint64_t seed, int block) : random(seed), driver(block), block(block) {
    for (const pmo::Json& source : table_sources()) tables.push_back(Modal::load(source, pmo::Setup{48000.0f, block}));
    for (int p = 0; p < kParams; ++p) streams[size_t(p)].value = random_value(random, p);
  }

  const pmo::modetable::Table* table() const { return chosen < 0 ? nullptr : tables[size_t(chosen)].get(); }

  void change_at_frame() {
    const int p = 1 + random.below(kParams - 1);
    Stream& s = streams[size_t(p)];
    const pmo::ParamInfo& info = Modal::info.params[size_t(p)];
    switch (random.below(5)) {
      case 0:
      case 1:
        s.from = s.value;
        s.to = random_value(random, p);
        s.left = 240;
        break;
      case 2:
        s.value = random_value(random, p);
        s.left = 0;
        break;
      case 3:
        s.depth = (info.max - info.min) * 0.05 * random.unit();
        s.rate = random.between(0.5, 40.0);
        break;
      default:
        s.depth = 0.0;
        break;
    }
  }

  void change_at_block() {
    if (random.below(12) == 0) streams[0].value = random_value(random, 0);
    if (random.below(16) == 0) chosen = random.below(int(tables.size()) + 1) - 1;
    if (random.below(24) == 0) {
      driver.reset();
      history.clear();
    }
  }

  std::vector<Values> render(bool changing, const std::vector<float>& input) {
    std::vector<Values> frames(static_cast<size_t>(block));
    for (Values& v : frames) {
      if (changing && random.below(24) == 0) change_at_frame();
      for (int p = 0; p < kParams; ++p) v[size_t(p)] = streams[size_t(p)].next(Modal::info.params[size_t(p)]);
      v[0] = float(streams[0].value);
      history.push_back({v, table()});
      if (history.size() > 4) history.pop_front();
    }
    driver.process(frames, table(), input);
    return frames;
  }

  bool fresh_enough() {
    for (auto then = history.rbegin(); then != history.rend(); ++then) {
      const Modal& ideal = oracle.at(then->values, then->table);
      if (same_targets(driver.modal_.bank_a(), ideal.bank_a()) &&
          same_targets(driver.modal_.bank_b(), ideal.bank_b()))
        return true;
    }
    return false;
  }

  Random random;
  Driver driver;
  int block;
  std::vector<TablePtr> tables;
  int chosen = -1;
  std::array<Stream, kParams> streams;
  std::deque<Moment> history;
  Oracle oracle;
};

struct EnginePlan {
  int block = 16;
  bool voices = false;
};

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

enum Id : uint32_t { kAudioIn = 1, kNotes, kModal, kMix, kAudioOut, kLfoA, kLfoB };

const char* param_id(int p) { return Modal::info.params[size_t(p)].id; }

size_t fixed_cables(bool voices) { return voices ? 6 : 3; }

pmo::Patch modal_patch(const EnginePlan& plan) {
  pmo::Patch patch;
  patch.settings.block_size = plan.block;
  patch.settings.polyphony = plan.voices ? 6 : 1;
  patch.settings.safety_limiter = false;
  auto add = [&](uint32_t id, const char* type) {
    pmo::PatchModule m;
    m.id = id;
    m.type = type;
    patch.modules.push_back(m);
  };
  add(kAudioIn, "audio_in");
  if (plan.voices) add(kNotes, "note_in");
  add(kModal, "modal");
  if (plan.voices) add(kMix, "voice_mix");
  add(kAudioOut, "audio_out");
  add(kLfoA, "lfo");
  add(kLfoB, "lfo");
  patch.modules[patch.modules.size() - 1].params["rate"] = 11.0;
  patch.modules[patch.modules.size() - 2].params["rate"] = 5.0;
  patch.cables.push_back(cable(kAudioIn, "left", kModal, "in", nullptr, 1.0));
  if (plan.voices) {
    patch.cables.push_back(cable(kNotes, "pitch", kModal, nullptr, "pitch", 1.0));
    patch.cables.push_back(cable(kModal, "left", kMix, "left", nullptr, 1.0));
    patch.cables.push_back(cable(kModal, "right", kMix, "right", nullptr, 1.0));
    patch.cables.push_back(cable(kMix, "left", kAudioOut, "left", nullptr, 1.0));
    patch.cables.push_back(cable(kMix, "right", kAudioOut, "right", nullptr, 1.0));
  } else {
    patch.cables.push_back(cable(kModal, "left", kAudioOut, "left", nullptr, 1.0));
    patch.cables.push_back(cable(kModal, "right", kAudioOut, "right", nullptr, 1.0));
  }
  return patch;
}

std::unique_ptr<pmo::Engine> engine_for(pmo::CompileResult built) {
  REQUIRE_MESSAGE(built.schedule != nullptr, built.error);
  return std::make_unique<pmo::Engine>(std::move(built.schedule));
}

struct Stereo {
  std::vector<float> left, right;
};

void run(pmo::Engine& engine, const std::vector<float>& audio, float side, const std::vector<pmo::Event>& events,
         Stereo* keep = nullptr) {
  std::vector<float> constant(audio.size(), side), left(audio.size()), right(audio.size());
  const float* in[2] = {audio.data(), constant.data()};
  float* out[2] = {left.data(), right.data()};
  engine.process(in, out, int(audio.size()), pmo::Transport{}, events);
  if (keep) {
    keep->left.insert(keep->left.end(), left.begin(), left.end());
    keep->right.insert(keep->right.end(), right.begin(), right.end());
  }
}

std::vector<float> burst() {
  std::vector<float> x(2048, 0.0f);
  Random r(5);
  for (int i = 0; i < 24; ++i) x[size_t(i)] = float(r.between(-8.0, 8.0));
  return x;
}

pmo::Event note(pmo::Event::Kind kind, int frame, int key, float value = 0.0f) {
  pmo::Event e;
  e.kind = kind;
  e.frame = frame;
  e.key = key;
  e.note_id = key;
  e.velocity = 0.8f;
  e.index = 1;
  e.value = value;
  return e;
}

struct EngineSequence {
  EngineSequence(uint64_t seed, EnginePlan chosen)
      : random(seed), plan(chosen), tables(seed % 2 == 0), editor(modal_patch(chosen), pmo::Registry::global(), 48000.0) {
    engine = engine_for(editor.build());
    for (int p = 0; p < kParams; ++p) live[size_t(p)] = built[size_t(p)] = Modal::info.params[size_t(p)].def;
  }

  float pick(int p) {
    if (plan.voices && p == Modal::kPitch) return float(random.between(0.0, 12.0));
    return random_value(random, p);
  }

  void flush() {
    REQUIRE(editor.flush(*engine));
    for (const auto& m : editor.patch().modules)
      if (m.id == kModal)
        for (int p = 0; p < kParams; ++p) {
          const auto at = m.params.find(param_id(p));
          const float v = at == m.params.end() ? Modal::info.params[size_t(p)].def : float(at->second);
          if (v != built[size_t(p)]) live[size_t(p)] = v;
          built[size_t(p)] = v;
        }
  }

  void edit(bool moving) {
    const size_t fixed = fixed_cables(plan.voices);
    const size_t cables = editor.patch().cables.size();
    const int p = 1 + random.below(kParams - 1);
    switch (random.below(8)) {
      case 0:
      case 1:
      case 2:
        editor.set_parameter(kModal, param_id(p), pick(p));
        break;
      case 3:
        editor.set_parameter(kModal, "modes", pick(0));
        break;
      case 4: {
        const pmo::ParamInfo& info = Modal::info.params[size_t(p)];
        const char* outlet = !moving || random.below(3) == 0 ? "right" : "out";
        const uint32_t from = outlet[0] == 'r' ? uint32_t(kAudioIn) : random.below(2) == 0 ? kLfoA : kLfoB;
        editor.add_cable(cable(from, outlet, kModal, nullptr, param_id(p),
                               random.below(5) == 0 ? 0.0 : (info.max - info.min) * random.between(-0.2, 0.2)));
        break;
      }
      case 5:
        if (cables > fixed) editor.delete_cable(fixed + size_t(random.below(int(cables - fixed))));
        break;
      case 6:
        if (cables > fixed) {
          const size_t chosen = fixed + size_t(random.below(int(cables - fixed)));
          if (moving || editor.patch().cables[chosen].from.module == kAudioIn)
            editor.set_cable_amount(chosen, random.between(-0.3, 0.3));
        }
        break;
      default: {
        if (!tables) break;
        const int t = random.below(int(table_sources().size()));
        editor.set_data(kModal, table_sources()[size_t(t)]);
        break;
      }
    }
    if (random.below(4) != 0) flush();
  }

  std::vector<pmo::Event> events(int frames, bool moving) {
    std::vector<pmo::Event> out;
    for (int n = random.below(4); n > 0; --n) {
      const int frame = random.below(frames);
      if (plan.voices && moving && random.below(2) == 0) {
        const int key = 50 + random.below(5);
        const int what = random.below(4);
        if (what == 0) out.push_back(note(pmo::Event::NoteChoke, frame, key));
        if (what == 1) out.push_back(note(pmo::Event::NoteOff, frame, key));
        if (what >= 2) out.push_back(note(pmo::Event::NoteOn, frame, key));
        if (what >= 1) out.push_back(note(pmo::Event::NoteExpression, frame, key, float(random.between(-3.0, 3.0))));
        continue;
      }
      pmo::Event e;
      e.kind = pmo::Event::Param;
      e.frame = frame;
      e.module = kModal;
      e.index = 1 + random.below(kParams - 1);
      e.value = pick(e.index);
      out.push_back(e);
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const pmo::Event& a, const pmo::Event& b) { return a.frame < b.frame; });
    for (const pmo::Event& e : out)
      if (e.kind == pmo::Event::Param) live[size_t(e.index)] = e.value;
    return out;
  }

  void step(bool moving) {
    for (int n = random.below(3); n > 0; --n) edit(moving);
    if (random.below(4) == 0) {
      const int p = 1 + random.below(kParams - 1);
      const float v = pick(p);
      REQUIRE(engine->post_param(kModal, p, v));
      live[size_t(p)] = v;
    }
    const int frames = plan.block * (1 + random.below(random.below(3) == 0 ? 1 + 700 / plan.block : 3));
    const std::vector<float> silence(static_cast<size_t>(frames), 0.0f);
    const std::vector<pmo::Event> now = events(frames, moving);
    run(*engine, silence, side, now);
    editor.idle(*engine);
    flush();
  }

  void still_the_lfos() {
    for (size_t i = editor.patch().cables.size(); i-- > fixed_cables(plan.voices);)
      if (editor.patch().cables[i].from.module == kLfoA || editor.patch().cables[i].from.module == kLfoB) {
        if (random.below(2) == 0)
          editor.delete_cable(i);
        else
          editor.set_cable_amount(i, 0.0);
      }
    flush();
  }

  std::vector<pmo::Event> final_notes(int frame) const {
    std::vector<pmo::Event> out;
    if (!plan.voices) return out;
    for (int key : {60, 67}) {
      out.push_back(note(pmo::Event::NoteOn, frame, key));
      out.push_back(note(pmo::Event::NoteExpression, frame, key, 0.25f * float(key - 62)));
    }
    return out;
  }

  void play_final_notes() {
    if (!plan.voices) return;
    std::vector<pmo::Event> choke;
    for (int key = 50; key < 55; ++key) choke.push_back(note(pmo::Event::NoteChoke, 0, key));
    const std::vector<float> silence(size_t(plan.block), 0.0f);
    run(*engine, silence, side, choke);
    run(*engine, silence, side, final_notes(random.below(plan.block)));
  }

  void play() {
    const bool notes_last = random.below(2) == 0;
    for (int i = 0; i < 16; ++i) step(true);
    still_the_lfos();
    if (!notes_last) play_final_notes();
    for (int i = 0; i < 4; ++i) step(false);
    if (notes_last) play_final_notes();
  }

  double mismatch() {
    const int remaining = (kLongestSettle / plan.block + 3) * plan.block;
    const std::vector<float> wait(static_cast<size_t>(remaining), 0.0f);
    run(*engine, wait, side, {});
    pmo::Patch final_patch = editor.patch();
    for (pmo::PatchModule& m : final_patch.modules)
      if (m.id == kModal)
        for (int p = 0; p < kParams; ++p) m.params[param_id(p)] = double(live[size_t(p)]);
    std::unique_ptr<pmo::Engine> ideal =
        engine_for(pmo::compile(final_patch, pmo::Registry::global(), 48000.0));
    run(*ideal, wait, side, final_notes(0));
    Stereo got, want;
    run(*engine, burst(), side, {}, &got);
    run(*ideal, burst(), side, {}, &want);
    double worst = 0.0, peak = 0.0;
    for (size_t i = 0; i < want.left.size(); ++i) {
      worst = std::max({worst, double(std::abs(got.left[i] - want.left[i])),
                        double(std::abs(got.right[i] - want.right[i]))});
      peak = std::max({peak, double(std::abs(want.left[i])), double(std::abs(want.right[i]))});
    }
    return peak > 1e-9 ? worst / peak : (worst > 1e-9 ? 1.0 : 0.0);
  }

  Random random;
  EnginePlan plan;
  bool tables = false;
  pmo::PatchEditor editor;
  std::unique_ptr<pmo::Engine> engine;
  std::array<float, kParams> live{}, built{};
  float side = 1.0f;
};

}

TEST_CASE("modal targets: they never lag the Parameters by more than three frames") {
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    int stale = 0, checked = 0;
    for (uint64_t seed = 1; seed <= 400; ++seed) {
      Sequence sequence(seed * 104729 + uint64_t(block), block);
      const std::vector<float> silence(static_cast<size_t>(block), 0.0f);
      const int blocks = std::max(12, 640 / block);
      for (int b = 0; b < blocks; ++b) {
        sequence.change_at_block();
        sequence.render(true, silence);
        ++checked;
        if (!sequence.fresh_enough()) {
          if (++stale == 1) MESSAGE("block " << block << " seed " << seed << " at " << b);
          break;
        }
      }
    }
    CAPTURE(block);
    CAPTURE(checked);
    CHECK(stale == 0);
  }
}

TEST_CASE("modal targets: a settled Lane matches one started at the target bit for bit") {
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    int coefficients = 0, output = 0;
    for (uint64_t seed = 1; seed <= 300; ++seed) {
      Sequence sequence(seed * 15485863 + uint64_t(block), block);
      const std::vector<float> silence(static_cast<size_t>(block), 0.0f);
      for (int b = 0; b < std::max(10, 320 / block); ++b) {
        sequence.change_at_block();
        sequence.render(true, silence);
      }
      for (Stream& s : sequence.streams) s.depth = 0.0;
      for (int i = 0; i < kLongestSettle + block; i += block) sequence.render(false, silence);
      Driver ideal(block);
      const std::vector<Values> final_values(static_cast<size_t>(block), sequence.history.back().values);
      for (int i = 0; i < 2 * 64; i += block) ideal.process(final_values, sequence.table(), silence);
      if (!on_target(sequence.driver.modal_.bank_a()) || !on_target(sequence.driver.modal_.bank_b()) ||
          !same_targets(sequence.driver.modal_.bank_a(), ideal.modal_.bank_a()) ||
          !same_targets(sequence.driver.modal_.bank_b(), ideal.modal_.bank_b()))
        ++coefficients;
      Random noise(seed);
      bool same = true;
      for (int at = 0; at < 256; at += block) {
        std::vector<float> input(static_cast<size_t>(block));
        for (float& x : input) x = at < 64 ? float(noise.between(-4.0, 4.0)) : 0.0f;
        sequence.render(false, input);
        ideal.process(final_values, sequence.table(), input);
        for (int i = 0; i < block; ++i)
          for (int side = 0; side < 2; ++side)
            same = same && sequence.driver.out(side, i) == ideal.out(side, i);
      }
      if (!same) ++output;
    }
    CAPTURE(block);
    CHECK(coefficients == 0);
    CHECK(output == 0);
  }
}

TEST_CASE("modal targets: a new table at the address of the last one is still a new table") {
  const pmo::Setup setup{48000.0f, 16};
  std::shared_ptr<pmo::modetable::Table> storage;
  Driver driver(16);
  Values v{};
  for (int p = 0; p < kParams; ++p) v[size_t(p)] = Modal::info.params[size_t(p)].def;
  const std::vector<Values> frames(16, v);
  const std::vector<float> silence(16, 0.0f);
  storage = std::make_shared<pmo::modetable::Table>(*Modal::load(table_sources()[0], setup));
  for (int i = 0; i < 8; ++i) driver.process(frames, storage.get(), silence);
  pmo::Json retuned = table_sources()[0];
  for (auto& mode : retuned["modes"]) mode["ratio"] = 1.1 * double(mode["ratio"]);
  *storage = *Modal::load(retuned, setup);
  for (int i = 0; i < 8; ++i) driver.process(frames, storage.get(), silence);
  Oracle oracle;
  CHECK(same_targets(driver.modal_.bank_a(), oracle.at(v, storage.get()).bank_a()));
}

TEST_CASE("modal targets: random edits, events, Cables and tables settle on the target through the Engine") {
  for (bool voices : {false, true}) {
    for (int block : {1, 2, 4, 8, 16, 32, 64}) {
      int wrong = 0;
      double worst = 0.0;
      for (uint64_t seed = 1; seed <= 150; ++seed) {
        EngineSequence sequence(seed * 6700417 + uint64_t(block), {block, voices});
        sequence.play();
        const double error = sequence.mismatch();
        worst = std::max(worst, error);
        if (error > 2e-5 && ++wrong == 1) MESSAGE("seed " << seed << " error " << error);
      }
      CAPTURE(voices);
      CAPTURE(block);
      CAPTURE(worst);
      CHECK(wrong == 0);
    }
  }
}

TEST_CASE("modal targets: a Cable step takes effect while an LFO keeps another Parameter moving") {
  struct Step {
    int param;
    double from, to;
  };
  const Step steps[] = {{Modal::kPitch, 60.0, 64.0},  {Modal::kDecay, 1.0, 3.0},      {Modal::kDamping, 0.0, 2.0},
                        {Modal::kTone, 0.0, 0.75},    {Modal::kStretch, 0.0, 0.3},    {Modal::kPosition, 0.13, 0.5},
                        {Modal::kWidth, 0.1, 0.9},    {Modal::kBRatio, 1.0, 2.5},     {Modal::kCoupling, 0.5, 4.0}};
  for (bool table_b : {false, true}) {
    for (int block : {1, 16, 64}) {
      for (const Step& step : steps) {
        for (int moving = 1; moving < kParams; ++moving) {
          const bool only_b = moving == Modal::kBRatio || moving == Modal::kCoupling;
          if (moving == step.param || (!table_b && (only_b || step.param >= Modal::kBRatio))) continue;
          for (int frame : {0, 3, 13, 15}) {
            auto render = [&](bool stepped) {
              pmo::Patch patch = modal_patch({block, false});
              const pmo::ParamInfo& info = Modal::info.params[size_t(moving)];
              for (pmo::PatchModule& m : patch.modules)
                if (m.id == kModal) {
                  m.params[param_id(moving)] = 0.5 * (double(info.min) + double(info.max));
                  m.params["pitch"] = 60.0;
                  if (table_b) m.data = table_sources()[1];
                  m.params[param_id(step.param)] = step.from;
                }
              patch.cables.push_back(
                  cable(kLfoA, "out", kModal, nullptr, param_id(moving), 0.1 * double(info.max - info.min)));
              patch.cables.push_back(cable(kAudioIn, "right", kModal, nullptr, param_id(step.param), step.to - step.from));
              const auto engine = engine_for(pmo::compile(patch, pmo::Registry::global(), 48000.0));
              std::vector<float> before(1024, 0.0f), side(1024, 1.0f), left(1024), right(1024);
              if (stepped) std::fill_n(side.begin(), 512 + frame, 0.0f);
              const float* in[2] = {before.data(), side.data()};
              float* out[2] = {left.data(), right.data()};
              engine->process(in, out, 1024, pmo::Transport{}, {});
              Stereo kept;
              run(*engine, burst(), 1.0f, {}, &kept);
              return kept;
            };
            const Stereo got = render(true), want = render(false);
            double worst = 0.0, peak = 0.0;
            for (size_t i = 0; i < want.left.size(); ++i) {
              worst = std::max({worst, double(std::abs(got.left[i] - want.left[i])),
                                double(std::abs(got.right[i] - want.right[i]))});
              peak = std::max(peak, double(std::abs(want.left[i])));
            }
            CAPTURE(table_b);
            CAPTURE(block);
            CAPTURE(frame);
            CAPTURE(param_id(moving));
            CAPTURE(param_id(step.param));
            REQUIRE(peak > 1e-6);
            CHECK(worst / peak < 1e-6);
          }
        }
      }
    }
  }
}

TEST_CASE("modal targets: impulse gain in the left and right targets scales with Mode T60 up to six seconds") {
  auto load_one = [](double source_t60) {
    const pmo::Json json{{"format", 1}, {"shape", "none"},
                         {"modes", {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", source_t60}}}}};
    return Modal::load(json, pmo::Setup{48000.0f, 16});
  };
  const TablePtr one = load_one(1.0);
  const TablePtr two = load_one(2.0);
  auto scaled_target = [&](float decay, const TablePtr& table) {
    Driver driver(16);
    Values v{};
    for (int p = 0; p < kParams; ++p) v[size_t(p)] = Modal::info.params[size_t(p)].def;
    v[size_t(Modal::kModes)] = 0.0f;
    v[size_t(Modal::kPitch)] = 60.0f;
    v[size_t(Modal::kDecay)] = decay;
    v[size_t(Modal::kWidth)] = 0.0f;
    const std::vector<Values> frames(16, v);
    const std::vector<float> silence(16, 0.0f);
    driver.process(frames, table.get(), silence);
    const Bank& b = driver.modal_.bank_a();
    const pmo::modal::Coefficients c =
        pmo::modal::mode_coefficients(48000.0f, float(pmo::math::note_to_freq(60.0f)),
                                      decay * float(table->modes[0].t60));
    const float drive = std::min(c.r, 1.99f);
    const double base = double(b.base_gain[0]) * 0.0625 * double(drive);
    REQUIRE(base > 0.0);
    return double(b.target_left[0]) / base;
  };
  const double d05 = scaled_target(0.5f, one);
  const double d2 = scaled_target(2.0f, one);
  const double d10 = scaled_target(10.0f, one);
  const double d12 = scaled_target(12.0f, one);
  const double two2 = scaled_target(2.0f, two);
  CAPTURE(d05);
  CAPTURE(d2);
  CAPTURE(d10);
  CAPTURE(d12);
  CAPTURE(two2);
  CHECK(d2 / d05 == doctest::Approx(4.0).epsilon(1e-4));
  CHECK(d10 / d2 == doctest::Approx(3.0).epsilon(1e-4));
  CHECK(d12 / d10 == doctest::Approx(1.0).epsilon(1e-4));
  CHECK(two2 / d2 == doctest::Approx(2.0).epsilon(1e-4));
}
