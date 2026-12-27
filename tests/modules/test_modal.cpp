// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/engine.h>
#include <pmo/modetable.h>
#include <pmo/patch.h>
#include <pmo/testing/module_rig.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "module_checks.h"
#include "modal/modal.h"
#include "strike/strike.h"

namespace {

using pmo::Json;
using pmo::analyze::Peak;
using pmo::analyze::PeakOptions;
using pmo::modal::Modal;
using pmo::modal::ModalScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using namespace pmot::module_checks;

constexpr double kPi = 3.14159265358979323846;

struct Settings {
  std::array<float, Modal::info.params.size()> values;
  Settings() {
    for (size_t i = 0; i < values.size(); ++i) values[i] = Modal::info.params[i].def;
  }
  Settings& set(int p, float v) {
    values[size_t(p)] = v;
    return *this;
  }
};

Json one_mode(double ratio = 1.0, double gain = 1.0, double t60 = 1.0, const char* shape = "none") {
  return Json{{"format", 1}, {"shape", shape}, {"modes", {{{"ratio", ratio}, {"gain", gain}, {"t60", t60}}}}};
}

Json fixed_mode(double hz, double gain = 1.0, double t60 = 1.0) {
  return Json{{"format", 1}, {"shape", "none"}, {"modes", {{{"hz", hz}, {"gain", gain}, {"t60", t60}}}}};
}

int rounded_frames(double seconds, float fs, int block = 16) {
  return std::max(block, int(std::ceil(seconds * double(fs) / block)) * block);
}

RigResult render(const Json& table, int frames, float fs, const Settings& settings,
                 const LaneSignals* input = nullptr, int block = 16) {
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = block, .sample_rate = fs, .seed = 34});
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  if (input) {
    in = *input;
  } else {
    in[0][0] = 1.0f;
  }
  rig.set_inlet(Modal::kIn, in);
  for (size_t p = 0; p < settings.values.size(); ++p)
    rig.set_param(int(p), const_lanes(1, frames, settings.values[p]));
  rig.set_data(table.dump());
  return rig.run(frames);
}

PeakOptions analysis_options(bool t60 = false) {
  PeakOptions opt;
  opt.min_level_db = -150.0;
  opt.max_peaks = 128;
  opt.measure_t60 = t60;
  opt.t60_to_db = -40.0;
  return opt;
}

std::optional<Peak> nearest_peak(const std::vector<float>& x, float fs, double hz, bool t60 = false) {
  const auto peaks = pmo::analyze::find_peaks(x, fs, analysis_options(t60));
  const Peak* best = nullptr;
  double distance = std::numeric_limits<double>::infinity();
  for (const Peak& p : peaks) {
    const double d = std::abs(1200.0 * std::log2(p.freq_hz / hz));
    if (d < distance) {
      distance = d;
      best = &p;
    }
  }
  if (!best || distance > 100.0 || (t60 && !std::isfinite(best->t60_s))) return std::nullopt;
  return *best;
}

