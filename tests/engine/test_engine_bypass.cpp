// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"

#include <pmo/engine.h>
#include <pmo/registry.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <concepts>
#include <cstdlib>
#include <new>
#include <span>
#include <string>
#include <vector>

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

constexpr double kFadeTotal = 240.0;
constexpr double kHalfPi = 1.57079632679489661923;

double fade_angle(int k) { return double(k) / (kFadeTotal - 1.0) * kHalfPi; }

void set_bypass_field(pmo::Patch& patch, uint32_t id, bool value) {
  for (pmo::PatchModule& module : patch.modules)
    if (module.id == id) module.bypass = value;
}

std::unique_ptr<pmo::Engine> engine_of(const pmo::Patch& patch, pmo::NodeCache* cache = nullptr) {
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0, cache);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  return std::make_unique<pmo::Engine>(std::move(compiled.schedule));
}

void apply_bypass(pmo::Patch& patch, pmo::NodeCache& cache, pmo::Engine& engine, uint32_t id, bool value) {
  set_bypass_field(patch, id, value);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  REQUIRE(engine.post_schedule(std::move(compiled.schedule)));
}

struct StereoOut {
  std::vector<float> l, r;
};

StereoOut process_arrays(pmo::Engine& engine, const std::vector<float>& in_l,
                         const std::vector<float>& in_r, std::span<const pmo::Event> events = {}) {
  const int frames = int(in_l.size());
  StereoOut out{std::vector<float>(size_t(frames), 99.0f), std::vector<float>(size_t(frames), 99.0f)};
  const float* in[2] = {in_l.data(), in_r.data()};
  float* to[2] = {out.l.data(), out.r.data()};
  const pmo::Transport transport{};
  engine.process(in, to, frames, transport, events);
  return out;
}

StereoOut process_const(pmo::Engine& engine, int frames, float left, float right,
                        std::span<const pmo::Event> events = {}) {
  return process_arrays(engine, std::vector<float>(size_t(frames), left),
                        std::vector<float>(size_t(frames), right), events);
}

void append(StereoOut& into, const StereoOut& part) {
  into.l.insert(into.l.end(), part.l.begin(), part.l.end());
  into.r.insert(into.r.end(), part.r.begin(), part.r.end());
}

pmo::Patch vca_patch() {
  return Build(16, false)
      .mod(1, "audio_in")
      .mod(2, "vca", {{"gain", 0.5}})
      .mod(3, "audio_out")
      .cable(1, "left", 2, "in")
      .cable(2, "out", 3, "left")
      .cable(2, "out", 3, "right")
      .patch();
}

pmo::Patch reverb_patch() {
  return Build(16, false)
      .mod(1, "audio_in")
      .mod(2, "reverb")
      .mod(3, "audio_out")
      .cable(1, "left", 2, "left")
      .cable(1, "right", 2, "right")
      .cable(2, "left", 3, "left")
      .cable(2, "right", 3, "right")
      .patch();
}

void check_fade(const std::vector<float>& got, float old_value, float new_value, int offset) {
  REQUIRE(got.size() >= size_t(offset + int(kFadeTotal) + 16));
  for (int k : {0, 1, 2, 30, 60, 119, 120, 180, 238, 239}) {
    CAPTURE(k);
    CAPTURE(offset);
    const double angle = fade_angle(k);
    const double want = double(new_value) * std::sin(angle) + double(old_value) * std::cos(angle);
    CHECK(std::abs(double(got[size_t(offset + k)]) - want) < 1e-5);
  }
  for (int i = 0; i < offset; ++i) {
    CAPTURE(i);
    CHECK(std::abs(double(got[size_t(i)]) - double(old_value)) < 1e-5);
  }
  for (size_t i = size_t(offset + int(kFadeTotal)); i < got.size(); ++i) {
    CAPTURE(i);
    CHECK(std::abs(double(got[i]) - double(new_value)) < 1e-5);
  }
  const float boundary = got[size_t(offset)];
  CHECK(std::abs(double(boundary) - double(old_value)) < 1e-5);
}

