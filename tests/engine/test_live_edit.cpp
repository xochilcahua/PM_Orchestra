// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
#include "engine/t38.h"
#include "engine/t57.h"
#include "voices/sha256.h"

#include <pmo/analyze/measure.h>
#include <pmo/analyze/wav.h>
#include <pmo/registry.h>
#include "../../core/src/engine/schedule.h"

#include <atomic>
#include <chrono>
#include <complex>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <new>
#include <random>
#include <thread>

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_LIVE_TIMING_SANITIZED 1
#endif
#endif
#ifdef __SANITIZE_ADDRESS__
#define PMO_LIVE_TIMING_SANITIZED 1
#endif

namespace {

std::atomic<long> g_audio_allocs{0};
std::atomic<long> g_audio_frees{0};
thread_local bool g_on_audio_thread = false;

void* counted_alloc(std::size_t n) {
  if (g_on_audio_thread) g_audio_allocs.fetch_add(1, std::memory_order_relaxed);
  std::size_t size = n == 0 ? 1 : n;
  void* p = std::malloc(size);
  if (p == nullptr) throw std::bad_alloc();
  return p;
}

void* counted_alloc(std::size_t n, std::size_t align) {
  if (n == 0) n = 1;
  const std::size_t a = align < sizeof(void*) ? sizeof(void*) : align;
  if (a <= alignof(std::max_align_t)) return counted_alloc(n);
  if (g_on_audio_thread) g_audio_allocs.fetch_add(1, std::memory_order_relaxed);
  const std::size_t rounded = (n + a - 1) / a * a;
  void* p = std::aligned_alloc(a, rounded);
  if (p == nullptr) throw std::bad_alloc();
  return p;
}

void counted_free(void* p) {
  if (g_on_audio_thread) g_audio_frees.fetch_add(1, std::memory_order_relaxed);
  std::free(p);
}

}

void* operator new(std::size_t n) { return counted_alloc(n); }
void* operator new[](std::size_t n) { return counted_alloc(n); }
void* operator new(std::size_t n, std::align_val_t a) { return counted_alloc(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return counted_alloc(n, std::size_t(a)); }
void operator delete(void* p) noexcept { counted_free(p); }
void operator delete[](void* p) noexcept { counted_free(p); }
void operator delete(void* p, std::size_t) noexcept { counted_free(p); }
void operator delete[](void* p, std::size_t) noexcept { counted_free(p); }
void operator delete(void* p, std::align_val_t) noexcept { counted_free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { counted_free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { counted_free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { counted_free(p); }

using namespace t13;

namespace {

struct Render {
  std::vector<float> l, r;
};

struct NoteLog {
  std::vector<pmo::NoteEnd> ends;
};

void capture_note_end(void* context, const pmo::NoteEnd& note) {
  static_cast<NoteLog*>(context)->ends.push_back(note);
}

void run_blocks(pmo::Engine& engine, int blocks, int frames, Render& out,
                const std::function<void(int, std::vector<pmo::Event>&)>& events = {}) {
  std::vector<float> in_l(size_t(frames), 0.0f), in_r(size_t(frames), 0.0f);
  std::vector<float> block_l(static_cast<size_t>(frames)), block_r(static_cast<size_t>(frames));
  for (int b = 0; b < blocks; ++b) {
    std::vector<pmo::Event> ev;
    if (events) events(b, ev);
    const float* in[2] = {in_l.data(), in_r.data()};
    float* to[2] = {block_l.data(), block_r.data()};
    pmo::Transport transport{};
    engine.process(in, to, frames, transport, ev);
    out.l.insert(out.l.end(), block_l.begin(), block_l.end());
    out.r.insert(out.r.end(), block_r.begin(), block_r.end());
  }
}

bool all_equal(const std::vector<float>& a, const std::vector<float>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (!(a[i] == b[i])) return false;
  return true;
}

double high_band_energy_db(const std::vector<float>& x, double rate, double cutoff_hz) {
  size_t n = 1;
  while (n < x.size()) n <<= 1;
  std::vector<std::complex<double>> a(n);
  for (size_t i = 0; i < x.size(); ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(x.size() - 1));
    a[i] = std::complex<double>(double(x[i]) * w, 0.0);
  }
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    const double ang = -2.0 * kPi / double(len);
    const std::complex<double> wlen(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      std::complex<double> w(1.0, 0.0);
      for (size_t j = 0; j < len / 2; ++j) {
        const std::complex<double> u = a[i + j];
        const std::complex<double> v = a[i + j + len / 2] * w;
        a[i + j] = u + v;
        a[i + j + len / 2] = u - v;
        w *= wlen;
      }
    }
  }
  const size_t first = size_t(std::ceil(cutoff_hz * double(n) / rate));
  double total = 0.0, high = 0.0;
  for (size_t i = 0; i <= n / 2; ++i) {
    const double e = std::norm(a[i]);
    total += e;
    if (i >= first) high += e;
  }
  if (total <= 0.0) return -300.0;
  return 10.0 * std::log10(std::max(high / total, 1e-300));
}

pmo::PatchCable cable_of(uint32_t from, const char* outlet, uint32_t to, const char* inlet) {
  pmo::PatchCable c;
  c.from.module = from;
  c.from.outlet = outlet;
  c.to.module = to;
  c.to.inlet = inlet;
  return c;
}

pmo::PatchCable param_cable_of(uint32_t from, const char* outlet, uint32_t to, const char* param,
                               double amount) {
  pmo::PatchCable c;
  c.from.module = from;
  c.from.outlet = outlet;
  c.to.module = to;
  c.to.param = param;
  c.amount = amount;
  return c;
}

pmo::PatchModule module_of(uint32_t id, const char* type) {
  pmo::PatchModule m;
  m.id = id;
  m.type = type;
  return m;
}

Build continuity_base() {
  return Build(16, false)
      .set("polyphony", 4)
      .set("seed", 7)
      .mod(1, "t13_sine", {{"note", 57.0}, {"amp", 0.6}})
      .mod(2, "t13_onepole", {{"coef", 0.2}})
      .mod(3, "t13_gain", {{"gain", 0.5}})
      .mod(4, "t13_const", {{"value", 0.2}})
      .mod(5, "t13_gain", {{"gain", 1.0}})
      .mod(6, "t13_const", {{"value", 0.5}})
      .mod(10, "audio_out")
      .cable(1, "out", 2, "in")
      .cable(2, "out", 3, "in")
      .cable(3, "out", 10, "left")
      .cable(4, "out", 5, "in")
      .mod_cable(6, "out", 5, "gain", 0.25)
      .cable(5, "out", 10, "right");
}

std::unique_ptr<pmo::Engine> engine_from_editor(pmo::PatchEditor& editor) {
  pmo::CompileResult c = editor.build();
  REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
  return std::make_unique<pmo::Engine>(std::move(c.schedule));
}

void write_wav_and_png(const std::string& dir, const std::string& name, const Render& out) {
  std::filesystem::create_directories(dir);
  pmo::analyze::Audio audio;
  audio.sample_rate = 48000.0;
  audio.channels = {out.l, out.r};
  std::string error;
  REQUIRE_MESSAGE(pmo::analyze::write_wav(dir + "/" + name + ".wav", audio,
                                          pmo::analyze::WavFormat::Float32, &error),
                  error);
  REQUIRE_MESSAGE(pmo::analyze::write_spectrogram_png(dir + "/" + name + ".png", out.l, 48000.0,
                                                      {}, &error),
                  error);
}

}

namespace {

struct RefEntry {
  int port = 0;
  int channel = 0;
  int key = 0;
  int note_id = -1;
  float velocity = 0.0f;
  float retune = 0.0f;
  float release_velocity = 0.0f;
  uint64_t order = 0;
  bool key_down = true;
  bool pedal_held = false;
};

struct RefModel {
  bool mono = false;
  bool legato = false;
  pmo::NotePriority priority = pmo::NotePriority::Last;
  int polyphony = 4;
  std::array<bool, 16> pedal{};
  std::vector<RefEntry> entries;
  uint64_t order = 1;

  bool use_mono() const { return mono || polyphony == 1; }

  void reset_all(pmo::PatchSettings next, bool keep_pedal = false) {
    mono = next.mono;
    legato = next.legato;
    priority = next.note_priority;
    polyphony = next.polyphony;
    if (!keep_pedal) pedal.fill(false);
    entries.clear();
    order = 1;
  }

  int find_entry(int port, int channel, int key) const {
    for (size_t i = 0; i < entries.size(); ++i)
      if (entries[i].port == port && entries[i].channel == channel && entries[i].key == key)
        return int(i);
    return -1;
  }

  static bool entry_matches(const RefEntry& e, int port, int channel, int key, int note_id) {
    if (port != -1 && e.port != port) return false;
    if (channel != -1 && e.channel != channel) return false;
    if (key != -1 && e.key != key) return false;
    return note_id == -1 || e.note_id == note_id;
  }

  bool better(const RefEntry& a, const RefEntry& b) const {
    if (priority == pmo::NotePriority::Last) return a.order > b.order;
    if (priority == pmo::NotePriority::High)
      return a.key > b.key || (a.key == b.key && a.order > b.order);
    return a.key < b.key || (a.key == b.key && a.order > b.order);
  }

  const RefEntry* best_candidate() const {
    bool have_down = false;
    for (const RefEntry& e : entries)
      if (e.key_down) {
        have_down = true;
        break;
      }
    const RefEntry* best = nullptr;
    for (const RefEntry& e : entries) {
      if (have_down ? !e.key_down : !e.pedal_held) continue;
      if (best == nullptr || better(e, *best)) best = &e;
    }
    return best;
  }

  void steal_one() {
    size_t victim = entries.size();
    for (size_t i = 0; i < entries.size(); ++i)
      if (!entries[i].key_down &&
          (victim == entries.size() || entries[i].order < entries[victim].order))
        victim = i;
    if (victim == entries.size())
      for (size_t i = 0; i < entries.size(); ++i)
        if (victim == entries.size() || entries[i].order < entries[victim].order) victim = i;
    if (victim < entries.size()) entries.erase(entries.begin() + std::ptrdiff_t(victim));
  }

  void apply_note_on(int port, int channel, int key, int note_id, float velocity, float retune) {
    if (!use_mono() && int(entries.size()) >= polyphony) steal_one();
    RefEntry entry;
    entry.port = port;
    entry.channel = channel;
    entry.key = key;
    entry.note_id = note_id;
    entry.velocity = velocity;
    entry.retune = retune;
    entry.order = order++;
    entries.push_back(entry);
  }

  void apply_note_off(int, int channel, int key, int note_id, float release_velocity) {
    for (size_t i = 0; i < entries.size();) {
      RefEntry& e = entries[i];
      if (!e.key_down || !entry_matches(e, -1, channel, key, note_id)) {
        ++i;
        continue;
      }
      e.key_down = false;
      e.release_velocity = release_velocity;
      if (channel >= 0 && channel < 16 && pedal[size_t(channel)]) {
        e.pedal_held = true;
        ++i;
      } else {
        entries.erase(entries.begin() + std::ptrdiff_t(i));
      }
    }
  }

  void apply_choke(int port, int channel, int key, int note_id) {
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [&](const RefEntry& e) {
                                   return entry_matches(e, port, channel, key, note_id);
                                 }),
                  entries.end());
  }

  void apply_sustain(int channel, bool on) {
    if (channel < 0 || channel >= 16) return;
    if (pedal[size_t(channel)] == on) return;
    pedal[size_t(channel)] = on;
    if (on) return;
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [&](const RefEntry& e) {
                                   return e.channel == channel && e.pedal_held;
                                 }),
                  entries.end());
  }

  void apply_settings(pmo::PatchSettings next) {
    if (next.polyphony != polyphony) {
      reset_all(next, true);
      return;
    }
    const bool old_poly = !use_mono();
    mono = next.mono;
    legato = next.legato;
    priority = next.note_priority;
    polyphony = next.polyphony;
    const bool new_poly = !use_mono();
    if (!old_poly && new_poly) {
      std::sort(entries.begin(), entries.end(),
                [](const RefEntry& a, const RefEntry& b) { return a.order < b.order; });
      std::vector<RefEntry> kept;
      for (const RefEntry& e : entries) {
        if (int(kept.size()) >= polyphony) {
          size_t victim = kept.size();
          for (size_t i = 0; i < kept.size(); ++i)
            if (!kept[i].key_down &&
                (victim == kept.size() || kept[i].order < kept[victim].order))
              victim = i;
          if (victim == kept.size())
            for (size_t i = 0; i < kept.size(); ++i)
              if (victim == kept.size() || kept[i].order < kept[victim].order) victim = i;
          if (victim < kept.size()) kept.erase(kept.begin() + std::ptrdiff_t(victim));
        }
        kept.push_back(e);
      }
      entries = std::move(kept);
    }
  }

  std::vector<std::tuple<int, int, int>> gated_voices() const {
    std::vector<std::tuple<int, int, int>> out;
    if (!use_mono()) {
      for (const RefEntry& e : entries) out.emplace_back(e.port, e.channel, e.key);
    } else if (const RefEntry* best = best_candidate()) {
      out.emplace_back(best->port, best->channel, best->key);
    }
    std::sort(out.begin(), out.end());
    return out;
  }
};