double cents(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

double note_for_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

Json shipped(const std::string& name) {
  std::ifstream in(std::string(PMO_MODETABLE_DIR) + "/" + name + ".json");
  REQUIRE(in.good());
  return Json::parse(in);
}

std::vector<float> swap_tables_between_blocks() {
  constexpr int kFrames = 16384;
  constexpr int kBlock = 16;
  constexpr int kSwap = 8192;
  auto a = pmo::modetable::parse(one_mode(1.0));
  auto b = pmo::modetable::parse(Json{{"format", 1}, {"shape", "none"},
      {"modes", {{{"ratio", 1.0}, {"gain", 0.4}, {"t60", 1.0}},
                  {{"ratio", 2.0}, {"gain", 0.2}, {"t60", 0.5}}}}});
  auto instance = pmo::entry_of<Modal>().make(1);
  instance->prepare(pmo::Setup{48000.0f, kBlock});
  instance->reset(0, pmo::kAllLanes);
  std::vector<pmo::f4> in(kBlock, pmo::f4(0.0f));
  std::vector<std::vector<pmo::f4>> params(Modal::info.params.size(),
      std::vector<pmo::f4>(kBlock, pmo::f4(0.0f)));
  for (size_t p = 0; p < params.size(); ++p)
    for (pmo::f4& v : params[p]) v = pmo::f4(Modal::info.params[p].def);
  for (pmo::f4& v : params[Modal::kPitch]) v = pmo::f4(33.0f);
  for (pmo::f4& v : params[Modal::kDecay]) v = pmo::f4(2.0f);
  std::vector<pmo::f4> left(kBlock), right(kBlock);
  const pmo::f4* ins[] = {in.data()};
  std::vector<const pmo::f4*> param_ptrs(params.size());
  for (size_t p = 0; p < params.size(); ++p) param_ptrs[p] = params[p].data();
  pmo::f4* outs[] = {left.data(), right.data()};
  bool connected = true;
  pmo::LaneBits steady[Modal::info.params.size()];
  std::fill(std::begin(steady), std::end(steady), pmo::kAllLanes);
  pmo::Rng rng[4];
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = kBlock;
  signals.inlets = ins;
  signals.connected = &connected;
  signals.params = param_ptrs.data();
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rng;
  signals.transport = &transport;
  std::vector<float> out(kFrames, 0.0f);
  for (int base = 0; base < kFrames; base += kBlock) {
    if (base == 0) in[0] = pmo::f4(1.0f);
    else in[0] = pmo::f4(0.0f);
    signals.data = base < kSwap ? static_cast<const void*>(a.get()) : static_cast<const void*>(b.get());
    instance->process(0, 1, signals);
    for (int i = 0; i < kBlock; ++i) out[size_t(base + i)] = left[size_t(i)][0];
  }
  return out;
}

uint64_t output_hash(const RigResult& r) {
  uint64_t h = 1469598103934665603ull;
  for (size_t o = 0; o < 2; ++o)
    for (float x : r.outlets[o][0]) {
      uint32_t u = 0;
      std::memcpy(&u, &x, sizeof(u));
      h ^= u;
      h *= 1099511628211ull;
    }
  return h;
}

Json with_table_b(Json a, const Json& b) {
  a["table_b"] = b;
  return a;
}

std::shared_ptr<const pmo::modetable::Table> load_table(const Json& data) {
  return Modal::load(data, pmo::Setup{48000.0f, 16});
}

std::shared_ptr<const pmo::modetable::Table> combine_tables(
    const std::shared_ptr<const pmo::modetable::Table>& a,
    const std::shared_ptr<const pmo::modetable::Table>& b) {
  auto combined = std::make_shared<pmo::modetable::Table>(*a);
  combined->table_b = b;
  return combined;
}

std::vector<float> render_switched(
    const std::vector<std::shared_ptr<const pmo::modetable::Table>>& tables,
    const std::vector<int>& segments, const Settings& settings) {
  constexpr int kBlock = 16;
  int total = 0;
  for (int frames : segments) total += frames;
  auto instance = pmo::entry_of<Modal>().make(1);
  instance->prepare(pmo::Setup{48000.0f, kBlock});
  instance->reset(0, pmo::kAllLanes);
  std::vector<pmo::f4> in(kBlock, pmo::f4(0.0f));
  std::vector<std::vector<pmo::f4>> params(Modal::info.params.size(),
      std::vector<pmo::f4>(kBlock, pmo::f4(0.0f)));
  for (size_t p = 0; p < params.size(); ++p)
    for (pmo::f4& v : params[p]) v = pmo::f4(settings.values[p]);
  std::vector<pmo::f4> left(kBlock), right(kBlock);
  const pmo::f4* ins[] = {in.data()};
  std::vector<const pmo::f4*> param_ptrs(params.size());
  for (size_t p = 0; p < params.size(); ++p) param_ptrs[p] = params[p].data();
  pmo::f4* outs[] = {left.data(), right.data()};
  bool connected = true;
  pmo::LaneBits steady[Modal::info.params.size()];
  std::fill(std::begin(steady), std::end(steady), pmo::kAllLanes);
  pmo::Rng rng[4];
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = kBlock;
  signals.inlets = ins;
  signals.connected = &connected;
  signals.params = param_ptrs.data();
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rng;
  signals.transport = &transport;
  std::vector<float> out(size_t(total), 0.0f);
  int base = 0;
  int segment = 0;
  int segment_end = segments.empty() ? 0 : segments[0];
  while (base < total) {
    while (base >= segment_end && segment + 1 < int(segments.size())) {
      ++segment;
      segment_end += segments[size_t(segment)];
    }
    std::fill(in.begin(), in.end(), pmo::f4(0.0f));
    if (base == 0) in[0] = pmo::f4(1.0f);
    signals.data = tables[size_t(segment)].get();
    instance->process(0, 1, signals);
    for (int i = 0; i < kBlock; ++i) out[size_t(base + i)] = left[size_t(i)][0];
    base += kBlock;
  }
  return out;
}

std::vector<float> render_switched_b(
    const std::shared_ptr<pmo::modetable::Table>& base_table,
    const std::vector<std::shared_ptr<const pmo::modetable::Table>>& b_tables,
    const std::vector<int>& segments, const Settings& settings) {
  constexpr int kBlock = 16;
  int total = 0;
  for (int frames : segments) total += frames;
  auto instance = pmo::entry_of<Modal>().make(1);
  instance->prepare(pmo::Setup{48000.0f, kBlock});
  instance->reset(0, pmo::kAllLanes);
  std::vector<pmo::f4> in(kBlock, pmo::f4(0.0f));
  std::vector<std::vector<pmo::f4>> params(Modal::info.params.size(),
      std::vector<pmo::f4>(kBlock, pmo::f4(0.0f)));
  for (size_t p = 0; p < params.size(); ++p)
    for (pmo::f4& v : params[p]) v = pmo::f4(settings.values[p]);
  std::vector<pmo::f4> left(kBlock), right(kBlock);
  const pmo::f4* ins[] = {in.data()};
  std::vector<const pmo::f4*> param_ptrs(params.size());
  for (size_t p = 0; p < params.size(); ++p) param_ptrs[p] = params[p].data();
  pmo::f4* outs[] = {left.data(), right.data()};
  bool connected = true;
  pmo::LaneBits steady[Modal::info.params.size()];
  std::fill(std::begin(steady), std::end(steady), pmo::kAllLanes);
  pmo::Rng rng[4];
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = kBlock;
  signals.inlets = ins;
  signals.connected = &connected;
  signals.params = param_ptrs.data();
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rng;
  signals.transport = &transport;
  std::vector<float> out(size_t(total), 0.0f);
  int base = 0;
  int segment = 0;
  int segment_end = segments.empty() ? 0 : segments[0];
  while (base < total) {
    while (base >= segment_end && segment + 1 < int(segments.size())) {
      ++segment;
      segment_end += segments[size_t(segment)];
    }
    std::fill(in.begin(), in.end(), pmo::f4(0.0f));
    if (base == 0) in[0] = pmo::f4(1.0f);
    base_table->table_b = b_tables[size_t(segment)];
    signals.data = base_table.get();
    instance->process(0, 1, signals);
    for (int i = 0; i < kBlock; ++i) out[size_t(base + i)] = left[size_t(i)][0];
    base += kBlock;
  }
  return out;
}

constexpr int kLevelBlock = 16;
constexpr float kLevelRate = 48000.0f;
constexpr int kLevelFrames = 4 * 48000;

double db20(double amplitude) { return 20.0 * std::log10(std::max(amplitude, 1.0e-300)); }

pmo::PatchCable level_cable(uint32_t from, const char* outlet, uint32_t to, const char* inlet,
                            const char* param, double amount = 1.0) {
  pmo::PatchCable c;
  c.from.module = from;
  c.from.outlet = outlet;
  c.to.module = to;
  if (inlet) c.to.inlet = inlet;
  if (param) c.to.param = param;
  c.amount = amount;
  return c;
}

Json level_table(const std::string& name) {
  if (name == "marimba") return shipped("marimba");
  if (name == "bell") return shipped("bell_simple");
  if (name == "membrane")
    return Json{{"format", 1}, {"name", "Membrane"},
                {"formula", {{"name", "membrane"}, {"count", 16}}}};
  return Json();
}

pmo::Patch strike_modal_patch(const std::string& table, int model, float decay) {
  pmo::Patch patch;
  patch.settings.polyphony = 16;
  patch.settings.block_size = kLevelBlock;
  patch.settings.seed = 1;
  patch.settings.safety_limiter = false;
  auto add = [&](uint32_t id, const char* type) {
    pmo::PatchModule m;
    m.id = id;
    m.type = type;
    patch.modules.push_back(std::move(m));
  };
  add(1, "note_in");
  add(2, "strike");
  add(3, "modal");
  add(4, "voice_mix");
  add(5, "audio_out");
  patch.modules[1].params = {{"model", double(model)}, {"hardness", 80.0},
                             {"velocity_to_hardness", 0.0}, {"length", 0.01}, {"level", 1.0}};
  patch.modules[2].params = {{"modes", 15.0}, {"pitch", 0.0}, {"decay", double(decay)},
                             {"damping", 0.5}, {"tone", 0.0}, {"stretch", 0.0},
                             {"position", 0.15}, {"width", 0.0}, {"b_ratio", 1.0},
                             {"coupling", 0.0}};
  if (table != "default") patch.modules[2].data = level_table(table);
  patch.modules[3].params = {{"max_tail", 4.0}};
  patch.modules[4].params = {{"gain", 0.0}};
  patch.cables.push_back(level_cable(1, "gate", 2, "gate", nullptr));
  patch.cables.push_back(level_cable(1, "velocity", 2, "velocity", nullptr));
  patch.cables.push_back(level_cable(2, "out", 3, "in", nullptr));
  patch.cables.push_back(level_cable(1, "pitch", 3, nullptr, "pitch"));
  patch.cables.push_back(level_cable(3, "left", 4, "left", nullptr));
  patch.cables.push_back(level_cable(3, "right", 4, "right", nullptr));
  patch.cables.push_back(level_cable(4, "left", 5, "left", nullptr));
  patch.cables.push_back(level_cable(4, "right", 5, "right", nullptr));
  return patch;
}

double strike_modal_peak_db(const std::string& table, int model, int note, float decay,
                            int frames = kLevelFrames) {
  pmo::CompileResult compiled =
      pmo::compile(strike_modal_patch(table, model, decay), pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  std::vector<float> in_l(size_t(frames), 0.0f), in_r(size_t(frames), 0.0f);
  std::vector<float> out_l(size_t(frames), 0.0f), out_r(size_t(frames), 0.0f);
  pmo::Event on;
  on.kind = pmo::Event::NoteOn;
  on.frame = 0;
  on.key = note;
  on.note_id = 1;
  on.velocity = 0.8f;
  std::vector<pmo::Event> events{on};
  int at = 0;
  while (at < frames) {
    const int n = std::min(512, frames - at);
    const float* in[2] = {in_l.data() + at, in_r.data() + at};
    float* out[2] = {out_l.data() + at, out_r.data() + at};
    engine.process(in, out, n, pmo::Transport{}, events);
    events.clear();
    at += n;
  }
  double peak = 0.0;
  for (int i = 0; i < frames; ++i)
    peak = std::max({peak, double(std::abs(out_l[size_t(i)])), double(std::abs(out_r[size_t(i)]))});
  return db20(peak);
}

RigResult render_impulse_scaled(float amplitude, int frames = 2048) {
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  in[0][0] = amplitude;
  Settings s;
  s.set(Modal::kModes, 0.0f).set(Modal::kPitch, 60.0f).set(Modal::kDecay, 1.0f)
      .set(Modal::kPosition, 0.0f);
  return render(one_mode(1.0, 1.0, 1.0, "none"), frames, kLevelRate, s, &in);
}

double render_impulse_peak(float amplitude, int frames = 2048) {
  const RigResult r = render_impulse_scaled(amplitude, frames);
  double peak = 0.0;
  for (size_t o = 0; o < 2; ++o)
    peak = std::max(peak, pmo::analyze::measure_levels(r.outlets[o][0]).peak);
  return peak;
}

}

enum class ModalChange { None, ParamEvent, LiveEdit, CableStep };

double ar2_frequency(const std::vector<float>& x, size_t begin, size_t count) {
  double s00 = 0.0, s01 = 0.0, s11 = 0.0, b0 = 0.0, b1 = 0.0;
  for (size_t i = begin + 2; i < begin + count; ++i) {
    const double x0 = x[i];
    const double x1 = x[i - 1];
    const double x2 = x[i - 2];
    s00 += x1 * x1;
    s01 += x1 * x2;
    s11 += x2 * x2;
    b0 += x1 * x0;
    b1 += x2 * x0;
  }
  const double det = s00 * s11 - s01 * s01;
  REQUIRE(std::abs(det) > 1e-30);
  const double c1 = (b0 * s11 - b1 * s01) / det;
  const double c2 = (s00 * b1 - s01 * b0) / det;
  REQUIRE(c2 < 0.0);
  const double cosw = c1 / (2.0 * std::sqrt(-c2));
  REQUIRE(std::abs(cosw) < 1.0);
  return std::acos(cosw) * 48000.0 / (2.0 * kPi);
}

std::vector<float> render_modal_engine(int block, ModalChange change, int change_frame) {
  constexpr int kFrames = 24096;
  pmo::Patch patch;
  patch.settings.block_size = block;
  patch.settings.polyphony = 1;
  patch.settings.seed = 7;
  patch.settings.safety_limiter = false;
  auto add = [&](uint32_t id, const char* type) {
    pmo::PatchModule m;
    m.id = id;
    m.type = type;
    patch.modules.push_back(std::move(m));
  };
  add(1, "audio_in");
  add(2, "modal");
  add(3, "audio_out");
  pmo::PatchModule& modal = patch.modules[1];
  modal.params["modes"] = 0.0;
  modal.params["pitch"] = change == ModalChange::None ? 69.0 : 57.0;
  modal.params["decay"] = 60.0;
  auto cable = [&](uint32_t from, const char* outlet, uint32_t to, const char* inlet,
                   const char* param, double amount) {
    pmo::PatchCable c;
    c.from.module = from;
    c.from.outlet = outlet;
    c.to.module = to;
    if (inlet) c.to.inlet = inlet;
    if (param) c.to.param = param;
    c.amount = amount;
    patch.cables.push_back(c);
  };
  cable(1, "left", 2, "in", nullptr, 1.0);
  cable(2, "left", 3, "left", nullptr, 1.0);
  if (change == ModalChange::CableStep) cable(1, "right", 2, nullptr, "pitch", 1.0);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  std::vector<float> in_l(kFrames, 0.0f), in_r(kFrames, 0.0f);
  in_l[4096] = 1.0f;
  if (change == ModalChange::CableStep)
    for (int i = change_frame; i < kFrames; ++i) in_r[size_t(i)] = 12.0f;
  std::vector<float> out_l(kFrames, 0.0f), out_r(kFrames, 0.0f);
  int at = 0;
  while (at < kFrames) {
    const int n = std::min(512, kFrames - at);
    if (change == ModalChange::LiveEdit && at == change_frame && at % 512 == 0)
      REQUIRE(engine.post_param(2, int(Modal::kPitch), 69.0f));
    std::vector<pmo::Event> events;
    if (change == ModalChange::ParamEvent && change_frame >= at && change_frame < at + n) {
      pmo::Event e;
      e.kind = pmo::Event::Param;
      e.frame = change_frame - at;
      e.module = 2;
      e.index = int(Modal::kPitch);
      e.value = 69.0f;
      events.push_back(e);
    }
    const float* in[2] = {in_l.data() + at, in_r.data() + at};
    float* to[2] = {out_l.data() + at, out_r.data() + at};
    engine.process(in, to, n, pmo::Transport{}, events);
    at += n;
  }
  return out_l;
}

std::vector<float> render_modal_param_engine(int block, int param, double from, double to,
                                             bool cable, int change_frame) {
  constexpr int kFrames = 8192;
  pmo::Patch patch;
  patch.settings.block_size = block;
  patch.settings.polyphony = 1;
  patch.settings.seed = 19;
  patch.settings.safety_limiter = false;
  auto add = [&](uint32_t id, const char* type) {
    pmo::PatchModule m;
    m.id = id;
    m.type = type;
    patch.modules.push_back(std::move(m));
  };
  add(1, "audio_in");
  add(2, "modal");
  add(3, "audio_out");
  pmo::PatchModule& modal = patch.modules[1];
  modal.params["modes"] = 6.0;
  modal.params["decay"] = 60.0;
  modal.params[Modal::info.params[size_t(param)].id] = from;
  auto cable_to = [&](uint32_t from_id, const char* outlet, uint32_t to_id, const char* inlet,
                      const char* to_param, double amount) {
    pmo::PatchCable c;
    c.from.module = from_id;
    c.from.outlet = outlet;
    c.to.module = to_id;
    if (inlet) c.to.inlet = inlet;
    if (to_param) c.to.param = to_param;
    c.amount = amount;
    patch.cables.push_back(c);
  };
  cable_to(1, "left", 2, "in", nullptr, 1.0);
  cable_to(2, "left", 3, "left", nullptr, 1.0);
  if (cable)
    cable_to(1, "right", 2, nullptr, Modal::info.params[size_t(param)].id, to - from);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  std::vector<float> in_l(kFrames, 0.0f), in_r(kFrames, 0.0f);
  in_l[2048] = 1.0f;
  if (cable)
    for (int i = change_frame; i < kFrames; ++i) in_r[size_t(i)] = 1.0f;
  std::vector<float> out_l(kFrames, 0.0f), out_r(kFrames, 0.0f);
  int at = 0;
  while (at < kFrames) {
    const int n = std::min(512, kFrames - at);
    std::vector<pmo::Event> events;
    if (!cable && change_frame >= at && change_frame < at + n) {
      pmo::Event e;
      e.kind = pmo::Event::Param;
      e.frame = change_frame - at;
      e.module = 2;
      e.index = param;
      e.value = float(to);
      events.push_back(e);
    }
    const float* in[2] = {in_l.data() + at, in_r.data() + at};
    float* to_out[2] = {out_l.data() + at, out_r.data() + at};
    engine.process(in, to_out, n, pmo::Transport{}, events);
    at += n;
  }
  return out_l;
}

std::vector<float> render_modal_voice(int block, bool reused, int expression_frame) {
  constexpr int kFrames = 24576;
  pmo::Patch patch;
  patch.settings.block_size = block;
  patch.settings.polyphony = 1;
  patch.settings.seed = 23;
  patch.settings.safety_limiter = false;
  auto add = [&](uint32_t id, const char* type) {
    pmo::PatchModule m;
    m.id = id;
    m.type = type;
    patch.modules.push_back(std::move(m));
  };
  add(1, "audio_in");
  add(2, "note_in");
  add(3, "modal");
  add(4, "audio_out");
  pmo::PatchModule& modal = patch.modules[2];
  modal.params["modes"] = 0.0;
  modal.params["decay"] = 60.0;
  modal.params["pitch"] = 0.0;
  auto cable = [&](uint32_t from_id, const char* outlet, uint32_t to_id, const char* inlet,
                   const char* to_param, double amount) {
    pmo::PatchCable c;
    c.from.module = from_id;
    c.from.outlet = outlet;
    c.to.module = to_id;
    if (inlet) c.to.inlet = inlet;
    if (to_param) c.to.param = to_param;
    c.amount = amount;
    patch.cables.push_back(c);
  };
  cable(1, "left", 3, "in", nullptr, 1.0);
  cable(2, "pitch", 3, nullptr, "pitch", 1.0);
  cable(3, "left", 4, "left", nullptr, 1.0);
  cable(3, "right", 4, "right", nullptr, 1.0);
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  std::vector<float> in_l(kFrames, 0.0f), in_r(kFrames, 0.0f);
  const int start = reused ? 144 : 0;
  in_l[size_t(start)] = 1.0f;
  std::vector<float> out_l(kFrames, 0.0f), out_r(kFrames, 0.0f);
  int at = 0;
  while (at < kFrames) {
    const int n = std::min(512, kFrames - at);
    std::vector<pmo::Event> events;
    auto note_on = [&](int frame, int key, int id) {
      pmo::Event e;
      e.kind = pmo::Event::NoteOn;
      e.frame = frame;
      e.key = key;
      e.note_id = id;
      e.velocity = 0.85f;
      events.push_back(e);
    };
    auto expression = [&](int frame, int id, float semitones) {
      pmo::Event e;
      e.kind = pmo::Event::NoteExpression;
      e.frame = frame;
      e.key = 60;
      e.note_id = id;
      e.index = 1;
      e.value = semitones;
      events.push_back(e);
    };
    if (at == 0 && !reused) {
      note_on(0, 60, 1);
      expression(expression_frame, 1, 2.0f);
    }
    if (at == 0 && reused) {
      note_on(0, 55, 1);
      pmo::Event choke_event;
      choke_event.kind = pmo::Event::NoteChoke;
      choke_event.frame = 128;
      choke_event.key = 55;
      choke_event.note_id = 1;
      events.push_back(choke_event);
      note_on(144, 60, 2);
      expression(144 + expression_frame, 2, 2.0f);
    }
    const float* in[2] = {in_l.data() + at, in_r.data() + at};
    float* to_out[2] = {out_l.data() + at, out_r.data() + at};
    engine.process(in, to_out, n, pmo::Transport{}, events);
    at += n;
  }
  return out_l;
}

TEST_CASE("modal: Inlet Outlets Parameters and Choices match Part 1") {
  REQUIRE(Modal::info.inlets.size() == 1);
  CHECK(std::string(Modal::info.inlets[0].id) == "in");
  REQUIRE(Modal::info.outlets.size() == 2);
  CHECK(std::string(Modal::info.outlets[Modal::kLeft].id) == "left");
  CHECK(std::string(Modal::info.outlets[Modal::kRight].id) == "right");
  REQUIRE(Modal::info.params.size() == 10);
  CHECK(std::string(Modal::info.params[Modal::kBRatio].id) == "b_ratio");
  CHECK(std::string(Modal::info.params[Modal::kBRatio].label) == "B Ratio");
  CHECK(Modal::info.params[Modal::kBRatio].min == 0.25f);
  CHECK(Modal::info.params[Modal::kBRatio].max == 4.0f);
  CHECK(Modal::info.params[Modal::kBRatio].def == 1.0f);
  CHECK(Modal::info.params[Modal::kBRatio].curve == pmo::Curve::logarithmic());
  CHECK(std::string(Modal::info.params[Modal::kCoupling].id) == "coupling");
  CHECK(std::string(Modal::info.params[Modal::kCoupling].label) == "Coupling");
  CHECK(Modal::info.params[Modal::kCoupling].min == 0.0f);
  CHECK(Modal::info.params[Modal::kCoupling].max == 10.0f);
  CHECK(Modal::info.params[Modal::kCoupling].def == 0.0f);
  const auto& modes = Modal::info.params[Modal::kModes];
  CHECK(modes.unit == pmo::Unit::Choice);
  CHECK(modes.min == 0.0f);
  CHECK(modes.max == 63.0f);
  REQUIRE(modes.options.size() == 64);
  CHECK(std::string(modes.options[0]) == "1");
  CHECK(std::string(modes.options[63]) == "64");
  CHECK(Modal::info.params[Modal::kPitch].unit == pmo::Unit::Semitones);
  CHECK(Modal::info.params[Modal::kDecay].unit == pmo::Unit::Seconds);
  CHECK(Modal::info.params[Modal::kDamping].min == 0.0f);
  CHECK(Modal::info.params[Modal::kDamping].max == 3.0f);
  CHECK(Modal::info.params[Modal::kStretch].min == -0.5f);
  CHECK(Modal::info.params[Modal::kStretch].max == 0.5f);
  CHECK(Modal::info.params[Modal::kPosition].min == 0.0f);
  CHECK(Modal::info.params[Modal::kPosition].max == 1.0f);
}

TEST_CASE("modal: exact trapezoidal SVF coefficients match the worked example and not the reciprocal-Q shortcut") {
  const auto c = pmo::modal::mode_coefficients(48000.0f, 440.0f, 1.0f);
  CHECK(std::abs(c.g - 0.028805896) <= 1.0e-6 * 0.028805896);
  CHECK(std::abs(c.q - 0.999712218) <= 1.0e-6 * 0.999712218);
  CHECK(std::abs(c.r - 0.005000052) <= 1.0e-6 * 0.005000052);
  CHECK(std::abs(c.h - 0.999027137) <= 1.0e-6 * 0.999027137);
  const double shortcut_q = 2.0 * c.g / (1.0 - c.q);
  CHECK(std::abs(c.r - 1.0 / shortcut_q) > 1.0e-6 * c.r);
}

TEST_CASE("modal: coefficients land exactly on target after a Parameter step") {
  const auto from = pmo::modal::mode_coefficients(48000.0f, 440.0f, 1.0f);
  const auto to = pmo::modal::mode_coefficients(48000.0f, 493.8833f, 0.7f);
  pmo::modal::Bank bank;
  for (size_t m = 0; m < 64; ++m) {
    const float k = 1.0f + 0.01f * float(m);
    bank.g[m] = from.g * k;
    bank.r[m] = from.r * k;
    bank.h[m] = from.h * k;
    bank.left[m] = from.r * k;
    bank.right[m] = from.g * k;
    bank.contact[m] = from.h * k;
    bank.target_g[m] = to.g * k;
    bank.target_r[m] = to.r * k;
    bank.target_h[m] = to.h * k;
    bank.target_left[m] = to.r * k;
    bank.target_right[m] = to.g * k;
    bank.target_contact[m] = to.h * k;
  }
  bank.set_deltas(0.25f);
  for (int left = 4; left > 0; --left) bank.advance(left);
  for (size_t m = 0; m < 64; ++m) {
    CAPTURE(m);
    CHECK(bank.g[m] == bank.target_g[m]);
    CHECK(bank.r[m] == bank.target_r[m]);
    CHECK(bank.h[m] == bank.target_h[m]);
    CHECK(bank.left[m] == bank.target_left[m]);
    CHECK(bank.right[m] == bank.target_right[m]);
    CHECK(bank.contact[m] == bank.target_contact[m]);
  }
}

TEST_CASE("modal: measured Mode frequency is within 1 cent from 20 Hz through the culling range") {
  for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const double high = std::min(0.4 * double(fs), 19900.0);
    for (double hz : {20.0, 55.0, 440.0, 5000.0, high}) {
      CAPTURE(fs);
      CAPTURE(hz);
      Settings s;
      s.set(Modal::kPitch, float(note_for_hz(hz))).set(Modal::kDecay, 8.0f);
      const int frames = rounded_frames(4.0, fs);
      const RigResult r = render(one_mode(), frames, fs, s);
      const auto p = nearest_peak(r.outlets[Modal::kLeft][0], fs, hz);
      REQUIRE(p.has_value());
      CHECK(std::abs(cents(p->freq_hz, hz)) <= 1.0);
    }
  }
}

