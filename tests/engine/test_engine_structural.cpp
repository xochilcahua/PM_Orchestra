// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
#include "engine/t57.h"

#include <pmo/registry.h>

#include <atomic>
#include <span>

using namespace t13;

namespace {

Build probe_patch() {
  return Build(16, false)
      .mod(1, "audio_in")
      .mod(2, "t57_probe", {{"mode", 0}})
      .mod(3, "audio_out")
      .cable(1, "left", 2, "in")
      .cable(2, "out", 3, "left")
      .cable(2, "state", 3, "right");
}

void set_mode(pmo::Patch& p, double mode) {
  for (pmo::PatchModule& m : p.modules)
    if (m.id == 2) m.params["mode"] = mode;
}

void set_module_mode(pmo::Patch& p, uint32_t id, double mode) {
  for (pmo::PatchModule& m : p.modules)
    if (m.id == id) m.params["mode"] = mode;
}

double fade_t(int k, int total) { return double(k) / double(total - 1); }

std::unique_ptr<pmo::Engine> engine_from(pmo::Patch& p, pmo::NodeCache& cache) {
  pmo::CompileResult c = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
  return std::make_unique<pmo::Engine>(std::move(c.schedule));
}

Stereo dc(size_t frames, float value) {
  return {std::vector<float>(frames, value), std::vector<float>(frames, value)};
}

bool all_finite_local(const std::vector<float>& x) {
  for (float v : x)
    if (!std::isfinite(v)) return false;
  return true;
}

constexpr pmo::ParamInfo kBadStructural[] = {
    {"level", "Level", 0.0f, 1.0f, 0.5f, pmo::Unit::Plain, {}, pmo::Curve::linear(), true}};
constexpr pmo::ModuleInfo kBadInfo = {"t57_bad_structural", "Bad Structural", {}, {}, kBadStructural};
const char* const kOptions[] = {"A", "B"};
constexpr pmo::ParamInfo kGoodStructural[] = {
    {"mode", "Mode", 0.0f, 1.0f, 0.0f, pmo::Unit::Choice, kOptions, pmo::Curve::linear(), true}};
constexpr pmo::ModuleInfo kGoodInfo = {"t57_good_structural", "Good Structural", {}, {}, kGoodStructural};

}

TEST_CASE("module_api: structural is valid only on a Choice") {
  pmo::Registry good;
  pmo::RegistryEntry good_entry;
  good_entry.info = &kGoodInfo;
  good.add(good_entry);
  CHECK(good.check().empty());
  pmo::Registry bad;
  pmo::RegistryEntry bad_entry;
  bad_entry.info = &kBadInfo;
  bad.add(bad_entry);
  const std::vector<std::string> messages = bad.check();
  REQUIRE(messages.size() == 1);
  CHECK(messages[0].find("structural") != std::string::npos);
}

TEST_CASE("engine: Setup carries structural Choice values for scalar and SIMD prepare") {
  t57::prepares.store(0);
  t57::last_prepared.store(-1);
  const pmo::RegistryEntry* scalar = pmo::Registry::global().find("t57_probe");
  REQUIRE(scalar != nullptr);
  const std::vector<int> structural{2, 0};
  const pmo::Setup setup{48000.0f, 16, std::span<const int>(structural)};
  std::unique_ptr<pmo::ModuleInstance> one = scalar->make(2);
  one->prepare(setup);
  CHECK(t57::prepares.load() == 2);
  CHECK(t57::last_prepared.load() == 2);
  const pmo::RegistryEntry* simd = pmo::Registry::global().find("t57_simd_probe");
  REQUIRE(simd != nullptr);
  t57::prepares.store(0);
  std::unique_ptr<pmo::ModuleInstance> groups = simd->make(5);
  groups->prepare(setup);
  CHECK(t57::prepares.load() == 2);
  CHECK(t57::last_prepared.load() == 2);
}

