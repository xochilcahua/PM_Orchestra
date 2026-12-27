// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/engine.h>
#include <pmo/registry.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::Json;
using t17test::WindowRig;

namespace {

Json make_patch(const std::string& type, const Json& params) {
  Json patch;
  patch["format"] = 1;
  patch["settings"] = {{"polyphony", 1}, {"block_size", 16}, {"safety_limiter", false}};
  patch["modules"] = Json::array();
  patch["modules"].push_back({{"id", 1}, {"type", "audio_in"}});
  patch["modules"].push_back({{"id", 2}, {"type", type}, {"params", params}});
  patch["modules"].push_back({{"id", 3}, {"type", "audio_out"}, {"params", {{"gain", 0.0}}}});
  patch["cables"] = Json::array();
  auto wire = [&](const char* from_out, uint32_t to, const char* to_in) {
    patch["cables"].push_back({{"from", {{"module", 1}, {"outlet", from_out}}},
                               {"to", {{"module", to}, {"inlet", to_in}}}});
  };
  auto out = [&](uint32_t from, const char* from_out, uint32_t to, const char* to_in) {
    patch["cables"].push_back({{"from", {{"module", from}, {"outlet", from_out}}},
                               {"to", {{"module", to}, {"inlet", to_in}}}});
  };
  auto stereo = [&](const char* in_l, const char* in_r, const char* out_l, const char* out_r) {
    wire("left", 2, in_l);
    wire("right", 2, in_r);
    out(2, out_l, 3, "left");
    out(2, out_r, 3, "right");
  };
  if (type == "chorus" || type == "compressor" || type == "delay" || type == "eq" ||
      type == "phaser" || type == "reverb") {
    stereo("left", "right", "left", "right");
  } else if (type == "mixer") {
    stereo("in1_l", "in1_r", "left", "right");
  } else if (type == "crossfade") {
    stereo("left_a", "right_a", "left", "right");
  } else if (type == "mid_side") {
    stereo("a", "b", "out_a", "out_b");
  } else if (type == "pan") {
    wire("left", 2, "in");
    out(2, "left", 3, "left");
    out(2, "right", 3, "right");
  } else if (type == "modal" || type == "string") {
    wire("left", 2, "in");
    out(2, "left", 3, "left");
    out(2, "right", 3, "right");
  } else if (type == "freq_shifter") {
    wire("left", 2, "in");
    out(2, "up", 3, "left");
    out(2, "down", 3, "right");
  } else if (type == "accumulate" || type == "analog_filter" || type == "blown" ||
             type == "chance" || type == "comb" || type == "convert" || type == "curve" ||
             type == "drive" || type == "filter" || type == "follower" || type == "function" ||
             type == "gate_delay" || type == "gate_length" || type == "hold" ||
             type == "meter" || type == "one_pole" || type == "quantizer" || type == "range" ||
             type == "scope" || type == "slew" || type == "statistics" || type == "table" ||
             type == "vca") {
    wire("left", 2, "in");
    out(2, "out", 3, "left");
  } else if (type == "divider" || type == "rhythm") {
    wire("left", 2, "clock");
    out(2, "out", 3, "left");
  } else if (type == "sequencer") {
    wire("left", 2, "clock");
    out(2, "value", 3, "left");
  } else if (type == "counter") {
    wire("left", 2, "up");
    out(2, "out", 3, "left");
  } else if (type == "timer") {
    wire("left", 2, "start");
    out(2, "out", 3, "left");
  } else if (type == "clock" || type == "random") {
    wire("left", 2, "reset");
    out(2, "out", 3, "left");
  } else if (type == "edge") {
    wire("left", 2, "in");
    out(2, "rise", 3, "left");
  } else if (type == "expression" || type == "logic") {
    wire("left", 2, "a");
    out(2, "out", 3, "left");
  } else if (type == "select") {
    wire("left", 2, "in1");
    out(2, "out", 3, "left");
  } else if (type == "route") {
    wire("left", 2, "in");
    out(2, "out1", 3, "left");
  } else {
    const pmo::RegistryEntry* entry = pmo::Registry::global().find(type);
    REQUIRE(entry != nullptr);
    if (type == "strike" || type == "envelope" || type == "segments") wire("left", 2, "gate");
    if (!entry->info->outlets.empty()) out(2, entry->info->outlets[0].id, 3, "left");
  }
  return patch;
}

std::vector<float> sine_220(int frames, float amp) {
  std::vector<float> x(size_t(frames), 0.0f);
  for (int i = 0; i < frames; ++i)
    x[size_t(i)] = amp * float(std::sin(2.0 * 3.14159265358979323846 * 220.0 * double(i) / 48000.0));
  return x;
}

void process(pmo::Engine& engine, const std::vector<float>& in, int& pos, int frames, float& prev,
             double& max_step, int tail_frames, double& tail_step) {
  std::vector<float> il(in.begin() + pos, in.begin() + pos + frames);
  std::vector<float> ir = il;
  std::vector<float> ol(size_t(frames), 0.0f), orr(size_t(frames), 0.0f);
  const float* pin[2] = {il.data(), ir.data()};
  float* pout[2] = {ol.data(), orr.data()};
  const pmo::Transport transport{};
  engine.process(pin, pout, frames, transport, {});
  pos += frames;
  const int tail_start = std::max(0, frames - tail_frames);
  for (int i = 0; i < frames; ++i) {
    const float v = ol[size_t(i)];
    const double step = std::abs(double(v) - double(prev));
    max_step = std::max(max_step, step);
    if (i > tail_start) tail_step = std::max(tail_step, step);
    prev = v;
  }
}

struct ToggleResult {
  double on_step = 0.0;
  double off_step = 0.0;
  double steady_step = 0.0;
};

ToggleResult run_toggle(WindowRig& rig, const Json& patch_json, float amp) {
  REQUIRE(rig.load_text(patch_json.dump()));
  REQUIRE(rig.ed().find_module(2) != nullptr);
  rig.select_module(2);
  const int total = 4096 + 1024 + 4096;
  std::vector<float> input = sine_220(total, amp);
  pmo::NodeCache cache;
  pmo::CompileResult initial = pmo::compile(rig.ed().patch(), pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(initial.schedule != nullptr, initial.error);
  pmo::Engine engine(std::move(initial.schedule));
  int pos = 0;
  float prev = 0.0f;
  double ignored = 0.0;
  double processed_step = 0.0;
  process(engine, input, pos, 4096, prev, ignored, 512, processed_step);
  rig.tap(ImGuiKey_D);
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  REQUIRE(*rig.ed().find_module(2)->bypass);
  pmo::CompileResult on = pmo::compile(rig.ed().patch(), pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(on.schedule != nullptr, on.error);
  REQUIRE(engine.post_schedule(std::move(on.schedule)));
  double on_step = 0.0;
  double bypassed_step = 0.0;
  process(engine, input, pos, 1024, prev, on_step, 512, bypassed_step);
  rig.tap(ImGuiKey_D);
  REQUIRE(rig.ed().find_module(2)->bypass.has_value());
  REQUIRE_FALSE(*rig.ed().find_module(2)->bypass);
  pmo::CompileResult off = pmo::compile(rig.ed().patch(), pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(off.schedule != nullptr, off.error);
  REQUIRE(engine.post_schedule(std::move(off.schedule)));
  double off_step = 0.0;
  double ignored_tail = 0.0;
  process(engine, input, pos, 4096, prev, off_step, 512, ignored_tail);
  return {on_step, off_step, std::max(processed_step, bypassed_step)};
}

}

TEST_CASE("T17 audio bypass: Mixer offset and Drive bias return without a click") {
  WindowRig rig(800, 500, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
  const ToggleResult mixer = run_toggle(rig, make_patch("mixer", {{"offset", 0.706}}), 0.5f);
  MESSAGE("BENCH bypass_mixer_offset on=" << mixer.on_step << " off=" << mixer.off_step
          << " steady=" << mixer.steady_step);
  CHECK(mixer.on_step <= 1.5 * mixer.steady_step + 0.001);
  CHECK(mixer.off_step <= 1.5 * mixer.steady_step + 0.001);
  const ToggleResult drive = run_toggle(rig, make_patch("drive", {{"bias", 0.77}}), 0.5f);
  MESSAGE("BENCH bypass_drive_bias on=" << drive.on_step << " off=" << drive.off_step
          << " steady=" << drive.steady_step);
  CHECK(drive.on_step <= 1.5 * drive.steady_step + 0.001);
  CHECK(drive.off_step <= 1.5 * drive.steady_step + 0.001);
}