TEST_CASE("modal: measured T60 is within 3 percent for 20 ms and longer throughout the culling range") {
  for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const double high = std::min(0.4 * double(fs), 19900.0);
    for (double hz : {20.0, 440.0, 5000.0, high}) {
      for (double t60 : {0.02, 0.2, 1.0}) {
        CAPTURE(fs);
        CAPTURE(hz);
        CAPTURE(t60);
        Settings s;
        s.set(Modal::kPitch, float(note_for_hz(hz))).set(Modal::kDecay, float(t60));
        if (t60 >= 0.02 && t60 * hz >= 3.0) {
          const int frames = rounded_frames(std::max(0.3, 1.15 * t60), fs);
          const RigResult r = render(one_mode(), frames, fs, s);
          const auto p = nearest_peak(r.outlets[Modal::kLeft][0], fs, hz, true);
          REQUIRE(p.has_value());
          REQUIRE(std::isfinite(p->t60_s));
          CHECK(std::abs(p->t60_s - t60) <= 0.03 * t60);
        } else {
          const auto c = pmo::modal::mode_coefficients(fs, float(hz), float(t60));
          const double g = std::tan(kPi * hz / double(fs));
          const double q = std::pow(10.0, -6.0 / (double(fs) * t60));
          const double r = (1.0 + g * g) * (1.0 - q) / (g * (1.0 + q));
          const double h = 1.0 / (1.0 + r * g + g * g);
          CHECK(std::abs(double(c.g) - g) <= 1.0e-6 * g);
          CHECK(std::abs(double(c.q) - q) <= 1.0e-6 * q);
          CHECK(std::abs(double(c.r) - r) <= 1.0e-6 * r);
          CHECK(std::abs(double(c.h) - h) <= 1.0e-6 * h);
        }
      }
    }
  }
}

TEST_CASE("modal: free bar Decay and Damping give the four worked decay times") {
  Json table{{"format", 1}, {"formula", {{"name", "bar"}, {"ends", "free"}, {"count", 4}}}};
  Settings s;
  s.set(Modal::kPitch, 45.0f).set(Modal::kDecay, 3.0f).set(Modal::kDamping, 1.0f).set(Modal::kModes, 3.0f);
  const int frames = rounded_frames(3.2, 48000.0f);
  const RigResult r = render(table, frames, 48000.0f, s);
  auto parsed = pmo::modetable::parse(table);
  const double expected[] = {3.000, 1.088, 0.555, 0.336};
  for (size_t i = 0; i < 4; ++i) {
    const double hz = 440.0 * std::pow(2.0, (45.0 - 69.0) / 12.0) * parsed->modes[i].ratio;
    CAPTURE(i);
    CAPTURE(hz);
    const auto p = nearest_peak(r.outlets[Modal::kLeft][0], 48000.0f, hz, true);
    REQUIRE(p.has_value());
    REQUIRE(std::isfinite(p->t60_s));
    CHECK(std::abs(p->t60_s - expected[i]) <= 0.03 * expected[i]);
  }
}

TEST_CASE("modal: table frequency decay and gain laws hold on measured peaks over Stretch and Tone") {
  for (float stretch : {-0.5f, 0.0f, 0.5f}) {
    std::array<double, 3> levels;
    for (int ti = 0; ti < 3; ++ti) {
      const float tone = float(ti - 1);
      Settings s;
      s.set(Modal::kPitch, 57.0f).set(Modal::kDecay, 1.0f).set(Modal::kDamping, 1.0f)
          .set(Modal::kTone, tone).set(Modal::kStretch, stretch);
      const RigResult r = render(one_mode(4.0), rounded_frames(0.5, 48000.0f), 48000.0f, s);
      const double hz = 220.0 * std::pow(4.0, 1.0 + double(stretch));
      const auto p = nearest_peak(r.outlets[Modal::kLeft][0], 48000.0f, hz, true);
      CAPTURE(stretch);
      CAPTURE(tone);
      REQUIRE(p.has_value());
      CHECK(std::abs(cents(p->freq_hz, hz)) <= 1.0);
      REQUIRE(std::isfinite(p->t60_s));
      CHECK(std::abs(p->t60_s - 0.25) <= 0.03 * 0.25);
      levels[size_t(ti)] = p->level_db;
    }
    CHECK(std::abs((levels[0] - levels[1]) - 20.0 * std::log10(4.0)) <= 0.1);
    CHECK(std::abs((levels[2] - levels[1]) + 20.0 * std::log10(4.0)) <= 0.1);
  }
}

TEST_CASE("modal: Fixed Modes ignore Pitch Stretch and Decay and use their own T60") {
  for (float pitch : {33.0f, 69.0f, 110.0f}) {
    for (float stretch : {-0.5f, 0.5f}) {
      for (float decay : {0.02f, 3.0f}) {
        Settings s;
        s.set(Modal::kPitch, pitch).set(Modal::kStretch, stretch).set(Modal::kDecay, decay);
        const RigResult r = render(fixed_mode(440.0, 1.0, 0.2), rounded_frames(0.3, 48000.0f), 48000.0f, s);
        const auto p = nearest_peak(r.outlets[Modal::kLeft][0], 48000.0f, 440.0, true);
        CAPTURE(pitch);
        CAPTURE(stretch);
        CAPTURE(decay);
        REQUIRE(p.has_value());
        CHECK(std::abs(cents(p->freq_hz, 440.0)) <= 1.0);
        REQUIRE(std::isfinite(p->t60_s));
        CHECK(std::abs(p->t60_s - 0.2) <= 0.03 * 0.2);
      }
    }
  }
}

TEST_CASE("modal: Nyquist fade is linear and the next culling region is silent without octave folding") {
  CHECK(pmo::modal::nyquist_fade(0.41f * 48000.0f, 48000.0f) == 1.0f);
  CHECK(std::abs(pmo::modal::nyquist_fade(0.44f * 48000.0f, 48000.0f) - 0.5f) <= 1.0e-6f);
  CHECK(pmo::modal::nyquist_fade(0.46f * 48000.0f, 48000.0f) == 0.0f);
  CHECK(pmo::modal::nyquist_fade(0.47f * 48000.0f, 48000.0f) == 0.0f);
  Settings s;
  s.set(Modal::kDecay, 0.5f);
  const LaneSignals full_input = sine_lanes(1, 48000, 0.42 * 44100, 44100.0, 0.001);
  const LaneSignals half_input = sine_lanes(1, 48000, 0.44 * 44100, 44100.0, 0.001);
  const RigResult full = render(fixed_mode(0.42 * 44100, 1.0, 0.5), 48000, 44100.0f, s, &full_input);
  const RigResult half = render(fixed_mode(0.44 * 44100, 1.0, 0.5), 48000, 44100.0f, s, &half_input);
  const double a = pmo::analyze::measure_levels(std::span<const float>(full.outlets[0][0]).last(24000)).rms;
  const double b = pmo::analyze::measure_levels(std::span<const float>(half.outlets[0][0]).last(24000)).rms;
  REQUIRE(a > 0.0);
  REQUIRE(b > 0.0);
  CHECK(std::abs(20.0 * std::log10(b / a) + 6.020599913) <= 0.1);
  for (double hz : {20001.0, 0.47 * 44100}) {
    Settings high = s;
    high.set(Modal::kPitch, float(note_for_hz(hz)));
    const RigResult culled = render(one_mode(), 48000, 44100.0f, high);
    CHECK(pmo::analyze::measure_levels(culled.outlets[0][0]).peak == 0.0);
    CHECK(pmo::analyze::find_peaks(culled.outlets[0][0], 44100.0f, analysis_options()).empty());
  }
}

TEST_CASE("modal: no measured spectral peak above 0.46 fs is within 100 dB of the main peak") {
  Settings s;
  s.set(Modal::kPitch, 69.0f).set(Modal::kDecay, 1.0f);
  const RigResult r = render(one_mode(), 96000, 48000.0f, s);
  const auto peaks = pmo::analyze::find_peaks(r.outlets[0][0], 48000.0f, analysis_options());
  REQUIRE(!peaks.empty());
  double main_db = -std::numeric_limits<double>::infinity();
  double high_db = -std::numeric_limits<double>::infinity();
  for (const Peak& p : peaks) {
    main_db = std::max(main_db, p.level_db);
    if (p.freq_hz > 0.46 * 48000.0) high_db = std::max(high_db, p.level_db);
  }
  CHECK(high_db <= main_db - 100.0);
}

TEST_CASE("modal: Modes more than 80 dB below the loudest are skipped") {
  Json with_quiet{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 2.0}, {"gain", 0.00008}, {"t60", 1.0}}}}};
  Settings s;
  s.set(Modal::kDecay, 0.2f).set(Modal::kModes, 1.0f);
  const RigResult a = render(with_quiet, 24000, 48000.0f, s);
  const RigResult b = render(one_mode(), 24000, 48000.0f, s);
  require_bit_exact(a.outlets[0], b.outlets[0]);
}

TEST_CASE("modal: moving Pitch through the culling limit makes no sample step above minus 60 dB of peak") {
  constexpr int kFrames = 65536;
  Json table{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 0.01}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 200.0}, {"gain", 0.0001}, {"t60", 1.0}}}}};
  LaneSignals pitch(1, std::vector<float>(kFrames));
  const double lo = note_for_hz(700.0), hi = note_for_hz(1100.0);
  for (int i = 0; i < kFrames; ++i)
    pitch[0][size_t(i)] = float(lo + (hi - lo) * double(i) / double(kFrames - 1));
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  LaneSignals in(1, std::vector<float>(kFrames, 0.0f));
  in[0][0] = 1.0f;
  rig.set_inlet(Modal::kIn, in);
  rig.set_data(table.dump());
  rig.set_param(Modal::kPitch, pitch);
  rig.set_param(Modal::kDecay, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Modal::kModes, const_lanes(1, kFrames, 1.0f));
  const RigResult r = rig.run(kFrames);
  const auto& x = r.outlets[0][0];
  const double peak = pmo::analyze::measure_levels(x).peak;
  double step = 0.0;
  for (size_t i = 1024; i < x.size(); ++i) step = std::max(step, std::abs(double(x[i]) - double(x[i - 1])));
  MESSAGE("culling peak=" << peak << " max_step=" << step << " limit=" << peak * 0.001);
  CHECK(step <= peak * 0.001);
}