TEST_CASE("engine: a structural event posts a coalesced request and keeps the prepared value") {
  pmo::Patch patch = probe_patch().patch();
  pmo::NodeCache cache;
  auto engine = engine_from(patch, cache);
  const long baseline_live = t57::live.load();
  const long baseline_prepares = t57::prepares.load();
  REQUIRE(baseline_live == 1);
  Stereo out = run(*engine, 256, {.in = dc(256, 0.5f)});
  CHECK(silent(std::vector<float>(out.r.begin() + 32, out.r.end())));
  const size_t before_events = t57::prepares.load();
  CHECK(before_events == baseline_prepares);
  const std::vector<pmo::Event> events = {
      param_event(0, 2, 0, 1.0f), param_event(4, 2, 0, 2.0f),
      param_event(8, 2, 0, 1.0f), param_event(12, 2, 0, 2.0f)};
  Stereo changed = run(*engine, 64, {.events = events, .in = dc(64, 0.5f)});
  CHECK(all_finite_local(changed.l));
  CHECK(t57::prepares.load() == before_events);
  CHECK(engine->has_structural_request());
  const std::vector<pmo::StructuralRequest> requests = engine->take_structural_requests();
  REQUIRE(requests.size() == 1);
  CHECK(requests[0].module == 2);
  CHECK(requests[0].param == 0);
  CHECK(requests[0].value == 2);
  CHECK_FALSE(engine->has_structural_request());
  CHECK(engine->take_structural_requests().empty());
  Stereo still = run(*engine, 256, {.in = dc(256, 0.5f)});
  CHECK(silent(std::vector<float>(still.r.begin() + 32, still.r.end())));
  for (size_t i = 32; i < still.l.size(); ++i)
    CHECK(std::abs(double(still.l[i]) - 0.125) <= 1e-6);
  CHECK(all_finite_local(still.l));
}

TEST_CASE("engine: a structural Patch edit prepares and swaps within two quanta") {
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  pmo::Patch patch = probe_patch().patch();
  pmo::NodeCache cache;
  auto engine = engine_from(patch, cache);
  Stereo out = run(*engine, 256, {.in = dc(256, 0.5f)});
  CHECK(all_finite_local(out.l));
  REQUIRE(t57::prepares.load() == 1);
  REQUIRE(t57::last_prepared.load() == 0);
  const long before = t57::prepares.load();
  set_mode(patch, 2.0);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  CHECK(t57::last_prepared.load() == 2);
  CHECK(t57::prepares.load() == before + 1);
  CHECK(t57::live.load() == 2);
  REQUIRE(engine->post_schedule(std::move(compiled.schedule)));
  Stereo swapped = run(*engine, 32, {.in = dc(32, 0.5f)});
  CHECK(t57::last_prepared.load() == 2);
  CHECK(swapped.r.back() > 0.0f);
  CHECK(swapped.r.back() < 2.0f);
  Stereo settled = run(*engine, 1024, {.in = dc(1024, 0.5f)});
  const float right = settled.r.back();
  const float left = settled.l.back();
  CHECK(std::abs(double(right) - 2.0) < 1e-4);
  CHECK(std::abs(double(left) - 0.375) < 1e-4);
  CHECK(all_finite_local(settled.l));
  CHECK(all_finite_local(settled.r));
  bool saw_old = false;
  while (std::unique_ptr<pmo::CompiledSchedule> old = engine->poll_replaced()) saw_old = true;
  CHECK(saw_old);
  CHECK(t57::live.load() == 1);
}

