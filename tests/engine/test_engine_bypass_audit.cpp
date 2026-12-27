// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
#include "engine/t57.h"

#include <pmo/engine.h>
#include <pmo/registry.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace t13;

namespace {

constexpr double kTolerance = 1e-3;

struct RenderOut {
  std::vector<float> l, r;
};

double max_step(const std::vector<float>& x) {
  double worst = 0.0;
  for (size_t i = 1; i < x.size(); ++i)
    worst = std::max(worst, std::abs(double(x[i]) - double(x[i - 1])));
  return worst;
}

double max_step_both(const RenderOut& out) {
  return std::max(max_step(out.l), max_step(out.r));
}

double max_peak(const std::vector<float>& x) {
  double worst = 0.0;
  for (float v : x) worst = std::max(worst, std::abs(double(v)));
  return worst;
}

double max_peak_both(const RenderOut& out) {
  return std::max(max_peak(out.l), max_peak(out.r));
}

bool is_gate_or_pulse(std::string_view type) {
  return type == "edge" || type == "logic" || type == "chance" || type == "compare" ||
         type == "clock" || type == "random" || type == "rhythm" || type == "divider" ||
         type == "counter" || type == "gate_length" || type == "gate_delay" || type == "timer" ||
         type == "transport" || type == "quantizer" || type == "table" || type == "sequencer";
}

bool is_number_block(std::string_view type) {
  return type == "math" || type == "range" || type == "function" || type == "convert" ||
         type == "values" || type == "accumulate" || type == "statistics" || type == "select" ||
         type == "route" || type == "expression";
}

double allowed_step(double own, double peak) {
  if (peak <= 1.0) return std::sqrt(2.0) * own + kTolerance;
  const double fade_slope = 0.5 * kPi / (0.005 * 48000.0 - 1.0);
  return std::sqrt(2.0) * own + peak * (fade_slope + kTolerance);
}

uint32_t seed_for(std::string_view type, int mode) {
  uint32_t h = 2166136261u;
  for (unsigned char c : type) {
    h ^= c;
    h *= 16777619u;
  }
  h ^= uint32_t(mode);
  h *= 16777619u;
  return h;
}

RenderOut process_arrays(pmo::Engine& engine, const std::vector<float>& in_l,
                         const std::vector<float>& in_r, int offset, int frames,
                         std::span<const pmo::Event> events = {}) {
  std::vector<float> il(in_l.begin() + offset, in_l.begin() + offset + frames);
  std::vector<float> ir(in_r.begin() + offset, in_r.begin() + offset + frames);
  RenderOut out{std::vector<float>(size_t(frames), 99.0f), std::vector<float>(size_t(frames), 99.0f)};
  const float* in[2] = {il.data(), ir.data()};
  float* to[2] = {out.l.data(), out.r.data()};
  const pmo::Transport transport{};
  engine.process(in, to, frames, transport, events);
  return out;
}

void append(RenderOut& into, const RenderOut& part) {
  into.l.insert(into.l.end(), part.l.begin(), part.l.end());
  into.r.insert(into.r.end(), part.r.begin(), part.r.end());
}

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

pmo::PatchModule module_of(uint32_t id, std::string type, bool bypass = false) {
  pmo::PatchModule module;
  module.id = id;
  module.type = std::move(type);
  if (bypass) module.bypass = true;
  return module;
}

pmo::PatchCable cable_of(uint32_t from, std::string outlet, uint32_t to, std::string inlet, double amount = 1.0) {
  pmo::PatchCable cable;
  cable.from.module = from;
  cable.from.outlet = std::move(outlet);
  cable.to.module = to;
  cable.to.inlet = std::move(inlet);
  cable.amount = amount;
  return cable;
}

pmo::Patch wiring_patch(const std::string& type, bool feedback, uint32_t* extra_cable) {
  pmo::Patch patch;
  patch.settings.block_size = 16;
  patch.settings.safety_limiter = false;
  patch.modules.push_back(module_of(1, "audio_in"));
  patch.modules.push_back(module_of(2, type));
  patch.modules.push_back(module_of(3, "audio_out"));
  pmo::PatchModule post_l = module_of(5, "vca");
  post_l.params["gain"] = 0.1;
  pmo::PatchModule post_r = module_of(6, "vca");
  post_r.params["gain"] = 0.1;
  patch.modules.push_back(post_l);
  patch.modules.push_back(post_r);
  patch.modules.push_back(module_of(7, "vca"));
  patch.cables.push_back(cable_of(1, "left", 7, "in"));
  if (extra_cable != nullptr) *extra_cable = uint32_t(patch.cables.size() - 1);
  patch.cables.push_back(cable_of(5, "out", 3, "left"));
  patch.cables.push_back(cable_of(6, "out", 3, "right"));
  auto stereo = [&](const char* in_l, const char* in_r, const char* out_l, const char* out_r) {
    patch.cables.push_back(cable_of(1, "left", 2, in_l));
    patch.cables.push_back(cable_of(1, "right", 2, in_r));
    patch.cables.push_back(cable_of(2, out_l, 5, "in"));
    patch.cables.push_back(cable_of(2, out_r, 6, "in"));
    if (feedback) {
      patch.cables.push_back(cable_of(2, out_l, 2, in_l, 0.1));
      patch.cables.push_back(cable_of(2, out_r, 2, in_r, 0.1));
    }
  };
  auto mono = [&](const char* inlet, const char* outlet) {
    patch.cables.push_back(cable_of(1, "left", 2, inlet));
    patch.cables.push_back(cable_of(2, outlet, 5, "in"));
    patch.cables.push_back(cable_of(2, outlet, 6, "in"));
    if (feedback) patch.cables.push_back(cable_of(2, outlet, 2, inlet, 0.1));
  };
  if (type == "chorus" || type == "compressor" || type == "delay" || type == "eq" ||
      type == "phaser" || type == "reverb") {
    stereo("left", "right", "left", "right");
  } else if (type == "mixer") {
    stereo("in1_l", "in1_r", "left", "right");
  } else if (type == "modal" || type == "string") {
    patch.cables.push_back(cable_of(1, "left", 2, "in"));
    patch.cables.push_back(cable_of(2, "left", 5, "in"));
    patch.cables.push_back(cable_of(2, "right", 6, "in"));
    if (feedback) patch.cables.push_back(cable_of(2, "left", 2, "in", 0.1));
  } else if (type == "freq_shifter") {
    patch.cables.push_back(cable_of(1, "left", 2, "in"));
    patch.cables.push_back(cable_of(2, "up", 5, "in"));
    patch.cables.push_back(cable_of(2, "down", 6, "in"));
    if (feedback) patch.cables.push_back(cable_of(2, "up", 2, "in", 0.1));
  } else if (type == "accumulate" || type == "analog_filter" || type == "blown" ||
             type == "chance" || type == "comb" || type == "convert" || type == "curve" ||
             type == "drive" || type == "filter" || type == "function" || type == "hold" ||
             type == "meter" || type == "range" || type == "scope" || type == "slew" ||
             type == "statistics" || type == "vca") {
    mono("in", "out");
  } else if (type == "edge") {
    mono("in", "rise");
  } else if (type == "compare" || type == "expression" || type == "logic" || type == "math") {
    mono("a", "out");
  } else if (type == "select") {
    mono("in1", "out");
  } else if (type == "route") {
    mono("in", "out1");
  } else {
    const pmo::RegistryEntry* entry = pmo::Registry::global().find(type);
    if (type == "strike" || type == "envelope" || type == "segments")
      patch.cables.push_back(cable_of(1, "left", 2, "gate"));
    if (!entry->info->outlets.empty()) {
      const char* outlet = entry->info->outlets[0].id;
      patch.cables.push_back(cable_of(2, outlet, 5, "in"));
      patch.cables.push_back(cable_of(2, outlet, 6, "in"));
    }
  }
  return patch;
}

std::vector<float> make_signal(int kind, int frames, float rate = 48000.0f) {
  std::vector<float> x(size_t(frames), 0.0f);
  if (kind == 0) {
    std::fill(x.begin(), x.end(), 1.0f);
  } else if (kind == 1) {
    for (int i = 0; i < frames; ++i)
      x[size_t(i)] = float(std::sin(2.0 * 3.14159265358979323846 * 220.0 * double(i) / double(rate)));
  } else {
    std::mt19937 rng(0x5EEDu + uint32_t(kind));
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    for (float& v : x) v = dist(rng);
  }
  return x;
}

RenderOut static_render(const pmo::Patch& patch, const std::vector<float>& in_l,
                        const std::vector<float>& in_r, int warm, int frames) {
  auto engine = engine_of(patch);
  for (int at = 0; at < warm; at += 16)
    process_arrays(*engine, in_l, in_r, at, 16);
  RenderOut out;
  for (int at = warm; at < warm + frames; at += 16)
    append(out, process_arrays(*engine, in_l, in_r, at, 16));
  return out;
}

struct Target {
  uint32_t id = 0;
  uint32_t extra_cable = 0;
};

Target open_editor_engine(pmo::PatchEditor& editor, std::unique_ptr<pmo::Engine>& engine) {
  pmo::CompileResult compiled = editor.build();
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule));
  return {};
}