double max_step(const std::vector<float>& x) {
  double worst = 0.0;
  for (size_t i = 1; i < x.size(); ++i) worst = std::max(worst, std::abs(double(x[i]) - double(x[i - 1]))); 
  return worst;
}

template <class T>
concept HasSetBypass = requires(T& editor) {
  { editor.set_bypass(uint32_t(0), true) } -> std::same_as<bool>;
};

template <class Editor>
void run_editor_bypass_test(Editor& editor) {
  if constexpr (HasSetBypass<Editor>) {
    pmo::CompileResult first = editor.build();
    REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
    pmo::Engine engine(std::move(first.schedule));
    process_const(engine, 64, 0.1f, 0.1f);
    CHECK_FALSE(editor.set_bypass(1, true));
    CHECK_FALSE(editor.set_bypass(1, false));
    CHECK_FALSE(editor.set_bypass(99, true));
    CHECK(editor.set_bypass(2, true));
    CHECK(editor.dirty());
    const pmo::PatchModule* changed = nullptr;
    for (const pmo::PatchModule& module : editor.patch().modules)
      if (module.id == 2) changed = &module;
    REQUIRE(changed != nullptr);
    REQUIRE(changed->bypass.has_value());
    CHECK(*changed->bypass);
    REQUIRE(editor.flush(engine));
    StereoOut out = process_const(engine, 512, 0.1f, 0.1f);
    check_fade(out.l, 0.05f, 0.1f, 16);
    CHECK(editor.set_bypass(2, false));
    REQUIRE(editor.flush(engine));
    StereoOut back = process_const(engine, 512, 0.1f, 0.1f);
    check_fade(back.l, 0.1f, 0.05f, 16);
  } else {
    FAIL("PatchEditor::set_bypass is missing");
  }
}

}

TEST_CASE("engine bypass: live toggle and return use a 5 ms equal-power crossfade without a click") {
  pmo::Patch patch = vca_patch();
  pmo::NodeCache cache;
  auto engine = engine_of(patch, &cache);
  process_const(*engine, 64, 0.1f, 0.1f);
  apply_bypass(patch, cache, *engine, 2, true);
  StereoOut bypassed = process_const(*engine, 512, 0.1f, 0.1f);
  check_fade(bypassed.l, 0.05f, 0.1f, 16);
  check_fade(bypassed.r, 0.05f, 0.1f, 16);
  CAPTURE(max_step(bypassed.l));
  CHECK(max_step(bypassed.l) <= 0.001);
  CHECK(max_step(bypassed.r) <= 0.001);
  apply_bypass(patch, cache, *engine, 2, false);
  StereoOut returned = process_const(*engine, 512, 0.1f, 0.1f);
  check_fade(returned.l, 0.1f, 0.05f, 16);
  check_fade(returned.r, 0.1f, 0.05f, 16);
  CAPTURE(max_step(returned.l));
  CHECK(max_step(returned.l) <= 0.001);
  CHECK(max_step(returned.r) <= 0.001);
}

TEST_CASE("engine bypass: per-Voice toggle crossfades every Voice over 5 ms") {
  pmo::Patch patch = Build(16, false)
                         .set("polyphony", 4)
                         .mod(1, "note_in")
                         .mod(2, "vca")
                         .mod(3, "audio_out")
                         .mod(4, "audio_in")
                         .mod_cable(1, "velocity", 2, "gain", 1.0)
                         .cable(4, "left", 2, "in")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .patch();
  pmo::NodeCache cache;
  auto engine = engine_of(patch, &cache);
  std::vector<pmo::Event> notes;
  for (int key : {60, 64}) {
    pmo::Event on;
    on.kind = pmo::Event::NoteOn;
    on.frame = 0;
    on.port = 0;
    on.channel = 0;
    on.key = key;
    on.note_id = key;
    on.velocity = 0.5f;
    notes.push_back(on);
  }
  StereoOut started = process_const(*engine, 64, 0.1f, 0.1f, notes);
  CHECK(std::abs(double(started.l.back()) - 0.1) < 1e-5);
  CHECK(std::abs(double(started.r.back()) - 0.1) < 1e-5);
  apply_bypass(patch, cache, *engine, 2, true);
  StereoOut bypassed = process_const(*engine, 512, 0.1f, 0.1f);
  check_fade(bypassed.l, 0.1f, 0.2f, 16);
  check_fade(bypassed.r, 0.1f, 0.2f, 16);
}