TEST_CASE("modal: Position nulls even series Modes by at least 60 dB and all weights reach the DSP") {
  Json table{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0}, {"count", 6}}}};
  std::array<RigResult, 2> results;
  for (int i = 0; i < 2; ++i) {
    Settings s;
    s.set(Modal::kPitch, 57.0f).set(Modal::kDecay, 0.5f).set(Modal::kModes, 5.0f)
        .set(Modal::kPosition, i == 0 ? 0.25f : 0.5f);
    results[size_t(i)] = render(table, 48000, 48000.0f, s);
  }
  for (int mode : {2, 6}) {
    const auto a = nearest_peak(results[0].outlets[0][0], 48000.0f, 220.0 * mode);
    const auto b = nearest_peak(results[1].outlets[0][0], 48000.0f, 220.0 * mode);
    REQUIRE(a.has_value());
    const double centre_db = b ? b->level_db : -200.0;
    CAPTURE(mode);
    CHECK(centre_db <= a->level_db - 60.0);
  }
}

TEST_CASE("modal: Width preserves Left plus Right and zero Width is identical stereo") {
  Json table{{"format", 1}, {"shape", "none"}, {"modes", Json::array()}};
  for (int i = 1; i <= 8; ++i) table["modes"].push_back({{"ratio", double(i)}, {"gain", 1.0}, {"t60", 1.0}});
  constexpr int kFrames = 8192;
  LaneSignals in = sine_lanes(1, kFrames, 137.0, 48000.0, 0.5);
  Settings s;
  s.set(Modal::kModes, 7.0f).set(Modal::kDecay, 0.2f).set(Modal::kWidth, 0.0f);
  const RigResult zero = render(table, kFrames, 48000.0f, s, &in);
  require_bit_exact(zero.outlets[0], zero.outlets[1]);
  s.set(Modal::kWidth, 1.0f);
  const RigResult wide = render(table, kFrames, 48000.0f, s, &in);
  const RigResult narrow = zero;
  double error = 0.0, peak = 0.0;
  for (size_t i = 0; i < wide.outlets[0][0].size(); ++i) {
    const double a = double(wide.outlets[0][0][i]) + double(wide.outlets[1][0][i]);
    const double b = double(narrow.outlets[0][0][i]) + double(narrow.outlets[1][0][i]);
    error = std::max(error, std::abs(a - b));
    peak = std::max(peak, std::abs(b));
  }
  REQUIRE(peak > 0.0);
  CHECK(error <= 1.0e-6 * peak);
}

TEST_CASE("modal: changing Table A between blocks while ringing makes no step above minus 40 dB") {
  const std::vector<float> x = swap_tables_between_blocks();
  const double present = pmo::analyze::measure_levels(std::span<const float>(x).subspan(4096, 8192)).peak;
  double step = 0.0;
  for (size_t i = 4097; i < 12288; ++i) step = std::max(step, std::abs(double(x[i]) - double(x[i - 1])));
  MESSAGE("table swap present=" << present << " max_step=" << step << " limit=" << present * 0.01);
  CHECK(step <= present * 0.01);
}

TEST_CASE("modal: every shipped table's measured Mode frequencies match its data within 1 cent") {
  const std::vector<std::string> names = {"marimba", "vibraphone", "agogo", "glass",
      "singing_bowl", "bell_simple", "vowel_a", "vowel_e", "vowel_i", "vowel_o", "vowel_u",
      "violin_body", "tambourine", "sleigh_bells"};
  for (const std::string& name : names) {
    const Json j = shipped(name);
    auto table = pmo::modetable::parse(j);
    for (size_t index = 0; index < table->modes.size(); ++index) {
      const auto& m = table->modes[index];
      const double hz = m.fixed ? m.hz : 440.0 * m.ratio;
      if (hz > 20000.0) continue;
      CAPTURE(name);
      CAPTURE(hz);
      Json single = j;
      single["modes"] = Json::array({j["modes"][index]});
      Settings s;
      s.set(Modal::kPitch, 69.0f).set(Modal::kDecay, 3.0f).set(Modal::kModes, 0.0f);
      const double seconds = m.fixed ? std::max(0.05, std::min(0.5, 1.2 * m.t60)) : 3.2;
      const RigResult r = render(single, rounded_frames(seconds, 48000.0f), 48000.0f, s);
      const auto p = nearest_peak(r.outlets[0][0], 48000.0f, hz);
      REQUIRE(p.has_value());
      CHECK(std::abs(cents(p->freq_hz, hz)) <= 1.0);
    }
  }
}

TEST_CASE("modal: f4 Mode batches are bit-exact against the plain scalar Mode loop") {
  Json table{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 13}}}};
  constexpr int kFrames = 16384;
  const LaneSignals in = full_scale_lanes(1, kFrames, 3401);
  auto run_at = [&](auto tag, int block) {
    using M = decltype(tag);
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = 1, .block = block, .sample_rate = 48000.0f, .seed = 34});
    rig.set_inlet(M::kIn, in);
    rig.set_data(table.dump());
    rig.set_param(M::kModes, const_lanes(1, kFrames, 12.0f));
    rig.set_param(M::kPitch, sweep_lanes(1, kFrames, 33.0f, 103.0f));
    rig.set_param(M::kDecay, sweep_lanes(1, kFrames, 0.02f, 3.0f));
    rig.set_param(M::kDamping, sweep_lanes(1, kFrames, 0.0f, 3.0f));
    rig.set_param(M::kTone, sweep_lanes(1, kFrames, -1.0f, 1.0f));
    rig.set_param(M::kStretch, sweep_lanes(1, kFrames, -0.5f, 0.5f));
    rig.set_param(M::kPosition, sweep_lanes(1, kFrames, 0.0f, 1.0f));
    rig.set_param(M::kWidth, sweep_lanes(1, kFrames, 0.0f, 1.0f));
    return rig.run(kFrames);
  };
  const RigResult reference = run_at(ModalScalar{}, 16);
  for (int block : {1, 4, 16, 64}) {
    CAPTURE(block);
    const RigResult batched = run_at(Modal{}, block);
    require_bit_exact(reference.outlets[0], batched.outlets[0]);
    require_bit_exact(reference.outlets[1], batched.outlets[1]);
  }
}

TEST_CASE("modal: all Parameters at audio rate for 60 seconds with 64 Modes stay finite denormal free and below peak 4") {
  constexpr int kFrames = 60 * 48000;
  LaneSignals in(1, std::vector<float>(kFrames, 0.0f));
  for (int i = 0; i < kFrames; i += 32) in[0][size_t(i)] = (i & 32) ? 1.0f : -1.0f;
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  rig.set_inlet(Modal::kIn, in);
  Json table{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 64}}}};
  rig.set_data(table.dump());
  rig.set_param(Modal::kModes, const_lanes(1, kFrames, 63.0f));
  for (int p : {Modal::kPitch, Modal::kDecay, Modal::kDamping, Modal::kTone, Modal::kStretch, Modal::kPosition, Modal::kWidth}) {
    const auto& pi = Modal::info.params[size_t(p)];
    rig.set_param(p, sweep_lanes(1, kFrames, pi.min, pi.max));
  }
  const double peak = require_stable(rig.run(kFrames), 4.0);
  MESSAGE("modal 60 s peak=" << peak);
}

TEST_CASE("modal: 32 Modes with steady Pitch costs at most 1 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  Json table{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0}, {"count", 32}}}};
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  rig.set_inlet(Modal::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0));
  rig.set_data(table.dump());
  rig.set_param(Modal::kModes, const_lanes(16, kFrames, 31.0f));
  rig.set_param(Modal::kPitch, const_lanes(16, kFrames, 57.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH modal-32-steady ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns,
              percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 1.0e7);
#endif
}

TEST_CASE("modal: 64 Modes with audio-rate Pitch costs at most 3 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  Json table{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0}, {"count", 64}}}};
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  rig.set_inlet(Modal::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0));
  rig.set_data(table.dump());
  rig.set_param(Modal::kModes, const_lanes(16, kFrames, 63.0f));
  rig.set_param(Modal::kPitch, sweep_lanes(16, kFrames, 33.0f, 110.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH modal-64-moving ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns,
              percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 3.0e7);
#endif
}

TEST_CASE("modal: Parameter ranges and defaults match the contract") {
  const auto& p = Modal::info.params;
  CHECK(p[Modal::kModes].min == 0.0f);
  CHECK(p[Modal::kModes].max == 63.0f);
  CHECK(p[Modal::kModes].def == 31.0f);
  CHECK(p[Modal::kPitch].min == 0.0f);
  CHECK(p[Modal::kPitch].max == 144.0f);
  CHECK(p[Modal::kPitch].def == 69.0f);
  CHECK(p[Modal::kPitch].curve == pmo::Curve::core(0.0f, 120.0f));
  CHECK(p[Modal::kDecay].min == 0.001f);
  CHECK(p[Modal::kDecay].max == 60.0f);
  CHECK(p[Modal::kDecay].def == 1.0f);
  CHECK(p[Modal::kDecay].curve == pmo::Curve::middle(1.0f));
  CHECK(p[Modal::kDamping].min == 0.0f);
  CHECK(p[Modal::kDamping].max == 3.0f);
  CHECK(p[Modal::kDamping].def == 0.0f);
  CHECK(p[Modal::kTone].min == -1.0f);
  CHECK(p[Modal::kTone].max == 1.0f);
  CHECK(p[Modal::kTone].def == 0.0f);
  CHECK(p[Modal::kStretch].min == -0.5f);
  CHECK(p[Modal::kStretch].max == 0.5f);
  CHECK(p[Modal::kStretch].def == 0.0f);
  CHECK(p[Modal::kPosition].min == 0.0f);
  CHECK(p[Modal::kPosition].max == 1.0f);
  CHECK(p[Modal::kPosition].def == 0.015f);
  CHECK(p[Modal::kWidth].min == 0.0f);
  CHECK(p[Modal::kWidth].max == 1.0f);
  CHECK(p[Modal::kWidth].def == 0.0f);
}

TEST_CASE("modal: exact SVF coefficients stay exact through the compensated exponential series") {
  auto check_case = [](float fs, float hz, float t60) {
    CAPTURE(fs);
    CAPTURE(hz);
    CAPTURE(t60);
    const auto c = pmo::modal::mode_coefficients(fs, hz, t60);
    const double g = std::tan(kPi * double(hz) / double(fs));
    const double q = std::pow(10.0, -6.0 / (double(fs) * double(t60)));
    const double r = (1.0 + g * g) * (1.0 - q) / (g * (1.0 + q));
    const double h = 1.0 / (1.0 + r * g + g * g);
    CHECK(std::abs(double(c.g) - g) <= 1.0e-6 * g);
    CHECK(std::abs(double(c.q) - q) <= 1.0e-6 * q);
    CHECK(std::abs(double(c.r) - r) <= 1.0e-6 * r);
    CHECK(std::abs(double(c.h) - h) <= 1.0e-6 * h);
  };
  check_case(48000.0f, 20.0f, 0.001f);
  check_case(48000.0f, 10.0f, 0.0006f);
  check_case(44100.0f, 20.0f, 0.001f);
}

TEST_CASE("modal: coefficient targets match the exact double formulas in corrected and uncorrected regions") {
  auto check_case = [](float fs, float hz, float t60) {
    CAPTURE(fs);
    CAPTURE(hz);
    CAPTURE(t60);
    const auto c = pmo::modal::mode_coefficients(fs, hz, t60);
    const double g0 = std::tan(kPi * double(hz) / double(fs));
    const double q = std::pow(10.0, -6.0 / (double(fs) * double(t60)));
    const double d = 1.0 - q;
    const double base_r = (1.0 + g0 * g0) * d / (g0 * (2.0 - d));
    double g = g0;
    double r = base_r;
    if (base_r > 0.02 && double(hz) * double(t60) >= 3.0) {
      const double target_cosine = (1.0 - g0 * g0) / (1.0 + g0 * g0);
      const double pole_cosine = target_cosine * 2.0 * std::sqrt(q) / (1.0 + q);
      g = std::sqrt((1.0 - pole_cosine) / (1.0 + pole_cosine));
      r = (1.0 + g * g) * d / (g * (2.0 - d));
    }
    const double h = 1.0 / (1.0 + r * g + g * g);
    CHECK(std::abs(double(c.g) - g) <= 1.0e-6 * g);
    CHECK(std::abs(double(c.q) - q) <= 1.0e-6 * q);
    CHECK(std::abs(double(c.r) - r) <= 1.0e-6 * r);
    CHECK(std::abs(double(c.h) - h) <= 1.0e-6 * h);
  };
  check_case(48000.0f, 440.0f, 0.1f);
  check_case(48000.0f, 440.0f, 0.2f);
  check_case(48000.0f, 440.0f, 0.25f);
  check_case(48000.0f, 440.0f, 0.26f);
  check_case(48000.0f, 440.0f, 0.3f);
  check_case(48000.0f, 1000.0f, 0.002f);
  check_case(48000.0f, 1000.0f, 0.00298f);
  check_case(48000.0f, 1000.0f, 0.00302f);
  check_case(48000.0f, 1000.0f, 0.0035f);
  check_case(44100.0f, 5000.0f, 0.001f);
  check_case(96000.0f, 5000.0f, 0.01f);
}