void step_check_engine(const pmo::Patch& patch, const std::vector<float>& in_l,
                       const std::vector<float>& in_r, int warm, int frames, bool mixed,
                       std::string_view type = {}) {
  const RenderOut active = static_render(patch, in_l, in_r, warm, frames);
  pmo::Patch bypass_patch = patch;
  set_bypass_field(bypass_patch, 2, true);
  const RenderOut bypass = static_render(bypass_patch, in_l, in_r, warm, frames);
  double peak = std::max(max_peak_both(active), max_peak_both(bypass));
  double own = std::max(max_step_both(active), max_step_both(bypass));
  pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
  std::unique_ptr<pmo::Engine> engine;
  open_editor_engine(editor, engine);
  for (int at = 0; at < warm; at += 16)
    process_arrays(*engine, in_l, in_r, at, 16);
  RenderOut out;
  bool bypassed = false;
  int extra_cable = 0;
  for (size_t i = 0; i < patch.cables.size(); ++i)
    if (patch.cables[i].from.module == 1 && patch.cables[i].to.module == 7 && patch.cables[i].to.inlet == "in")
      extra_cable = int(i);
  std::mt19937 rng(77u);
  int next_toggle = 200 + int(rng() % 600u);
  int next_edit = 700 + int(rng() % 700u);
  int toggle_count = 0;
  for (int at = warm; at < warm + frames; at += 16) {
    const int local = at - warm;
    bool did_toggle = false;
    if (local >= next_toggle) {
      bypassed = !bypassed;
      REQUIRE(editor.set_bypass(2, bypassed));
      REQUIRE(editor.flush(*engine));
      if (!bypassed) {
        const std::vector<float> tail_in_l(in_l.begin() + at, in_l.end());
        const std::vector<float> tail_in_r(in_r.begin() + at, in_r.end());
        const RenderOut restarted = static_render(patch, tail_in_l, tail_in_r, 0, frames - local);
        own = std::max(own, max_step_both(restarted));
      }
      did_toggle = true;
      ++toggle_count;
      next_toggle = local + 200 + int(rng() % 1800u);
    }
    if (mixed && (local >= next_edit || (did_toggle && toggle_count % 2 == 0))) {
      REQUIRE(editor.set_cable_amount(size_t(extra_cable), (toggle_count % 2 == 0) ? 0.5 : 1.0));
      REQUIRE(editor.flush(*engine));
      next_edit = local + 500 + int(rng() % 1500u);
    }
    append(out, process_arrays(*engine, in_l, in_r, at, 16));
  }
  REQUIRE(toggle_count >= 2);
  const double allowed = allowed_step(own, peak);
  if (is_gate_or_pulse(type)) {
    const double gate_allowed = allowed_step(std::max(own, peak), peak);
    CAPTURE(max_step_both(out));
    CAPTURE(gate_allowed);
    CHECK(max_step_both(out) <= gate_allowed);
    return;
  }
  CAPTURE(max_step_both(out));
  CAPTURE(allowed);
  CHECK(max_step_both(out) <= allowed);
}

}