std::vector<std::tuple<int, int, int>> actual_gated_voices(const pmo::CompiledSchedule::Impl& impl) {
  std::vector<std::tuple<int, int, int>> out;
  for (const pmo::Voice& v : impl.voices)
    if (v.in_use && v.gated) out.emplace_back(v.port, v.channel, v.key);
  std::sort(out.begin(), out.end());
  return out;
}

}

TEST_CASE("live edit: unchanged Modules stay continuous across five unrelated edits") {
  struct Scenario {
    const char* name;
    std::function<bool(pmo::PatchEditor&)> edit;
    bool right_changes;
  };
  const Scenario cases[] = {
      {"add unconnected Module",
       [](pmo::PatchEditor& e) { return e.add_module(module_of(20, "t13_gain")); }, false},
      {"delete unrelated Module", [](pmo::PatchEditor& e) { return e.delete_module(4); }, true},
      {"add Cable elsewhere",
       [](pmo::PatchEditor& e) {
         return e.add_cable(param_cable_of(4, "out", 5, "gain", 0.5));
       },
       true},
      {"change another Module's Parameter",
       [](pmo::PatchEditor& e) { return e.set_parameter(4, "value", 0.25); }, true},
      {"change a Cable Amount elsewhere",
       [](pmo::PatchEditor& e) { return e.set_cable_amount(4, 0.5); }, true},
  };
  Render reference;
  {
    const pmo::Patch p = continuity_base().patch();
    pmo::CompileResult c = pmo::compile(p, pmo::Registry::global(), 48000.0);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    pmo::Engine engine(std::move(c.schedule));
    run_blocks(engine, 256, 16, reference);
  }
  REQUIRE(reference.l.size() == 256 * 16);
  for (const Scenario& s : cases) {
    CAPTURE(s.name);
    const pmo::Patch p = continuity_base().patch();
    pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    CHECK(pmo::CompiledSchedule::live_count() == 1);
    Render out;
    run_blocks(*engine, 64, 16, out);
    REQUIRE(s.edit(editor));
    REQUIRE(editor.flush(*engine));
    CHECK(pmo::CompiledSchedule::live_count() == 2);
    run_blocks(*engine, 1, 16, out);
    editor.idle(*engine);
    CHECK(pmo::CompiledSchedule::live_count() == 1);
    run_blocks(*engine, 191, 16, out);
    CHECK(all_equal(out.l, reference.l));
    if (s.right_changes) CHECK_FALSE(all_equal(out.r, reference.r));
  }
}

TEST_CASE("live edit: state is kept or rebuilt by rule") {
  {
    t38::prepares.store(0);
    t38::resets.store(0);
    t38::live.store(0);
    const pmo::Patch p = Build(16, false)
                             .mod(1, "t13_const", {{"value", 1.0}})
                             .mod(2, "t38_state", {{"gain", 1.0}})
                             .mod(3, "audio_out")
                             .cable(1, "out", 2, "in")
                             .cable(2, "out", 3, "left")
                             .patch();
    pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    CHECK(t38::prepares.load() == 1);
    CHECK(t38::resets.load() == 1);
    CHECK(t38::live.load() == 1);
    Render before;
    run_blocks(*engine, 4, 16, before);
    REQUIRE(editor.set_parameter(2, "gain", 0.5));
    REQUIRE(editor.flush(*engine));
    Render after;
    run_blocks(*engine, 4, 16, after);
    CHECK(t38::prepares.load() == 1);
    CHECK(t38::resets.load() == 1);
    CHECK(t38::live.load() == 1);
    CHECK(after.l.front() > 1.0f);
  }
  {
    t38::prepares.store(0);
    t38::resets.store(0);
    t38::live.store(0);
    const pmo::Patch p = Build(16, false)
                             .mod(1, "t13_const", {{"value", 1.0}})
                             .mod(2, "t38_state", {{"gain", 1.0}})
                             .mod(3, "audio_out")
                             .cable(1, "out", 2, "in")
                             .cable(2, "out", 3, "left")
                             .patch();
    pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    REQUIRE(editor.add_cable(param_cable_of(1, "out", 2, "gain", 0.25)));
    REQUIRE(editor.flush(*engine));
    Render before;
    run_blocks(*engine, 2, 16, before);
    CHECK(t38::prepares.load() == 1);
    CHECK(t38::resets.load() == 1);
    REQUIRE(editor.set_cable_amount(2, 0.5));
    REQUIRE(editor.flush(*engine));
    Render after;
    run_blocks(*engine, 2, 16, after);
    CHECK(t38::prepares.load() == 1);
    CHECK(t38::resets.load() == 1);
  }
  {
    t38::prepares.store(0);
    t38::resets.store(0);
    t38::loads.store(0);
    t38::live.store(0);
    const pmo::Patch p = Build(16, false)
                             .mod(1, "t13_const", {{"value", 0.0}})
                             .mod(2, "t38_state", {{"gain", 1.0}})
                             .data(pmo::Json(0.5))
                             .mod(3, "audio_out")
                             .cable(1, "out", 2, "in")
                             .cable(2, "out", 3, "left")
                             .patch();
    pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    CHECK(t38::prepares.load() == 1);
    CHECK(t38::resets.load() == 1);
    CHECK(t38::loads.load() == 2);
    Render before;
    run_blocks(*engine, 2, 16, before);
    REQUIRE(editor.set_data(2, pmo::Json(1.25)));
    REQUIRE(editor.flush(*engine));
    Render after;
    run_blocks(*engine, 2, 16, after);
    CHECK(t38::prepares.load() == 1);
    CHECK(t38::resets.load() == 1);
    CHECK(t38::loads.load() == 3);
    CHECK(std::abs(double(after.l.back()) - double(before.l.back()) - 0.75) < 1e-5);
  }
  {
    t38::prepares.store(0);
    t38::resets.store(0);
    t38::live.store(0);
    const pmo::Patch p = Build(16, false)
                             .set("polyphony", 4)
                             .mod(1, "note_in")
                             .mod(2, "t38_state", {{"gain", 1.0}})
                             .mod(3, "audio_out")
                             .cable(1, "gate", 2, "in")
                             .cable(2, "out", 3, "left")
                             .patch();
    pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    CHECK(t38::prepares.load() == 4);
    CHECK(t38::live.load() == 4);
    REQUIRE(editor.add_module(module_of(4, "audio_in")));
    REQUIRE(editor.add_cable(cable_of(4, "left", 2, "in")));
    REQUIRE(editor.delete_cable(0));
    REQUIRE(editor.flush(*engine));
    Render after_move;
    run_blocks(*engine, 1, 16, after_move);
    editor.idle(*engine);
    CHECK(t38::prepares.load() == 5);
    CHECK(t38::live.load() == 1);
  }
  {
    t38::prepares.store(0);
    t38::resets.store(0);
    t38::live.store(0);
    pmo::Patch p = Build(16, false)
                       .mod(1, "t13_const", {{"value", 1.0}})
                       .mod(2, "t38_state", {{"gain", 1.0}})
                       .mod(3, "audio_out")
                       .cable(1, "out", 2, "in")
                       .cable(2, "out", 3, "left")
                       .patch();
    pmo::NodeCache cache;
    {
      pmo::CompileResult first = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
      REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
      CHECK(t38::prepares.load() == 1);
    }
    t57::prepares.store(0);
    for (pmo::PatchModule& m : p.modules)
      if (m.id == 2) m.type = "t57_probe";
    pmo::CompileResult second = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
    REQUIRE_MESSAGE(second.schedule != nullptr, second.error);
    CHECK(t57::prepares.load() == 1);
    CHECK(t38::prepares.load() == 1);
    CHECK(t38::live.load() == 0);
  }
  {
    t38::prepares.store(0);
    t38::resets.store(0);
    pmo::Patch p = Build(16, false)
                       .set("polyphony", 4)
                       .mod(1, "t13_const", {{"value", 1.0}})
                       .mod(2, "t38_state", {{"gain", 1.0}})
                       .mod(3, "audio_out")
                       .cable(1, "out", 2, "in")
                       .cable(2, "out", 3, "left")
                       .patch();
    pmo::NodeCache cache;
    pmo::CompileResult c = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    CHECK(t38::prepares.load() == 1);
    p.settings.polyphony = 8;
    c = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    CHECK(t38::prepares.load() == 2);
    p.settings.block_size = 32;
    c = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    CHECK(t38::prepares.load() == 3);
    p.settings.rate_class = pmo::RateClass::High;
    c = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    CHECK(t38::prepares.load() == 4);
    c = pmo::compile(p, pmo::Registry::global(), 96000.0, &cache);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    CHECK(t38::prepares.load() == 5);
  }
}

TEST_CASE("live edit: zero audio-thread allocations over 10000 random edits during a 60 s render") {
  constexpr int kBlock = 64;
  constexpr int kRate = 48000;
  constexpr int64_t kBlocks = int64_t(60) * kRate / kBlock;
  constexpr int kEdits = 10000;
  pmo::Patch base = Build(kBlock, false)
                        .set("seed", 5)
                        .mod(1, "t13_const", {{"value", 1.0}})
                        .mod(2, "t13_gain", {{"gain", 0.5}})
                        .mod(3, "audio_out")
                        .cable(1, "out", 2, "in")
                        .cable(2, "out", 3, "left")
                        .patch();
  pmo::PatchEditor editor(base, pmo::Registry::global(), 48000.0);
  pmo::CompileResult initial = editor.build();
  REQUIRE_MESSAGE(initial.schedule != nullptr, initial.error);
  pmo::Engine engine(std::move(initial.schedule), 64);
  std::atomic<int64_t> progress{0};
  std::atomic<int> applied{0};
  std::atomic<bool> stop_audio{false};
  g_audio_allocs.store(0);
  g_audio_frees.store(0);
  g_on_audio_thread = false;
  std::thread audio([&] {
    g_on_audio_thread = true;
    std::array<float, kBlock> in_l{}, in_r{}, out_l{}, out_r{};
    const float* in[2] = {in_l.data(), in_r.data()};
    float* out[2] = {out_l.data(), out_r.data()};
    pmo::Transport transport{};
    for (int64_t b = 0; b < kBlocks && !stop_audio.load(std::memory_order_relaxed); ++b) {
      const int needed = int((b * kEdits) / kBlocks);
      while (applied.load(std::memory_order_acquire) < needed && !stop_audio.load(std::memory_order_relaxed))
        std::this_thread::yield();
      engine.process(in, out, kBlock, transport, {});
      progress.store(b + 1, std::memory_order_release);
    }
    g_on_audio_thread = false;
  });
  std::mt19937 rng(12345);
  int open_cables = 0;
  std::vector<uint32_t> spare_modules;
  for (int i = 0; i < kEdits; ++i) {
    const int64_t when = (int64_t(i) * kBlocks) / kEdits;
    while (progress.load(std::memory_order_acquire) < when) std::this_thread::yield();
    const int kind = int(rng() % 4u);
    bool ok = true;
    if (kind == 0) {
      const double gain = 0.1 + double(rng() % 1000) / 500.0;
      ok = editor.set_parameter(2, "gain", gain);
    } else if (kind == 1) {
      if (open_cables > 0) {
        ok = editor.set_cable_amount(2, 0.1 + double(rng() % 50) / 100.0);
      } else {
        ok = editor.add_cable(param_cable_of(1, "out", 2, "gain",
                                             double(int(rng() % 100) - 50) / 100.0));
        if (ok) ++open_cables;
      }
    } else if (kind == 2) {
      if (open_cables > 0) {
        ok = editor.delete_cable(2);
        if (ok) --open_cables;
      } else {
        ok = editor.add_cable(param_cable_of(1, "out", 2, "gain", 0.25));
        if (ok) ++open_cables;
      }
    } else {
      if (spare_modules.empty() || (rng() % 2u) == 0u) {
        const uint32_t id = 1000u + uint32_t(i);
        ok = editor.add_module(module_of(id, "vca"));
        if (ok) spare_modules.push_back(id);
      } else {
        const uint32_t id = spare_modules.front();
        ok = editor.delete_module(id);
        if (ok) spare_modules.erase(spare_modules.begin());
      }
    }
    REQUIRE(ok);
    while (!editor.flush(engine)) {
      while (engine.poll_replaced()) {
      }
      std::this_thread::yield();
    }
    while (engine.poll_replaced()) {
    }
    applied.store(i + 1, std::memory_order_release);
  }
  audio.join();
  g_on_audio_thread = false;
  const long allocs = g_audio_allocs.load();
  const long frees = g_audio_frees.load();
  CHECK(allocs == 0);
  CHECK(frees == 0);
  while (engine.poll_replaced()) {
  }
  editor.idle(engine);
  const std::filesystem::path dir = PMO_EVIDENCE_DIR;
  std::filesystem::create_directories(dir);
  std::ofstream log(dir / "alloc.txt", std::ios::trunc);
  log << "audio_thread_allocs=" << allocs << "\n"
      << "audio_thread_frees=" << frees << "\n"
      << "edits=" << kEdits << "\n"
      << "render_seconds=60\n"
      << "blocks=" << kBlocks << "\n";
}