TEST_CASE("engine: a SIMD structural Choice prepares per Lane Group and swaps") {
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  pmo::Patch p;
  const pmo::LoadResult loaded = pmo::load_patch(R"({
    "format": 1,
    "settings": {"polyphony": 8, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "t57_simd_probe", "params": {"mode": 0}},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "in"}},
      {"from": {"module": 2, "outlet": "state"}, "to": {"module": 3, "inlet": "left"}}
    ],
    "exposed": [{"module": 2, "param": "mode", "slot": 0}]
  })", pmo::Registry::global(), p);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  pmo::NodeCache cache;
  auto engine = engine_from(p, cache);
  CHECK(t57::prepares.load() == 2);
  REQUIRE(t57::last_prepared.load() == 0);
  pmo::Event on;
  on.kind = pmo::Event::NoteOn;
  on.port = 0;
  on.channel = 0;
  on.key = 60;
  on.velocity = 0.8f;
  on.note_id = 1;
  Stereo out = run(*engine, 256, {.events = {on}});
  CHECK(silent(std::vector<float>(out.l.begin() + 32, out.l.end())));
  const long before = t57::prepares.load();
  Stereo changed = run(*engine, 128, {.events = {slot_event(0, 0, 1.0f)}});
  CHECK(t57::prepares.load() == before);
  CHECK(changed.l.back() == 0.0f);
  const std::vector<pmo::StructuralRequest> requests = engine->take_structural_requests();
  REQUIRE(requests.size() == 1);
  CHECK(requests[0].module == 2);
  CHECK(requests[0].param == 0);
  CHECK(requests[0].value == 2);
  for (pmo::PatchModule& m : p.modules)
    if (m.id == 2) m.params["mode"] = 2.0;
  pmo::CompileResult compiled = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  CHECK(t57::prepares.load() == before + 2);
  CHECK(t57::last_prepared.load() == 2);
  REQUIRE(engine->post_schedule(std::move(compiled.schedule)));
  run(*engine, 32);
  Stereo settled = run(*engine, 1024);
  CHECK(std::abs(double(settled.l.back()) - 2.0) < 1e-4);
  CHECK(t57::live.load() == 4);
  while (std::unique_ptr<pmo::CompiledSchedule> old = engine->poll_replaced()) {
  }
  CHECK(t57::live.load() == 2);
}

TEST_CASE("engine: the crossfade at a structural Module's Outlet is equal-power over 5 ms") {
  t57::tap.fill(0.0f);
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  pmo::Patch patch = Build(16, false)
                         .mod(1, "t57_probe", {{"mode", 1}})
                         .mod(2, "t57_tap")
                         .mod(3, "audio_out")
                         .cable(1, "state", 2, "in")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .patch();
  pmo::NodeCache cache;
  auto engine = engine_from(patch, cache);
  const int total = int(std::llround(0.005 * 48000.0));
  run(*engine, 128);
  for (size_t i = 0; i < 128; ++i) REQUIRE(t57::tap[i] == 1.0f);
  const long before = t57::prepares.load();
  set_module_mode(patch, 1, 2.0);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  CHECK(t57::prepares.load() == before + 1);
  REQUIRE(engine->post_schedule(std::move(compiled.schedule)));
  run(*engine, 512);
  for (int k : {0, 1, 2, 30, 60, 119, 120, 180, 238, 239}) {
    CAPTURE(k);
    const double t = fade_t(k, total) * kPi / 2.0;
    const double want = 1.0 * std::cos(t) + 2.0 * std::sin(t);
    CHECK(std::abs(double(t57::tap[128 + size_t(k)]) - want) < 1e-5);
  }
  for (int k : {240, 241, 300, 400}) {
    CAPTURE(k);
    CHECK(std::abs(double(t57::tap[128 + size_t(k)]) - 2.0) < 1e-6);
  }
}

TEST_CASE("engine: a fading structural instance reads the live Transport") {
  t57::tap.fill(0.0f);
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  pmo::Patch patch = Build(16, false)
                         .mod(1, "t57_transport", {{"mode", 0}})
                         .mod(2, "t57_tap")
                         .mod(3, "audio_out")
                         .cable(1, "out", 2, "in")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .patch();
  pmo::NodeCache cache;
  auto engine = engine_from(patch, cache);
  const int total = int(std::llround(0.005 * 48000.0));
  std::vector<float> in(16, 0.0f), l(16), r(16);
  const float* ins[2] = {in.data(), in.data()};
  float* outs[2] = {l.data(), r.data()};
  auto block = [&](double tempo, double beat) {
    const pmo::Transport transport{.tempo = tempo, .beat = beat, .playing = false};
    engine->process(ins, outs, 16, transport, {});
  };
  for (int b = 0; b < 4; ++b) block(90.0, 3.0);
  CHECK(std::abs(double(t57::tap[63]) - 390.0) < 1e-4);
  set_module_mode(patch, 1, 1.0);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  REQUIRE(engine->post_schedule(std::move(compiled.schedule)));
  block(90.0, 3.0);
  CHECK(std::abs(double(t57::tap[64]) - 390.0) < 1e-3);
  block(75.0, 5.0);
  for (int k : {0, 1, 7, 15}) {
    CAPTURE(k);
    const double t = fade_t(16 + k, total) * kPi / 2.0;
    const double want = 575.0 * std::cos(t);
    CHECK(std::abs(double(t57::tap[80 + size_t(k)]) - want) < 1e-3);
  }
}