TEST_CASE("bypass audit: feedback reads the old Outlet on the toggle block") {
  pmo::Patch patch = Build(16, false)
                         .mod(1, "audio_in")
                         .mod(2, "vca", {{"gain", 1.0}})
                         .mod(3, "audio_out")
                         .cable(1, "left", 2, "in")
                         .cable(2, "out", 2, "in", 0.6)
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .patch();
  pmo::NodeCache cache;
  auto engine = engine_of(patch, &cache);
  std::vector<float> in(4096, 0.015f);
  RenderOut warm;
  for (int at = 0; at < 1024; at += 16)
    process_arrays(*engine, in, in, at, 16);
  apply_bypass(patch, cache, *engine, 2, true);
  RenderOut out;
  for (int at = 1024; at < 4096; at += 16)
    append(out, process_arrays(*engine, in, in, at, 16));
  CHECK(std::abs(double(out.l.back()) - 0.0375) < 1e-4);
  CAPTURE(max_step(out.l));
  CHECK(max_step(out.l) <= kTolerance);
  apply_bypass(patch, cache, *engine, 2, false);
  RenderOut back;
  for (int at = 0; at < 1024; at += 16)
    append(back, process_arrays(*engine, in, in, at, 16));
  CHECK(std::abs(double(back.l.back()) - 0.0375) < 1e-4);
  CAPTURE(max_step(back.l));
  CHECK(max_step(back.l) <= kTolerance);
}