TEST_CASE("live edit: old schedules are freed on main within one idle call") {
  t38::prepares.store(0);
  t38::resets.store(0);
  t38::live.store(0);
  const pmo::Patch p = Build(16, false)
                           .mod(1, "t13_const", {{"value", 1.0}})
                           .mod(2, "t38_state", {{"gain", 1.0}})
                           .mod(3, "audio_out")
                           .cable(1, "out", 2, "in")
                           .cable(2, "out", 3, "left")
                           .patch();
  pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  CHECK(pmo::CompiledSchedule::live_count() == 1);
  for (int i = 0; i < 100; ++i) {
    REQUIRE(editor.set_parameter(2, "gain", 0.5 + double(i % 3) * 0.25));
    REQUIRE(editor.flush(*engine));
    CHECK(pmo::CompiledSchedule::live_count() == 2);
    Render swapped;
    run_blocks(*engine, 1, 16, swapped);
    CHECK(pmo::CompiledSchedule::live_count() == 2);
    editor.idle(*engine);
    CHECK(pmo::CompiledSchedule::live_count() == 1);
    CHECK(t38::prepares.load() == 1);
    CHECK(t38::live.load() == 1);
  }
  {
    REQUIRE(editor.add_module(module_of(8, "t38_state")));
    REQUIRE(editor.add_cable(cable_of(1, "out", 8, "in")));
    REQUIRE(editor.add_cable(cable_of(8, "out", 3, "right")));
    REQUIRE(editor.flush(*engine));
    Render added;
    run_blocks(*engine, 1, 16, added);
    CHECK(t38::live.load() == 2);
    editor.idle(*engine);
    CHECK(t38::live.load() == 2);
    REQUIRE(editor.delete_module(8));
    REQUIRE(editor.flush(*engine));
    Render deleted;
    run_blocks(*engine, 1, 16, deleted);
    CHECK(t38::live.load() == 2);
    editor.idle(*engine);
    CHECK(t38::live.load() == 1);
  }
}