TEST_CASE("engine bypass: returning from bypass starts the Module from reset with no old tail") {
  pmo::Patch patch = Build(16, false)
                         .mod(1, "audio_in")
                         .mod(2, "delay", {{"time", 0.01}, {"feedback", 0.8}, {"mix", 0.5}})
                         .mod(3, "audio_out")
                         .cable(1, "left", 2, "left")
                         .cable(1, "right", 2, "right")
                         .cable(2, "left", 3, "left")
                         .cable(2, "right", 3, "right")
                         .patch();
  pmo::NodeCache cache;
  auto engine = engine_of(patch, &cache);
  StereoOut burst = process_const(*engine, 768, 0.5f, 0.5f);
  StereoOut tail = process_const(*engine, 64, 0.0f, 0.0f);
  bool tail_sounding = false;
  for (float v : tail.l)
    if (std::abs(v) > 1e-4f) tail_sounding = true;
  REQUIRE(tail_sounding);
  apply_bypass(patch, cache, *engine, 2, true);
  StereoOut faded = process_const(*engine, 512, 0.0f, 0.0f);
  for (size_t i = 400; i < faded.l.size(); ++i) {
    CAPTURE(i);
    REQUIRE(std::abs(faded.l[i]) < 1e-6f);
  }
  apply_bypass(patch, cache, *engine, 2, false);
  StereoOut returned = process_const(*engine, 2048, 0.0f, 0.0f);
  for (size_t i = 0; i < returned.l.size(); ++i) {
    CAPTURE(i);
    REQUIRE(std::abs(returned.l[i]) < 1e-6f);
  }
}

TEST_CASE("engine bypass: Voices whose sound came from a bypassed Module still end") {
  struct Log {
    std::vector<pmo::NoteEnd> ends;
  };
  auto capture = [](void* context, const pmo::NoteEnd& note) {
    static_cast<Log*>(context)->ends.push_back(note);
  };
  pmo::Patch patch = Build(16, false)
                         .set("polyphony", 4)
                         .mod(1, "note_in")
                         .mod(2, "strike")
                         .mod(3, "audio_out")
                         .cable(1, "gate", 2, "gate")
                         .cable(1, "velocity", 2, "velocity")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .patch();
  set_bypass_field(patch, 2, true);
  auto engine = engine_of(patch);
  Log log;
  engine->set_note_end_callback(&log, capture);
  pmo::Event on;
  on.kind = pmo::Event::NoteOn;
  on.frame = 0;
  on.port = 0;
  on.channel = 0;
  on.key = 60;
  on.note_id = 1;
  on.velocity = 0.8f;
  StereoOut held = process_const(*engine, 16, 0.0f, 0.0f, std::span<const pmo::Event>(&on, 1));
  for (float v : held.l) REQUIRE(v == 0.0f);
  for (float v : held.r) REQUIRE(v == 0.0f);
  pmo::Event off = on;
  off.kind = pmo::Event::NoteOff;
  off.release_velocity = 0.5f;
  auto rest = process_const(*engine, 16000, 0.0f, 0.0f, std::span<const pmo::Event>(&off, 1));
  for (float v : rest.l) REQUIRE(v == 0.0f);
  for (float v : rest.r) REQUIRE(v == 0.0f);
  REQUIRE(log.ends.size() == 1);
  CHECK(log.ends[0].key == 60);
  CHECK(log.ends[0].note_id == 1);
}