TEST_CASE("bypass audit: a Cable Amount edit inside the fade carries the fade") {
  pmo::Patch patch = Build(16, false)
                         .mod(1, "audio_in")
                         .mod(2, "vca", {{"gain", 0.5}})
                         .mod(3, "audio_out")
                         .mod(4, "vca", {{"gain", 0.5}})
                         .cable(1, "left", 2, "in")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .cable(1, "left", 4, "in")
                         .patch();
  std::vector<float> in(1024, 0.1f);
  pmo::PatchEditor reference_editor(patch, pmo::Registry::global(), 48000.0);
  std::unique_ptr<pmo::Engine> reference_engine;
  open_editor_engine(reference_editor, reference_engine);
  for (int at = 0; at < 64; at += 16)
    process_arrays(*reference_engine, in, in, at, 16);
  REQUIRE(reference_editor.set_bypass(2, true));
  REQUIRE(reference_editor.flush(*reference_engine));
  RenderOut reference;
  for (int at = 64; at < 1024; at += 16)
    append(reference, process_arrays(*reference_engine, in, in, at, 16));

  pmo::Patch edited = Build(16, false)
                          .mod(1, "audio_in")
                          .mod(2, "vca", {{"gain", 0.5}})
                          .mod(3, "audio_out")
                          .mod(4, "vca", {{"gain", 0.5}})
                          .cable(1, "left", 2, "in")
                          .cable(2, "out", 3, "left")
                          .cable(2, "out", 3, "right")
                          .cable(1, "left", 4, "in")
                          .patch();
  pmo::PatchEditor editor(edited, pmo::Registry::global(), 48000.0);
  std::unique_ptr<pmo::Engine> engine;
  open_editor_engine(editor, engine);
  for (int at = 0; at < 64; at += 16)
    process_arrays(*engine, in, in, at, 16);
  REQUIRE(editor.set_bypass(2, true));
  REQUIRE(editor.flush(*engine));
  RenderOut actual;
  append(actual, process_arrays(*engine, in, in, 64, 16));
  REQUIRE(editor.set_cable_amount(3, 0.5));
  REQUIRE(editor.flush(*engine));
  for (int at = 80; at < 1024; at += 16)
    append(actual, process_arrays(*engine, in, in, at, 16));
  CHECK(first_difference(actual.l, reference.l) == -1);
  CHECK(first_difference(actual.r, reference.r) == -1);
}