TEST_CASE("live edit: Parameter edits and schedule swaps share one queue in order") {
  const pmo::Patch base = Build(16, false)
                              .mod(1, "t13_probe", {{"value", 0.25}})
                              .mod(2, "audio_out")
                              .cable(1, "value", 2, "left")
                              .patch();
  pmo::CompileResult initial = pmo::compile(base, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(initial.schedule != nullptr, initial.error);
  pmo::Engine engine(std::move(initial.schedule));
  for (int i = 0; i < 500; ++i) {
    pmo::Patch p = base;
    const double swap_value = double(i % 10) * 0.01;
    for (pmo::PatchModule& m : p.modules)
      if (m.id == 1) m.params["value"] = swap_value;
    const double param_value = swap_value + 0.05;
    pmo::CompileResult c = pmo::compile(p, pmo::Registry::global(), 48000.0);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    if ((i % 2) == 0) {
      REQUIRE(engine.post_schedule(std::move(c.schedule)));
      REQUIRE(engine.post_param(1, 0, float(param_value)));
    } else {
      REQUIRE(engine.post_param(1, 0, float(param_value)));
      REQUIRE(engine.post_schedule(std::move(c.schedule)));
    }
    Render out;
    run_blocks(engine, 160, 16, out);
    const double want = (i % 2) == 0 ? param_value : swap_value;
    CAPTURE(i);
    CHECK(std::abs(double(out.l.back()) - want) < 1e-5);
    while (engine.poll_replaced()) {
    }
  }
}

TEST_CASE("live edit: full queue marks the Patch dirty and sends the latest edit when space returns") {
  const pmo::Patch base = Build(16, false)
                              .mod(1, "t13_probe", {{"value", 0.25}})
                              .mod(2, "audio_out")
                              .cable(1, "value", 2, "left")
                              .patch();
  pmo::CompileResult initial = pmo::compile(base, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(initial.schedule != nullptr, initial.error);
  pmo::Engine engine(std::move(initial.schedule), 4);
  pmo::PatchEditor editor(base, pmo::Registry::global(), 48000.0);
  Render warm;
  run_blocks(engine, 1, 16, warm);
  bool saw_full = false;
  constexpr int kEdits = 40;
  for (int i = 0; i < kEdits; ++i) {
    const double value = 0.1 + double(i) * 0.02;
    REQUIRE(editor.set_parameter(1, "value", value));
    if (!editor.flush(engine)) saw_full = true;
  }
  CHECK(saw_full);
  CHECK(editor.dirty());
  REQUIRE(editor.patch().modules.size() >= 1);
  for (const pmo::PatchModule& m : editor.patch().modules)
    if (m.id == 1) CHECK(std::abs(m.params.at("value") - (0.1 + double(kEdits - 1) * 0.02)) < 1e-9);
  Render drain;
  run_blocks(engine, 1, 16, drain);
  editor.idle(engine);
  CHECK_FALSE(editor.dirty());
  Render settled;
  run_blocks(engine, 160, 16, settled);
  const double want = 0.1 + double(kEdits - 1) * 0.02;
  CHECK(std::abs(double(settled.l.back()) - want) < 1e-5);
  editor.idle(engine);
  CHECK(pmo::CompiledSchedule::live_count() == 1);
}

TEST_CASE("live edit: a swap removing the only sounding path is corrected below -80 dB above 5 kHz") {
  const pmo::Patch p = Build(16, false)
                           .set("polyphony", 4)
                           .mod(1, "t13_sine", {{"note", 57.0}, {"amp", 0.8}})
                           .mod(2, "audio_out")
                           .cable(1, "out", 2, "left")
                           .cable(1, "out", 2, "right")
                           .patch();
  constexpr int kBlocks = 512;
  Render reference;
  {
    pmo::CompileResult c = pmo::compile(p, pmo::Registry::global(), 48000.0);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    pmo::Engine engine(std::move(c.schedule));
    run_blocks(engine, kBlocks, 16, reference);
  }
  pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render edited;
  run_blocks(*engine, 128, 16, edited);
  REQUIRE(editor.delete_cable(0));
  REQUIRE(editor.flush(*engine));
  run_blocks(*engine, kBlocks - 128, 16, edited);
  editor.idle(*engine);
  CHECK(std::abs(double(edited.l.back())) < 1e-6);
  const double db = high_band_energy_db(edited.l, 48000.0, 5000.0);
  CAPTURE(db);
  CHECK(db <= -80.0);
  std::vector<float> hard = reference.l;
  std::fill(hard.begin() + 128 * 16, hard.end(), 0.0f);
  const double hard_db = high_band_energy_db(hard, 48000.0, 5000.0);
  CAPTURE(hard_db);
  CHECK(hard_db > -80.0);
}

TEST_CASE("live edit: the same script at the same blocks gives the same SHA-256 in three runs") {
  auto run_script = [&]() {
    const pmo::Patch p = Build(16, false)
                             .set("seed", 11)
                             .mod(1, "t13_noise", {{"level", 0.4}})
                             .mod(2, "t13_gain", {{"gain", 0.5}})
                             .mod(3, "audio_out")
                             .cable(1, "out", 2, "in")
                             .cable(2, "out", 3, "left")
                             .cable(2, "out", 3, "right")
                             .patch();
    pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    Render out;
    for (int b = 0; b < 128; ++b) {
      if (b == 16) {
        REQUIRE(editor.set_parameter(2, "gain", 0.75));
        REQUIRE(editor.flush(*engine));
      }
      if (b == 32) {
        REQUIRE(editor.add_module(module_of(4, "t13_onepole")));
        REQUIRE(editor.add_cable(cable_of(1, "out", 4, "in")));
        REQUIRE(editor.add_cable(cable_of(4, "out", 3, "right")));
        REQUIRE(editor.flush(*engine));
      }
      if (b == 64) {
        REQUIRE(editor.set_cable_amount(0, 1.0));
        REQUIRE(editor.delete_module(4));
        REQUIRE(editor.flush(*engine));
      }
      run_blocks(*engine, 1, 16, out);
      editor.idle(*engine);
    }
    std::string bytes(reinterpret_cast<const char*>(out.l.data()),
                      out.l.size() * sizeof(float));
    bytes.append(reinterpret_cast<const char*>(out.r.data()), out.r.size() * sizeof(float));
    return voices_test::sha256_hex(bytes);
  };
  const std::string a = run_script();
  const std::string b = run_script();
  const std::string c = run_script();
  MESSAGE("live edit SHA-256 " << a);
  CHECK(a == b);
  CHECK(a == c);
}

TEST_CASE("live edit: Note In outlets refresh in the first block after a graph swap") {
  const pmo::Patch p = Build(16, false)
                           .set("polyphony", 4)
                           .set("seed", 3)
                           .mod(1, "note_in")
                           .mod(2, "t13_gain", {{"gain", 1.0}})
                           .mod(3, "audio_out")
                           .cable(1, "gate", 2, "in")
                           .cable(2, "out", 3, "left")
                           .cable(2, "out", 3, "right")
                           .patch();
  auto note = [](pmo::Event& e) {
    e.kind = pmo::Event::NoteOn;
    e.frame = 0;
    e.port = 0;
    e.channel = 0;
    e.key = 60;
    e.velocity = 0.8f;
    e.note_id = 1;
  };
  Render reference;
  {
    pmo::CompileResult c = pmo::compile(p, pmo::Registry::global(), 48000.0);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    pmo::Engine engine(std::move(c.schedule));
    run_blocks(engine, 64, 16, reference, [&](int b, std::vector<pmo::Event>& ev) {
      if (b == 0) {
        ev.emplace_back();
        note(ev.back());
      }
    });
  }
  pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render swapped;
  run_blocks(*engine, 16, 16, swapped, [&](int b, std::vector<pmo::Event>& ev) {
    if (b == 0) {
      ev.emplace_back();
      note(ev.back());
    }
  });
  REQUIRE(editor.add_module(module_of(9, "t13_gain")));
  REQUIRE(editor.flush(*engine));
  run_blocks(*engine, 2, 16, swapped);
  for (size_t i = 17 * 16; i < 18 * 16; ++i) {
    CAPTURE(i);
    REQUIRE(swapped.l[i] == reference.l[i]);
    REQUIRE(swapped.r[i] == reference.r[i]);
  }
  run_blocks(*engine, 46, 16, swapped);
  editor.idle(*engine);
  CHECK(all_equal(swapped.l, reference.l));
  CHECK(all_equal(swapped.r, reference.r));
  CHECK(std::any_of(swapped.l.begin(), swapped.l.end(), [](float v) { return v > 0.0f; }));
}

TEST_CASE("live edit: voice-mode settings keep held notes sounding without NOTE_END") {
  for (int kind = 0; kind < 4; ++kind) {
    CAPTURE(kind);
    const pmo::Patch base = Build(16, false)
                                .set("polyphony", 4)
                                .mod(1, "note_in")
                                .mod(2, "audio_out")
                                .cable(1, "gate", 2, "left")
                                .cable(1, "gate", 2, "right")
                                .patch();
    pmo::PatchEditor editor(base, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    NoteLog notes;
    engine->set_note_end_callback(&notes, capture_note_end);
    Render out;
    run_blocks(*engine, 16, 16, out, [](int b, std::vector<pmo::Event>& ev) {
      if (b != 0) return;
      pmo::Event on;
      on.kind = pmo::Event::NoteOn;
      on.frame = 0;
      on.port = 0;
      on.channel = 0;
      on.key = 60;
      on.velocity = 0.8f;
      on.note_id = 1;
      ev.push_back(on);
    });
    REQUIRE(out.l.back() == 1.0f);
    pmo::PatchSettings settings = editor.patch().settings;
    if (kind == 0) settings.mono = true;
    else if (kind == 1) settings.legato = true;
    else if (kind == 2) settings.glide_time = 0.05;
    else settings.note_priority = pmo::NotePriority::Low;
    REQUIRE(editor.set_settings(settings));
    REQUIRE(editor.flush(*engine));
    Render after;
    run_blocks(*engine, 16, 16, after);
    CHECK(notes.ends.empty());
    for (size_t i = 0; i < after.l.size(); ++i) {
      CAPTURE(i);
      REQUIRE(after.l[i] == 1.0f);
      REQUIRE(after.r[i] == 1.0f);
    }
    Render tail;
    run_blocks(*engine, 200, 16, tail, [](int b, std::vector<pmo::Event>& ev) {
      if (b != 0) return;
      pmo::Event off;
      off.kind = pmo::Event::NoteOff;
      off.frame = 0;
      off.port = 0;
      off.channel = 0;
      off.key = 60;
      off.release_velocity = 0.5f;
      off.note_id = 1;
      ev.push_back(off);
    });
    REQUIRE(notes.ends.size() == 1);
    CHECK(notes.ends[0].key == 60);
    CHECK(tail.l.back() == 0.0f);
    editor.idle(*engine);
  }
}

TEST_CASE("live edit: a Polyphony change ends every held Voice with NOTE_END and click correction") {
  const pmo::Patch base = Build(16, false)
                              .set("polyphony", 4)
                              .mod(1, "note_in")
                              .mod(2, "audio_out")
                              .cable(1, "gate", 2, "left")
                              .cable(1, "gate", 2, "right")
                              .patch();
  pmo::PatchEditor editor(base, pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  NoteLog notes;
  engine->set_note_end_callback(&notes, capture_note_end);
  Render out;
  run_blocks(*engine, 16, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    for (int key : {60, 64, 67}) {
      pmo::Event on;
      on.kind = pmo::Event::NoteOn;
      on.frame = 0;
      on.port = 0;
      on.channel = 0;
      on.key = key;
      on.velocity = 0.8f;
      on.note_id = key;
      ev.push_back(on);
    }
  });
  REQUIRE(out.l.back() == 3.0f);
  pmo::PatchSettings settings = editor.patch().settings;
  settings.polyphony = 2;
  REQUIRE(editor.set_settings(settings));
  REQUIRE(editor.flush(*engine));
  Render after;
  run_blocks(*engine, 128, 16, after);
  REQUIRE(notes.ends.size() == 3);
  std::vector<int> keys;
  for (const pmo::NoteEnd& e : notes.ends) keys.push_back(e.key);
  std::sort(keys.begin(), keys.end());
  CHECK(keys == std::vector<int>{60, 64, 67});
  CHECK(std::abs(double(after.l.back())) < 1e-6);
  float max_step = 0.0f;
  float prev = out.l.back();
  for (float v : after.l) {
    max_step = std::max(max_step, std::abs(v - prev));
    prev = v;
  }
  CAPTURE(max_step);
  CHECK(max_step <= 0.2f);
  editor.idle(*engine);
}

TEST_CASE("live edit: voice-mode switches match playing held keys in the target mode") {
  struct Mode {
    const char* name;
    bool mono;
    bool legato;
  };
  const Mode modes[] = {{"poly", false, false}, {"mono", true, false}, {"legato", true, true}};
  const pmo::NotePriority priorities[] = {pmo::NotePriority::Last, pmo::NotePriority::Low,
                                          pmo::NotePriority::High};
  const char* priority_names[] = {"last", "low", "high"};
  const int held_keys[] = {60, 64, 67};
  auto note_event = [](pmo::Event::Kind kind, int key) {
    pmo::Event e;
    e.kind = kind;
    e.frame = 0;
    e.port = 0;
    e.channel = 0;
    e.key = key;
    e.note_id = key;
    e.velocity = 0.8f;
    e.release_velocity = 0.5f;
    return e;
  };
  auto play_event = [&](pmo::Engine& engine, const pmo::Event& event) {
    Render out;
    run_blocks(engine, 200, 16, out, [&](int b, std::vector<pmo::Event>& ev) {
      if (b == 0) ev.push_back(event);
    });
    return out.l.back();
  };
  auto settle = [&](pmo::Engine& engine) {
    Render out;
    run_blocks(engine, 200, 16, out);
    return out.l.back();
  };
  auto target_winner = [&](pmo::NotePriority priority) {
    return priority == pmo::NotePriority::Low ? 60 : 67;
  };
  for (int source_mode = 0; source_mode < 3; ++source_mode) {
    for (int source_priority = 0; source_priority < 3; ++source_priority) {
      for (int target_mode = 0; target_mode < 3; ++target_mode) {
        for (int target_priority = 0; target_priority < 3; ++target_priority) {
          CAPTURE(source_mode);
          CAPTURE(source_priority);
          CAPTURE(target_mode);
          CAPTURE(target_priority);
          Build base(16, false);
          base.set("polyphony", 4)
              .set("mono", modes[source_mode].mono)
              .set("legato", modes[source_mode].legato)
              .set("note_priority", priority_names[source_priority])
              .mod(1, "note_in")
              .mod(2, "t13_gain", {{"gain", 0.0}})
              .mod(3, "audio_out")
              .cable(1, "gate", 2, "in")
              .mod_cable(1, "pitch", 2, "gain", 1.0)
              .cable(2, "out", 3, "left");
          pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
          auto engine = engine_from_editor(editor);
          NoteLog notes;
          engine->set_note_end_callback(&notes, capture_note_end);
          for (int key : held_keys) play_event(*engine, note_event(pmo::Event::NoteOn, key));
          const size_t ends_before_switch = notes.ends.size();
          CHECK(ends_before_switch == 0);
          const float source_sounding = settle(*engine);
          const float expected_source =
              source_mode == 0 ? 191.0f : float(target_winner(priorities[source_priority]));
          CHECK(std::abs(source_sounding - expected_source) < 0.01f);
          pmo::PatchSettings settings = editor.patch().settings;
          settings.mono = modes[target_mode].mono;
          settings.legato = modes[target_mode].legato;
          settings.note_priority = priorities[target_priority];
          REQUIRE(editor.set_settings(settings));
          REQUIRE(editor.flush(*engine));
          const float after_switch = settle(*engine);
          const float expected_after_switch =
              target_mode == 0 ? 191.0f : float(target_winner(priorities[target_priority]));
          CHECK(std::abs(after_switch - expected_after_switch) < 0.01f);
          CHECK(notes.ends.size() == ends_before_switch);
          std::array<bool, 128> active{};
          for (int key : held_keys) active[uint8_t(key)] = true;
          for (int key : {67, 64, 60}) {
            active[uint8_t(key)] = false;
            float expected = 0.0f;
            if (target_mode == 0) {
              for (int k : held_keys)
                if (active[uint8_t(k)]) expected += float(k);
            } else {
              int winner = 0;
              for (int k : held_keys) {
                if (!active[uint8_t(k)]) continue;
                if (winner == 0 ||
                    (target_priority == 1 ? k < winner : k > winner))
                  winner = k;
              }
              expected = float(winner);
            }
            const float sounding = play_event(*engine, note_event(pmo::Event::NoteOff, key));
            CHECK(std::abs(sounding - expected) < 0.01f);
          }
          CHECK(notes.ends.size() == 3);
          const float new_note = play_event(*engine, note_event(pmo::Event::NoteOn, 62));
          CHECK(std::abs(new_note - 62.0f) < 0.01f);
          const float after_new = play_event(*engine, note_event(pmo::Event::NoteOff, 62));
          CHECK(std::abs(after_new) < 0.01f);
          CHECK(notes.ends.size() == 4);
          std::vector<int> end_keys;
          for (const pmo::NoteEnd& e : notes.ends) end_keys.push_back(e.key);
          std::sort(end_keys.begin(), end_keys.end());
          CHECK(end_keys == std::vector<int>{60, 62, 64, 67});
        }
      }
    }
  }
}

TEST_CASE("live edit: a Polyphony change stamps NOTE_END with the swap frame") {
  const pmo::Patch base = Build(16, false)
                              .set("polyphony", 4)
                              .mod(1, "note_in")
                              .mod(2, "audio_out")
                              .cable(1, "gate", 2, "left")
                              .cable(1, "gate", 2, "right")
                              .patch();
  pmo::PatchEditor editor(base, pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  NoteLog notes;
  engine->set_note_end_callback(&notes, capture_note_end);
  std::vector<float> in_l(4, 0.0f), in_r(4, 0.0f), out_l(4, 0.0f), out_r(4, 0.0f);
  const float* in[2] = {in_l.data(), in_r.data()};
  float* out[2] = {out_l.data(), out_r.data()};
  pmo::Transport transport{};
  pmo::Event on;
  on.kind = pmo::Event::NoteOn;
  on.frame = 0;
  on.port = 0;
  on.channel = 0;
  on.key = 60;
  on.note_id = 1;
  on.velocity = 0.8f;
  engine->process(in, out, 4, transport, std::span<const pmo::Event>(&on, 1));
  pmo::PatchSettings settings = editor.patch().settings;
  settings.polyphony = 2;
  REQUIRE(editor.set_settings(settings));
  REQUIRE(editor.flush(*engine));
  std::vector<float> in2_l(20, 0.0f), in2_r(20, 0.0f), out2_l(20, 0.0f), out2_r(20, 0.0f);
  const float* in2[2] = {in2_l.data(), in2_r.data()};
  float* out2[2] = {out2_l.data(), out2_r.data()};
  engine->process(in2, out2, 20, transport, {});
  REQUIRE(notes.ends.size() == 1);
  CHECK(notes.ends[0].key == 60);
  CHECK(notes.ends[0].frame == 12);
  editor.idle(*engine);
}

TEST_CASE("live edit: sustained keys survive mode switches and end on pedal release") {
  struct Mode {
    const char* name;
    bool mono;
    bool legato;
  };
  const Mode modes[] = {{"poly", false, false}, {"mono", true, false}, {"legato", true, true}};
  const pmo::NotePriority priorities[] = {pmo::NotePriority::Last, pmo::NotePriority::Low,
                                          pmo::NotePriority::High};
  const char* priority_names[] = {"last", "low", "high"};
  const int keys[] = {60, 64, 67};
  auto note_event = [](pmo::Event::Kind kind, int key) {
    pmo::Event e;
    e.kind = kind;
    e.frame = 0;
    e.port = 0;
    e.channel = 0;
    e.key = key;
    e.note_id = key;
    e.velocity = 0.8f;
    e.release_velocity = 0.5f;
    return e;
  };
  auto pedal_event = [](bool on) {
    pmo::Event e;
    e.kind = pmo::Event::Sustain;
    e.frame = 0;
    e.port = 0;
    e.channel = 0;
    e.value = on ? 1.0f : 0.0f;
    return e;
  };
  auto run_event = [](pmo::Engine& engine, const pmo::Event& event, int frames = 16) {
    std::vector<float> in_l(size_t(frames), 0.0f), in_r(size_t(frames), 0.0f);
    std::vector<float> out_l(size_t(frames), 0.0f), out_r(size_t(frames), 0.0f);
    const float* in[2] = {in_l.data(), in_r.data()};
    float* out[2] = {out_l.data(), out_r.data()};
    pmo::Transport transport{};
    engine.process(in, out, frames, transport, std::span<const pmo::Event>(&event, 1));
  };
  auto run_silence = [](pmo::Engine& engine, int frames) {
    std::vector<float> in_l(size_t(frames), 0.0f), in_r(size_t(frames), 0.0f);
    std::vector<float> out_l(size_t(frames), 0.0f), out_r(size_t(frames), 0.0f);
    const float* in[2] = {in_l.data(), in_r.data()};
    float* out[2] = {out_l.data(), out_r.data()};
    pmo::Transport transport{};
    engine.process(in, out, frames, transport, {});
  };
  for (int scenario = 0; scenario < 2; ++scenario) {
    for (int source_mode = 0; source_mode < 3; ++source_mode) {
      for (int source_priority = 0; source_priority < 3; ++source_priority) {
        for (int target_mode = 0; target_mode < 3; ++target_mode) {
          for (int target_priority = 0; target_priority < 3; ++target_priority) {
            CAPTURE(scenario);
            CAPTURE(source_mode);
            CAPTURE(source_priority);
            CAPTURE(target_mode);
            CAPTURE(target_priority);
            Build base(16, false);
            base.set("polyphony", 4)
                .set("mono", modes[source_mode].mono)
                .set("legato", modes[source_mode].legato)
                .set("note_priority", priority_names[source_priority])
                .mod(1, "note_in")
                .mod(2, "audio_out")
                .cable(1, "gate", 2, "left");
            pmo::Patch initial = base.patch();
            pmo::PatchEditor editor(initial, pmo::Registry::global(), 48000.0);
            pmo::CompileResult compiled = editor.build();
            REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
            pmo::CompiledSchedule::Impl* impl = &compiled.schedule->impl();
            auto engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
            NoteLog notes;
            engine->set_note_end_callback(&notes, capture_note_end);
            RefModel model;
            model.reset_all(initial.settings);
            const std::vector<std::tuple<int, int, int>> expected_empty;
            for (int key : keys) {
              run_event(*engine, note_event(pmo::Event::NoteOn, key));
              model.apply_note_on(0, 0, key, key, 0.8f, 0.0f);
              CHECK(actual_gated_voices(*impl) == model.gated_voices());
            }
            run_event(*engine, pedal_event(true));
            model.apply_sustain(0, true);
            for (int key : keys) {
              if (scenario == 1 && key == 60) continue;
              run_event(*engine, note_event(pmo::Event::NoteOff, key));
              model.apply_note_off(0, 0, key, key, 0.5f);
              CHECK(actual_gated_voices(*impl) == model.gated_voices());
            }
            const auto before_switch = actual_gated_voices(*impl);
            CHECK(before_switch == model.gated_voices());
            CHECK_FALSE(before_switch.empty());
            pmo::PatchSettings settings = editor.patch().settings;
            settings.mono = modes[target_mode].mono;
            settings.legato = modes[target_mode].legato;
            settings.note_priority = priorities[target_priority];
            REQUIRE(editor.set_settings(settings));
            REQUIRE(editor.flush(*engine));
            run_silence(*engine, 64);
            model.apply_settings(settings);
            while (engine->poll_replaced()) {
            }
            const auto after_switch = actual_gated_voices(*impl);
            CHECK(after_switch == model.gated_voices());
            if (target_mode != 0)
              CHECK(after_switch.size() == 1);
            else
              CHECK(after_switch.size() == 3);
            CHECK_FALSE(after_switch.empty());
            run_event(*engine, pedal_event(false));
            model.apply_sustain(0, false);
            const auto after_pedal_up = actual_gated_voices(*impl);
            CHECK(after_pedal_up == model.gated_voices());
            if (scenario == 0) CHECK(after_pedal_up.empty());
            else CHECK_FALSE(after_pedal_up.empty());
            if (scenario == 1) {
              run_event(*engine, note_event(pmo::Event::NoteOff, 60));
              model.apply_note_off(0, 0, 60, 60, 0.5f);
              CHECK(actual_gated_voices(*impl) == model.gated_voices());
              CHECK(actual_gated_voices(*impl).empty());
            }
            run_silence(*engine, 4000);
            REQUIRE(notes.ends.size() == 3);
            std::vector<int> end_keys;
            for (const pmo::NoteEnd& e : notes.ends) end_keys.push_back(e.key);
            std::sort(end_keys.begin(), end_keys.end());
            CHECK(end_keys == std::vector<int>{60, 64, 67});
          }
        }
      }
    }
  }
}

TEST_CASE("live edit: more than 256 held keys stay trackable and safe") {
  Build base(16, false);
  base.set("polyphony", 4)
      .set("mono", false)
      .set("legato", false)
      .set("note_priority", "last")
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "gate", 2, "left");
  pmo::Patch initial = base.patch();
  pmo::PatchEditor editor(initial, pmo::Registry::global(), 48000.0);
  pmo::CompileResult compiled = editor.build();
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::CompiledSchedule::Impl* impl = &compiled.schedule->impl();
  auto engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
  auto send = [&](std::vector<pmo::Event> events) {
    std::vector<float> in_l(16, 0.0f), in_r(16, 0.0f), out_l(16, 0.0f), out_r(16, 0.0f);
    const float* in[2] = {in_l.data(), in_r.data()};
    float* out[2] = {out_l.data(), out_r.data()};
    pmo::Transport transport{};
    engine->process(in, out, 16, transport, events);
  };
  auto note = [](pmo::Event::Kind kind, int channel, int key) {
    pmo::Event e;
    e.kind = kind;
    e.frame = 0;
    e.port = 0;
    e.channel = channel;
    e.key = key;
    e.note_id = -1;
    e.velocity = 0.7f;
    e.release_velocity = 0.5f;
    return e;
  };
  for (int i = 0; i < 256; ++i) {
    const int channel = i / 64;
    const int key = 60 + i % 64;
    send({note(pmo::Event::NoteOn, channel, key)});
  }
  for (int i = 0; i < 44; ++i) send({note(pmo::Event::NoteOn, 4, i)});
  CHECK(actual_gated_voices(*impl) == std::vector<std::tuple<int, int, int>>{{0, 4, 40}, {0, 4, 41}, {0, 4, 42}, {0, 4, 43}});
  pmo::PatchSettings settings = editor.patch().settings;
  settings.mono = true;
  settings.legato = false;
  settings.note_priority = pmo::NotePriority::Low;
  REQUIRE(editor.set_settings(settings));
  REQUIRE(editor.flush(*engine));
  std::vector<float> in_l(64, 0.0f), in_r(64, 0.0f), out_l(64, 0.0f), out_r(64, 0.0f);
  const float* in[2] = {in_l.data(), in_r.data()};
  float* out[2] = {out_l.data(), out_r.data()};
  pmo::Transport transport{};
  engine->process(in, out, 64, transport, {});
  while (engine->poll_replaced()) {
  }
  const auto gated = actual_gated_voices(*impl);
  REQUIRE(gated.size() == 1);
  CHECK(gated[0] == std::make_tuple(0, 4, 40));
  for (int i = 0; i < 256; ++i) {
    const int channel = i / 64;
    const int key = 60 + i % 64;
    send({note(pmo::Event::NoteOff, channel, key)});
  }
  for (int i = 0; i < 44; ++i) send({note(pmo::Event::NoteOff, 4, i)});
  std::vector<float> tail_l(4000, 0.0f), tail_r(4000, 0.0f), tail_out_l(4000, 0.0f), tail_out_r(4000, 0.0f);
  const float* tail_in[2] = {tail_l.data(), tail_r.data()};
  float* tail_out[2] = {tail_out_l.data(), tail_out_r.data()};
  engine->process(tail_in, tail_out, 4000, transport, {});
  CHECK(actual_gated_voices(*impl).empty());
  for (const pmo::Voice& v : impl->voices) CHECK_FALSE((v.in_use && v.gated));
}

TEST_CASE("live edit: a legato switch keeps the surviving oscillator without a retrigger") {
  Build base(16, false);
  base.set("polyphony", 4)
      .set("mono", false)
      .set("legato", false)
      .set("note_priority", "last")
      .mod(1, "note_in")
      .mod(2, "analog_osc", {{"shape", 0.35}, {"unison", 1.0}})
      .mod(3, "audio_out")
      .cable(1, "pitch", 2, "pitch")
      .cable(2, "out", 3, "left")
      .cable(2, "out", 3, "right");
  const pmo::Patch patch = base.patch();
  pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
  auto switched = engine_from_editor(editor);
  pmo::CompileResult reference_compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(reference_compiled.schedule != nullptr, reference_compiled.error);
  pmo::Engine reference(std::move(reference_compiled.schedule));
  auto note_on = [](pmo::Event& e) {
    e.kind = pmo::Event::NoteOn;
    e.frame = 0;
    e.port = 0;
    e.channel = 0;
    e.key = 60;
    e.note_id = 1;
    e.velocity = 0.8f;
  };
  auto run = [&](pmo::Engine& engine, Render& out, int blocks, bool with_note) {
    pmo::Event on;
    note_on(on);
    run_blocks(engine, blocks, 16, out, [&](int b, std::vector<pmo::Event>& ev) {
      if (with_note && b == 0) ev.push_back(on);
    });
  };
  Render switched_before;
  Render reference_before;
  run(*switched, switched_before, 8, true);
  run(reference, reference_before, 8, true);
  REQUIRE(all_equal(switched_before.l, reference_before.l));
  pmo::PatchSettings settings = editor.patch().settings;
  settings.mono = true;
  settings.legato = true;
  settings.note_priority = pmo::NotePriority::Last;
  REQUIRE(editor.set_settings(settings));
  REQUIRE(editor.flush(*switched));
  Render switched_after;
  Render reference_after;
  run(*switched, switched_after, 64, false);
  run(reference, reference_after, 64, false);
  editor.idle(*switched);
  CHECK(all_equal(switched_after.l, reference_after.l));
  CHECK(all_equal(switched_after.r, reference_after.r));
  CHECK_FALSE(switched_after.l.empty());
  CHECK(std::any_of(switched_after.l.begin(), switched_after.l.end(),
                    [](float v) { return v != 0.0f; }));
}

TEST_CASE("live edit: a voice-mode switch corrects endings and gives a stolen winner its pitch and velocity") {
  {
    Build base(16, false);
    base.set("polyphony", 4)
        .mod(1, "note_in")
        .mod(2, "audio_out")
        .cable(1, "gate", 2, "left")
        .cable(1, "gate", 2, "right");
    pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    Render before;
    run_blocks(*engine, 1, 16, before, [](int b, std::vector<pmo::Event>& ev) {
      if (b != 0) return;
      for (int key : {60, 64, 67}) {
        pmo::Event e;
        e.kind = pmo::Event::NoteOn;
        e.frame = 0;
        e.port = 0;
        e.channel = 0;
        e.key = key;
        e.note_id = key;
        e.velocity = 0.8f;
        ev.push_back(e);
      }
    });
    Render settled;
    run_blocks(*engine, 32, 16, settled);
    REQUIRE(std::abs(double(settled.l.back()) - 3.0) < 1e-4);
    pmo::PatchSettings settings = editor.patch().settings;
    settings.mono = true;
    settings.legato = true;
    settings.note_priority = pmo::NotePriority::High;
    REQUIRE(editor.set_settings(settings));
    REQUIRE(editor.flush(*engine));
    Render after;
    run_blocks(*engine, 128, 16, after);
    editor.idle(*engine);
    REQUIRE(settled.l.back() == 3.0f);
    float max_step = 0.0f;
    float prev = settled.l.back();
    for (float v : after.l) {
      max_step = std::max(max_step, std::abs(v - prev));
      prev = v;
    }
    CAPTURE(max_step);
    CHECK(max_step <= 0.2f);
    CHECK(std::abs(double(after.l.back()) - 1.0) < 1e-4);
    CHECK(std::abs(double(after.r.back()) - 1.0) < 1e-4);
  }
  for (int target_legato = 0; target_legato < 2; ++target_legato) {
    CAPTURE(target_legato);
    Build base(16, false);
    base.set("polyphony", 2)
        .set("mono", false)
        .set("legato", false)
        .set("note_priority", "last")
        .mod(1, "note_in")
        .mod(2, "audio_out")
        .cable(1, "pitch", 2, "left")
        .cable(1, "velocity", 2, "right");
    pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
    pmo::CompileResult compiled = editor.build();
    REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
    pmo::CompiledSchedule::Impl* impl = &compiled.schedule->impl();
    auto engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
    auto send = [&](pmo::Event::Kind kind, int key, float velocity, float release) {
      pmo::Event e;
      e.kind = kind;
      e.frame = 0;
      e.port = 0;
      e.channel = 0;
      e.key = key;
      e.note_id = key;
      e.velocity = velocity;
      e.release_velocity = release;
      std::vector<float> in_l(16, 0.0f), in_r(16, 0.0f), out_l(16, 0.0f), out_r(16, 0.0f);
      const float* in[2] = {in_l.data(), in_r.data()};
      float* out[2] = {out_l.data(), out_r.data()};
      pmo::Transport transport{};
      engine->process(in, out, 16, transport, std::span<const pmo::Event>(&e, 1));
    };
    send(pmo::Event::NoteOn, 60, 0.2f, 0.0f);
    send(pmo::Event::NoteOn, 64, 0.4f, 0.0f);
    send(pmo::Event::NoteOn, 67, 0.8f, 0.0f);
    const auto before = actual_gated_voices(*impl);
    REQUIRE(before.size() == 2);
    REQUIRE(std::find(before.begin(), before.end(), std::make_tuple(0, 0, 60)) == before.end());
    pmo::PatchSettings settings = editor.patch().settings;
    settings.mono = true;
    settings.legato = target_legato != 0;
    settings.note_priority = pmo::NotePriority::Low;
    REQUIRE(editor.set_settings(settings));
    REQUIRE(editor.flush(*engine));
    Render after;
    run_blocks(*engine, 180, 16, after);
    editor.idle(*engine);
    const auto gated = actual_gated_voices(*impl);
    REQUIRE(gated.size() == 1);
    CHECK(gated[0] == std::make_tuple(0, 0, 64));
    REQUIRE(impl->voices.size() > 0);
    const pmo::Voice* winner = nullptr;
    for (const pmo::Voice& v : impl->voices)
      if (v.in_use && v.gated) winner = &v;
    REQUIRE(winner != nullptr);
    CHECK(winner->key == 64);
    CHECK(std::abs(double(winner->velocity) - 0.4) < 1e-5);
    CHECK(std::abs(double(after.l.back()) - 64.0) < 0.05);
    CHECK(std::abs(double(after.r.back()) - 0.4) < 0.01);
  }
}

TEST_CASE("live edit: 5000 random event and switch sequences match the reference without allocations") {
  constexpr int kBlock = 64;
  constexpr int kFlush = 3200;
  constexpr int kSequences = 5000;
  const int keys[] = {60, 62, 64, 65, 67, 72, 74, 76};
  struct FixedNoteLog {
    std::array<pmo::NoteEnd, 4096> ends{};
    std::size_t count = 0;
    bool overflow = false;
  };
  auto fixed_capture = [](void* context, const pmo::NoteEnd& note) {
    FixedNoteLog* log = static_cast<FixedNoteLog*>(context);
    if (log->count < log->ends.size())
      log->ends[log->count++] = note;
    else
      log->overflow = true;
  };
  struct Step {
    enum Kind { NoteOn, NoteOff, Choke, SustainOn, SustainOff, Switch, Polyphony };
    Kind kind = NoteOn;
    int channel = 0;
    int key = 60;
    int note_id = -1;
    float velocity = 0.8f;
    float release_velocity = 0.5f;
    float retune = 0.0f;
    pmo::PatchSettings settings;
    int frames = 32;
    int event_frame = 0;
    int pause_frames = 0;
  };
  struct Sequence {
    pmo::PatchSettings initial;
    std::vector<Step> steps;
  };
  auto priority_from = [](std::mt19937_64& rng) {
    const unsigned value = unsigned(rng() % 3u);
    return value == 0 ? pmo::NotePriority::Last
                      : value == 1 ? pmo::NotePriority::Low : pmo::NotePriority::High;
  };
  auto make_settings = [&](std::mt19937_64& rng) {
    pmo::PatchSettings s;
    s.block_size = kBlock;
    s.rate_class = pmo::RateClass::Normal;
    s.safety_limiter = false;
    s.polyphony = 1 + int(rng() % 4u);
    s.mono = (rng() % 2u) == 0u;
    s.legato = (rng() % 2u) == 0u;
    s.note_priority = priority_from(rng);
    return s;
  };
  auto make_sequence = [&](uint64_t seed) {
    std::mt19937_64 rng(seed);
    Sequence sequence;
    sequence.initial = make_settings(rng);
    pmo::PatchSettings current = sequence.initial;
    RefModel model;
    model.reset_all(current);
    int next_note_id = 1;
    const int count = 8 + int(rng() % 8u);
    auto make_event_step = [&](Step::Kind kind, int channel, int key, int note_id) {
      Step step;
      step.kind = kind;
      step.channel = channel;
      step.key = key;
      step.note_id = note_id;
      step.velocity = 0.2f + 0.7f * float(rng() % 1000u) / 999.0f;
      step.release_velocity = 0.2f + 0.6f * float(rng() % 1000u) / 999.0f;
      step.frames = 1 + int(rng() % 96u);
      step.event_frame = int(rng() % uint64_t(step.frames));
      return step;
    };
    for (int i = 0; i < count; ++i) {
      const unsigned pick = unsigned(rng() % 100u);
      Step step;
      if (pick < 30u) {
        int channel = int(rng() % 3u);
        int key = keys[rng() % 8u];
        for (int attempt = 0; attempt < 64 && model.find_entry(0, channel, key) >= 0; ++attempt) {
          channel = int(rng() % 3u);
          key = keys[rng() % 8u];
        }
        if (model.find_entry(0, channel, key) >= 0) {
          --i;
          continue;
        }
        const int note_id = (rng() % 2u) == 0u ? -1 : next_note_id++;
        step = make_event_step(Step::NoteOn, channel, key, note_id);
        model.apply_note_on(0, channel, key, note_id, step.velocity, 0.0f);
      } else if (pick < 55u) {
        int channel = int(rng() % 3u);
        int key = keys[rng() % 8u];
        int note_id = -1;
        if (!model.entries.empty() && (rng() % 100u) < 80u) {
          const RefEntry& e = model.entries[size_t(rng() % model.entries.size())];
          channel = e.channel;
          key = e.key;
          if ((rng() % 10u) == 0u) note_id = next_note_id++;
          else if (e.note_id != -1 && (rng() % 3u) != 0u) note_id = e.note_id;
        }
        step = make_event_step(Step::NoteOff, channel, key, note_id);
        model.apply_note_off(0, channel, key, note_id, step.release_velocity);
      } else if (pick < 60u) {
        int channel = int(rng() % 3u);
        int key = keys[rng() % 8u];
        int note_id = -1;
        if (!model.entries.empty()) {
          const RefEntry& e = model.entries[size_t(rng() % model.entries.size())];
          channel = e.channel;
          key = e.key;
          if ((rng() % 10u) == 0u) note_id = next_note_id++;
          else if (e.note_id != -1 && (rng() % 2u) == 0u) note_id = e.note_id;
        }
        step = make_event_step(Step::Choke, channel, key, note_id);
        model.apply_choke(0, channel, key, note_id);
      } else if (pick < 68u) {
        const int channel = int(rng() % 3u);
        step = make_event_step(Step::SustainOn, channel, 0, -1);
        model.apply_sustain(channel, true);
      } else if (pick < 76u) {
        const int channel = int(rng() % 3u);
        step = make_event_step(Step::SustainOff, channel, 0, -1);
        model.apply_sustain(channel, false);
      } else if (pick < 91u) {
        pmo::PatchSettings next = current;
        const unsigned what = unsigned(rng() % 3u);
        if (what == 0u) {
          next.mono = !current.mono;
        } else if (what == 1u) {
          next.legato = !current.legato;
        } else {
          pmo::NotePriority replacement = priority_from(rng);
          if (replacement == current.note_priority)
            replacement = replacement == pmo::NotePriority::Last ? pmo::NotePriority::Low
                                                                 : pmo::NotePriority::Last;
          next.note_priority = replacement;
        }
        step.kind = Step::Switch;
        step.settings = next;
        step.frames = 128 + int(rng() % 64u);
        step.pause_frames = 1 + int(rng() % (kBlock - 1));
        current = next;
        model.apply_settings(current);
      } else {
        pmo::PatchSettings next = current;
        int replacement = current.polyphony;
        while (replacement == current.polyphony) replacement = 1 + int(rng() % 4u);
        next.polyphony = replacement;
        step.kind = Step::Polyphony;
        step.settings = next;
        step.frames = 128 + int(rng() % 64u);
        step.pause_frames = 1 + int(rng() % (kBlock - 1));
        current = next;
        model.apply_settings(current);
      }
      sequence.steps.push_back(step);
    }
    return sequence;
  };
  auto describe_step = [&](const Step& step) {
    std::ostringstream out;
    const char* names[] = {"on", "off", "choke", "sustain_on", "sustain_off", "switch", "polyphony"};
    out << names[int(step.kind)] << " ch=" << step.channel << " key=" << step.key
        << " id=" << step.note_id;
    if (step.kind == Step::Switch || step.kind == Step::Polyphony)
      out << " poly=" << step.settings.polyphony << " mono=" << step.settings.mono
          << " legato=" << step.settings.legato
          << " prio=" << int(step.settings.note_priority) << " pause=" << step.pause_frames;
    else
      out << " f=" << step.frames << " at=" << step.event_frame;
    return out.str();
  };
  auto describe_gated = [](const std::vector<std::tuple<int, int, int>>& gated) {
    std::ostringstream out;
    out << "[";
    for (size_t i = 0; i < gated.size(); ++i) {
      if (i != 0) out << ",";
      out << std::get<1>(gated[i]) << "/" << std::get<2>(gated[i]);
    }
    out << "]";
    return out.str();
  };
  auto run_sequence = [&](const Sequence& sequence, std::string* failure) {
    auto fail = [&](const std::string& text) {
      if (failure != nullptr) *failure = text;
      return false;
    };
    Build base(kBlock, false);
    base.mod(1, "note_in").mod(2, "audio_out").cable(1, "gate", 2, "left");
    pmo::Patch patch = base.patch();
    patch.settings = sequence.initial;
    pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
    pmo::CompileResult compiled = editor.build();
    if (compiled.schedule == nullptr) return fail("initial compile: " + compiled.error);
    pmo::CompiledSchedule::Impl* impl = &compiled.schedule->impl();
    auto engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
    FixedNoteLog notes;
    engine->set_note_end_callback(&notes, fixed_capture);
    RefModel model;
    model.reset_all(sequence.initial);
    pmo::PatchSettings current_settings = sequence.initial;
    std::vector<std::tuple<int, int, int, int>> host_notes;
    std::array<float, 8192> in_l{};
    std::array<float, 8192> in_r{};
    std::array<float, 8192> out_l{};
    std::array<float, 8192> out_r{};
    const float* in[2] = {in_l.data(), in_r.data()};
    float* out[2] = {out_l.data(), out_r.data()};
    pmo::Transport transport{};
    auto call = [&](int frames, const pmo::Event* events, int event_count) {
      const long allocs = g_audio_allocs.load();
      const long frees = g_audio_frees.load();
      g_on_audio_thread = true;
      engine->process(in, out, frames, transport,
                      std::span<const pmo::Event>(events, size_t(event_count)));
      g_on_audio_thread = false;
      if (g_audio_allocs.load() != allocs || g_audio_frees.load() != frees)
        return fail("audio-thread allocation during process");
      return true;
    };
    auto has_ungated_voice = [&]() {
      for (const pmo::Voice& v : impl->voices)
        if (v.in_use && !v.gated) return true;
      return false;
    };
    auto flush_released = [&]() {
      if (!has_ungated_voice()) return true;
      if (!call(kFlush, nullptr, 0)) return false;
      while (engine->poll_replaced()) {
      }
      if (has_ungated_voice()) return fail("released Voice did not end after flush");
      return true;
    };
    auto check_gated = [&](const Step& step, size_t index) {
      const auto actual = actual_gated_voices(*impl);
      const auto expected = model.gated_voices();
      if (actual != expected)
        return fail("step " + std::to_string(index) + " " + describe_step(step) +
                    " gated actual=" + describe_gated(actual) +
                    " expected=" + describe_gated(expected));
      return true;
    };
    auto event_of = [&](const Step& step) {
      pmo::Event e;
      e.frame = step.event_frame;
      e.port = 0;
      e.channel = step.channel;
      e.key = step.key;
      e.note_id = step.note_id;
      e.velocity = step.velocity;
      e.release_velocity = step.release_velocity;
      e.retune = step.retune;
      if (step.kind == Step::NoteOn) e.kind = pmo::Event::NoteOn;
      else if (step.kind == Step::NoteOff) e.kind = pmo::Event::NoteOff;
      else if (step.kind == Step::Choke) e.kind = pmo::Event::NoteChoke;
      else {
        e.kind = pmo::Event::Sustain;
        e.value = step.kind == Step::SustainOn ? 1.0f : 0.0f;
      }
      return e;
    };
    for (size_t index = 0; index < sequence.steps.size(); ++index) {
      const Step& step = sequence.steps[index];
      if (step.kind == Step::Switch || step.kind == Step::Polyphony) {
        editor.set_settings(step.settings);
        pmo::CompileResult next = editor.build();
        if (next.schedule == nullptr) return fail("switch compile: " + next.error);
        pmo::CompiledSchedule::Impl* next_impl = &next.schedule->impl();
        const bool replace = step.settings.polyphony != current_settings.polyphony;
        if (!engine->post_schedule(std::move(next.schedule)))
          return fail("post_schedule rejected switch");
        if (step.pause_frames > 0 && !call(step.pause_frames, nullptr, 0)) return false;
        if (!call(step.frames, nullptr, 0)) return false;
        while (engine->poll_replaced()) {
        }
        if (replace) impl = next_impl;
        current_settings = step.settings;
        model.apply_settings(step.settings);
        if (!flush_released()) return false;
        if (!check_gated(step, index)) return false;
        continue;
      }
      pmo::Event event = event_of(step);
      if (!call(step.frames, &event, 1)) return false;
      if (step.kind == Step::NoteOn) {
        host_notes.emplace_back(0, step.channel, step.key, step.note_id);
        model.apply_note_on(0, step.channel, step.key, step.note_id, step.velocity, step.retune);
      } else if (step.kind == Step::NoteOff) {
        model.apply_note_off(0, step.channel, step.key, step.note_id, step.release_velocity);
      } else if (step.kind == Step::Choke) {
        model.apply_choke(0, step.channel, step.key, step.note_id);
      } else {
        model.apply_sustain(step.channel, step.kind == Step::SustainOn);
      }
      if (!flush_released()) return false;
      if (!check_gated(step, index)) return false;
    }
    std::vector<pmo::Event> cleanup;
    const std::vector<RefEntry> held_for_cleanup = model.entries;
    for (const RefEntry& e : held_for_cleanup) {
      pmo::Event event;
      event.kind = pmo::Event::NoteOff;
      event.frame = 0;
      event.port = 0;
      event.channel = e.channel;
      event.key = e.key;
      event.note_id = -1;
      event.release_velocity = 0.5f;
      cleanup.push_back(event);
      model.apply_note_off(0, e.channel, e.key, -1, 0.5f);
    }
    for (int channel = 0; channel < 16; ++channel) {
      if (!model.pedal[size_t(channel)]) continue;
      pmo::Event event;
      event.kind = pmo::Event::Sustain;
      event.frame = 0;
      event.port = 0;
      event.channel = channel;
      event.value = 0.0f;
      cleanup.push_back(event);
      model.apply_sustain(channel, false);
    }
    if (!cleanup.empty()) {
      if (!call(kFlush, cleanup.data(), int(cleanup.size()))) return false;
      while (engine->poll_replaced()) {
      }
    }
    if (!call(kFlush, nullptr, 0)) return false;
    while (engine->poll_replaced()) {
    }
    if (!actual_gated_voices(*impl).empty()) return fail("a Voice is still gated after cleanup");
    for (const pmo::Voice& v : impl->voices)
      if (v.in_use) return fail("a Voice is still active after cleanup");
    if (notes.overflow) return fail("NOTE_END log overflow");
    std::vector<std::tuple<int, int, int, int>> ends;
    ends.reserve(notes.count);
    for (size_t i = 0; i < notes.count; ++i)
      ends.emplace_back(notes.ends[i].port, notes.ends[i].channel, notes.ends[i].key,
                        notes.ends[i].note_id);
    std::sort(ends.begin(), ends.end());
    std::sort(host_notes.begin(), host_notes.end());
    if (ends != host_notes)
      return fail("NOTE_END count/content mismatch: notes=" + std::to_string(host_notes.size()) +
                  " ends=" + std::to_string(ends.size()));
    return true;
  };
  auto describe_sequence = [&](const Sequence& sequence) {
    std::ostringstream out;
    out << "initial poly=" << sequence.initial.polyphony << " mono=" << sequence.initial.mono
        << " legato=" << sequence.initial.legato
        << " prio=" << int(sequence.initial.note_priority) << " |";
    for (const Step& step : sequence.steps) out << " [" << describe_step(step) << "]";
    return out.str();
  };
  for (int index = 0; index < kSequences; ++index) {
    const uint64_t seed = 0x5EED0000ULL + uint64_t(index);
    Sequence sequence = make_sequence(seed);
    std::string failure;
    if (run_sequence(sequence, &failure)) continue;
    Sequence minimal = sequence;
    bool changed = true;
    while (changed) {
      changed = false;
      for (size_t i = 0; i < minimal.steps.size(); ++i) {
        Sequence candidate = minimal;
        candidate.steps.erase(candidate.steps.begin() + std::ptrdiff_t(i));
        std::string candidate_failure;
        if (run_sequence(candidate, &candidate_failure)) continue;
        minimal = std::move(candidate);
        failure = std::move(candidate_failure);
        changed = true;
        break;
      }
    }
    std::ostringstream message;
    message << "seed " << seed << " (0x" << std::hex << seed << std::dec << ") failure: "
            << failure << "\nshortest sequence (" << minimal.steps.size()
            << "): " << describe_sequence(minimal);
    FAIL_CHECK(message.str());
    return;
  }
  MESSAGE("random voice reference sequences checked: " << kSequences);
}

TEST_CASE("live edit: held notes follow strict CLAP note ids") {
  auto run_event = [](pmo::Engine& engine, const pmo::Event& event) {
    std::vector<float> in_l(16, 0.0f), in_r(16, 0.0f), out_l(16, 0.0f), out_r(16, 0.0f);
    const float* in[2] = {in_l.data(), in_r.data()};
    float* out[2] = {out_l.data(), out_r.data()};
    pmo::Transport transport{};
    engine.process(in, out, 16, transport, std::span<const pmo::Event>(&event, 1));
  };
  auto make_event = [](pmo::Event::Kind kind, int channel, int key, int note_id) {
    pmo::Event e;
    e.kind = kind;
    e.frame = 0;
    e.port = 0;
    e.channel = channel;
    e.key = key;
    e.note_id = note_id;
    e.velocity = 0.8f;
    e.release_velocity = 0.5f;
    return e;
  };
  for (int legato = 0; legato < 2; ++legato) {
    CAPTURE(legato);
    Build base(16, false);
    base.set("polyphony", 4)
        .set("mono", true)
        .set("legato", legato != 0)
        .set("note_priority", "last")
        .mod(1, "note_in")
        .mod(2, "audio_out")
        .cable(1, "gate", 2, "left");
    pmo::Patch patch = base.patch();
    pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
    pmo::CompileResult compiled = editor.build();
    REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
    pmo::CompiledSchedule::Impl* impl = &compiled.schedule->impl();
    auto engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
    NoteLog notes;
    engine->set_note_end_callback(&notes, capture_note_end);
    auto flush_silence = [&](int frames) {
      std::vector<float> in_l(size_t(frames), 0.0f), in_r(size_t(frames), 0.0f);
      std::vector<float> out_l(size_t(frames), 0.0f), out_r(size_t(frames), 0.0f);
      const float* in[2] = {in_l.data(), in_r.data()};
      float* out[2] = {out_l.data(), out_r.data()};
      pmo::Transport transport{};
      engine->process(in, out, frames, transport, {});
    };
    run_event(*engine, make_event(pmo::Event::NoteOn, 0, 60, 1));
    run_event(*engine, make_event(pmo::Event::NoteOn, 0, 60, 2));
    CHECK(actual_gated_voices(*impl) == std::vector<std::tuple<int, int, int>>{{0, 0, 60}});
    const size_t ends_before = notes.ends.size();
    run_event(*engine, make_event(pmo::Event::NoteOff, 0, 60, 1));
    CHECK(actual_gated_voices(*impl) == std::vector<std::tuple<int, int, int>>{{0, 0, 60}});
    REQUIRE(notes.ends.size() == ends_before + 1);
    CHECK(notes.ends.back().key == 60);
    CHECK(notes.ends.back().note_id == 1);
    run_event(*engine, make_event(pmo::Event::NoteOff, 0, 60, 2));
    CHECK(actual_gated_voices(*impl).empty());
    CHECK(notes.ends.size() == ends_before + 1);
    flush_silence(4000);
    REQUIRE(notes.ends.size() == 2);
    std::vector<std::pair<int, int>> ids;
    for (const pmo::NoteEnd& n : notes.ends) ids.emplace_back(n.key, n.note_id);
    std::sort(ids.begin(), ids.end());
    CHECK(ids == std::vector<std::pair<int, int>>{{60, 1}, {60, 2}});

    pmo::PatchEditor strict_editor(patch, pmo::Registry::global(), 48000.0);
    pmo::CompileResult strict_compiled = strict_editor.build();
    REQUIRE_MESSAGE(strict_compiled.schedule != nullptr, strict_compiled.error);
    pmo::CompiledSchedule::Impl* strict_impl = &strict_compiled.schedule->impl();
    auto strict_engine = std::make_unique<pmo::Engine>(std::move(strict_compiled.schedule));
    NoteLog strict_notes;
    strict_engine->set_note_end_callback(&strict_notes, capture_note_end);
    run_event(*strict_engine, make_event(pmo::Event::NoteOn, 0, 60, 1));
    run_event(*strict_engine, make_event(pmo::Event::NoteOff, 0, 60, 99));
    CHECK(actual_gated_voices(*strict_impl) == std::vector<std::tuple<int, int, int>>{{0, 0, 60}});
    CHECK(strict_notes.ends.empty());
    run_event(*strict_engine, make_event(pmo::Event::NoteChoke, 0, 60, 98));
    CHECK(actual_gated_voices(*strict_impl) == std::vector<std::tuple<int, int, int>>{{0, 0, 60}});
    CHECK(strict_notes.ends.empty());
    run_event(*strict_engine, make_event(pmo::Event::NoteOff, 0, 60, -1));
    CHECK(actual_gated_voices(*strict_impl).empty());
    {
      std::vector<float> in_l(4000, 0.0f), in_r(4000, 0.0f), out_l(4000, 0.0f), out_r(4000, 0.0f);
      const float* in[2] = {in_l.data(), in_r.data()};
      float* out[2] = {out_l.data(), out_r.data()};
      pmo::Transport transport{};
      strict_engine->process(in, out, 4000, transport, {});
    }
    CHECK(strict_notes.ends.size() == 1);
  }
}

TEST_CASE("live edit: a failed Voice start is reported to Notes") {
  Build base(16, false);
  base.set("polyphony", 1)
      .set("mono", true)
      .set("legato", false)
      .mod(1, "note_in")
      .mod(2, "voice_mix", {{"max_tail", 20.0}})
      .mod(3, "audio_out")
      .cable(1, "gate", 2, "left")
      .cable(2, "left", 3, "left");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  pmo::CompileResult compiled = editor.build();
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::CompiledSchedule::Impl* impl = &compiled.schedule->impl();
  auto engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
  NoteLog notes;
  engine->set_note_end_callback(&notes, capture_note_end);
  impl->polyphony = 0;
  impl->note_on(0, 0, 60, 1, 0.8f, 0.0f, 0);
  CHECK(impl->notes.active_count() == 0);
  REQUIRE(notes.ends.size() == 1);
  CHECK(notes.ends[0].key == 60);
  CHECK(notes.ends[0].note_id == 1);
  CHECK(actual_gated_voices(*impl).empty());
  for (const pmo::Voice& v : impl->voices) CHECK_FALSE(v.in_use);
}

TEST_CASE("live edit: output wiring edits crossfade without a click") {
  Build base(16, false);
  base.set("polyphony", 4)
      .mod(1, "t13_const", {{"value", 0.5}})
      .mod(2, "t13_const", {{"value", -0.5}})
      .mod(3, "audio_out")
      .cable(1, "out", 3, "left")
      .cable(1, "out", 3, "right");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render before;
  run_blocks(*engine, 32, 16, before);
  REQUIRE(before.l.back() == 0.5f);
  REQUIRE(editor.delete_cable(0));
  REQUIRE(editor.delete_cable(0));
  REQUIRE(editor.add_cable(cable_of(2, "out", 3, "left")));
  REQUIRE(editor.add_cable(cable_of(2, "out", 3, "right")));
  REQUIRE(editor.flush(*engine));
  Render after;
  run_blocks(*engine, 128, 16, after);
  editor.idle(*engine);
  CHECK(std::abs(double(after.l.back()) + 0.5) < 1e-4);
  float max_step = 0.0f;
  float prev = before.l.back();
  for (float v : after.l) {
    max_step = std::max(max_step, std::abs(v - prev));
    prev = v;
  }
  CAPTURE(max_step);
  CHECK(max_step <= 0.2f);
}

TEST_CASE("live edit: Feedback Cable continuity survives a graph swap") {
  const pmo::Patch base = Build(16, false)
                              .set("polyphony", 4)
                              .mod(1, "t13_const", {{"value", 0.5}})
                              .mod(2, "t13_simd_sum", {{"k", 0.5}})
                              .mod(3, "audio_out")
                              .mod(9, "t13_const", {{"value", 0.1}})
                              .mod(10, "t13_gain", {{"gain", 1.0}})
                              .cable(1, "out", 2, "a")
                              .cable(2, "out", 2, "b")
                              .cable(2, "out", 3, "left")
                              .cable(9, "out", 10, "in")
                              .cable(10, "out", 3, "right")
                              .patch();
  Render reference;
  {
    pmo::CompileResult c = pmo::compile(base, pmo::Registry::global(), 48000.0);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    pmo::Engine engine(std::move(c.schedule));
    run_blocks(engine, 256, 16, reference);
  }
  pmo::PatchEditor editor(base, pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render out;
  run_blocks(*engine, 64, 16, out);
  REQUIRE(editor.set_parameter(9, "value", 0.25));
  REQUIRE(editor.flush(*engine));
  run_blocks(*engine, 1, 16, out);
  editor.idle(*engine);
  run_blocks(*engine, 191, 16, out);
  CHECK(all_equal(out.l, reference.l));
  CHECK_FALSE(all_equal(out.r, reference.r));
}

TEST_CASE("live edit: live edits are deterministic across host buffer patterns") {
  auto run = [&](const std::string& pattern) {
    const pmo::Patch base = Build(16, false)
                                .set("seed", 11)
                                .mod(1, "t13_noise", {{"level", 0.4}})
                                .mod(2, "t13_gain", {{"gain", 0.5}})
                                .mod(3, "audio_out")
                                .cable(1, "out", 2, "in")
                                .cable(2, "out", 3, "left")
                                .cable(2, "out", 3, "right")
                                .patch();
    pmo::PatchEditor editor(base, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    constexpr int kBlocks = 160;
    constexpr int kFrames = kBlocks * 16;
    std::vector<float> in_l(size_t(kFrames), 0.0f), in_r(size_t(kFrames), 0.0f);
    std::vector<float> out_l(size_t(kFrames), 0.0f), out_r(size_t(kFrames), 0.0f);
    std::mt19937 rng(456);
    auto next_size = [&]() {
      if (pattern == "random") return 1 + int(rng() % 97u);
      return std::stoi(pattern);
    };
    const int edit_frames[] = {32 * 16, 64 * 16, 96 * 16};
    int edit_index = 0;
    int at = 0;
    while (at < kFrames) {
      if (edit_index < 3 && at == edit_frames[edit_index]) {
        if (edit_index == 0) {
          REQUIRE(editor.set_parameter(2, "gain", 0.75));
        } else if (edit_index == 1) {
          REQUIRE(editor.add_module(module_of(4, "t13_onepole")));
          REQUIRE(editor.add_cable(cable_of(1, "out", 4, "in")));
          REQUIRE(editor.add_cable(cable_of(4, "out", 3, "right")));
        } else {
          REQUIRE(editor.delete_module(4));
        }
        REQUIRE(editor.flush(*engine));
        ++edit_index;
      }
      const int next_edit = edit_index < 3 ? edit_frames[edit_index] : kFrames;
      const int n = std::min({next_size(), kFrames - at, next_edit - at});
      const float* in[2] = {in_l.data() + at, in_r.data() + at};
      float* to[2] = {out_l.data() + at, out_r.data() + at};
      pmo::Transport transport{};
      engine->process(in, to, n, transport, {});
      at += n;
      editor.idle(*engine);
    }
    std::string bytes(reinterpret_cast<const char*>(out_l.data()),
                      out_l.size() * sizeof(float));
    bytes.append(reinterpret_cast<const char*>(out_r.data()), out_r.size() * sizeof(float));
    return voices_test::sha256_hex(bytes);
  };
  const std::string a = run("1");
  const std::string b = run("37");
  const std::string c = run("512");
  const std::string d = run("random");
  MESSAGE("host pattern SHA-256 " << a);
  CHECK(a == b);
  CHECK(a == c);
  CHECK(a == d);
}

TEST_CASE("live edit: PatchEditor reports block-size and sample-rate changes that need a restart") {
  for (int kind = 0; kind < 2; ++kind) {
    CAPTURE(kind);
    const pmo::Patch base = Build(16, false)
                                .mod(1, "t13_probe", {{"value", 0.25}})
                                .mod(2, "audio_out")
                                .cable(1, "value", 2, "left")
                                .patch();
    pmo::PatchEditor editor(base, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    Render warm;
    run_blocks(*engine, 4, 16, warm);
    pmo::PatchSettings settings = editor.patch().settings;
    if (kind == 0) settings.block_size = 32;
    else settings.rate_class = pmo::RateClass::High;
    REQUIRE(editor.set_settings(settings));
    CHECK_FALSE(editor.flush(*engine));
    CHECK(editor.dirty());
    CHECK_FALSE(editor.error().empty());
    CHECK(pmo::CompiledSchedule::live_count() == 1);
    Render still;
    run_blocks(*engine, 4, 16, still);
    CHECK(still.l.back() == warm.l.back());
    settings = editor.patch().settings;
    settings.block_size = base.settings.block_size;
    settings.rate_class = base.settings.rate_class;
    REQUIRE(editor.set_settings(settings));
    REQUIRE(editor.flush(*engine));
    CHECK_FALSE(editor.dirty());
    Render swapped;
    run_blocks(*engine, 1, 16, swapped);
    editor.idle(*engine);
    CHECK(pmo::CompiledSchedule::live_count() == 1);
  }
}

TEST_CASE("live edit: evidence renders an added filter mid-note and a deleted branch") {
  const std::string dir = PMO_EVIDENCE_DIR;
  {
    Build b(16, false);
    b.set("polyphony", 4)
        .set("seed", 3)
        .mod(1, "note_in")
        .mod(2, "analog_osc", {{"shape", 0.35}, {"unison", 1.0}})
        .mod(3, "audio_out")
        .cable(1, "pitch", 2, "pitch")
        .cable(2, "out", 3, "left")
        .cable(2, "out", 3, "right");
    const pmo::Patch p = b.patch();
    pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    Render out;
    for (int block = 0; block < 1500; ++block) {
      std::vector<pmo::Event> ev;
      if (block == 0) {
        pmo::Event e;
        e.kind = pmo::Event::NoteOn;
        e.frame = 0;
        e.port = 0;
        e.channel = 0;
        e.key = 60;
        e.velocity = 0.8f;
        e.note_id = 1;
        ev.push_back(e);
      }
      if (block == 120) {
        REQUIRE(editor.add_module(module_of(4, "filter")));
        REQUIRE(editor.add_cable(cable_of(2, "out", 4, "in")));
        REQUIRE(editor.delete_cable(2));
        REQUIRE(editor.delete_cable(1));
        REQUIRE(editor.add_cable(cable_of(4, "out", 3, "left")));
        REQUIRE(editor.add_cable(cable_of(4, "out", 3, "right")));
        REQUIRE(editor.flush(*engine));
      }
      if (block == 600) {
        pmo::Event e;
        e.kind = pmo::Event::NoteOff;
        e.frame = 0;
        e.port = 0;
        e.channel = 0;
        e.key = 60;
        e.release_velocity = 0.5f;
        e.note_id = 1;
        ev.push_back(e);
      }
      if (block == 0 || block == 600) {
        std::vector<float> zeros(16, 0.0f), bl(16), br(16);
        const float* in[2] = {zeros.data(), zeros.data()};
        float* to[2] = {bl.data(), br.data()};
        pmo::Transport tr{};
        engine->process(in, to, 16, tr, ev);
        out.l.insert(out.l.end(), bl.begin(), bl.end());
        out.r.insert(out.r.end(), br.begin(), br.end());
      } else {
        run_blocks(*engine, 1, 16, out);
      }
      editor.idle(*engine);
    }
    write_wav_and_png(dir, "add_filter", out);
  }
  {
    Build b(16, false);
    b.set("polyphony", 4)
        .set("seed", 3)
        .mod(1, "note_in")
        .mod(2, "t37_osc", {{"level", 0.5}})
        .mod(3, "t13_sine", {{"note", 69.0}, {"amp", 0.25}})
        .mod(4, "audio_out")
        .cable(1, "pitch", 2, "pitch")
        .cable(2, "out", 4, "left")
        .cable(3, "out", 4, "right");
    const pmo::Patch p = b.patch();
    pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
    auto engine = engine_from_editor(editor);
    Render out;
    for (int block = 0; block < 1500; ++block) {
      std::vector<pmo::Event> ev;
      if (block == 0) {
        pmo::Event e;
        e.kind = pmo::Event::NoteOn;
        e.frame = 0;
        e.port = 0;
        e.channel = 0;
        e.key = 60;
        e.velocity = 0.8f;
        e.note_id = 1;
        ev.push_back(e);
      }
      if (block == 300) {
        REQUIRE(editor.delete_module(3));
        REQUIRE(editor.flush(*engine));
      }
      if (block == 0) {
        std::vector<float> zeros(16, 0.0f), bl(16), br(16);
        const float* in[2] = {zeros.data(), zeros.data()};
        float* to[2] = {bl.data(), br.data()};
        pmo::Transport tr{};
        engine->process(in, to, 16, tr, ev);
        out.l.insert(out.l.end(), bl.begin(), bl.end());
        out.r.insert(out.r.end(), br.begin(), br.end());
      } else {
        run_blocks(*engine, 1, 16, out);
      }
      editor.idle(*engine);
    }
    write_wav_and_png(dir, "delete_branch", out);
  }
}

namespace {

pmo::Event note_event_of(pmo::Event::Kind kind, int key, float value, int port = 0,
                         int channel = 0, int id = 1) {
  pmo::Event e;
  e.kind = kind;
  e.frame = 0;
  e.port = port;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  if (kind == pmo::Event::NoteOn) e.velocity = value;
  if (kind == pmo::Event::NoteOff) e.release_velocity = value;
  return e;
}

pmo::Event expression_event_of(int frame, int key, int which, float value) {
  pmo::Event e;
  e.kind = pmo::Event::NoteExpression;
  e.frame = frame;
  e.port = 0;
  e.channel = 0;
  e.key = key;
  e.note_id = -1;
  e.index = which;
  e.value = value;
  return e;
}

pmo::Event sustain_event_of(int port, int channel, bool on) {
  pmo::Event e;
  e.kind = pmo::Event::Sustain;
  e.frame = 0;
  e.port = port;
  e.channel = channel;
  e.value = on ? 1.0f : 0.0f;
  return e;
}

}

TEST_CASE("live edit: mono fallback restores Pressure and Slide for the whole block") {
  Build base(16, false);
  base.set("polyphony", 1)
      .set("mono", true)
      .set("legato", false)
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "pressure", 2, "left")
      .cable(1, "slide", 2, "right");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render out;
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(note_event_of(pmo::Event::NoteOn, 60, 0.8f, 0, 0, 1));
    ev.push_back(expression_event_of(0, 60, 2, 0.7f));
    ev.push_back(expression_event_of(0, 60, 3, 0.4f));
    ev.push_back(note_event_of(pmo::Event::NoteOn, 64, 0.8f, 0, 0, 2));
    ev.push_back(note_event_of(pmo::Event::NoteOff, 64, 0.5f, 0, 0, 2));
  });
  Render after;
  run_blocks(*engine, 1, 16, after);
  REQUIRE(after.l.size() == 16);
  for (size_t i = 0; i < 16; ++i) {
    CAPTURE(i);
    REQUIRE(after.l[i] == 0.7f);
    REQUIRE(after.r[i] == 0.4f);
  }
}

TEST_CASE("live edit: Sustain off releases Voices at its own event frame") {
  Build base(16, false);
  base.set("polyphony", 4)
      .set("mono", false)
      .set("legato", false)
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "gate", 2, "left")
      .cable(1, "release_velocity", 2, "right");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render out;
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(sustain_event_of(0, 0, true));
    ev.push_back(note_event_of(pmo::Event::NoteOn, 60, 0.8f));
  });
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(note_event_of(pmo::Event::NoteOff, 60, 0.5f));
  });
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(expression_event_of(2, 60, 2, 0.25f));
    pmo::Event off = sustain_event_of(0, 0, false);
    off.frame = 10;
    ev.push_back(off);
  });
  run_blocks(*engine, 1, 16, out);
  REQUIRE(out.l.size() == 64);
  for (int i = 0; i < 16; ++i) {
    CAPTURE(i);
    const float want = i < 10 ? 1.0f : 0.0f;
    REQUIRE(out.l[size_t(48 + i)] == want);
  }
}