TEST_CASE("modal: Modes 1 renders only the first Mode and matches a one-Mode table") {
  const Json multi{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 2.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 3.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 4.0}, {"gain", 1.0}, {"t60", 1.0}}}}};
  Settings s;
  s.set(Modal::kPitch, 57.0f).set(Modal::kDecay, 0.5f).set(Modal::kModes, 0.0f);
  const RigResult many = render(multi, 8192, 48000.0f, s);
  CHECK(pmo::analyze::measure_levels(many.outlets[Modal::kLeft][0]).peak > 0.0);
  Settings ref;
  ref.set(Modal::kPitch, 57.0f).set(Modal::kDecay, 0.5f).set(Modal::kModes, 31.0f);
  const RigResult one = render(one_mode(1.0, 1.0, 1.0, "none"), 8192, 48000.0f, ref);
  require_bit_exact(many.outlets[Modal::kLeft], one.outlets[Modal::kLeft]);
  require_bit_exact(many.outlets[Modal::kRight], one.outlets[Modal::kRight]);
}

TEST_CASE("modal: changing Modes down to 1 clears the removed Modes") {
  constexpr int kFrames = 8192;
  constexpr int kChange = 4096;
  const Json table{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 2.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 3.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 4.0}, {"gain", 1.0}, {"t60", 1.0}}}}};
  LaneSignals modes(1, std::vector<float>(size_t(kFrames), 3.0f));
  for (int i = kChange; i < kFrames; ++i) modes[0][size_t(i)] = 0.0f;
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  in[0][0] = 1.0f;
  rig.set_inlet(Modal::kIn, in);
  rig.set_param(Modal::kPitch, const_lanes(1, kFrames, 57.0f));
  rig.set_param(Modal::kDecay, const_lanes(1, kFrames, 0.5f));
  rig.set_param(Modal::kModes, modes);
  rig.set_data(table.dump());
  const RigResult changed = rig.run(kFrames);
  Settings s;
  s.set(Modal::kPitch, 57.0f).set(Modal::kDecay, 0.5f).set(Modal::kModes, 0.0f);
  const RigResult one = render(table, kFrames, 48000.0f, s);
  for (int i = kChange + 8; i < kFrames; ++i) {
    CAPTURE(i);
    CHECK(pmot::same(changed.outlets[Modal::kLeft][0][size_t(i)],
                     one.outlets[Modal::kLeft][0][size_t(i)]));
    CHECK(pmot::same(changed.outlets[Modal::kRight][0][size_t(i)],
                     one.outlets[Modal::kRight][0][size_t(i)]));
  }
}

TEST_CASE("modal: a Fixed Mode at ratio one matches the equivalent ratio Mode") {
  Settings s;
  s.set(Modal::kPitch, 69.0f).set(Modal::kDecay, 0.2f);
  const int frames = rounded_frames(0.3, 48000.0f);
  const RigResult fixed = render(fixed_mode(440.0, 1.0, 0.2), frames, 48000.0f, s);
  const RigResult ratio = render(one_mode(1.0, 1.0, 1.0), frames, 48000.0f, s);
  require_bit_exact(fixed.outlets[Modal::kLeft], ratio.outlets[Modal::kLeft]);
  require_bit_exact(fixed.outlets[Modal::kRight], ratio.outlets[Modal::kRight]);
}

TEST_CASE("modal: moving each shaping Parameter changes the ringing output") {
  constexpr int kFrames = 8192;
  constexpr int kBlock = 16;
  const Json table{{"format", 1}, {"shape", "sin"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 2.0}, {"gain", 1.0}, {"t60", 1.0}}}}};
  auto run = [&](int moving, bool vary) {
    ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f, .seed = 34});
    LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
    in[0][0] = 1.0f;
    rig.set_inlet(Modal::kIn, in);
    for (size_t p = 0; p < Modal::info.params.size(); ++p)
      rig.set_param(int(p), const_lanes(1, kFrames, Modal::info.params[p].def));
    rig.set_param(Modal::kPitch, const_lanes(1, kFrames, 57.0f));
    rig.set_param(Modal::kDecay, const_lanes(1, kFrames, 0.5f));
    rig.set_param(Modal::kModes, const_lanes(1, kFrames, 1.0f));
    LaneSignals value(1, std::vector<float>(size_t(kFrames), Modal::info.params[size_t(moving)].def));
    if (vary) {
      const float lo = Modal::info.params[size_t(moving)].def;
      const float hi = Modal::info.params[size_t(moving)].max;
      for (int i = 512; i < kFrames; ++i)
        value[0][size_t(i)] = float(lo + (hi - lo) * double(i - 512) / double(kFrames - 513));
    }
    rig.set_param(moving, value);
    rig.set_data(table.dump());
    return rig.run(kFrames);
  };
  for (int moving : {int(Modal::kTone), int(Modal::kStretch), int(Modal::kDamping),
                     int(Modal::kPosition), int(Modal::kWidth)}) {
    CAPTURE(moving);
    const RigResult steady = run(moving, false);
    const RigResult moved = run(moving, true);
    double diff = 0.0;
    for (size_t o = 0; o < 2; ++o)
      for (int i = 0; i < kFrames; ++i)
        diff = std::max(diff, std::abs(double(moved.outlets[o][0][size_t(i)]) -
                                       double(steady.outlets[o][0][size_t(i)])));
    CHECK(diff > 1.0e-8);
  }
}

TEST_CASE("modal: moving Width keeps Left plus Right constant and changes the stereo balance") {
  constexpr int kFrames = 8192;
  constexpr int kStep = 2048;
  const Json table{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 2.0}, {"gain", 1.0}, {"t60", 1.0}}}}};
  auto run = [&](const LaneSignals& width) {
    ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
    LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
    in[0][0] = 1.0f;
    rig.set_inlet(Modal::kIn, in);
    for (size_t p = 0; p < Modal::info.params.size(); ++p)
      rig.set_param(int(p), const_lanes(1, kFrames, Modal::info.params[p].def));
    rig.set_param(Modal::kPitch, const_lanes(1, kFrames, 57.0f));
    rig.set_param(Modal::kDecay, const_lanes(1, kFrames, 0.5f));
    rig.set_param(Modal::kModes, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Modal::kWidth, width);
    rig.set_data(table.dump());
    return rig.run(kFrames);
  };
  LaneSignals moving = const_lanes(1, kFrames, 0.0f);
  for (int i = kStep; i < kFrames; ++i) moving[0][size_t(i)] = 1.0f;
  const RigResult narrow = run(const_lanes(1, kFrames, 0.0f));
  const RigResult wide = run(moving);
  double error = 0.0, peak = 0.0, right_diff = 0.0;
  for (int i = 0; i < kFrames; ++i) {
    const double a = double(wide.outlets[0][0][size_t(i)]) + double(wide.outlets[1][0][size_t(i)]);
    const double b = double(narrow.outlets[0][0][size_t(i)]) + double(narrow.outlets[1][0][size_t(i)]);
    error = std::max(error, std::abs(a - b));
    peak = std::max(peak, std::abs(b));
    right_diff = std::max(right_diff, std::abs(double(wide.outlets[1][0][size_t(i)]) -
                                               double(narrow.outlets[1][0][size_t(i)])));
  }
  REQUIRE(peak > 0.0);
  CHECK(error <= 1.0e-6 * peak);
  CHECK(right_diff > 1.0e-8);
}

TEST_CASE("modal: Width puts the lowest Mode on the Right at Width one") {
  const Json table{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 0.5}},
       {{"ratio", 100.0}, {"gain", 1.0}, {"t60", 0.5}}}}};
  Settings s;
  s.set(Modal::kModes, 1.0f).set(Modal::kDecay, 0.5f).set(Modal::kWidth, 1.0f);
  const RigResult r = render(table, 4096, 48000.0f, s);
  CHECK(pmo::analyze::measure_levels(r.outlets[Modal::kLeft][0]).peak == 0.0);
  CHECK(pmo::analyze::measure_levels(r.outlets[Modal::kRight][0]).peak > 0.0);
}

TEST_CASE("modal: a swapped Table A takes effect once the transition ends") {
  const std::vector<float> x = swap_tables_between_blocks();
  Settings s;
  s.set(Modal::kPitch, 33.0f).set(Modal::kDecay, 2.0f);
  const RigResult a = render(one_mode(), 16384, 48000.0f, s);
  auto rms = [](const std::vector<float>& v) {
    double sum = 0.0;
    for (size_t i = 12288; i < v.size(); ++i) sum += double(v[i]) * double(v[i]);
    return std::sqrt(sum / double(v.size() - 12288));
  };
  const double swapped = rms(x);
  const double old = rms(a.outlets[0][0]);
  REQUIRE(old > 0.0);
  CHECK(swapped <= 0.6 * old);
}

TEST_CASE("modal: changing Modes while ringing adds a driven Mode") {
  constexpr int kFrames = 32768;
  const Json table{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 0.5}},
       {{"ratio", 2.0}, {"gain", 1.0}, {"t60", 0.5}}}}};
  auto run = [&](bool add) {
    LaneSignals modes(1, std::vector<float>(size_t(kFrames), 0.0f));
    if (add)
      for (int i = 16384; i < kFrames; ++i) modes[0][size_t(i)] = 1.0f;
    ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
    rig.set_inlet(Modal::kIn, sine_lanes(1, kFrames, 440.0, 48000.0, 0.5));
    rig.set_param(Modal::kPitch, const_lanes(1, kFrames, 57.0f));
    rig.set_param(Modal::kDecay, const_lanes(1, kFrames, 0.5f));
    rig.set_param(Modal::kModes, modes);
    rig.set_data(table.dump());
    return rig.run(kFrames);
  };
  const RigResult added = run(true);
  const RigResult single = run(false);
  double diff = 0.0;
  for (int i = 16384; i < kFrames; ++i)
    diff = std::max(diff, std::abs(double(added.outlets[0][0][size_t(i)]) -
                                   double(single.outlets[0][0][size_t(i)])));
  CHECK(diff > 1.0e-7);
}

TEST_CASE("modal: reset clears the coefficient-update cadence for the next block") {
  constexpr int kBlock = 1;
  auto table = pmo::modetable::parse(one_mode(1.0));
  auto instance = pmo::entry_of<Modal>().make(1);
  auto fresh = pmo::entry_of<Modal>().make(1);
  const pmo::Setup setup{48000.0f, kBlock};
  instance->prepare(setup);
  instance->reset(0, pmo::kAllLanes);
  fresh->prepare(setup);
  fresh->reset(0, pmo::kAllLanes);
  auto run_frame = [&](pmo::ModuleInstance& inst, float input) {
    std::vector<pmo::f4> in(static_cast<size_t>(kBlock), pmo::f4(input));
    std::vector<std::vector<pmo::f4>> params(Modal::info.params.size(),
        std::vector<pmo::f4>(static_cast<size_t>(kBlock), pmo::f4(0.0f)));
    for (size_t p = 0; p < params.size(); ++p)
      for (pmo::f4& v : params[p]) v = pmo::f4(Modal::info.params[p].def);
    std::vector<pmo::f4> left(static_cast<size_t>(kBlock)), right(static_cast<size_t>(kBlock));
    const pmo::f4* ins[] = {in.data()};
    std::vector<const pmo::f4*> param_ptrs(params.size());
    for (size_t p = 0; p < params.size(); ++p) param_ptrs[p] = params[p].data();
    pmo::f4* outs[] = {left.data(), right.data()};
    bool connected = true;
    pmo::LaneBits steady[Modal::info.params.size()];
    std::fill(std::begin(steady), std::end(steady), pmo::kAllLanes);
    pmo::Rng rngs[4];
    pmo::Transport transport;
    pmo::GroupSignals signals;
    signals.frames = kBlock;
    signals.inlets = ins;
    signals.connected = &connected;
    signals.params = param_ptrs.data();
    signals.steady = steady;
    signals.outlets = outs;
    signals.rngs = rngs;
    signals.transport = &transport;
    signals.data = table.get();
    inst.process(0, 1, signals);
    return std::array<float, 2>{left[0][0], right[0][0]};
  };
  run_frame(*instance, 0.0f);
  instance->reset(0, pmo::kAllLanes);
  const std::array<float, 2> after = run_frame(*instance, 1.0f);
  const std::array<float, 2> reference = run_frame(*fresh, 1.0f);
  CHECK(reference[0] != 0.0f);
  CHECK(after[0] == reference[0]);
  CHECK(after[1] == reference[1]);
}

TEST_CASE("modal: shape none matches a sine shape at Position half") {
  Settings s;
  s.set(Modal::kPitch, 57.0f).set(Modal::kDecay, 0.5f).set(Modal::kPosition, 0.5f);
  const RigResult none = render(one_mode(2.0, 1.0, 1.0, "none"), 4096, 48000.0f, s);
  const RigResult sine = render(one_mode(2.0, 1.0, 1.0, "sin"), 4096, 48000.0f, s);
  double error = 0.0, peak = 0.0;
  for (int i = 0; i < 4096; ++i) {
    error = std::max(error, std::abs(double(none.outlets[0][0][size_t(i)]) -
                                     double(sine.outlets[0][0][size_t(i)])));
    peak = std::max(peak, std::abs(double(sine.outlets[0][0][size_t(i)])));
  }
  REQUIRE(peak > 0.0);
  CHECK(error <= 1.0e-6 * peak);
}

