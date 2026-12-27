// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <patchbay/patchbay.h>
#include <pmo/gui/ui.h>
#include <doctest/doctest.h>

#include <controlbay/layouts.h>
#include <patchbay/param_format.h>
#include <pmo/engine.h>
#include <pmo/param_map.h>
#include <pmo/registry.h>
#include <tad/format.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <utility>

namespace {

struct Usual {
  const char* module;
  const char* param;
  float low, high;
  float travel;
};

constexpr Usual kUsual[] = {
    {"accumulate", "low", -1.0f, 1.0f, 0.49f},
    {"accumulate", "high", -1.0f, 1.0f, 0.49f},
    {"additive", "centroid", 0.1f, 0.7f, 0.59f},
    {"additive", "slope", 0.2f, 0.8f, 0.59f},
    {"additive", "bumps", 0.0f, 0.6f, 0.59f},
    {"additive", "harmonics", 4.0f, 24.0f, 0.86f},
    {"additive", "coarse", -24.0f, 24.0f, 0.49f},
    {"additive", "fine", -20.0f, 20.0f, 0.49f},
    {"analog_filter", "cutoff", 36.0f, 110.0f, 0.54f},
    {"analog_filter", "resonance", 0.1f, 0.8f, 0.69f},
    {"analog_filter", "drive", 0.0f, 0.7f, 0.69f},
    {"analog_osc", "coarse", -24.0f, 24.0f, 0.49f},
    {"analog_osc", "fine", -20.0f, 20.0f, 0.49f},
    {"analog_osc", "shape", 0.0f, 1.0f, 0.99f},
    {"analog_osc", "pulse_width", 0.1f, 0.9f, 0.79f},
    {"analog_osc", "fm_amount", 0.1f, 2.0f, 0.46f},
    {"analog_osc", "detune", 3.0f, 30.0f, 0.47f},
    {"audio_out", "gain", -24.0f, 3.0f, 0.54f},
    {"blown", "pitch", 36.0f, 96.0f, 0.46f},
    {"blown", "breath", 0.4f, 1.1f, 0.57f},
    {"blown", "breath_noise", 0.01f, 0.3f, 0.51f},
    {"blown", "tension", 0.2f, 0.8f, 0.59f},
    {"blown", "taper", 0.1f, 0.5f, 0.79f},
    {"blown", "brightness", 4.0f, 50.0f, 0.59f},
    {"blown", "level", 0.3f, 2.0f, 0.63f},
    {"cc_in", "cc", 0.0f, 127.0f, 0.99f},
    {"cc_in", "smooth", 0.0f, 0.05f, 0.49f},
    {"chance", "chance", 0.0f, 1.0f, 0.99f},
    {"chorus", "rate", 0.1f, 5.0f, 0.56f},
    {"chorus", "amount", 0.1f, 0.7f, 0.62f},
    {"chorus", "delay", 0.001f, 0.007f, 0.43f},
    {"chorus", "feedback", -0.9f, 0.9f, 0.89f},
    {"chorus", "mix", 0.1f, 0.6f, 0.49f},
    {"clock", "rate", 0.05f, 12.0f, 0.54f},
    {"clock", "swing", 0.0f, 0.5f, 0.65f},
    {"comb", "pitch", 36.0f, 96.0f, 0.46f},
    {"comb", "feedback", -0.8f, 0.8f, 0.49f},
    {"compare", "value", -1.0f, 1.0f, 0.49f},
    {"compare", "width", 0.0f, 1.0f, 0.60f},
    {"compressor", "low_upper_threshold", -40.0f, -10.0f, 0.38f},
    {"compressor", "low_upper_ratio", 1.5f, 10.0f, 0.57f},
    {"compressor", "low_lower_threshold", -55.0f, -20.0f, 0.48f},
    {"compressor", "low_lower_ratio", 1.0f, 5.0f, 0.64f},
    {"compressor", "low_gain", -9.0f, 9.0f, 0.36f},
    {"compressor", "mid_upper_threshold", -40.0f, -10.0f, 0.38f},
    {"compressor", "mid_upper_ratio", 1.5f, 10.0f, 0.57f},
    {"compressor", "mid_lower_threshold", -55.0f, -20.0f, 0.48f},
    {"compressor", "mid_lower_ratio", 1.0f, 5.0f, 0.64f},
    {"compressor", "mid_gain", -9.0f, 9.0f, 0.36f},
    {"compressor", "high_upper_threshold", -45.0f, -15.0f, 0.41f},
    {"compressor", "high_upper_ratio", 1.5f, 10.0f, 0.57f},
    {"compressor", "high_lower_threshold", -55.0f, -20.0f, 0.48f},
    {"compressor", "high_lower_ratio", 1.0f, 5.0f, 0.64f},
    {"compressor", "high_gain", -9.0f, 9.0f, 0.36f},
    {"compressor", "attack", 0.001f, 0.1f, 0.55f},
    {"compressor", "release", 0.03f, 1.0f, 0.40f},
    {"compressor", "input_gain", -12.0f, 12.0f, 0.49f},
    {"compressor", "output_gain", -6.0f, 12.0f, 0.36f},
    {"compressor", "mix", 0.3f, 1.0f, 0.69f},
    {"counter", "length", 1.0f, 32.0f, 0.23f},
    {"counter", "step", -12.0f, 12.0f, 0.49f},
    {"crossfade", "mix", 0.0f, 1.0f, 0.99f},
    {"delay", "time", 0.03f, 1.0f, 0.59f},
    {"delay", "feedback", 0.2f, 0.75f, 0.49f},
    {"delay", "low_cut", 36.0f, 84.0f, 0.35f},
    {"delay", "high_cut", 72.0f, 127.0f, 0.40f},
    {"delay", "drive", 0.0f, 1.0f, 0.99f},
    {"delay", "mix", 0.1f, 0.6f, 0.49f},
    {"divider", "amount", 1.0f, 16.0f, 0.22f},
    {"divider", "offset", 0.0f, 15.0f, 0.22f},
    {"drive", "drive", 0.0f, 24.0f, 0.39f},
    {"drive", "bias", -0.5f, 0.5f, 0.49f},
    {"drive", "crush", 2.0f, 12.0f, 0.55f},
    {"drive", "level", 0.3f, 1.5f, 0.52f},
    {"edge", "threshold", -1.0f, 1.0f, 0.49f},
    {"edge", "amount", 0.0f, 1.0f, 0.60f},
    {"envelope", "delay", 0.005f, 1.0f, 0.51f},
    {"envelope", "attack", 0.001f, 2.0f, 0.66f},
    {"envelope", "decay", 0.03f, 3.0f, 0.48f},
    {"envelope", "release", 0.03f, 3.0f, 0.48f},
    {"envelope", "sustain", 0.1f, 1.0f, 0.89f},
    {"envelope", "attack_curve", -0.7f, 0.7f, 0.69f},
    {"envelope", "decay_curve", -0.7f, 0.3f, 0.49f},
    {"envelope", "release_curve", -0.7f, 0.3f, 0.49f},
    {"envelope", "velocity_amount", 0.0f, 1.0f, 0.99f},
    {"expression", "x", -1.0f, 1.0f, 0.49f},
    {"expression", "y", -1.0f, 1.0f, 0.49f},
    {"eq", "low_freq", 36.0f, 72.0f, 0.26f},
    {"eq", "bell1_freq", 48.0f, 96.0f, 0.35f},
    {"eq", "bell2_freq", 72.0f, 115.0f, 0.31f},
    {"eq", "high_freq", 84.0f, 120.0f, 0.26f},
    {"eq", "low_gain", -6.0f, 6.0f, 0.49f},
    {"eq", "bell1_gain", -6.0f, 6.0f, 0.49f},
    {"eq", "bell2_gain", -6.0f, 6.0f, 0.49f},
    {"eq", "high_gain", -6.0f, 6.0f, 0.49f},
    {"eq", "bell1_q", 0.7f, 5.0f, 0.63f},
    {"eq", "bell2_q", 0.7f, 5.0f, 0.63f},
    {"filter", "cutoff", 36.0f, 110.0f, 0.54f},
    {"filter", "resonance", 0.1f, 0.85f, 0.74f},
    {"filter", "gain", -9.0f, 9.0f, 0.74f},
    {"follower", "attack", 0.001f, 0.1f, 0.49f},
    {"follower", "release", 0.01f, 1.0f, 0.53f},
    {"follower", "gain", 0.25f, 4.0f, 0.53f},
    {"freq_shifter", "shift", -500.0f, 500.0f, 0.73f},
    {"freq_shifter", "feedback", 0.1f, 0.8f, 0.73f},
    {"freq_shifter", "mix", 0.1f, 1.0f, 0.89f},
    {"gate_delay", "time", 0.01f, 0.5f, 0.60f},
    {"gate_length", "length", 0.01f, 1.0f, 0.49f},
    {"lfo", "rate", 0.05f, 12.0f, 0.59f},
    {"lfo", "phase_offset", 0.0f, 1.0f, 0.99f},
    {"math", "value", -1.0f, 1.0f, 0.49f},
    {"meter", "hold", 0.1f, 3.0f, 0.52f},
    {"mid_side", "width", 0.0f, 2.0f, 0.99f},
    {"mixer", "level1", -24.0f, 3.0f, 0.54f},
    {"mixer", "pan1", -0.8f, 0.8f, 0.79f},
    {"mixer", "level2", -24.0f, 3.0f, 0.54f},
    {"mixer", "pan2", -0.8f, 0.8f, 0.79f},
    {"mixer", "level3", -24.0f, 3.0f, 0.54f},
    {"mixer", "pan3", -0.8f, 0.8f, 0.79f},
    {"mixer", "level4", -24.0f, 3.0f, 0.54f},
    {"mixer", "pan4", -0.8f, 0.8f, 0.79f},
    {"mixer", "offset", -1.0f, 1.0f, 0.99f},
    {"modal", "pitch", 24.0f, 96.0f, 0.56f},
    {"modal", "decay", 0.1f, 10.0f, 0.54f},
    {"modal", "damping", 0.1f, 1.0f, 0.47f},
    {"modal", "tone", -0.5f, 1.0f, 0.74f},
    {"modal", "stretch", -0.05f, 0.05f, 0.49f},
    {"modal", "position", 0.01f, 0.5f, 0.71f},
    {"modal", "width", 0.0f, 1.0f, 0.99f},
    {"modal", "b_ratio", 0.5f, 2.0f, 0.49f},
    {"modal", "coupling", 0.05f, 3.0f, 0.58f},
    {"noise", "color", 0.0f, 3.0f, 0.99f},
    {"noise", "density", 5.0f, 2000.0f, 0.62f},
    {"noise", "rate", 12.0f, 120.0f, 0.84f},
    {"one_pole", "cutoff", 36.0f, 110.0f, 0.54f},
    {"operator", "ratio", 0.25f, 16.0f, 0.66f},
    {"operator", "fine", -20.0f, 20.0f, 0.49f},
    {"operator", "level", 0.05f, 1.0f, 0.90f},
    {"operator", "feedback", 0.1f, 0.8f, 0.69f},
    {"operator", "warp_amount", 0.1f, 0.9f, 0.72f},
    {"pan", "pan", -0.8f, 0.8f, 0.79f},
    {"particles", "density", 100.0f, 10000.0f, 0.46f},
    {"particles", "decay", 0.03f, 2.0f, 0.60f},
    {"particles", "grain", 0.2f, 1.0f, 0.79f},
    {"particles", "grain_decay", 0.0015f, 0.02f, 0.65f},
    {"particles", "level", 0.3f, 2.0f, 0.63f},
    {"phaser", "center", 48.0f, 100.0f, 0.40f},
    {"phaser", "feedback", -0.9f, 0.9f, 0.89f},
    {"phaser", "blend", -1.0f, 1.0f, 0.99f},
    {"phaser", "rate", 0.05f, 4.0f, 0.60f},
    {"phaser", "sweep", 4.0f, 36.0f, 0.66f},
    {"phaser", "stereo_phase", 0.0f, 1.0f, 0.99f},
    {"phaser", "mix", 0.1f, 0.6f, 0.49f},
    {"quantizer", "transpose", -24.0f, 24.0f, 0.49f},
    {"random", "rate", 0.05f, 12.0f, 0.54f},
    {"random", "amount", 0.0f, 1.0f, 0.99f},
    {"random", "length", 4.0f, 16.0f, 0.37f},
    {"random", "change", 0.0f, 0.5f, 0.49f},
    {"range", "in_low", -1.0f, 1.0f, 0.49f},
    {"range", "in_high", -1.0f, 1.0f, 0.49f},
    {"range", "out_low", -1.0f, 1.0f, 0.49f},
    {"range", "out_high", -1.0f, 1.0f, 0.49f},
    {"reverb", "size", 0.2f, 0.9f, 0.69f},
    {"reverb", "decay", 0.5f, 10.0f, 0.46f},
    {"reverb", "diffusion", 0.4f, 1.0f, 0.59f},
    {"reverb", "buildup", 0.3f, 1.0f, 0.69f},
    {"reverb", "damping", 0.1f, 0.7f, 0.59f},
    {"reverb", "modulation", 0.1f, 0.7f, 0.59f},
    {"reverb", "width", 0.3f, 1.0f, 0.69f},
    {"reverb", "predelay", 0.005f, 0.15f, 0.42f},
    {"reverb", "mix", 0.05f, 0.5f, 0.44f},
    {"rhythm", "steps", 4.0f, 16.0f, 0.37f},
    {"rhythm", "hits", 1.0f, 16.0f, 0.45f},
    {"rhythm", "rotate", 0.0f, 15.0f, 0.47f},
    {"route", "select", 1.0f, 8.0f, 0.99f},
    {"scope", "time", 0.002f, 0.2f, 0.65f},
    {"scope", "level", -1.0f, 1.0f, 0.49f},
    {"scope", "scale", 0.1f, 10.0f, 0.49f},
    {"segments", "rate", 0.25f, 4.0f, 0.59f},
    {"segments", "velocity_amount", 0.0f, 1.0f, 0.99f},
    {"select", "select", 1.0f, 8.0f, 0.99f},
    {"sequencer", "steps", 1.0f, 16.0f, 0.99f},
    {"sequencer", "gate_length", 0.1f, 0.9f, 0.79f},
    {"sequencer", "offset", -12.0f, 12.0f, 0.49f},
    {"slew", "rise", 0.005f, 1.0f, 0.59f},
    {"slew", "fall", 0.005f, 1.0f, 0.59f},
    {"statistics", "window", 0.005f, 0.5f, 0.65f},
    {"strike", "hardness", 55.0f, 115.0f, 0.58f},
    {"strike", "velocity_to_hardness", 0.5f, 3.0f, 0.61f},
    {"strike", "length", 0.001f, 0.03f, 0.54f},
    {"strike", "level", 0.3f, 2.0f, 0.63f},
    {"string", "pitch", 24.0f, 96.0f, 0.56f},
    {"string", "decay", 0.2f, 10.0f, 0.53f},
    {"string", "brightness", 4.0f, 50.0f, 0.54f},
    {"string", "position", 0.1f, 0.4f, 0.62f},
    {"string", "dispersion", 0.0f, 1.0f, 0.99f},
    {"string", "tension_glide", 0.0f, 1.0f, 0.99f},
    {"string", "buzz", 0.05f, 0.8f, 0.74f},
    {"string", "bow_speed", -0.4f, 0.4f, 0.64f},
    {"string", "bow_force", 0.1f, 0.8f, 0.63f},
    {"table", "length", 0.1f, 5.0f, 0.55f},
    {"table", "position_offset", 0.0f, 1.0f, 0.99f},
    {"values", "value1", -1.0f, 1.0f, 0.49f},
    {"values", "value2", -1.0f, 1.0f, 0.49f},
    {"values", "value3", -1.0f, 1.0f, 0.49f},
    {"values", "value4", -1.0f, 1.0f, 0.49f},
    {"vca", "gain", -1.0f, 1.0f, 0.99f},
    {"voice_mix", "max_tail", 1.0f, 20.0f, 0.57f},
    {"wavetable", "frame", 0.0f, 64.0f, 0.69f},
    {"wavetable", "warp_amount", 0.1f, 0.9f, 0.79f},
    {"wavetable", "coarse", -24.0f, 24.0f, 0.49f},
    {"wavetable", "fine", -0.2f, 0.2f, 0.49f},
    {"wavetable", "unison", 1.0f, 7.0f, 0.99f},
    {"wavetable", "detune", 3.0f, 30.0f, 0.47f},
};

void each_continuous(const std::function<void(const pmo::ModuleInfo&, const pmo::ParamInfo&)>& visit) {
  REQUIRE(pmo::compile(pmo::Patch{}, pmo::Registry::global(), 48000.0).schedule != nullptr);
  REQUIRE(!pmo::Registry::global().entries().empty());
  for (const auto& entry : pmo::Registry::global().entries())
    for (const pmo::ParamInfo& param : entry.info->params)
      if (param.unit != pmo::Unit::Choice) visit(*entry.info, param);
}

bool has_two_sides(const pmo::ParamInfo& p) {
  return p.min < 0.0f && p.max > 0.0f && p.def == 0.0f && !(p.unit == pmo::Unit::Decibels && p.min != -p.max);
}

}