TEST_CASE("live edit: a Polyphony change keeps the pedal state per channel and port") {
  Build base(16, false);
  base.set("polyphony", 4)
      .set("mono", false)
      .set("legato", false)
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "gate", 2, "left");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render out;
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(sustain_event_of(0, 0, true));
    ev.push_back(sustain_event_of(1, 1, true));
  });
  pmo::PatchSettings settings = editor.patch().settings;
  settings.polyphony = 3;
  REQUIRE(editor.set_settings(settings));
  REQUIRE(editor.flush(*engine));
  run_blocks(*engine, 1, 16, out);
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(note_event_of(pmo::Event::NoteOn, 64, 0.8f, 0, 0, 1));
    ev.push_back(note_event_of(pmo::Event::NoteOn, 65, 0.8f, 1, 0, 2));
    ev.push_back(note_event_of(pmo::Event::NoteOn, 66, 0.8f, 0, 1, 3));
  });
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(note_event_of(pmo::Event::NoteOff, 64, 0.5f, 0, 0, 1));
    ev.push_back(note_event_of(pmo::Event::NoteOff, 65, 0.5f, 1, 0, 2));
    ev.push_back(note_event_of(pmo::Event::NoteOff, 66, 0.5f, 0, 1, 3));
  });
  run_blocks(*engine, 1, 16, out);
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(sustain_event_of(0, 0, false));
  });
  run_blocks(*engine, 1, 16, out);
  for (int i = 0; i < 16; ++i) {
    CAPTURE(i);
    REQUIRE(out.l[size_t(4 * 16 + i)] == 1.0f);
    REQUIRE(out.l[size_t(5 * 16 + i)] == 1.0f);
    REQUIRE(out.l[size_t(6 * 16 + i)] == 0.0f);
  }
  editor.idle(*engine);
}