TEST_CASE("modal: a Modes change at a block boundary applies on that block's first sample") {
  constexpr int kFrames = 32768;
  constexpr int kChange = 16384;
  const Json table{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 0.5}},
       {{"ratio", 2.0}, {"gain", 1.0}, {"t60", 0.5}}}}};
  auto run = [&](bool add) {
    LaneSignals modes(1, std::vector<float>(size_t(kFrames), 0.0f));
    if (add)
      for (int i = kChange; i < kFrames; ++i) modes[0][size_t(i)] = 1.0f;
    ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
    rig.set_inlet(Modal::kIn, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Modal::kPitch, sweep_lanes(1, kFrames, 57.0, 69.0));
    rig.set_param(Modal::kDecay, const_lanes(1, kFrames, 0.5f));
    rig.set_param(Modal::kModes, modes);
    rig.set_data(table.dump());
    return rig.run(kFrames);
  };
  const RigResult added = run(true);
  const RigResult single = run(false);
  CHECK(added.outlets[0][0][size_t(kChange - 1)] == single.outlets[0][0][size_t(kChange - 1)]);
  CHECK(added.outlets[0][0][size_t(kChange)] != single.outlets[0][0][size_t(kChange)]);
}


TEST_CASE("modal: empty Table B is bit-identical to Part 1 Modal") {
  Json harmonic{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 13}}}};
  Settings s;
  s.set(Modal::kModes, 12.0f).set(Modal::kPitch, 57.0f).set(Modal::kDecay, 1.3f)
      .set(Modal::kDamping, 0.4f).set(Modal::kTone, -0.3f).set(Modal::kStretch, 0.12f)
      .set(Modal::kPosition, 0.27f).set(Modal::kWidth, 0.6f);
  const RigResult base = render(harmonic, 16384, 48000.0f, s);
  CHECK(output_hash(base) == 4193720259903733254ull);
  const RigResult marimba = render(shipped("marimba"), 16384, 48000.0f, s);
  CHECK(output_hash(marimba) == 16230252063676626904ull);
  const RigResult null_b = render(with_table_b(harmonic, Json(nullptr)), 16384, 48000.0f, s);
  require_bit_exact(base.outlets[0], null_b.outlets[0]);
  require_bit_exact(base.outlets[1], null_b.outlets[1]);
  Settings driven = s;
  driven.set(Modal::kCoupling, 7.5f).set(Modal::kBRatio, 0.5f);
  const RigResult driven_base = render(harmonic, 16384, 48000.0f, driven);
  const RigResult driven_null = render(with_table_b(harmonic, Json(nullptr)), 16384, 48000.0f, driven);
  require_bit_exact(driven_base.outlets[0], driven_null.outlets[0]);
  require_bit_exact(driven_base.outlets[1], driven_null.outlets[1]);
}

TEST_CASE("modal: coupling step matches the double precision reference") {
  struct Case {
    float stretch, previous_d, w_a, w_b, g_a, g_b, k;
  };
  const Case cases[] = {
      {0.0125f, -0.037f, 0.71f, -0.23f, 0.015f, 0.027f, 0.0041f},
      {-0.004f, 0.061f, -0.44f, 0.92f, 0.031f, 0.008f, 0.12f},
      {0.3f, 0.0f, 0.0f, 0.0f, 0.02f, 0.02f, 0.0f},
      {0.001f, 0.002f, 1.7f, -0.8f, 0.004f, 0.011f, 0.51f}};
  for (const Case& c : cases) {
    CAPTURE(c.k);
    const pmo::modal::CouplingStep got =
        pmo::modal::coupling_step(c.stretch, c.previous_d, c.w_a, c.w_b, c.g_a, c.g_b, c.k);
    const double gsum = double(c.g_a) + double(c.g_b);
    const double f0 = double(c.k) * (double(c.stretch) + 0.5 * double(c.previous_d));
    const double d = (double(c.w_a) - double(c.w_b) - gsum * f0) / (1.0 + gsum * double(c.k) / 2.0);
    const double force = f0 + double(c.k) * d / 2.0;
    const double stretch = double(c.stretch) + (d + double(c.previous_d)) / 2.0;
    CHECK(std::abs(double(got.d) - d) <= 1.0e-6 * std::abs(d));
    CHECK(std::abs(double(got.force) - force) <= 1.0e-6 * std::max(std::abs(force), 1.0e-12));
    CHECK(std::abs(double(got.stretch) - stretch) <= 1.0e-6 * std::max(std::abs(stretch), 1.0e-12));
  }
}

TEST_CASE("modal: two coupled Modes split to f0 and f0 times sqrt of one plus kappa") {
  const Json a = one_mode(1.0, 1.0, 1.0, "none");
  const Json b = one_mode(1.0, -0.3, 0.2, "none");
  const double kappas[] = {0.02, 0.1, 0.5, 1.0};
  const double upper_expected[] = {222.2, 230.7, 269.4, 311.1};
  for (size_t i = 0; i < 4; ++i) {
    CAPTURE(kappas[i]);
    Settings s;
    s.set(Modal::kPitch, float(note_for_hz(220.0))).set(Modal::kDecay, 4.0f)
        .set(Modal::kModes, 0.0f).set(Modal::kBRatio, 1.0f).set(Modal::kCoupling, float(kappas[i]));
    const RigResult r = render(with_table_b(a, b), rounded_frames(8.0, 48000.0f), 48000.0f, s);
    PeakOptions deep = analysis_options();
    deep.min_level_db = -300.0;
    deep.max_peaks = 256;
    const auto find_in = [&](double hz) -> std::optional<Peak> {
      const auto peaks = pmo::analyze::find_peaks(r.outlets[Modal::kLeft][0], 48000.0f, deep);
      const Peak* best = nullptr;
      double distance = std::numeric_limits<double>::infinity();
      for (const Peak& p : peaks) {
        const double d = std::abs(1200.0 * std::log2(p.freq_hz / hz));
        if (d < distance) {
          distance = d;
          best = &p;
        }
      }
      if (!best || distance > 100.0) return std::nullopt;
      return *best;
    };
    const double lower = 220.0;
    const double upper = 220.0 * std::sqrt(1.0 + kappas[i]);
    CHECK(std::abs(upper_expected[i] - upper) <= 0.005 * upper_expected[i]);
    const auto p_low = find_in(lower);
    const auto p_high = find_in(upper);
    REQUIRE(p_low.has_value());
    REQUIRE(p_high.has_value());
    CHECK(std::abs(p_low->freq_hz - lower) <= 0.005 * lower);
    CHECK(std::abs(p_high->freq_hz - upper) <= 0.005 * upper);
    CHECK(std::abs(p_high->freq_hz - upper_expected[i]) <= 0.005 * upper_expected[i]);
  }
}

TEST_CASE("modal: coupled energy never grows with Table A and Table B one Mode each") {
  const Json a = one_mode(1.0, 1.0, 1.0, "none");
  const Json b = one_mode(1.0, 1.0, 1.0, "none");
  constexpr int kFrames = 60 * 48000;
  for (int step = 0; step <= 10; ++step) {
    const float kappa = float(step);
    CAPTURE(kappa);
    Settings s;
    s.set(Modal::kPitch, float(note_for_hz(220.0))).set(Modal::kDecay, 60.0f)
        .set(Modal::kModes, 0.0f).set(Modal::kBRatio, 1.0f).set(Modal::kCoupling, kappa);
    const RigResult r = render(with_table_b(a, b), kFrames, 48000.0f, s);
    const auto& x = r.outlets[Modal::kLeft][0];
    REQUIRE(pmo::analyze::scan_non_finite(x).nan_count == 0);
    double previous_db = -std::numeric_limits<double>::infinity();
    for (int second = 0; second < 60; ++second) {
      const double rms = pmo::analyze::measure_levels(
          std::span<const float>(x).subspan(second * 48000, 48000)).rms;
      const double db = rms > 0.0 ? 20.0 * std::log10(rms) : -std::numeric_limits<double>::infinity();
      if (std::isfinite(previous_db) && std::isfinite(db)) {
        CAPTURE(second);
        CHECK(db - previous_db <= 0.01);
      }
      previous_db = db;
    }
  }
}

TEST_CASE("modal: Table B Ratio scales its table ratio and Pitch") {
  const double ratios[] = {0.5, 1.0, 1.5, 2.0};
  Json a = one_mode(1.0, 1.0, 1.0, "none");
  const Json b = one_mode(1.5, 1.0, 1.0, "none");
  for (double br : ratios) {
    CAPTURE(br);
    Settings s;
    s.set(Modal::kPitch, float(note_for_hz(220.0))).set(Modal::kDecay, 1.0f)
        .set(Modal::kModes, 0.0f).set(Modal::kBRatio, float(br)).set(Modal::kCoupling, 0.0f);
    const double expected = 220.0 * br * 1.5;
    const RigResult r = render(with_table_b(a, b), rounded_frames(2.0, 48000.0f), 48000.0f, s);
    const auto p = nearest_peak(r.outlets[Modal::kLeft][0], 48000.0f, expected);
    REQUIRE(p.has_value());
    CHECK(std::abs(cents(p->freq_hz, expected)) <= 1.0);
  }
  Settings extremes;
  extremes.set(Modal::kPitch, float(note_for_hz(220.0))).set(Modal::kDecay, 1.0f)
      .set(Modal::kModes, 0.0f).set(Modal::kBRatio, Modal::info.params[Modal::kBRatio].max)
      .set(Modal::kCoupling, 0.0f);
  const RigResult top = render(with_table_b(a, b), rounded_frames(1.0, 48000.0f), 48000.0f, extremes);
  const auto p_top = nearest_peak(top.outlets[Modal::kLeft][0], 48000.0f, 220.0 * 4.0 * 1.5);
  REQUIRE(p_top.has_value());
  CHECK(std::abs(cents(p_top->freq_hz, 220.0 * 4.0 * 1.5)) <= 1.0);
}

TEST_CASE("modal: Table B culling leaves no output above 0.46 fs") {
  Json a = one_mode(1.0, 1.0, 0.5, "none");
  Json b{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"hz", 20000.0}, {"gain", 1.0}, {"t60", 0.5}},
       {{"ratio", 200.0}, {"gain", 1.0}, {"t60", 0.5}}}}};
  Settings s;
  s.set(Modal::kPitch, float(note_for_hz(220.0))).set(Modal::kDecay, 0.5f).set(Modal::kModes, 1.0f);
  const RigResult r = render(with_table_b(a, b), 96000, 48000.0f, s);
  const auto peaks = pmo::analyze::find_peaks(r.outlets[Modal::kLeft][0], 48000.0f, analysis_options());
  REQUIRE(!peaks.empty());
  double main_db = -std::numeric_limits<double>::infinity();
  double high_db = -std::numeric_limits<double>::infinity();
  for (const Peak& p : peaks) {
    main_db = std::max(main_db, p.level_db);
    if (p.freq_hz > 0.46 * 48000.0) high_db = std::max(high_db, p.level_db);
  }
  CHECK(high_db <= main_db - 100.0);
}

TEST_CASE("modal: Width applies to Table B and preserves Left plus Right") {
  Json a = fixed_mode(20000.0, 1.0, 0.5);
  Json b{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 1.0}},
       {{"ratio", 2.0}, {"gain", 1.0}, {"t60", 1.0}}}}};
  constexpr int kFrames = 8192;
  const LaneSignals in = sine_lanes(1, kFrames, 137.0, 48000.0, 0.05);
  Settings s;
  s.set(Modal::kPitch, float(note_for_hz(220.0))).set(Modal::kDecay, 0.2f)
      .set(Modal::kModes, 1.0f).set(Modal::kWidth, 0.0f);
  const RigResult narrow = render(with_table_b(a, b), kFrames, 48000.0f, s, &in);
  require_bit_exact(narrow.outlets[0], narrow.outlets[1]);
  s.set(Modal::kWidth, 1.0f);
  const RigResult wide = render(with_table_b(a, b), kFrames, 48000.0f, s, &in);
  double error = 0.0, peak = 0.0, right_diff = 0.0;
  for (int i = 0; i < kFrames; ++i) {
    const double a_sum = double(wide.outlets[0][0][size_t(i)]) + double(wide.outlets[1][0][size_t(i)]);
    const double b_sum = double(narrow.outlets[0][0][size_t(i)]) + double(narrow.outlets[1][0][size_t(i)]);
    error = std::max(error, std::abs(a_sum - b_sum));
    peak = std::max(peak, std::abs(b_sum));
    right_diff = std::max(right_diff, std::abs(double(wide.outlets[1][0][size_t(i)]) -
                                               double(narrow.outlets[1][0][size_t(i)])));
  }
  REQUIRE(peak > 0.0);
  CHECK(error <= 1.0e-6 * peak);
  CHECK(right_diff > 1.0e-8);
}

TEST_CASE("modal: all Parameters at audio rate with Table B stay finite denormal free for 60 seconds") {
  constexpr int kFrames = 60 * 48000;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; i += 32) in[0][size_t(i)] = (i & 32) ? 1.0f : -1.0f;
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  rig.set_inlet(Modal::kIn, in);
  Json a{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 32}}}};
  Json b{{"format", 1}, {"formula", {{"name", "bar"}, {"ends", "free"}, {"count", 16}}}};
  rig.set_data(with_table_b(a, b).dump());
  rig.set_param(Modal::kModes, const_lanes(1, kFrames, 31.0f));
  for (int p : {int(Modal::kPitch), int(Modal::kDecay), int(Modal::kDamping), int(Modal::kTone),
                int(Modal::kStretch), int(Modal::kPosition), int(Modal::kWidth),
                int(Modal::kBRatio), int(Modal::kCoupling)}) {
    const auto& pi = Modal::info.params[size_t(p)];
    rig.set_param(p, sweep_lanes(1, kFrames, pi.min, pi.max));
  }
  const RigResult r = rig.run(kFrames);
  double peak = 0.0;
  for (size_t o = 0; o < r.outlets.size(); ++o) {
    require_clean(r.outlets[o][0]);
    peak = std::max(peak, pmo::analyze::measure_levels(r.outlets[o][0]).peak);
  }
  MESSAGE("modal coupled 60 s peak=" << peak);
  CHECK(peak <= 64.0);
}