TEST_CASE("bypass audit: two queued edits in the same buffer carry the fade") {
  pmo::Patch patch = Build(16, false)
                         .mod(1, "audio_in")
                         .mod(2, "vca", {{"gain", 0.5}})
                         .mod(3, "audio_out")
                         .mod(4, "vca", {{"gain", 0.5}})
                         .cable(1, "left", 2, "in")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .cable(1, "left", 4, "in")
                         .patch();
  std::vector<float> in(1024, 0.1f);
  pmo::PatchEditor reference_editor(patch, pmo::Registry::global(), 48000.0);
  std::unique_ptr<pmo::Engine> reference_engine;
  open_editor_engine(reference_editor, reference_engine);
  for (int at = 0; at < 64; at += 16)
    process_arrays(*reference_engine, in, in, at, 16);
  REQUIRE(reference_editor.set_bypass(2, true));
  REQUIRE(reference_editor.flush(*reference_engine));
  RenderOut reference;
  for (int at = 64; at < 1024; at += 16)
    append(reference, process_arrays(*reference_engine, in, in, at, 16));

  pmo::Patch edited = Build(16, false)
                          .mod(1, "audio_in")
                          .mod(2, "vca", {{"gain", 0.5}})
                          .mod(3, "audio_out")
                          .mod(4, "vca", {{"gain", 0.5}})
                          .cable(1, "left", 2, "in")
                          .cable(2, "out", 3, "left")
                          .cable(2, "out", 3, "right")
                          .cable(1, "left", 4, "in")
                          .patch();
  pmo::PatchEditor editor(edited, pmo::Registry::global(), 48000.0);
  std::unique_ptr<pmo::Engine> engine;
  open_editor_engine(editor, engine);
  for (int at = 0; at < 64; at += 16)
    process_arrays(*engine, in, in, at, 16);
  REQUIRE(editor.set_bypass(2, true));
  REQUIRE(editor.flush(*engine));
  REQUIRE(editor.set_cable_amount(3, 0.5));
  REQUIRE(editor.flush(*engine));
  RenderOut actual;
  for (int at = 64; at < 1024; at += 16)
    append(actual, process_arrays(*engine, in, in, at, 16));
  CHECK(first_difference(actual.l, reference.l) == -1);
  CHECK(first_difference(actual.r, reference.r) == -1);
}

TEST_CASE("bypass audit: a second bypass in the same buffer has no cut") {
  pmo::Patch patch = Build(16, false)
                         .mod(1, "audio_in")
                         .mod(2, "vca", {{"gain", 0.5}})
                         .mod(3, "audio_out")
                         .cable(1, "left", 2, "in")
                         .cable(2, "out", 3, "left")
                         .cable(2, "out", 3, "right")
                         .patch();
  pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
  std::unique_ptr<pmo::Engine> engine;
  open_editor_engine(editor, engine);
  std::vector<float> in(1024, 0.1f);
  for (int at = 0; at < 64; at += 16)
    process_arrays(*engine, in, in, at, 16);
  REQUIRE(editor.set_bypass(2, true));
  REQUIRE(editor.flush(*engine));
  REQUIRE(editor.set_bypass(2, false));
  REQUIRE(editor.flush(*engine));
  RenderOut out;
  for (int at = 64; at < 1024; at += 16)
    append(out, process_arrays(*engine, in, in, at, 16));
  CAPTURE(max_step(out.l));
  CHECK(max_step(out.l) <= kTolerance);
  CHECK(std::abs(double(out.l.back()) - 0.05) < 1e-4);
}