TEST_CASE("live edit: a mono steal of a releasing lane carries the 2 ms correction") {
  Build base(16, false);
  base.set("polyphony", 1)
      .set("mono", true)
      .set("legato", false)
      .mod(1, "note_in")
      .mod(2, "voice_mix", {{"max_tail", 20.0}})
      .mod(3, "audio_out")
      .cable(1, "velocity", 2, "left")
      .cable(1, "velocity", 2, "right")
      .cable(2, "left", 3, "left")
      .cable(2, "right", 3, "right");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render out;
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b == 0) ev.push_back(note_event_of(pmo::Event::NoteOn, 60, 0.8f));
  });
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b == 0) ev.push_back(note_event_of(pmo::Event::NoteOff, 60, 0.5f));
  });
  run_blocks(*engine, 1, 16, out);
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b == 0) ev.push_back(note_event_of(pmo::Event::NoteOn, 64, 0.0f, 0, 0, 2));
  });
  run_blocks(*engine, 1, 16, out);
  REQUIRE(out.l.size() == 80);
  const size_t steal = 4 * 16;
  CAPTURE(out.l[steal]);
  CHECK(out.l[steal] > 0.4f);
  CHECK(out.l[steal] < 0.7f);
  CHECK(out.l[steal + 15] < out.l[steal]);
}

