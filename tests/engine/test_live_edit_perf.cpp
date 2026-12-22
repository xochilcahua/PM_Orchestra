// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "../../core/src/engine/notes.h"

#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <sstream>
#include <string>
#include <vector>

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

namespace {

struct Counts {
  long allocs = 0;
  long frees = 0;
};

struct EventCost {
  double on = 0.0;
  double off = 0.0;
  double choke = 0.0;
  double on_only = 0.0;
  double off_only = 0.0;
  double choke_only = 0.0;
  long allocs = 0;
  long frees = 0;
};

struct SwitchCost {
  double ns = 0.0;
  long allocs = 0;
  long frees = 0;
};

struct WorstCost {
  double ns = 0.0;
  long allocs = 0;
  long frees = 0;
};

pmo::Event note_event(pmo::Event::Kind kind, int port, int channel, int key, int id, float velocity) {
  pmo::Event e;
  e.kind = kind;
  e.frame = 0;
  e.port = port;
  e.channel = channel;
  e.key = key;
  e.note_id = id;
  e.velocity = velocity;
  e.release_velocity = 0.5f;
  return e;
}

std::string patch_json(bool mono, bool legato, pmo::NotePriority priority, int polyphony) {
  const char* priority_name = priority == pmo::NotePriority::Low
                                  ? "low"
                                  : priority == pmo::NotePriority::High ? "high" : "last";
  std::ostringstream out;
  out << "{\"format\":1,\"settings\":{\"block_size\":16,\"safety_limiter\":false,"
      << "\"polyphony\":" << polyphony << ",\"mono\":" << (mono ? "true" : "false")
      << ",\"legato\":" << (legato ? "true" : "false")
      << ",\"note_priority\":\"" << priority_name << "\"},\"modules\":["
      << "{\"id\":1,\"type\":\"note_in\"},"
      << "{\"id\":2,\"type\":\"voice_mix\",\"params\":{\"max_tail\":0.0}},"
      << "{\"id\":3,\"type\":\"audio_out\"}],\"cables\":["
      << "{\"from\":{\"module\":1,\"outlet\":\"gate\"},\"to\":{\"module\":2,\"inlet\":\"left\"}},"
      << "{\"from\":{\"module\":1,\"outlet\":\"gate\"},\"to\":{\"module\":2,\"inlet\":\"right\"}},"
      << "{\"from\":{\"module\":2,\"outlet\":\"left\"},\"to\":{\"module\":3,\"inlet\":\"left\"}},"
      << "{\"from\":{\"module\":2,\"outlet\":\"right\"},\"to\":{\"module\":3,\"inlet\":\"right\"}}]}";
  return out.str();
}

std::unique_ptr<pmo::Engine> make_engine(bool mono, bool legato, pmo::NotePriority priority,
                                         int polyphony) {
  const std::string json = patch_json(mono, legato, priority, polyphony);
  pmo::Patch patch;
  const pmo::LoadResult loaded = pmo::load_patch(json, pmo::Registry::global(), patch);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  return std::make_unique<pmo::Engine>(std::move(compiled.schedule));
}

std::vector<pmo::Event> held_setup(int count) {
  std::vector<pmo::Event> events;
  events.reserve(size_t(count));
  for (int i = 0; i < count; ++i)
    events.push_back(note_event(pmo::Event::NoteOn, 0, (i / 128) % 16, i % 128, i + 1, 0.5f));
  return events;
}

template <size_t N>
double median_of(std::array<double, N> values) {
  std::sort(values.begin(), values.end());
  if constexpr (N % 2 == 1)
    return values[N / 2];
  else
    return 0.5 * (values[N / 2 - 1] + values[N / 2]);
}

constexpr int kEventBatches = 5;
constexpr int kEventBatchCalls = 64;
constexpr int kSwitchBatches = 5;
constexpr int kSwitchBatchSamples = 5;
constexpr int kLegatoBatches = 5;
constexpr int kLegatoBatchCalls = 256;
constexpr int kWorstBatches = 5;
constexpr int kWorstBatchSamples = 5;

}