TEST_CASE("engine bypass: Note In, Audio In, Audio Out and Voice Mix cannot be bypassed") {
  for (const char* type : {"audio_in", "audio_out", "note_in", "voice_mix"}) {
    CAPTURE(type);
    pmo::Patch patch;
    patch.settings.block_size = 16;
    patch.settings.safety_limiter = false;
    pmo::PatchModule module;
    module.id = 1;
    module.type = type;
    module.bypass = true;
    patch.modules.push_back(module);
    const pmo::CompileResult result = pmo::compile(patch, pmo::Registry::global(), 48000.0);
    CHECK(result.schedule == nullptr);
    CHECK(result.error.find("cannot be bypassed") != std::string::npos);
  }
  pmo::Patch custom = Build(16, false)
                          .mod(1, "t13_gain", {{"gain", 0.5}})
                          .mod(2, "audio_out")
                          .cable(1, "out", 2, "left")
                          .patch();
  set_bypass_field(custom, 1, true);
  const pmo::CompileResult result = pmo::compile(custom, pmo::Registry::global(), 48000.0);
  CHECK(result.schedule == nullptr);
  CHECK(result.error.find("bypass") != std::string::npos);
}

TEST_CASE("engine bypass: PatchEditor toggles the saved bypass field and the live sound") {
  pmo::Patch patch = vca_patch();
  pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
  run_editor_bypass_test(editor);
}

TEST_CASE("engine bypass: static bypass output is the same at every block size") {
  constexpr int kFrames = 2048;
  const Stereo input{expected_noise(23, 1, 0.5f, kFrames), expected_noise(23, 2, 0.5f, kFrames)};
  pmo::Patch patch = Build(16, false)
                         .mod(1, "audio_in")
                         .mod(2, "filter")
                         .mod(3, "vca", {{"gain", 0.5}})
                         .mod(4, "audio_out")
                         .cable(1, "left", 2, "in")
                         .cable(2, "out", 3, "in")
                         .cable(3, "out", 4, "left")
                         .cable(3, "out", 4, "right")
                         .patch();
  set_bypass_field(patch, 2, true);
  patch.settings.block_size = 1;
  const Stereo reference = render(patch, kFrames, {.in = input});
  CHECK(rms(reference.l, 100, 1000) > 0.01);
  for (int block : kBlocks) {
    CAPTURE(block);
    patch.settings.block_size = block;
    const Stereo out = render(patch, kFrames, {.in = input});
    CHECK(first_difference(out.l, reference.l, size_t(block - 1)) == -1);
    CHECK(first_difference(out.r, reference.r, size_t(block - 1)) == -1);
  }
}