TEST_CASE("bypass audit: a structural fade carries through an unrelated edit") {
  pmo::Patch patch = Build(16, false)
                         .mod(1, "t57_probe", {{"mode", 1}})
                         .mod(2, "audio_out")
                         .mod(3, "t13_const", {{"value", 0.1}})
                         .mod(4, "t13_gain", {{"gain", 1.0}})
                         .cable(1, "state", 2, "left")
                         .cable(1, "state", 2, "right")
                         .cable(3, "out", 4, "in")
                         .patch();
  pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
  std::unique_ptr<pmo::Engine> engine;
  open_editor_engine(editor, engine);
  std::vector<float> zeros(1024, 0.0f);
  for (int at = 0; at < 64; at += 16)
    process_arrays(*engine, zeros, zeros, at, 16);
  REQUIRE(editor.set_parameter(1, "mode", 2.0));
  REQUIRE(editor.flush(*engine));
  RenderOut first;
  append(first, process_arrays(*engine, zeros, zeros, 64, 16));
  REQUIRE(editor.set_parameter(3, "value", 0.2));
  REQUIRE(editor.flush(*engine));
  RenderOut out;
  for (int at = 80; at < 592; at += 16)
    append(out, process_arrays(*engine, zeros, zeros, at, 16));
  RenderOut all = first;
  append(all, out);
  const int total = int(std::llround(0.005 * 48000.0));
  for (int k : {0, 1, 2, 15, 16, 17, 30, 60, 119, 120, 180, 238, 239}) {
    CAPTURE(k);
    const double t = double(k) / double(total - 1) * kPi / 2.0;
    const double want = 1.0 * std::cos(t) + 2.0 * std::sin(t);
    CHECK(std::abs(double(all.l[size_t(16 + k)]) - want) < 1e-5);
  }
  for (int k : {240, 241, 300}) {
    CAPTURE(k);
    CHECK(std::abs(double(all.l[size_t(16 + k)]) - 2.0) < 1e-5);
  }
}

TEST_CASE("bypass audit: returning Module input fades for Delay, Modal and Chorus") {
  struct Case {
    const char* type;
    int capture_frames;
  };
  const Case cases[] = {{"delay", 15000}, {"modal", 6000}, {"chorus", 6000}};
  const int warm = 1024;
  const int bypassed_frames = 20000;
  for (const Case& c : cases) {
    CAPTURE(c.type);
    pmo::Patch patch;
    patch.settings.block_size = 16;
    patch.settings.safety_limiter = false;
    patch.modules.push_back(module_of(1, "audio_in"));
    patch.modules.push_back(module_of(2, c.type));
    patch.modules.push_back(module_of(3, "audio_out"));
    pmo::PatchCable left_in, right_in, left_out, right_out;
    if (std::string_view(c.type) == "modal") {
      left_in = cable_of(1, "left", 2, "in");
      left_out = cable_of(2, "left", 3, "left");
      right_out = cable_of(2, "right", 3, "right");
      patch.cables.push_back(left_in);
      patch.cables.push_back(left_out);
      patch.cables.push_back(right_out);
    } else {
      left_in = cable_of(1, "left", 2, "left");
      right_in = cable_of(1, "right", 2, "right");
      left_out = cable_of(2, "left", 3, "left");
      right_out = cable_of(2, "right", 3, "right");
      patch.cables.push_back(left_in);
      patch.cables.push_back(right_in);
      patch.cables.push_back(left_out);
      patch.cables.push_back(right_out);
    }
    pmo::NodeCache cache;
    auto engine = engine_of(patch, &cache);
    const int total = warm + bypassed_frames + c.capture_frames + 64;
    std::vector<float> in(size_t(total), 0.0f);
    for (int i = 0; i < total; ++i)
      in[size_t(i)] = float(0.125 * std::sin(2.0 * 3.14159265358979323846 * 220.0 * double(i) / 48000.0));
    for (int at = 0; at < warm; at += 16) process_arrays(*engine, in, in, at, 16);
    apply_bypass(patch, cache, *engine, 2, true);
    for (int at = warm; at < warm + bypassed_frames; at += 16)
      process_arrays(*engine, in, in, at, 16);
    apply_bypass(patch, cache, *engine, 2, false);
    RenderOut out;
    for (int at = warm + bypassed_frames; at < warm + bypassed_frames + c.capture_frames; at += 16)
      append(out, process_arrays(*engine, in, in, at, 16));
    const double own = double(0.125) * 2.0 * 3.14159265358979323846 * 220.0 / 48000.0;
    pmo::Patch ref = patch;
    auto ref_engine = engine_of(ref);
    for (int at = 0; at < warm; at += 16) process_arrays(*ref_engine, in, in, at, 16);
    RenderOut ref_out;
    for (int at = warm; at < warm + c.capture_frames; at += 16)
      append(ref_out, process_arrays(*ref_engine, in, in, at, 16));
    CAPTURE(max_step_both(out));
    CHECK(max_step_both(out) <= std::max(own, max_step_both(ref_out)) + kTolerance);
  }
}

