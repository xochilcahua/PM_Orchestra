// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

enum class Kind { Forbidden, Silence, Pass };

struct Route {
  std::string inlet;
  std::string outlet;
};

struct Expected {
  Kind kind;
  std::vector<Route> routes;
};

const std::map<std::string, Expected, std::less<>>& expected_bypass() {
  static const std::map<std::string, Expected, std::less<>> table = {
      {"additive", {Kind::Silence, {}}},
      {"analog_filter", {Kind::Pass, {{"in", "out"}}}},
      {"analog_osc", {Kind::Silence, {}}},
      {"audio_in", {Kind::Forbidden, {}}},
      {"audio_out", {Kind::Forbidden, {}}},
      {"blown", {Kind::Pass, {{"in", "out"}}}},
      {"chorus", {Kind::Pass, {{"left", "left"}, {"right", "right"}}}},
      {"compressor", {Kind::Pass, {{"left", "left"}, {"right", "right"}}}},
      {"delay", {Kind::Pass, {{"left", "left"}, {"right", "right"}}}},
      {"drive", {Kind::Pass, {{"in", "out"}}}},
      {"envelope", {Kind::Silence, {}}},
      {"eq", {Kind::Pass, {{"left", "left"}, {"right", "right"}}}},
      {"filter", {Kind::Pass, {{"in", "out"}}}},
      {"freq_shifter", {Kind::Pass, {{"in", "up"}, {"in", "down"}}}},
      {"lfo", {Kind::Silence, {}}},
      {"mixer", {Kind::Pass, {{"in1_l", "left"}, {"in1_r", "right"}}}},
      {"modal", {Kind::Pass, {{"in", "left"}, {"in", "right"}}}},
      {"noise", {Kind::Silence, {}}},
      {"note_in", {Kind::Forbidden, {}}},
      {"operator", {Kind::Silence, {}}},
      {"particles", {Kind::Silence, {}}},
      {"phaser", {Kind::Pass, {{"left", "left"}, {"right", "right"}}}},
      {"reverb", {Kind::Pass, {{"left", "left"}, {"right", "right"}}}},
      {"strike", {Kind::Silence, {}}},
      {"vca", {Kind::Pass, {{"in", "out"}}}},
      {"voice_mix", {Kind::Forbidden, {}}},
      {"wavetable", {Kind::Silence, {}}},
  };
  return table;
}

pmo::PatchModule module_of(uint32_t id, std::string type, bool bypass) {
  pmo::PatchModule module;
  module.id = id;
  module.type = std::move(type);
  if (bypass) module.bypass = true;
  return module;
}

pmo::PatchCable cable_of(uint32_t from, std::string outlet, uint32_t to, std::string inlet) {
  pmo::PatchCable cable;
  cable.from.module = from;
  cable.from.outlet = std::move(outlet);
  cable.to.module = to;
  cable.to.inlet = std::move(inlet);
  return cable;
}

struct Render {
  std::vector<float> left;
  std::vector<float> right;
};

Render render_patch(const pmo::Patch& patch, float in_left, float in_right, int frames) {
  pmo::CompileResult compiled = pmo::compile(patch, pmo::Registry::global(), 48000.0);
  REQUIRE_MESSAGE(compiled.schedule != nullptr, compiled.error);
  pmo::Engine engine(std::move(compiled.schedule));
  std::vector<float> input_left(size_t(frames), in_left), input_right(size_t(frames), in_right);
  Render out{std::vector<float>(size_t(frames), 77.0f), std::vector<float>(size_t(frames), 77.0f)};
  const float* in[2] = {input_left.data(), input_right.data()};
  float* to[2] = {out.left.data(), out.right.data()};
  const pmo::Transport transport{};
  engine.process(in, to, frames, transport, {});
  for (float v : out.left) {
    CHECK(std::isfinite(v));
    CHECK(std::fpclassify(v) != FP_SUBNORMAL);
  }
  for (float v : out.right) {
    CHECK(std::isfinite(v));
    CHECK(std::fpclassify(v) != FP_SUBNORMAL);
  }
  return out;
}