TEST_CASE("live edit: a legato move keeps Gate high before its event frame") {
  Build base(16, false);
  base.set("polyphony", 1)
      .set("mono", true)
      .set("legato", true)
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "gate", 2, "left");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render out;
  run_blocks(*engine, 3, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b == 0) ev.push_back(note_event_of(pmo::Event::NoteOn, 60, 0.8f, 0, 0, 1));
    if (b == 1) {
      pmo::Event on = note_event_of(pmo::Event::NoteOn, 64, 0.8f, 0, 0, 2);
      on.frame = 5;
      ev.push_back(on);
    }
  });
  REQUIRE(out.l.size() == 48);
  for (int i = 0; i < 16; ++i) {
    CAPTURE(i);
    REQUIRE(out.l[size_t(32 + i)] == 1.0f);
  }
}

TEST_CASE("live edit: a mono retrigger carries the 2 ms correction") {
  Build base(16, false);
  base.set("polyphony", 1)
      .set("mono", true)
      .set("legato", false)
      .mod(1, "note_in")
      .mod(2, "voice_mix", {{"max_tail", 20.0}})
      .mod(3, "audio_out")
      .cable(1, "velocity", 2, "left")
      .cable(1, "velocity", 2, "right")
      .cable(2, "left", 3, "left")
      .cable(2, "right", 3, "right");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render out;
  run_blocks(*engine, 3, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b == 0) ev.push_back(note_event_of(pmo::Event::NoteOn, 60, 0.8f, 0, 0, 1));
    if (b == 1) ev.push_back(note_event_of(pmo::Event::NoteOn, 64, 0.0f, 0, 0, 2));
  });
  REQUIRE(out.l.size() == 48);
  const size_t retrigger = 2 * 16;
  CAPTURE(out.l[retrigger]);
  CHECK(out.l[retrigger] > 0.4f);
  CHECK(out.l[retrigger] < 0.7f);
  CHECK(out.l[retrigger + 15] < out.l[retrigger]);
}