TEST_CASE("engine bypass: absent bypass and explicit false are bit-identical with the same schedule") {
  pmo::Patch absent = Build(16, false)
                          .set("seed", 9)
                          .mod(1, "audio_in")
                          .mod(2, "drive", {{"drive", 9.0}, {"bias", 0.2}, {"level", 0.8}})
                          .mod(3, "audio_out")
                          .cable(1, "left", 2, "in")
                          .cable(1, "right", 2, "in")
                          .cable(2, "out", 3, "left")
                          .cable(2, "out", 3, "right")
                          .patch();
  pmo::Patch explicit_false = absent;
  set_bypass_field(explicit_false, 2, false);
  size_t frames = 1024;
  const Stereo input{expected_noise(31, 1, 0.4f, frames), expected_noise(31, 2, 0.4f, frames)};
  const Stereo a = render(absent, frames, {.in = input});
  const Stereo b = render(explicit_false, frames, {.in = input});
  CHECK(a.l == b.l);
  CHECK(a.r == b.r);
  pmo::CompileResult ca = pmo::compile(absent, pmo::Registry::global(), 48000.0);
  pmo::CompileResult cb = pmo::compile(explicit_false, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(ca.schedule != nullptr, ca.error);
  REQUIRE_MESSAGE(cb.schedule != nullptr, cb.error);
  const std::string da = pmo::dump(*ca.schedule);
  const std::string db = pmo::dump(*cb.schedule);
  CHECK(da == db);
  CHECK(da.find("bypass") == std::string::npos);
}

TEST_CASE("engine bypass: a bypassed source keeps its control Inlets during the fade") {
  pmo::Patch patch = Build(16, false)
                         .set("polyphony", 4)
                         .mod(1, "note_in")
                         .mod(2, "envelope", {{"delay", 0.0},
                                              {"attack", 0.0},
                                              {"decay", 0.0},
                                              {"sustain", 1.0},
                                              {"release", 0.0},
                                              {"velocity_amount", 0.0}})
                         .mod(3, "audio_out")
                         .cable(1, "gate", 2, "gate")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .patch();
  pmo::NodeCache cache;
  auto engine = engine_of(patch, &cache);
  pmo::Event on;
  on.kind = pmo::Event::NoteOn;
  on.frame = 0;
  on.port = 0;
  on.channel = 0;
  on.key = 60;
  on.note_id = 1;
  on.velocity = 0.8f;
  StereoOut held = process_const(*engine, 64, 0.0f, 0.0f, std::span<const pmo::Event>(&on, 1));
  REQUIRE(std::abs(double(held.l.back()) - 1.0) < 1e-5);
  apply_bypass(patch, cache, *engine, 2, true);
  StereoOut bypassed = process_const(*engine, 512, 0.0f, 0.0f);
  check_fade(bypassed.l, 1.0f, 0.0f, 16);
  check_fade(bypassed.r, 1.0f, 0.0f, 16);
}

TEST_CASE("engine bypass: Parameter events while bypassed are kept on return") {
  pmo::Patch patch = vca_patch();
  pmo::NodeCache cache;
  auto engine = engine_of(patch, &cache);
  process_const(*engine, 64, 0.1f, 0.1f);
  apply_bypass(patch, cache, *engine, 2, true);
  StereoOut bypassed = process_const(*engine, 256, 0.1f, 0.1f);
  CHECK(std::abs(double(bypassed.l.back()) - 0.1) < 1e-5);
  const std::vector<pmo::Event> events = {param_event(0, 2, 0, 0.25f)};
  StereoOut automated = process_const(*engine, 64, 0.1f, 0.1f, events);
  CHECK(std::abs(double(automated.l.back()) - 0.1) < 1e-5);
  StereoOut settled_bypass = process_const(*engine, 256, 0.1f, 0.1f);
  CHECK(std::abs(double(settled_bypass.l.back()) - 0.1) < 1e-5);
  apply_bypass(patch, cache, *engine, 2, false);
  StereoOut returned = process_const(*engine, 512, 0.1f, 0.1f);
  check_fade(returned.l, 0.1f, 0.025f, 16);
}

TEST_CASE("engine bypass: toggling back within the fade chains without a cut") {
  pmo::Patch patch = vca_patch();
  pmo::NodeCache cache;
  auto engine = engine_of(patch, &cache);
  process_const(*engine, 64, 0.1f, 0.1f);
  apply_bypass(patch, cache, *engine, 2, true);
  StereoOut first = process_const(*engine, 64, 0.1f, 0.1f);
  apply_bypass(patch, cache, *engine, 2, false);
  StereoOut chained = process_const(*engine, 512, 0.1f, 0.1f);
  CAPTURE(max_step(chained.l));
  CHECK(max_step(chained.l) <= 0.0015);
  CHECK(std::abs(double(chained.l.back()) - 0.05) < 1e-5);
  CHECK(first.l.size() == 64);
}

TEST_CASE("engine bypass: repeated live bypass script is deterministic") {
  auto run_script = [&]() {
    pmo::Patch patch = reverb_patch();
    pmo::NodeCache cache;
    auto engine = engine_of(patch, &cache);
    StereoOut total;
    append(total, process_const(*engine, 128, 0.1f, -0.05f));
    apply_bypass(patch, cache, *engine, 2, true);
    append(total, process_const(*engine, 512, 0.1f, -0.05f));
    apply_bypass(patch, cache, *engine, 2, false);
    append(total, process_const(*engine, 512, 0.1f, -0.05f));
    return total;
  };
  const StereoOut a = run_script();
  const StereoOut b = run_script();
  CHECK(a.l == b.l);
  CHECK(a.r == b.r);
}

TEST_CASE("engine bypass: live toggle and fade allocate nothing on the audio thread") {
  pmo::Patch patch = reverb_patch();
  pmo::NodeCache cache;
  auto engine = engine_of(patch, &cache);
  auto run_audio = [&](int frames) {
    std::vector<float> in_l(size_t(frames), 0.1f), in_r(size_t(frames), 0.1f);
    std::vector<float> out_l(size_t(frames), 0.0f), out_r(size_t(frames), 0.0f);
    const float* in[2] = {in_l.data(), in_r.data()};
    float* to[2] = {out_l.data(), out_r.data()};
    const pmo::Transport transport{};
    const long a0 = g_audio_allocs.load();
    const long f0 = g_audio_frees.load();
    g_on_audio_thread = true;
    engine->process(in, to, frames, transport, {});
    g_on_audio_thread = false;
    return std::pair<long, long>(g_audio_allocs.load() - a0, g_audio_frees.load() - f0);
  };
  {
    const auto [da, df] = run_audio(64);
    CHECK(da == 0);
    CHECK(df == 0);
  }
  for (int direction = 0; direction < 2; ++direction) {
    const bool value = direction == 0;
    apply_bypass(patch, cache, *engine, 2, value);
    const auto [da, df] = run_audio(512);
    CHECK(da == 0);
    CHECK(df == 0);
    const auto [sa, sf] = run_audio(64);
    CHECK(sa == 0);
    CHECK(sf == 0);
  }
}

TEST_CASE("engine bypass: a bypassed Module costs less than half the active Module's CPU") {
  pmo::Patch active = Build(64, false)
                          .mod(1, "audio_in")
                          .mod(2, "modal")
                          .mod(3, "audio_out")
                          .cable(1, "left", 2, "in")
                          .cable(2, "left", 3, "left")
                          .cable(2, "right", 3, "right")
                          .patch();
  active.settings.block_size = 64;
  pmo::Patch bypassed = active;
  set_bypass_field(bypassed, 2, true);
  auto time_patch = [](const pmo::Patch& patch) {
    auto engine = engine_of(patch);
    std::vector<float> in_l(64, 0.2f), in_r(64, -0.1f), out_l(64), out_r(64);
    const float* in[2] = {in_l.data(), in_r.data()};
    float* to[2] = {out_l.data(), out_r.data()};
    const pmo::Transport transport{};
    engine->process(in, to, 64, transport, {});
    double best = 1e30;
    for (int run = 0; run < 5; ++run) {
      const auto start = std::chrono::steady_clock::now();
      for (int block = 0; block < 256; ++block) engine->process(in, to, 64, transport, {});
      const auto end = std::chrono::steady_clock::now();
      best = std::min(best, std::chrono::duration<double>(end - start).count());
    }
    return best;
  };
  const double active_s = time_patch(active);
  const double bypass_s = time_patch(bypassed);
  MESSAGE("BENCH bypass_modal active_s=" << active_s << " bypass_s=" << bypass_s
                                         << " ratio=" << (bypass_s / active_s));
  CHECK(bypass_s * 2.0 < active_s);
}