TEST_CASE("every Parameter: ends exact, strictly rising, value to knob and back") {
  each_continuous([](const pmo::ModuleInfo& info, const pmo::ParamInfo& p) {
    CAPTURE(std::string(info.type));
    CAPTURE(std::string(p.id));
    CHECK(pmo::param_from_slot(p, 0.0f) == p.min);
    CHECK(pmo::param_from_slot(p, 1.0f) == p.max);
    CHECK(pmo::slot_from_param(p, p.min) == 0.0f);
    CHECK(pmo::slot_from_param(p, p.max) == 1.0f);
    float last = p.min;
    int flat = 0;
    double worst = 0.0;
    for (int i = 1; i <= 4096; ++i) {
      const float v = pmo::param_from_slot(p, float(i) / 4096.0f);
      if (!(v > last)) ++flat;
      last = v;
      const double back = double(pmo::param_from_slot(p, pmo::slot_from_param(p, v)));
      worst = std::max(worst, std::fabs(back - double(v)) / double(p.max - p.min));
    }
    CHECK(flat == 0);
    CHECK(worst < 1e-6);
    CHECK(pmo::param_from_slot(p, pmo::slot_from_param(p, p.def)) == doctest::Approx(p.def).epsilon(1e-6));
  });
}

TEST_CASE("every Parameter with two sides has its zero exactly in the middle") {
  int seen = 0;
  each_continuous([&](const pmo::ModuleInfo& info, const pmo::ParamInfo& p) {
    if (!has_two_sides(p)) return;
    ++seen;
    CAPTURE(std::string(info.type));
    CAPTURE(std::string(p.id));
    CHECK(pmo::slot_from_param(p, 0.0f) == doctest::Approx(0.5f).epsilon(1e-6));
    CHECK(std::fabs(pmo::param_from_slot(p, 0.5f)) <= 1e-6f * (p.max - p.min));
  });
  CHECK(seen > 30);
}