TEST_CASE("live edit: a priority change that moves the Voice glides from the swap block frame 0") {
  Build base(16, false);
  base.set("polyphony", 2)
      .set("mono", true)
      .set("legato", true)
      .set("glide_time", 0.0)
      .set("note_priority", "last")
      .mod(1, "note_in")
      .mod(2, "audio_out")
      .cable(1, "pitch", 2, "left");
  pmo::PatchEditor editor(base.patch(), pmo::Registry::global(), 48000.0);
  auto engine = engine_from_editor(editor);
  Render out;
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(note_event_of(pmo::Event::NoteOn, 60, 0.8f, 0, 0, 1));
    ev.push_back(note_event_of(pmo::Event::NoteOn, 64, 0.8f, 0, 0, 2));
  });
  run_blocks(*engine, 1, 16, out, [](int b, std::vector<pmo::Event>& ev) {
    if (b != 0) return;
    ev.push_back(expression_event_of(5, 64, 2, 0.5f));
  });
  pmo::PatchSettings settings = editor.patch().settings;
  settings.note_priority = pmo::NotePriority::Low;
  settings.glide_time = 0.02;
  REQUIRE(editor.set_settings(settings));
  REQUIRE(editor.flush(*engine));
  run_blocks(*engine, 2, 16, out);
  REQUIRE(out.l.size() == 64);
  const int duration = 960;
  for (int i = 0; i < 16; ++i) {
    const double want = 64.0 - 4.0 * double(i) / double(duration);
    const double got = double(out.l[size_t(48 + i)]);
    CAPTURE(i);
    CAPTURE(want);
    CAPTURE(got);
    REQUIRE(std::abs(got - want) < 1e-4);
  }
  editor.idle(*engine);
}