namespace {

struct ToggleSteps {
  double on = 0.0;
  double off = 0.0;
};

void process_tracked(pmo::Engine& engine, const std::vector<float>& in, int& pos, int frames, float& prev_l,
                     float& prev_r, double& worst) {
  for (int at = pos; at < pos + frames; at += 16) {
    RenderOut part = process_arrays(engine, in, in, at, 16);
    for (float value : part.l) {
      worst = std::max(worst, std::abs(double(value) - double(prev_l)));
      prev_l = value;
    }
    for (float value : part.r) {
      worst = std::max(worst, std::abs(double(value) - double(prev_r)));
      prev_r = value;
    }
  }
  pos += frames;
}

ToggleSteps toggle_steps(const pmo::Patch& patch, const std::vector<float>& in, int warm, int span) {
  pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
  std::unique_ptr<pmo::Engine> engine;
  open_editor_engine(editor, engine);
  int pos = 0;
  float prev_l = 0.0f;
  float prev_r = 0.0f;
  double ignored = 0.0;
  process_tracked(*engine, in, pos, warm, prev_l, prev_r, ignored);
  REQUIRE(editor.set_bypass(2, true));
  REQUIRE(editor.flush(*engine));
  ToggleSteps steps;
  process_tracked(*engine, in, pos, span, prev_l, prev_r, steps.on);
  process_tracked(*engine, in, pos, span, prev_l, prev_r, ignored);
  REQUIRE(editor.set_bypass(2, false));
  REQUIRE(editor.flush(*engine));
  process_tracked(*engine, in, pos, span, prev_l, prev_r, steps.off);
  return steps;
}

void apply_param_set(pmo::Patch& patch, const pmo::ModuleInfo& info, int mode, std::mt19937& rng) {
  if (mode == 0) return;
  for (pmo::PatchModule& module : patch.modules) {
    if (module.id != 2) continue;
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (const pmo::ParamInfo& param : info.params) {
      float value = param.def;
      if (mode == 1) {
        value = param.min;
      } else if (mode == 2) {
        value = param.max;
      } else if (param.unit == pmo::Unit::Choice) {
        const int lo = int(std::lround(param.min));
        const int hi = int(std::lround(param.max));
        std::uniform_int_distribution<int> choice(lo, hi);
        value = float(choice(rng));
      } else {
        value = param.min + unit(rng) * (param.max - param.min);
      }
      module.params[param.id] = value;
    }
  }
}

}