TEST_CASE("modal: stability with In at zero does not grow at extreme Coupling and B Ratio") {
  constexpr int kFrames = 60 * 48000;
  const Json a = one_mode(1.0, 1.0, 1.0, "none");
  const Json b = one_mode(1.5, 1.0, 1.0, "none");
  for (float br : {0.25f, 4.0f}) {
    CAPTURE(br);
    Settings s;
    s.set(Modal::kPitch, float(note_for_hz(220.0))).set(Modal::kDecay, 1.0f)
        .set(Modal::kModes, 0.0f).set(Modal::kBRatio, br).set(Modal::kCoupling, 10.0f);
    LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
    in[0][0] = 1.0f;
    const RigResult r = render(with_table_b(a, b), kFrames, 48000.0f, s, &in);
    const auto& x = r.outlets[Modal::kLeft][0];
    require_clean(x);
    const double early = pmo::analyze::measure_levels(std::span<const float>(x).subspan(0, 48000)).rms;
    double late = 0.0;
    for (int second = 50; second < 60; ++second)
      late = std::max(late, pmo::analyze::measure_levels(
          std::span<const float>(x).subspan(second * 48000, 48000)).rms);
    REQUIRE(early > 0.0);
    CHECK(late <= early);
  }
}

TEST_CASE("modal: 32 Modes in each table with steady Pitch and Coupling costs at most 2 percent per Voice") {
  constexpr int kFrames = 48000;
  Json a{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 32}}}};
  Json b{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 32}}}};
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  rig.set_inlet(Modal::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0));
  rig.set_data(with_table_b(a, b).dump());
  rig.set_param(Modal::kModes, const_lanes(16, kFrames, 31.0f));
  rig.set_param(Modal::kPitch, const_lanes(16, kFrames, 57.0f));
  rig.set_param(Modal::kBRatio, const_lanes(16, kFrames, 1.0f));
  rig.set_param(Modal::kCoupling, const_lanes(16, kFrames, 1.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH modal-coupled-64-steady ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
              ns, percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 2.0e7);
#endif
}

TEST_CASE("modal: f4 Table B Mode batches are bit-exact against the scalar Mode loop with coupling on") {
  Json a{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 13}}}};
  Json b{{"format", 1}, {"formula", {{"name", "bar"}, {"ends", "free"}, {"count", 13}}}};
  const Json data = with_table_b(a, b);
  constexpr int kFrames = 16384;
  const LaneSignals in = full_scale_lanes(1, kFrames, 3401);
  auto run_at = [&](auto tag, int block) {
    using M = decltype(tag);
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = 1, .block = block, .sample_rate = 48000.0f, .seed = 34});
    rig.set_inlet(M::kIn, in);
    rig.set_data(data.dump());
    rig.set_param(M::kModes, const_lanes(1, kFrames, 12.0f));
    rig.set_param(M::kPitch, sweep_lanes(1, kFrames, 33.0f, 103.0f));
    rig.set_param(M::kDecay, sweep_lanes(1, kFrames, 0.02f, 3.0f));
    rig.set_param(M::kDamping, sweep_lanes(1, kFrames, 0.0f, 3.0f));
    rig.set_param(M::kTone, sweep_lanes(1, kFrames, -1.0f, 1.0f));
    rig.set_param(M::kStretch, sweep_lanes(1, kFrames, -0.5f, 0.5f));
    rig.set_param(M::kPosition, sweep_lanes(1, kFrames, 0.0f, 1.0f));
    rig.set_param(M::kWidth, sweep_lanes(1, kFrames, 0.0f, 1.0f));
    rig.set_param(M::kBRatio, sweep_lanes(1, kFrames, 0.25f, 4.0f));
    rig.set_param(M::kCoupling, sweep_lanes(1, kFrames, 0.0f, 10.0f));
    return rig.run(kFrames);
  };
  const RigResult reference = run_at(ModalScalar{}, 16);
  for (int block : {1, 4, 16, 64}) {
    CAPTURE(block);
    const RigResult batched = run_at(Modal{}, block);
    require_bit_exact(reference.outlets[0], batched.outlets[0]);
    require_bit_exact(reference.outlets[1], batched.outlets[1]);
  }
}

TEST_CASE("modal: exact SVF coefficients stay exact for very short T60") {
  const auto c = pmo::modal::mode_coefficients(48000.0f, 20.0f, 0.0001f);
  const double g = std::tan(kPi * 20.0 / 48000.0);
  const double q = std::pow(10.0, -6.0 / (48000.0 * 0.0001));
  const double r = (1.0 + g * g) * (1.0 - q) / (g * (1.0 + q));
  const double h = 1.0 / (1.0 + r * g + g * g);
  CHECK(std::abs(double(c.g) - g) <= 1.0e-6 * g);
  CHECK(std::abs(double(c.q) - q) <= 1.0e-6 * q);
  CHECK(std::abs(double(c.r) - r) <= 1.0e-6 * r);
  CHECK(std::abs(double(c.h) - h) <= 1.0e-6 * h);
}

TEST_CASE("modal: removing Table B clears its ringing and coupling before it returns") {
  const Json silent_a = fixed_mode(20000.0, 1.0, 0.5);
  const Json with_b = with_table_b(silent_a, one_mode(1.0, 1.0, 1.0, "none"));
  Settings s;
  s.set(Modal::kPitch, float(note_for_hz(220.0))).set(Modal::kDecay, 1.0f)
      .set(Modal::kModes, 0.0f).set(Modal::kBRatio, 1.0f).set(Modal::kCoupling, 0.5f);
  const auto t_with = load_table(with_b);
  const auto t_without = load_table(silent_a);
  const std::vector<float> x =
      render_switched({t_with, t_without, t_with}, {1024, 1024, 2048}, s);
  const double first = pmo::analyze::measure_levels(std::span<const float>(x).subspan(0, 1024)).peak;
  const double third = pmo::analyze::measure_levels(std::span<const float>(x).subspan(2048, 2048)).peak;
  REQUIRE(first > 0.0);
  CHECK(third == 0.0);
}

TEST_CASE("modal: swapping Table A while coupled rings the new table without a step") {
  const Json b = fixed_mode(20000.0, 1.0, 0.5);
  const auto shared_b = pmo::modetable::parse(b);
  Settings s;
  s.set(Modal::kPitch, 21.0f).set(Modal::kDecay, 60.0f)
      .set(Modal::kModes, 0.0f).set(Modal::kBRatio, 1.0f).set(Modal::kCoupling, 0.5f);
  const std::vector<float> x = render_switched(
      {combine_tables(pmo::modetable::parse(one_mode(1.0, 1.0, 1.0, "none")), shared_b),
       combine_tables(pmo::modetable::parse(one_mode(1.0, 0.7, 1.0, "none")), shared_b)},
      {8192, 8192}, s);
  const double present = pmo::analyze::measure_levels(std::span<const float>(x).subspan(4096, 8192)).peak;
  double step = 0.0;
  for (size_t i = 4097; i < 12288; ++i) step = std::max(step, std::abs(double(x[i]) - double(x[i - 1])));
  MESSAGE("coupled A swap present=" << present << " max_step=" << step << " limit=" << present * 0.01);
  CHECK(step <= present * 0.01);
  const double before = pmo::analyze::measure_levels(std::span<const float>(x).subspan(1024, 4096)).rms;
  const double after = pmo::analyze::measure_levels(std::span<const float>(x).subspan(10240, 4096)).rms;
  CHECK(after <= 0.9 * before);
}

TEST_CASE("modal: swapping Table B while coupled rings the new table without a step") {
  const Json a = fixed_mode(20000.0, 1.0, 0.5);
  const auto base_a = std::make_shared<pmo::modetable::Table>(*pmo::modetable::parse(a));
  Settings s;
  s.set(Modal::kPitch, 21.0f).set(Modal::kDecay, 60.0f)
      .set(Modal::kModes, 0.0f).set(Modal::kBRatio, 1.0f).set(Modal::kCoupling, 0.5f);
  const std::vector<float> x = render_switched_b(
      base_a,
      {pmo::modetable::parse(one_mode(1.0, 1.0, 1.0, "none")),
       pmo::modetable::parse(one_mode(1.0, 0.7, 1.0, "none"))},
      {8192, 8192}, s);
  const double present = pmo::analyze::measure_levels(std::span<const float>(x).subspan(4096, 8192)).peak;
  double step = 0.0;
  for (size_t i = 4097; i < 12288; ++i) step = std::max(step, std::abs(double(x[i]) - double(x[i - 1])));
  MESSAGE("coupled B swap present=" << present << " max_step=" << step << " limit=" << present * 0.01);
  CHECK(step <= present * 0.01);
  const double before = pmo::analyze::measure_levels(std::span<const float>(x).subspan(1024, 4096)).rms;
  const double after = pmo::analyze::measure_levels(std::span<const float>(x).subspan(10240, 4096)).rms;
  CHECK(after <= 0.9 * before);
}

TEST_CASE("modal: changing Modes while coupled rings adds the new Mode") {
  constexpr int kFrames = 32768;
  constexpr int kChange = 16384;
  const Json a{{"format", 1}, {"shape", "none"}, {"modes",
      {{{"ratio", 1.0}, {"gain", 1.0}, {"t60", 0.5}},
       {{"ratio", 2.0}, {"gain", 1.0}, {"t60", 0.5}}}}};
  const Json data = with_table_b(a, one_mode(1.5, 1.0, 0.5, "none"));
  auto run = [&](bool add) {
    LaneSignals modes(1, std::vector<float>(size_t(kFrames), 0.0f));
    if (add)
      for (int i = kChange; i < kFrames; ++i) modes[0][size_t(i)] = 1.0f;
    ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
    rig.set_inlet(Modal::kIn, sine_lanes(1, kFrames, 220.0, 48000.0, 0.5));
    rig.set_param(Modal::kPitch, const_lanes(1, kFrames, 57.0f));
    rig.set_param(Modal::kDecay, const_lanes(1, kFrames, 0.5f));
    rig.set_param(Modal::kModes, modes);
    rig.set_param(Modal::kCoupling, const_lanes(1, kFrames, 0.5f));
    rig.set_data(data.dump());
    return rig.run(kFrames);
  };
  const RigResult added = run(true);
  const RigResult single = run(false);
  double diff = 0.0;
  for (int i = kChange; i < kFrames; ++i)
    diff = std::max(diff, std::abs(double(added.outlets[0][0][size_t(i)]) -
                                   double(single.outlets[0][0][size_t(i)])));
  CHECK(diff > 1.0e-7);
}

TEST_CASE("modal: every Parameter step settles on target pitch through the Engine") {
  constexpr int kWindow = 12000;
  constexpr size_t kBegin = 24096 - kWindow - 2048;
  std::array<std::vector<float>, 3> refs;
  std::array<double, 3> ref_hz{};
  const int blocks[3] = {1, 16, 64};
  for (int bi = 0; bi < 3; ++bi) {
    refs[size_t(bi)] = render_modal_engine(blocks[bi], ModalChange::None, 0);
    ref_hz[size_t(bi)] = ar2_frequency(refs[size_t(bi)], kBegin, kWindow);
  }
  auto output_diff = [](const std::vector<float>& a, const std::vector<float>& b) {
    double diff = 0.0;
    for (size_t i = 0; i < a.size(); ++i) diff = std::max(diff, double(std::abs(a[i] - b[i])));
    return diff;
  };
  auto cents_from = [&](const std::vector<float>& x, int bi) {
    return 1200.0 * std::log2(ar2_frequency(x, kBegin, kWindow) / ref_hz[size_t(bi)]);
  };
  for (int bi = 0; bi < 3; ++bi) {
    const int block = blocks[bi];
    for (int frame = 0; frame <= 16; ++frame) {
      CAPTURE(block);
      CAPTURE(frame);
      const std::vector<float> got = render_modal_engine(block, ModalChange::ParamEvent, frame);
      CHECK(output_diff(got, refs[size_t(bi)]) == 0.0);
      CHECK(std::abs(cents_from(got, bi)) <= 0.01);
      const std::vector<float> cable = render_modal_engine(block, ModalChange::CableStep, 1024 + frame);
      CHECK(output_diff(cable, refs[size_t(bi)]) == 0.0);
      CHECK(std::abs(cents_from(cable, bi)) <= 0.01);
    }
    const std::vector<float> live = render_modal_engine(block, ModalChange::LiveEdit, 1024);
    CHECK(output_diff(live, refs[size_t(bi)]) == 0.0);
    CHECK(std::abs(cents_from(live, bi)) <= 0.01);
  }
}