TEST_CASE("engine: more than 512 pending structural requests are neither dropped nor misrouted") {
  constexpr int kModules = 513;
  Build b(16, false);
  b.mod(10000, "audio_out");
  for (int i = 1; i <= kModules; ++i)
    b.mod(uint32_t(i), "t57_probe", {{"mode", 0}}).cable(uint32_t(i), "state", 10000, "left");
  pmo::Patch patch = b.patch();
  pmo::NodeCache cache;
  auto engine = engine_from(patch, cache);
  std::vector<pmo::Event> events;
  events.reserve(kModules);
  for (int i = 1; i <= kModules; ++i)
    events.push_back(param_event(0, uint32_t(i), 0, float((i % 2) + 1)));
  run(*engine, 64, {.events = events});
  REQUIRE(engine->has_structural_request());
  const std::vector<pmo::StructuralRequest> requests = engine->take_structural_requests();
  CHECK(engine->full_structural_mailbox_posts() == 0);
  REQUIRE(requests.size() == size_t(kModules));
  std::vector<int> values(size_t(kModules + 1), 0);
  for (const pmo::StructuralRequest& request : requests) {
    REQUIRE(request.module >= 1);
    REQUIRE(request.module <= uint32_t(kModules));
    REQUIRE(request.param == 0);
    values[size_t(request.module)] = request.value;
  }
  for (int i = 1; i <= kModules; ++i) CHECK(values[size_t(i)] == (i % 2) + 1);
}