TEST_CASE("every Parameter in semitones is linear in semitones where it is of use") {
  each_continuous([](const pmo::ModuleInfo& info, const pmo::ParamInfo& p) {
    if (p.unit != pmo::Unit::Semitones || std::string(p.id) == "fine") return;
    CAPTURE(std::string(info.type));
    CAPTURE(std::string(p.id));
    CHECK((p.curve.kind == pmo::Curve::Kind::Linear || p.curve.kind == pmo::Curve::Kind::Core));
  });
}

TEST_CASE("every Parameter gives its usual values their share of the travel") {
  std::set<std::pair<std::string, std::string>> listed;
  for (const Usual& usual : kUsual) {
    CAPTURE(std::string(usual.module));
    CAPTURE(std::string(usual.param));
    listed.insert({usual.module, usual.param});
    const pmo::RegistryEntry* entry = pmo::Registry::global().find(usual.module);
    REQUIRE(entry != nullptr);
    const int index = pmo::index_of(entry->info->params, usual.param);
    REQUIRE(index >= 0);
    const pmo::ParamInfo& p = entry->info->params[size_t(index)];
    CHECK(pmo::slot_from_param(p, usual.high) - pmo::slot_from_param(p, usual.low) >= usual.travel);
  }
  each_continuous([&](const pmo::ModuleInfo& info, const pmo::ParamInfo& p) {
    if (std::string(p.id) == "seed") return;
    CAPTURE(std::string(info.type));
    CAPTURE(std::string(p.id));
    CHECK(listed.contains({info.type, p.id}));
  });
}