TEST_CASE("modal: Damping Tone Stretch and Position refresh after a Parameter event or Cable step") {
  struct Case { int param; double target; };
  const Case cases[] = {{Modal::kDamping, 2.0}, {Modal::kTone, 0.75},
                        {Modal::kStretch, 0.4}, {Modal::kPosition, 0.37}};
  auto output_diff = [](const std::vector<float>& a, const std::vector<float>& b) {
    double diff = 0.0;
    for (size_t i = 0; i < a.size(); ++i) diff = std::max(diff, double(std::abs(a[i] - b[i])));
    return diff;
  };
  for (const Case& cs : cases) {
    const double from = double(Modal::info.params[size_t(cs.param)].def);
    for (int block : {1, 16, 64}) {
      const std::vector<float> reference =
          render_modal_param_engine(block, cs.param, cs.target, cs.target, false, 0);
      const double cable_target = double(float(from) + float(cs.target - from));
      const std::vector<float> cable_reference =
          render_modal_param_engine(block, cs.param, cable_target, cable_target, false, 0);
      for (int frame = 0; frame <= 16; ++frame) {
        CAPTURE(Modal::info.params[size_t(cs.param)].id);
        CAPTURE(block);
        CAPTURE(frame);
        const std::vector<float> event =
            render_modal_param_engine(block, cs.param, from, cs.target, false, frame);
        CHECK(output_diff(event, reference) == 0.0);
        const std::vector<float> cable =
            render_modal_param_engine(block, cs.param, from, cs.target, true, 1024 + frame);
        CHECK(output_diff(cable, cable_reference) == 0.0);
      }
    }
  }
}

TEST_CASE("modal: a tuning expression late in a Voice's first block takes effect for fresh and reused Voices") {
  for (int block : {1, 16, 64}) {
    for (bool reused : {false, true}) {
      for (int frame : {13, 14, 15}) {
        CAPTURE(block);
        CAPTURE(reused);
        CAPTURE(frame);
        const std::vector<float> got = render_modal_voice(block, reused, frame);
        const size_t begin = size_t((reused ? 144 : 0) + 4096);
        const double measured = ar2_frequency(got, begin, 12000);
        const double expected = double(pmo::math::note_to_freq(62.0f));
        CAPTURE(measured);
        CAPTURE(expected);
        CHECK(std::abs(1200.0 * std::log2(measured / expected)) <= 0.1);
      }
    }
  }
}

TEST_CASE("modal levels: Strike Mallet reference peaks at -15 dBFS") {
  const double peak = strike_modal_peak_db("default", 0, 60, 2.0f);
  CAPTURE(peak);
  CHECK(peak >= -16.0);
  CHECK(peak <= -14.0);
}

TEST_CASE("modal levels: all Strike study combinations stay finite and bounded and change at most 6 dB over Decay") {
  const char* tables[] = {"default", "marimba", "bell", "membrane"};
  const int notes[] = {36, 60, 84};
  const float decays[] = {0.2f, 0.5f, 2.0f, 10.0f};
  double lowest = 1.0e9;
  double highest = -1.0e9;
  double worst_spread = 0.0;
  int below = 0;
  int above = 0;
  for (int model = 0; model < 3; ++model) {
    for (const char* table : tables) {
      for (int note : notes) {
        double lo = 1.0e9;
        double hi = -1.0e9;
        for (float decay : decays) {
          const double peak = strike_modal_peak_db(table, model, note, decay);
          CAPTURE(model);
          CAPTURE(table);
          CAPTURE(note);
          CAPTURE(decay);
          CAPTURE(peak);
          CHECK(peak >= -40.0);
          CHECK(peak <= 6.0);
          below += peak < -36.0;
          above += peak > -3.0;
          lowest = std::min(lowest, peak);
          highest = std::max(highest, peak);
          lo = std::min(lo, peak);
          hi = std::max(hi, peak);
        }
        const double spread = hi - lo;
        worst_spread = std::max(worst_spread, spread);
        CAPTURE(model);
        CAPTURE(table);
        CAPTURE(note);
        CAPTURE(spread);
        CHECK(spread <= 6.0);
      }
    }
  }
  MESSAGE("study peaks " << lowest << " to " << highest << " dBFS, span " << (highest - lowest)
                         << ", below -36 " << below << ", above -3 " << above
                         << ", worst Decay change " << worst_spread);
}

TEST_CASE("modal levels: tuning and T60 stay within 0.1 cent and 0.5 percent of their targets") {
  for (double hz : {55.0, 220.0, 440.0, 5000.0, 10000.0, 19000.0}) {
    for (double t60 : {0.02, 0.2, 1.0}) {
      if (t60 * hz < 3.0) continue;
      Settings s;
      s.set(Modal::kPitch, float(note_for_hz(hz))).set(Modal::kDecay, float(t60));
      const int frames = rounded_frames(std::max(0.3, 1.15 * t60), 48000.0f);
      const RigResult r = render(one_mode(), frames, 48000.0f, s);
      const auto p = nearest_peak(r.outlets[Modal::kLeft][0], 48000.0f, hz, true);
      REQUIRE(p.has_value());
      REQUIRE(std::isfinite(p->t60_s));
      CAPTURE(hz);
      CAPTURE(t60);
      CAPTURE(p->freq_hz);
      CAPTURE(p->t60_s);
      CHECK(std::abs(cents(p->freq_hz, hz)) <= 0.1);
      CHECK(std::abs(p->t60_s - t60) <= 0.005 * t60);
    }
  }
}

TEST_CASE("modal levels: limiter is bit-identical to the linear output at -3 dBFS") {
  double peak = 0.0;
  float amplitude = 1.0f;
  for (int i = 0; i < 120; ++i) {
    peak = render_impulse_peak(amplitude);
    if (peak <= 0.70) break;
    amplitude *= 0.5f;
  }
  for (int i = 0; i < 120 && peak < 0.70; ++i) {
    amplitude *= 2.0f;
    peak = render_impulse_peak(amplitude);
  }
  float lo = peak < 0.70 ? amplitude : amplitude * 0.5f;
  float hi = peak < 0.70 ? amplitude * 2.0f : amplitude;
  for (int i = 0; i < 60; ++i) {
    const float mid = 0.5f * (lo + hi);
    const double p = render_impulse_peak(mid);
    if (p < 0.70) lo = mid;
    else hi = mid;
  }
  const double chosen = render_impulse_peak(lo);
  CAPTURE(lo);
  CAPTURE(chosen);
  REQUIRE(chosen >= 0.69);
  REQUIRE(chosen <= 0.70);
  const RigResult full = render_impulse_scaled(lo);
  const RigResult half = render_impulse_scaled(lo * 0.5f);
  for (size_t o = 0; o < 2; ++o) {
    REQUIRE(full.outlets[o][0].size() == half.outlets[o][0].size());
    for (size_t i = 0; i < full.outlets[o][0].size(); ++i)
      CHECK(full.outlets[o][0][i] == 2.0f * half.outlets[o][0][i]);
  }
}

TEST_CASE("modal levels: a steady 0 dBFS sine on each first 8 Modes stays under +6 dBFS") {
  constexpr int kFrames = 48000;
  const double f0 = double(pmo::math::note_to_freq(60.0f));
  Json table{{"format", 1}, {"shape", "sin"}, {"modes", Json::array()}};
  for (int i = 0; i < 8; ++i)
    table["modes"].push_back({{"ratio", i + 1}, {"gain", 1.0}, {"t60", 1.0}, {"k", i + 1}});
  for (int m = 0; m < 8; ++m) {
    const double hz = f0 * double(m + 1);
    Settings s;
    s.set(Modal::kModes, 7.0f).set(Modal::kPitch, 60.0f).set(Modal::kDecay, 10.0f)
        .set(Modal::kDamping, 0.0f).set(Modal::kTone, 0.0f).set(Modal::kStretch, 0.0f)
        .set(Modal::kPosition, 0.137f).set(Modal::kWidth, 0.0f);
    const LaneSignals in = sine_lanes(1, kFrames, hz, 48000.0, 1.0);
    const RigResult r = render(table, kFrames, 48000.0f, s, &in, 16);
    double peak = 0.0;
    for (size_t o = 0; o < 2; ++o) {
      require_clean(r.outlets[o][0]);
      peak = std::max(peak, pmo::analyze::measure_levels(r.outlets[o][0]).peak);
    }
    const double peak_db = db20(peak);
    CAPTURE(m);
    CAPTURE(hz);
    CAPTURE(peak_db);
    CHECK(peak > 0.0);
    CHECK(peak_db < 6.0);
  }
}

TEST_CASE("modal levels: noise and audio-rate modulation of every Parameter stay finite and bounded") {
  constexpr int kFrames = 48000;
  std::mt19937 rng(63);
  LaneSignals input(1, std::vector<float>(size_t(kFrames), 0.0f));
  {
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    for (float& x : input[0]) x = dist(rng);
  }
  Json a{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 16}}}};
  Json b{{"format", 1}, {"formula", {{"name", "bar"}, {"ends", "free"}, {"count", 16}}}};
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  rig.set_inlet(Modal::kIn, input);
  rig.set_data(with_table_b(a, b).dump());
  {
    LaneSignals modes(1, std::vector<float>(size_t(kFrames), 0.0f));
    std::uniform_int_distribution<int> choice(0, 31);
    for (int base = 0; base < kFrames; base += 16) {
      const float v = float(choice(rng));
      for (int i = 0; i < 16; ++i) modes[0][size_t(base + i)] = v;
    }
    rig.set_param(Modal::kModes, modes);
  }
  for (int p : {int(Modal::kPitch), int(Modal::kDecay), int(Modal::kDamping), int(Modal::kTone),
                int(Modal::kStretch), int(Modal::kPosition), int(Modal::kWidth),
                int(Modal::kBRatio), int(Modal::kCoupling)}) {
    const auto& info = Modal::info.params[size_t(p)];
    std::uniform_real_distribution<float> dist(info.min, info.max);
    LaneSignals v(1, std::vector<float>(size_t(kFrames), 0.0f));
    for (float& x : v[0]) x = dist(rng);
    rig.set_param(p, v);
  }
  const RigResult r = rig.run(kFrames);
  double peak = 0.0;
  for (size_t o = 0; o < r.outlets.size(); ++o) {
    require_clean(r.outlets[o][0]);
    peak = std::max(peak, pmo::analyze::measure_levels(r.outlets[o][0]).peak);
  }
  MESSAGE("noise modulation peak=" << peak);
  CHECK(peak <= 2.0);
}

TEST_CASE("modal levels: a silent Modal Voice still ends") {
  constexpr int kFrames = 4 * 48000;
  pmo::CompileResult compiled =
      pmo::compile(strike_modal_patch("default", 0, 2.0f), pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  struct EndState {
    int count = 0;
    int frame = -1;
  } end;
  engine.set_note_end_callback(&end, [](void* ctx, const pmo::NoteEnd& note) {
    auto* state = static_cast<EndState*>(ctx);
    ++state->count;
    state->frame = note.frame;
  });
  std::vector<float> in_l(size_t(kFrames), 0.0f), in_r(size_t(kFrames), 0.0f);
  std::vector<float> out_l(size_t(kFrames), 0.0f), out_r(size_t(kFrames), 0.0f);
  std::vector<pmo::Event> pending;
  pmo::Event on;
  on.kind = pmo::Event::NoteOn;
  on.frame = 0;
  on.key = 60;
  on.note_id = 1;
  on.velocity = 0.8f;
  pending.push_back(on);
  int at = 0;
  while (at < kFrames) {
    const int n = std::min(512, kFrames - at);
    std::vector<pmo::Event> events;
    for (pmo::Event e : pending) {
      if (e.frame >= at && e.frame < at + n) {
        e.frame -= at;
        events.push_back(e);
      }
    }
    pending.erase(std::remove_if(pending.begin(), pending.end(),
                                 [&](const pmo::Event& e) { return e.frame < at + n; }),
                  pending.end());
    if (4800 >= at && 4800 < at + n) {
      pmo::Event off;
      off.kind = pmo::Event::NoteOff;
      off.frame = 4800 - at;
      off.key = 60;
      off.note_id = 1;
      off.release_velocity = 0.4f;
      events.push_back(off);
    }
    const float* in[2] = {in_l.data() + at, in_r.data() + at};
    float* out[2] = {out_l.data() + at, out_r.data() + at};
    engine.process(in, out, n, pmo::Transport{}, events);
    at += n;
  }
  CAPTURE(end.frame);
  CHECK(end.count == 1);
  CHECK(end.frame >= 0);
  CHECK(end.frame < 192000);
}

TEST_CASE("modal levels: CPU per Voice stays within the Modal budget with limiter and Decay gain") {
  constexpr int kFrames = 48000;
  Json table{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0}, {"count", 32}}}};
  {
    ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 34});
    rig.set_inlet(Modal::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0));
    rig.set_data(table.dump());
    rig.set_param(Modal::kModes, const_lanes(16, kFrames, 31.0f));
    rig.set_param(Modal::kPitch, const_lanes(16, kFrames, 57.0f));
    rig.set_param(Modal::kDecay, const_lanes(16, kFrames, 2.0f));
    const double ns = rig.bench(1.0);
    std::printf("BENCH modal-levels-32-steady ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
                ns, percent_of_one_core(ns));
    CHECK(std::isfinite(ns));
    CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    CHECK(ns <= 1.0e7);
#endif
  }
  {
    ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 34});
    rig.set_inlet(Modal::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0));
    rig.set_data(table.dump());
    rig.set_param(Modal::kModes, const_lanes(16, kFrames, 31.0f));
    rig.set_param(Modal::kPitch, const_lanes(16, kFrames, 57.0f));
    rig.set_param(Modal::kDecay, sweep_lanes(16, kFrames, 0.05f, 8.0f));
    const double ns = rig.bench(1.0);
    std::printf("BENCH modal-levels-32-moving-decay ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
                ns, percent_of_one_core(ns));
    CHECK(std::isfinite(ns));
    CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    CHECK(ns <= 3.0e7);
#endif
  }
}