TEST_CASE("live edit perf: voice-mode switch cost stays under budget with many held keys") {
  const std::filesystem::path dir = PMO_EVIDENCE_DIR;
  std::filesystem::create_directories(dir);
  std::ofstream log(dir / "perf.txt", std::ios::trunc);
  auto bench = [&](const std::string& name, double value) {
    std::ostringstream line;
    line << name << "=" << value;
    const std::string text = line.str();
    log << text << "\n";
    MESSAGE("BENCH live_edit_perf " << text);
  };

  std::array<float, 16> in_l{}, in_r{}, out_l{}, out_r{};
  const float* in[2] = {in_l.data(), in_r.data()};
  float* out[2] = {out_l.data(), out_r.data()};
  pmo::Transport transport{};

  auto measure_event = [&](bool mono, bool legato, pmo::NotePriority priority, int polyphony,
                           int held_count, const char* prefix) {
    auto engine = make_engine(mono, legato, priority, polyphony);
    Counts counts;
    auto tracked = [&](auto&& fn) {
      const long a0 = g_audio_allocs.load();
      const long f0 = g_audio_frees.load();
      g_on_audio_thread = true;
      fn();
      g_on_audio_thread = false;
      counts.allocs += g_audio_allocs.load() - a0;
      counts.frees += g_audio_frees.load() - f0;
    };
    auto timed = [&](const pmo::Event* event, size_t count) {
      const long a0 = g_audio_allocs.load();
      const long f0 = g_audio_frees.load();
      const auto start = std::chrono::steady_clock::now();
      g_on_audio_thread = true;
      engine->process(in, out, 16, transport, std::span<const pmo::Event>(event, count));
      g_on_audio_thread = false;
      const auto finish = std::chrono::steady_clock::now();
      counts.allocs += g_audio_allocs.load() - a0;
      counts.frees += g_audio_frees.load() - f0;
      return std::chrono::duration<double, std::nano>(finish - start).count();
    };
    const std::vector<pmo::Event> setup = held_setup(held_count);
    tracked([&] { engine->process(in, out, 16, transport, setup); });
    const pmo::Event on = note_event(pmo::Event::NoteOn, 1, 0, 60, 10000, 0.8f);
    const pmo::Event off = note_event(pmo::Event::NoteOff, 1, 0, 60, 10000, 0.8f);
    const pmo::Event choke = note_event(pmo::Event::NoteChoke, 1, 0, 60, 10000, 0.8f);
    double best_on = 1e30;
    double best_off = 1e30;
    double best_choke = 1e30;
    double best_on_block = 1e30;
    double best_off_block = 1e30;
    double best_choke_block = 1e30;
    double best_on_only = 1e30;
    double best_off_only = 1e30;
    double best_choke_only = 1e30;
    for (int batch = 0; batch < kEventBatches; ++batch) {
      std::array<double, kEventBatchCalls> on_samples{};
      std::array<double, kEventBatchCalls> off_samples{};
      std::array<double, kEventBatchCalls> choke_samples{};
      std::array<double, kEventBatchCalls> on_block_samples{};
      std::array<double, kEventBatchCalls> off_block_samples{};
      std::array<double, kEventBatchCalls> choke_block_samples{};
      std::array<double, kEventBatchCalls> on_only_samples{};
      std::array<double, kEventBatchCalls> off_only_samples{};
      std::array<double, kEventBatchCalls> choke_only_samples{};
      for (int i = 0; i < kEventBatchCalls; ++i) {
        on_block_samples[size_t(i)] = timed(nullptr, 0);
        on_samples[size_t(i)] = timed(&on, 1);
        on_only_samples[size_t(i)] =
            on_samples[size_t(i)] - on_block_samples[size_t(i)];
        tracked([&] {
          engine->process(in, out, 16, transport, std::span<const pmo::Event>(&off, 1));
        });
      }
      for (int i = 0; i < kEventBatchCalls; ++i) {
        tracked([&] {
          engine->process(in, out, 16, transport, std::span<const pmo::Event>(&on, 1));
        });
        off_block_samples[size_t(i)] = timed(nullptr, 0);
        off_samples[size_t(i)] = timed(&off, 1);
        off_only_samples[size_t(i)] =
            off_samples[size_t(i)] - off_block_samples[size_t(i)];
      }
      for (int i = 0; i < kEventBatchCalls; ++i) {
        tracked([&] {
          engine->process(in, out, 16, transport, std::span<const pmo::Event>(&on, 1));
        });
        choke_block_samples[size_t(i)] = timed(nullptr, 0);
        choke_samples[size_t(i)] = timed(&choke, 1);
        choke_only_samples[size_t(i)] =
            choke_samples[size_t(i)] - choke_block_samples[size_t(i)];
      }
      best_on = std::min(best_on, median_of(on_samples));
      best_off = std::min(best_off, median_of(off_samples));
      best_choke = std::min(best_choke, median_of(choke_samples));
      best_on_block = std::min(best_on_block, median_of(on_block_samples));
      best_off_block = std::min(best_off_block, median_of(off_block_samples));
      best_choke_block = std::min(best_choke_block, median_of(choke_block_samples));
      best_on_only = std::min(best_on_only, median_of(on_only_samples));
      best_off_only = std::min(best_off_only, median_of(off_only_samples));
      best_choke_only = std::min(best_choke_only, median_of(choke_only_samples));
    }
    bench(std::string(prefix) + "_on_ns", best_on);
    bench(std::string(prefix) + "_off_ns", best_off);
    bench(std::string(prefix) + "_choke_ns", best_choke);
    bench(std::string(prefix) + "_on_block_ns", best_on_block);
    bench(std::string(prefix) + "_off_block_ns", best_off_block);
    bench(std::string(prefix) + "_choke_block_ns", best_choke_block);
    bench(std::string(prefix) + "_on_only_ns", best_on_only);
    bench(std::string(prefix) + "_off_only_ns", best_off_only);
    bench(std::string(prefix) + "_choke_only_ns", best_choke_only);
    return EventCost{best_on,   best_off,        best_choke,      best_on_only,
                     best_off_only, best_choke_only, counts.allocs, counts.frees};
  };

  const EventCost poly_one =
      measure_event(false, false, pmo::NotePriority::Last, 128, 1, "event_poly_1");
  const EventCost poly_many =
      measure_event(false, false, pmo::NotePriority::Last, 128, 128, "event_poly_128");
  const EventCost held_one =
      measure_event(true, true, pmo::NotePriority::Last, 128, 1, "event_held_1");
  const EventCost held_many =
      measure_event(true, true, pmo::NotePriority::Last, 128, 128, "event_held_128");
  const EventCost held_full =
      measure_event(true, true, pmo::NotePriority::Last, 128, 2048, "event_held_2048");
  for (const EventCost* c : {&poly_one, &poly_many, &held_one, &held_many, &held_full}) {
    CHECK(c->allocs == 0);
    CHECK(c->frees == 0);
    CHECK(c->on > 0.0);
    CHECK(c->off > 0.0);
    CHECK(c->choke > 0.0);
  }
#ifndef PMO_LIVE_TIMING_SANITIZED
  CHECK(held_full.on_only < 20000.0);
  CHECK(held_full.off_only < 20000.0);
  CHECK(held_full.choke_only < 20000.0);
#endif

  auto measure_switch = [&](bool target_mono, bool target_legato,
                            pmo::NotePriority target_priority) {
    const std::string initial_json = patch_json(true, true, pmo::NotePriority::Last, 128);
    pmo::Patch initial;
    const pmo::LoadResult loaded = pmo::load_patch(initial_json, pmo::Registry::global(), initial);
    REQUIRE_MESSAGE(loaded.ok, loaded.error);
    const std::vector<pmo::Event> setup = held_setup(2048);
    Counts counts;
    double best = 1e30;
    for (int batch = 0; batch < kSwitchBatches; ++batch) {
      std::array<double, kSwitchBatchSamples> samples{};
      for (int s = 0; s < kSwitchBatchSamples; ++s) {
        pmo::PatchEditor editor(initial, pmo::Registry::global(), 48000.0);
        pmo::CompileResult compiled = editor.build();
        REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
        auto engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
        const long a0 = g_audio_allocs.load();
        const long f0 = g_audio_frees.load();
        g_on_audio_thread = true;
        engine->process(in, out, 16, transport, setup);
        g_on_audio_thread = false;
        counts.allocs += g_audio_allocs.load() - a0;
        counts.frees += g_audio_frees.load() - f0;
        pmo::PatchSettings settings = editor.patch().settings;
        settings.mono = target_mono;
        settings.legato = target_legato;
        settings.note_priority = target_priority;
        REQUIRE(editor.set_settings(settings));
        pmo::CompileResult next = editor.build();
        REQUIRE_MESSAGE(next.schedule != nullptr, next.error);
        REQUIRE(engine->post_schedule(std::move(next.schedule)));
        const long a1 = g_audio_allocs.load();
        const long f1 = g_audio_frees.load();
        const auto start = std::chrono::steady_clock::now();
        g_on_audio_thread = true;
        engine->process(in, out, 16, transport, {});
        g_on_audio_thread = false;
        const auto finish = std::chrono::steady_clock::now();
        counts.allocs += g_audio_allocs.load() - a1;
        counts.frees += g_audio_frees.load() - f1;
        samples[size_t(s)] =
            std::chrono::duration<double, std::nano>(finish - start).count();
        editor.idle(*engine);
      }
      best = std::min(best, median_of(samples));
    }
    return SwitchCost{best, counts.allocs, counts.frees};
  };
  const SwitchCost switch_mono_legato = measure_switch(true, false, pmo::NotePriority::Last);
  const SwitchCost switch_priority = measure_switch(true, true, pmo::NotePriority::Low);
  const SwitchCost switch_poly = measure_switch(false, false, pmo::NotePriority::Low);
  bench("switch_2048_mono_legato_ns", switch_mono_legato.ns);
  bench("switch_2048_priority_ns", switch_priority.ns);
  bench("switch_2048_poly_ns", switch_poly.ns);
  for (const SwitchCost* c : {&switch_mono_legato, &switch_priority, &switch_poly}) {
    CHECK(c->allocs == 0);
    CHECK(c->frees == 0);
    CHECK(c->ns > 0.0);
#ifndef PMO_LIVE_TIMING_SANITIZED
    CHECK(c->ns < 1000000.0);
#endif
  }
  std::vector<pmo::Event> pedal_setup;
  pedal_setup.push_back(note_event(pmo::Event::Sustain, 0, 0, 0, 0, 0.0f));
  pedal_setup[0].value = 1.0f;
  std::vector<pmo::Event> held_setup_2048;
  held_setup_2048.reserve(2048);
  for (int i = 0; i < 2048; ++i) {
    pedal_setup.push_back(note_event(pmo::Event::NoteOn, 0, 0, i % 128, i + 1, 0.5f));
    held_setup_2048.push_back(note_event(pmo::Event::NoteOn, 0, 0, i % 128, i + 1, 0.5f));
  }
  std::vector<pmo::Event> same_key_setup;
  same_key_setup.reserve(2048);
  for (int i = 0; i < 2048; ++i)
    same_key_setup.push_back(note_event(pmo::Event::NoteOn, 0, 0, 60, i + 1, 0.5f));
  pmo::Event pedal_lift = note_event(pmo::Event::Sustain, 0, 0, 0, 0, 0.0f);
  pedal_lift.channel = 0;
  pedal_lift.value = 0.0f;
  pmo::Event wildcard_off = note_event(pmo::Event::NoteOff, 0, 0, -1, -1, 0.0f);
  wildcard_off.release_velocity = 0.0f;
  pmo::Event wildcard_choke = note_event(pmo::Event::NoteChoke, -1, -1, -1, -1, 0.5f);
  pmo::Event port_choke = note_event(pmo::Event::NoteChoke, 0, -1, -1, -1, 0.5f);
  std::vector<pmo::Event> pedal_release{wildcard_off};

  auto measure_worst = [&](bool legato, pmo::NotePriority priority,
                           const std::vector<pmo::Event>& setup,
                           const std::vector<pmo::Event>& prepare,
                           const pmo::Event& op, const std::string& name) {
    Counts counts;
    double best = 1e30;
    for (int batch = 0; batch < kWorstBatches; ++batch) {
      std::array<double, kWorstBatchSamples> samples{};
      for (int s = 0; s < kWorstBatchSamples; ++s) {
        auto engine = make_engine(true, legato, priority, 128);
        auto tracked_call = [&](const pmo::Event* events, size_t count) {
          const long a0 = g_audio_allocs.load();
          const long f0 = g_audio_frees.load();
          g_on_audio_thread = true;
          engine->process(in, out, 16, transport,
                          std::span<const pmo::Event>(events, count));
          g_on_audio_thread = false;
          counts.allocs += g_audio_allocs.load() - a0;
          counts.frees += g_audio_frees.load() - f0;
        };
        tracked_call(setup.data(), setup.size());
        if (!prepare.empty()) tracked_call(prepare.data(), prepare.size());
        const long a0 = g_audio_allocs.load();
        const long f0 = g_audio_frees.load();
        const auto start = std::chrono::steady_clock::now();
        g_on_audio_thread = true;
        engine->process(in, out, 16, transport, std::span<const pmo::Event>(&op, 1));
        g_on_audio_thread = false;
        const auto finish = std::chrono::steady_clock::now();
        counts.allocs += g_audio_allocs.load() - a0;
        counts.frees += g_audio_frees.load() - f0;
        samples[size_t(s)] =
            std::chrono::duration<double, std::nano>(finish - start).count();
      }
      best = std::min(best, median_of(samples));
    }
    bench(name, best);
    return WorstCost{best, counts.allocs, counts.frees};
  };

  auto priority_word = [](pmo::NotePriority priority) {
    return priority == pmo::NotePriority::Low
               ? "low"
               : priority == pmo::NotePriority::High ? "high" : "last";
  };
  for (bool legato : {false, true}) {
    for (pmo::NotePriority priority :
         {pmo::NotePriority::Last, pmo::NotePriority::Low, pmo::NotePriority::High}) {
      const std::string base = std::string("worst_2048_") + (legato ? "legato_" : "mono_") +
                               priority_word(priority);
      const std::vector<WorstCost> costs{
          measure_worst(legato, priority, pedal_setup, {}, wildcard_off,
                        base + "_wildcard_off_pedal_ns"),
          measure_worst(legato, priority, held_setup_2048, {}, wildcard_choke,
                        base + "_wildcard_choke_ns"),
          measure_worst(legato, priority, same_key_setup, {}, port_choke,
                        base + "_port_choke_same_key_ns"),
          measure_worst(legato, priority, pedal_setup, pedal_release, pedal_lift,
                        base + "_pedal_lift_ns")};
      for (const WorstCost& c : costs) {
        CHECK(c.allocs == 0);
        CHECK(c.frees == 0);
        CHECK(c.ns > 0.0);
#ifndef PMO_LIVE_TIMING_SANITIZED
        CHECK(c.ns < 1000000.0);
#endif
      }
    }
  }

  const double note_list_bytes = double(sizeof(pmo::Notes));
  bench("note_list_bytes", note_list_bytes);
  CHECK(note_list_bytes <= 256.0 * 1024.0);

  {
    auto engine = make_engine(true, true, pmo::NotePriority::Last, 128);
    Counts counts;
    auto tracked = [&](auto&& fn) {
      const long a0 = g_audio_allocs.load();
      const long f0 = g_audio_frees.load();
      g_on_audio_thread = true;
      fn();
      g_on_audio_thread = false;
      counts.allocs += g_audio_allocs.load() - a0;
      counts.frees += g_audio_frees.load() - f0;
    };
    std::array<float, 16> a_l{}, a_r{}, b_l{}, b_r{};
    const float* local_in[2] = {a_l.data(), a_r.data()};
    float* local_out[2] = {b_l.data(), b_r.data()};
    pmo::Transport local_transport{};
    const pmo::Event hold = note_event(pmo::Event::NoteOn, 0, 0, 60, 1, 0.8f);
    tracked([&] {
      engine->process(local_in, local_out, 1, local_transport,
                      std::span<const pmo::Event>(&hold, 1));
    });
    const pmo::Event on = note_event(pmo::Event::NoteOn, 0, 0, 64, 2, 0.8f);
    const pmo::Event off = note_event(pmo::Event::NoteOff, 0, 0, 64, 2, 0.8f);
    double best_mean = 1e30;
    double best_median = 1e30;
    double total_ns = 0.0;
    long total_calls = 0;
    for (int batch = 0; batch < kLegatoBatches; ++batch) {
      std::array<double, kLegatoBatchCalls> samples{};
      double sum = 0.0;
      for (int i = 0; i < kLegatoBatchCalls; ++i) {
        const long a0 = g_audio_allocs.load();
        const long f0 = g_audio_frees.load();
        const auto start = std::chrono::steady_clock::now();
        g_on_audio_thread = true;
        engine->process(local_in, local_out, 1, local_transport,
                        std::span<const pmo::Event>(&on, 1));
        g_on_audio_thread = false;
        const auto finish = std::chrono::steady_clock::now();
        counts.allocs += g_audio_allocs.load() - a0;
        counts.frees += g_audio_frees.load() - f0;
        const double ns = std::chrono::duration<double, std::nano>(finish - start).count();
        samples[size_t(i)] = ns;
        sum += ns;
        tracked([&] {
          engine->process(local_in, local_out, 1, local_transport,
                          std::span<const pmo::Event>(&off, 1));
        });
      }
      total_ns += sum;
      total_calls += kLegatoBatchCalls;
      best_mean = std::min(best_mean, sum / double(kLegatoBatchCalls));
      best_median = std::min(best_median, median_of(samples));
    }
    const double overall_mean = total_ns / double(total_calls);
    bench("legato_note_on_ns", best_mean);
    bench("legato_note_on_mean_ns", overall_mean);
    bench("legato_note_on_median_ns", best_median);
    CHECK(counts.allocs == 0);
    CHECK(counts.frees == 0);
    CHECK(best_mean > 0.0);
    CHECK(overall_mean > 0.0);
    CHECK(best_median > 0.0);
#ifndef PMO_LIVE_TIMING_SANITIZED
    CHECK(best_mean < 2000.0);
#endif
  }
  log.close();
}