TEST_CASE("Patch Bay, inspector and Control Bay put every Parameter where the host puts it") {
  each_continuous([](const pmo::ModuleInfo& info, const pmo::ParamInfo& p) {
    CAPTURE(std::string(info.type));
    CAPTURE(std::string(p.id));
    const pmo::ui::ParamFormatSpec format = pmo::ui::param_format_spec(p);
    double to_display = 1.0, to_engine = 1.0;
    const pmo::ui::ValueSpec control = pmo::ui::control_value_spec(p, to_display, to_engine);
    double worst = 0.0;
    for (int i = 0; i <= 200; ++i) {
      const float slot = float(i) / 200.0f;
      const double host = double(pmo::param_from_slot(p, slot));
      const double range = double(p.max) - double(p.min);
      worst = std::max(worst, std::fabs(pmo::ui::norm_to_val(double(slot), format.spec) * format.to_engine - host) / range);
      worst = std::max(worst, std::fabs(pmo::ui::norm_to_val(double(slot), control) * to_engine - host) / range);
      const double seen = double(pmo::slot_from_param(p, float(host)));
      worst = std::max(worst, std::fabs(pmo::ui::val_to_norm(host * format.to_display, format.spec) - seen));
      worst = std::max(worst, std::fabs(pmo::ui::val_to_norm(host * to_display, control) - seen));
    }
    CHECK(worst < 1e-6);
  });
}