pmo::Patch wired_patch(const std::string& type, const std::string& outlet) {
  pmo::Patch patch;
  patch.settings.block_size = 16;
  patch.settings.safety_limiter = false;
  patch.modules.push_back(module_of(1, "audio_in", false));
  patch.modules.push_back(module_of(2, type, true));
  patch.modules.push_back(module_of(3, "audio_out", false));
  patch.cables.push_back(cable_of(2, outlet, 3, "left"));
  return patch;
}

void connect_inputs(pmo::Patch& patch, const pmo::ModuleInfo& info, const Expected& expected) {
  std::map<std::string, bool, std::less<>> connected;
  for (const Route& route : expected.routes) {
    if (connected[route.inlet]) continue;
    connected[route.inlet] = true;
    const bool right = route.inlet == "right" || route.inlet == "in1_r";
    patch.cables.push_back(cable_of(1, right ? "right" : "left", 2, route.inlet));
  }
  for (const pmo::PortInfo& inlet : info.inlets) {
    const std::string id(inlet.id);
    if (connected[id]) continue;
    if (expected.kind == Kind::Pass) {
      patch.cables.push_back(cable_of(1, "right", 2, id));
    } else {
      patch.cables.push_back(cable_of(1, "left", 2, id));
    }
  }
}

}

TEST_CASE("module bypass: every registered Module has a documented bypass rule") {
  const auto& expected = expected_bypass();
  const auto entries = pmo::Registry::global().entries();
  CHECK(entries.size() == expected.size());
  CHECK(expected.size() == 27);
  for (const pmo::RegistryEntry& entry : entries) {
    const std::string type(entry.info->type);
    CAPTURE(type);
    REQUIRE_MESSAGE(expected.find(type) != expected.end(), "registered Module has no bypass row");
  }
  for (const auto& [type, row] : expected) {
    CAPTURE(type);
    CHECK(pmo::Registry::global().find(type) != nullptr);
  }
}

TEST_CASE("module bypass: every Module passes or silences its documented Outlets") {
  const auto& expected = expected_bypass();
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries()) {
    const std::string type(entry.info->type);
    CAPTURE(type);
    const Expected& rule = expected.at(type);
    if (rule.kind == Kind::Forbidden) {
      pmo::Patch patch;
      patch.settings.block_size = 16;
      patch.settings.safety_limiter = false;
      patch.modules.push_back(module_of(1, type, true));
      const pmo::CompileResult result = pmo::compile(patch, pmo::Registry::global(), 48000.0);
      CHECK(result.schedule == nullptr);
      CHECK(result.error.find("cannot be bypassed") != std::string::npos);
      continue;
    }
    for (const pmo::PortInfo& outlet : entry.info->outlets) {
      const std::string outlet_id(outlet.id);
      CAPTURE(outlet_id);
      pmo::Patch patch = wired_patch(type, outlet_id);
      connect_inputs(patch, *entry.info, rule);
      const bool pass = rule.kind == Kind::Pass;
      const Render out = render_patch(patch, pass ? 0.25f : 1.0f, pass ? 0.5f : -1.0f, 128);
      float want = 0.0f;
      for (const Route& route : rule.routes)
        if (route.outlet == outlet_id) want = (route.inlet == "right" || route.inlet == "in1_r") ? 0.5f : 0.25f;
      for (size_t i = 0; i < out.left.size(); ++i) {
        CAPTURE(i);
        CHECK(out.right[i] == out.left[i]);
      }
      if (want == 0.0f) {
        for (size_t i = 0; i < out.left.size(); ++i) REQUIRE(out.left[i] == 0.0f);
      } else {
        for (size_t i = 64; i < out.left.size(); ++i) {
          CAPTURE(i);
          REQUIRE(std::abs(out.left[i] - want) < 1e-6f);
        }
      }
    }
  }
}