TEST_CASE("engine: a second structural swap within 5 ms chains the fade without a cut") {
  t57::tap.fill(0.0f);
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  pmo::Patch patch = Build(16, false)
                         .mod(1, "t57_probe", {{"mode", 0}})
                         .mod(2, "t57_tap")
                         .mod(3, "audio_out")
                         .cable(1, "state", 2, "in")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .patch();
  pmo::NodeCache cache;
  auto engine = engine_from(patch, cache);
  const int total = int(std::llround(0.005 * 48000.0));
  run(*engine, 64);
  set_module_mode(patch, 1, 1.0);
  pmo::CompileResult first = pmo::compile(patch, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
  REQUIRE(engine->post_schedule(std::move(first.schedule)));
  run(*engine, 16);
  for (int k = 0; k < 16; ++k) {
    const double want = std::sin(fade_t(k, total) * kPi / 2.0);
    CHECK(std::abs(double(t57::tap[64 + size_t(k)]) - want) < 1e-5);
  }
  set_module_mode(patch, 1, 2.0);
  pmo::CompileResult second = pmo::compile(patch, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(second.schedule != nullptr, second.error);
  REQUIRE(engine->post_schedule(std::move(second.schedule)));
  run(*engine, 512);
  auto b_out = [&](int p) {
    const int clamped = std::min(p, total - 1);
    return std::sin(fade_t(clamped, total) * kPi / 2.0);
  };
  for (int j : {0, 1, 8, 15, 16, 50, 127, 223, 224, 238, 239}) {
    CAPTURE(j);
    const double angle = fade_t(j, total) * kPi / 2.0;
    const double want = 2.0 * std::sin(angle) + b_out(16 + j) * std::cos(angle);
    CHECK(std::abs(double(t57::tap[80 + size_t(j)]) - want) < 1e-5);
  }
  for (int j : {240, 300, 400}) {
    CAPTURE(j);
    CHECK(std::abs(double(t57::tap[80 + size_t(j)]) - 2.0) < 1e-6);
  }
  CHECK(std::abs(double(t57::tap[80]) - double(t57::tap[79])) < 0.02);
}

TEST_CASE("engine: structural mailboxes are freed with retired schedules and never overflow") {
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  pmo::Patch patch = probe_patch().patch();
  pmo::NodeCache cache;
  auto engine = engine_from(patch, cache);
  CHECK(engine->live_structural_mailboxes() == 1);
  CHECK(engine->full_structural_mailbox_posts() == 0);
  for (int i = 0; i < 1000; ++i) {
    for (pmo::PatchModule& m : patch.modules)
      if (m.id == 2) m.params["gain"] = (i % 2) == 0 ? 0.5 : 1.0;
    pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0, &cache);
    REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
    REQUIRE(engine->post_schedule(std::move(compiled.schedule)));
    run(*engine, 32);
    bool returned = false;
    while (std::unique_ptr<pmo::CompiledSchedule> old = engine->poll_replaced()) returned = true;
    CHECK(returned);
    CHECK(engine->live_structural_mailboxes() <= 2);
    CHECK(engine->full_structural_mailbox_posts() == 0);
  }
  CHECK(engine->live_structural_mailboxes() == 1);
  CHECK(engine->full_structural_mailbox_posts() == 0);
}

TEST_CASE("engine: a failed schedule post leaves the NodeCache unchanged so the retry crossfades") {
  t57::tap.fill(0.0f);
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  const pmo::Patch patch = Build(16, false)
                               .mod(1, "t57_probe", {{"mode", 0}})
                               .mod(2, "t57_tap")
                               .mod(3, "audio_out")
                               .cable(1, "state", 2, "in")
                               .cable(2, "out", 3, "left")
                               .cable(2, "out", 3, "right")
                               .patch();
  pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
  pmo::CompileResult first = editor.build();
  REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
  auto engine = std::make_unique<pmo::Engine>(std::move(first.schedule), 128);
  run(*engine, 64);
  for (int i = 0; i < 64; ++i) {
    pmo::CompileResult filler = editor.build();
    REQUIRE_MESSAGE(filler.schedule != nullptr, filler.error);
    REQUIRE(engine->post_schedule(std::move(filler.schedule)));
  }
  REQUIRE(editor.set_parameter(1, "mode", 2.0));
  CHECK_FALSE(editor.flush(*engine));
  run(*engine, 128);
  while (engine->poll_replaced()) {
  }
  t57::tap.fill(0.0f);
  REQUIRE(editor.flush(*engine));
  run(*engine, 512);
  const int total = int(std::llround(0.005 * 48000.0));
  const double expected_mid = 2.0 * std::sin(fade_t(120, total) * kPi / 2.0);
  CAPTURE(t57::tap[192 + 120]);
  CAPTURE(expected_mid);
  CHECK(std::abs(double(t57::tap[192 + 120]) - expected_mid) < 1e-4);
}

TEST_CASE("engine: an unrelated live edit reuses unchanged Module data without fading Expression") {
  pmo::Patch patch = Build(16, false)
                         .mod(1, "t13_impulse", {{"at", 160.0}, {"level", 1.0}})
                         .mod(2, "expression")
                         .data(pmo::Json{{"expr", "a"}})
                         .mod(3, "t13_const", {{"value", 0.5}})
                         .mod(4, "t13_gain", {{"gain", 1.0}})
                         .mod(5, "audio_out")
                         .cable(1, "out", 2, "a")
                         .cable(2, "out", 5, "left")
                         .cable(3, "out", 4, "in")
                         .cable(4, "out", 5, "right")
                         .patch();
  pmo::NodeCache cache;
  auto engine = engine_from(patch, cache);
  run(*engine, 128, {.sizes = fixed(16)});
  for (pmo::PatchModule& m : patch.modules)
    if (m.id == 4) m.params["gain"] = 0.5;
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  REQUIRE(engine->post_schedule(std::move(compiled.schedule)));
  const Stereo after = run(*engine, 192, {.sizes = fixed(16)});
  CHECK(after.l[48] == doctest::Approx(1.0f).epsilon(1e-6));
}