TEST_CASE("bypass audit: every Module toggles smoothly with random and extreme Parameters in both directions") {
  const std::vector<std::string> expected = {
      "accumulate", "additive", "analog_filter", "analog_osc", "audio_in", "audio_out", "blown",
      "cc_in", "chance", "chorus", "clock", "comb", "compare", "compressor", "convert", "counter",
      "crossfade", "curve", "delay", "divider", "drive", "edge", "envelope", "eq", "expression",
      "filter", "follower", "freq_shifter", "function", "gate_delay", "gate_length", "hold", "lfo",
      "logic", "math", "meter", "mid_side", "mixer", "modal", "noise", "note_in", "one_pole",
      "operator", "pan", "particles", "phaser", "quantizer", "random", "range", "reverb", "rhythm",
      "route", "scope", "segments", "select", "sequencer", "slew", "statistics", "strike", "string",
      "table", "timer", "transport", "values", "vca", "voice_mix", "wavetable"};
  const int warm = 512;
  const int span = 512;
  for (const std::string& type : expected) {
    CAPTURE(type);
    const pmo::RegistryEntry* entry = pmo::Registry::global().find(type);
    REQUIRE(entry != nullptr);
    if (type == "audio_in" || type == "audio_out" || type == "note_in" || type == "voice_mix") continue;
    double largest_on = 0.0;
    double largest_off = 0.0;
    double largest_ratio = 0.0;
    for (int mode = 0; mode < 5; ++mode) {
      CAPTURE(mode);
      std::mt19937 rng(seed_for(type, mode));
      pmo::Patch patch = wiring_patch(type, false, nullptr);
      apply_param_set(patch, *entry->info, mode, rng);
      const int total = warm + span * 4 + 64;
      const std::vector<float> in = make_signal(1, total);
      const ToggleSteps steps = toggle_steps(patch, in, warm, span);
      pmo::Patch bypass_patch = patch;
      set_bypass_field(bypass_patch, 2, true);
      const RenderOut active = static_render(patch, in, in, warm, span);
      const RenderOut bypass = static_render(bypass_patch, in, in, warm, span);
      const std::vector<float> silence(in.size(), 0.0f);
      const RenderOut undriven = static_render(patch, silence, silence, warm, span);
      const std::vector<float> tail_in(in.begin() + warm + 2 * span, in.end());
      const RenderOut restarted = static_render(patch, tail_in, tail_in, 0, span);
      double own = std::max({max_step_both(active), max_step_both(bypass), max_step_both(undriven),
                             max_step_both(restarted)});
      double peak = std::max({max_peak_both(active), max_peak_both(bypass), max_peak_both(undriven)});
      if (is_gate_or_pulse(type)) {
        const RenderOut active_full = static_render(patch, in, in, 0, warm + span * 4);
        own = std::max({own, max_step_both(active_full), max_peak_both(active_full)});
        peak = std::max(peak, max_peak_both(active_full));
      }
      const double allowed = allowed_step(own, peak);
      largest_on = std::max(largest_on, steps.on);
      largest_off = std::max(largest_off, steps.off);
      largest_ratio = std::max(largest_ratio, std::max(steps.on, steps.off) / allowed);
      CAPTURE(steps.on);
      CAPTURE(steps.off);
      CAPTURE(allowed);
      CHECK(steps.on <= allowed);
      CHECK(steps.off <= allowed);
    }
    MESSAGE("BENCH bypass_param_audit type=" << type << " on=" << largest_on << " off=" << largest_off
                                             << " worst_ratio=" << largest_ratio);
  }
}

TEST_CASE("bypass audit: every registered Module toggles smoothly across signals, edits and feedback") {
  const bool with_feedback = true;
  const std::vector<std::string> expected = {
      "accumulate", "additive", "analog_filter", "analog_osc", "audio_in", "audio_out", "blown",
      "cc_in", "chance", "chorus", "clock", "comb", "compare", "compressor", "convert", "counter",
      "crossfade", "curve", "delay", "divider", "drive", "edge", "envelope", "eq", "expression",
      "filter", "follower", "freq_shifter", "function", "gate_delay", "gate_length", "hold", "lfo",
      "logic", "math", "meter", "mid_side", "mixer", "modal", "noise", "note_in", "one_pole",
      "operator", "pan", "particles", "phaser", "quantizer", "random", "range", "reverb", "rhythm",
      "route", "scope", "segments", "select", "sequencer", "slew", "statistics", "strike", "string",
      "table", "timer", "transport", "values", "vca", "voice_mix", "wavetable"};
  for (const std::string& type : expected) {
    CAPTURE(type);
    const pmo::RegistryEntry* entry = pmo::Registry::global().find(type);
    REQUIRE(entry != nullptr);
    if (type == "audio_in" || type == "audio_out" || type == "note_in" || type == "voice_mix") {
      pmo::Patch patch = wiring_patch(type, false, nullptr);
      pmo::PatchEditor editor(patch, pmo::Registry::global(), 48000.0);
      CHECK_FALSE(editor.set_bypass(2, true));
      CHECK_FALSE(editor.set_bypass(2, false));
      continue;
    }
    uint32_t extra_cable = 0;
    pmo::Patch patch = wiring_patch(type, with_feedback, &extra_cable);
    const int warm = 512;
    const int frames = 12000;
    const int total = warm + frames;
    const bool mixed = !is_number_block(type) && !is_gate_or_pulse(type);
    for (int kind = 0; kind < 3; ++kind) {
      CAPTURE(kind);
      std::vector<float> in = make_signal(kind, total);
      step_check_engine(patch, in, in, warm, frames, mixed, type);
    }
  }
}