TEST_CASE("the plain Patch Bay rows put a Parameter shown in Hz where the host puts it") {
  pmo::gui::UiConfig config;
  config.width = 1000;
  config.height = 800;
  pmo::gui::Ui ui(config);
  pmo::ui::PatchEditor editor(pmo::Registry::global());
  pmo::ui::Patchbay patchbay(editor);
  const uint32_t id = editor.add_module("modal", 0.0, 0.0);
  const pmo::ParamInfo* pitch = editor.param_info(id, "pitch");
  REQUIRE(pitch != nullptr);
  REQUIRE(pitch->unit == pmo::Unit::Semitones);
  REQUIRE(pitch->curve.kind == pmo::Curve::Kind::Core);
  ui.set_scene([&] { patchbay.draw("patchbay"); });
  ui.settle();
  std::string name;
  for (const std::string& n : ui.widgets().names())
    if (n.starts_with("param/") && n.ends_with("/pitch")) name = n;
  REQUIRE_FALSE(name.empty());
  const pmo::gui::Rect row = ui.widgets().rect(name);
  for (const float at : {0.25f, 0.5f, 0.75f}) {
    ui.drag(row.cx(), row.cy(), row.x0 + at * (row.x1 - row.x0), row.cy());
    const double slot = double(pmo::slot_from_param(*pitch, float(editor.patch().modules[0].params.at("pitch"))));
    CHECK(std::fabs(slot - double(at)) < 0.03);
  }
}
