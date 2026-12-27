// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/engine.h>
#include <pmo/math.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr double kRate = 48000.0;
constexpr double kTwoPi = 6.283185307179586;
constexpr int kRampFrames = 240;
constexpr int kStaleFrames = 3;
constexpr double kMargin = 3.0;
constexpr int kEngineSettle = 2048;
constexpr int kEngineDelay = 64;

using Lanes = std::array<double, 4>;
using Signal = std::vector<float>;
using RateOf = std::function<double(double)>;

enum class Wave { Silence, Noise, Bands, Gate, Step, Burst, Pulses, Sine };

struct Input {
  Wave wave = Wave::Silence;
  double amp = 0.0;
  int frames = 0;
};

struct Context {
  Input input;
  int settle = 1024;
  int probe = 1024;
  int step_at = 960;
  double tolerance = 1e-5;
  double phase_tolerance = 5e-3;
  bool by_share = false;
  bool draws_across_reuse = false;
  std::map<std::string, double> base = {};
  std::map<std::string, Lanes> targets = {};
  std::set<std::string> disconnected = {};
  std::map<std::string, double> driven = {};
  std::set<std::string> still = {};
  std::set<std::string> deaf = {};
  std::map<std::string, RateOf> phase_rate = {};
  std::string data = {};
};

const std::map<std::string, std::string>& exclusions() {
  static const std::map<std::string, std::string> all = {
      {"audio_out.gain", "the Engine applies it; the last case checks it"},
      {"cc_in.cc", "standalone process writes rest value; CC changes run through Engine events"},
      {"cc_in.smooth", "standalone process writes rest value; CC ramps run through Engine events"},
      {"meter.hold", "UI display setting only; Outlet passes In unchanged"},
      {"noise.seed", "a new Seed restarts the generator, so the output never meets one that started with it; test_noise"},
      {"scope.level", "UI display setting only; Outlet passes In unchanged"},
      {"scope.scale", "UI display setting only; Outlet passes In unchanged"},
      {"scope.time", "UI display setting only; Outlet passes In unchanged"},
      {"voice_mix.max_tail", "it ends Voices and makes no sound; voices_lifetime"},
  };
  return all;
}

Lanes around(double centre, double spread) {
  return {centre - 1.5 * spread, centre - 0.5 * spread, centre + 0.5 * spread, centre + 1.5 * spread};
}

double note_rate(double note) { return double(pmo::math::note_to_freq(float(note))); }
double same_rate(double hertz) { return hertz; }

const char* const kModalTables =
    R"({"format":1,"shape":"sin","modes":[{"ratio":1,"gain":1,"t60":1},{"ratio":2.01,"gain":0.8,"t60":0.9},
        {"ratio":3.03,"gain":0.7,"t60":0.8},{"ratio":4.07,"gain":0.6,"t60":0.7},{"ratio":5.1,"gain":0.5,"t60":0.6},
        {"ratio":6.15,"gain":0.45,"t60":0.55},{"ratio":7.2,"gain":0.4,"t60":0.5}],
        "table_b":{"format":1,"shape":"cos","modes":[{"ratio":1.5,"gain":0.9,"t60":0.8},{"ratio":2.51,"gain":0.75,"t60":0.75},
        {"ratio":3.52,"gain":0.65,"t60":0.7},{"ratio":4.53,"gain":0.55,"t60":0.65},{"ratio":5.54,"gain":0.5,"t60":0.6},
        {"ratio":6.55,"gain":0.45,"t60":0.55},{"ratio":7.56,"gain":0.4,"t60":0.5}]}})";

const char* const kWavetable =
    R"({"frames":[[0.0,0.5,1.0,0.5,0.0,-0.5,-1.0,-0.5],[0.0,0.25,0.5,0.75,1.0,0.75,0.5,0.25],
        [0.9,-0.5,0.3,0.5,-0.6,0.5,-0.7,-0.4],[0.0,1.0,0.0,-1.0,0.0,1.0,0.0,-1.0]]})";

std::map<std::string, Context> make_contexts() {
  std::map<std::string, Context> c;
  c["accumulate"] = {.input = {Wave::Step, -100.0},
                     .probe = 4096,
                     .base = {{"low", 0.5}, {"high", 2.0}},
                     .targets = {{"low", around(0.5, 0.05)}, {"high", around(0.5, 0.05)}},
                     .disconnected = {"reset"}};
  c["additive"] = {.settle = 8192,
                   .probe = 8192,
                   .step_at = 4800,
                   .tolerance = 1e-4,
                   .base = {{"harmonics", 3.0}, {"slope", 0.3578}},
                   .targets = {{"harmonics", {1.9, 3.9, 5.9, 7.9}},
                               {"coarse", {3.0, 5.0, 7.0, 9.0}},
                               {"fine", {30.0, 45.0, 60.0, 75.0}}},
                   .disconnected = {"pitch", "fm"},
                   .still = {"coarse", "fine", "harmonics"},
                   .phase_rate = {{"coarse", [](double v) { return note_rate(60.0 + v); }},
                                  {"fine", [](double v) { return note_rate(60.0 + v * 0.01); }}}};
  c["analog_filter"] = {.input = {Wave::Noise, 0.9},
                        .settle = 2048,
                        .base = {{"cutoff", 57.0}, {"resonance", 0.7}, {"drive", 0.6}},
                        .targets = {{"cutoff", around(57.0, 2.0)}, {"resonance", around(0.8, 0.04)}}};
  c["analog_osc"] = {.input = {Wave::Step, 1.0},
                     .settle = 2048,
                     .probe = 8192,
                     .base = {{"unison", 6.0}, {"detune", 20.0}, {"shape", 0.75}},
                     .targets = {{"coarse", around(7.0, 1.0)},
                                 {"fine", around(50.0, 5.0)},
                                 {"detune", {30.0, 45.0, 60.0, 80.0}}},
                     .disconnected = {"pitch", "fm", "pm", "sync"}};
  c["blown"] = {.input = {Wave::Step, 1.0},
                .probe = 8192,
                .targets = {{"pitch", {48.0, 52.0, 57.0, 60.0}}, {"brightness", around(40.0, 4.0)}},
                .disconnected = {"in"},
                .driven = {{"breath", 0.8}}};
  c["chance"] = {.input = {Wave::Noise, 2.0},
                 .probe = 32768,
                 .draws_across_reuse = true,
                 .targets = {{"chance", {0.02, 0.05, 0.95, 0.98}}}};
  c["chorus"] = {.input = {Wave::Noise, 0.8},
                 .settle = 4096,
                 .probe = 8192,
                 .step_at = 9600,
                 .base = {{"model", 2.0}, {"rate", 1.0}, {"amount", 0.8}, {"feedback", 0.4}, {"mix", 0.8}},
                 .targets = {{"rate", {6.0, 8.0, 10.0, 12.0}}, {"delay", around(0.002, 0.0002)}},
                 .still = {"rate"},
                 .phase_rate = {{"rate", same_rate}}};
  c["clock"] = {.base = {{"sync", 0.0}, {"swing", 0.25}},
                .targets = {{"rate", {4.0, 5.0, 6.0, 7.0}}, {"swing", around(0.4, 0.05)}},
                .disconnected = {"reset"},
                .still = {"rate"},
                .phase_rate = {{"rate", [](double r) { return 0.5 * r; }}}};
  c["comb"] = {.input = {Wave::Noise, 0.8},
               .settle = 2048,
               .probe = 4096,
               .targets = {{"pitch", {57.0, 61.0, 65.0, 73.0}}, {"feedback", around(0.5, 0.05)}}};
  c["compare"] = {.input = {Wave::Noise, 0.8},
                  .probe = 8192,
                  .base = {{"value", 0.2}, {"width", 0.2}},
                  .targets = {{"value", around(0.4, 0.04)}, {"width", around(0.6, 0.05)}},
                  .disconnected = {"b"}};
  c["compressor"] = {.input = {Wave::Bands, 1.0},
                     .settle = 2048,
                     .probe = 8192,
                     .base = {{"bands", 1.0}, {"attack", 0.005}, {"release", 0.05}, {"mix", 1.0}},
                     .targets = {{"attack", around(0.2, 0.01)},
                                 {"release", around(0.5, 0.02)},
                                 {"input_gain", around(12.0, 0.5)},
                                 {"output_gain", around(-12.0, 0.5)},
                                 {"mix", around(0.5, 0.02)}}};
  for (const std::string band : {"low", "mid", "high"}) {
    Context& k = c["compressor"];
    k.base[band + "_upper_threshold"] = -18.0;
    k.base[band + "_upper_ratio"] = 4.0;
    k.base[band + "_lower_threshold"] = -24.0;
    k.base[band + "_lower_ratio"] = 4.0;
    k.targets[band + "_upper_threshold"] = around(-30.0, 0.5);
    k.targets[band + "_upper_ratio"] = around(2.0, 0.1);
    k.targets[band + "_lower_threshold"] = around(-12.0, 0.5);
    k.targets[band + "_lower_ratio"] = around(4.0, 0.2);
    k.targets[band + "_gain"] = around(-12.0, 0.5);
  }
  c["counter"] = {.input = {Wave::Pulses, 1.0},
                  .probe = 4096,
                  .targets = {{"length", {2.499, 3.499, 4.499, 5.499}}, {"step", around(2.0, 0.2)}},
                  .disconnected = {"down", "reset"}};
  c["crossfade"] = {.input = {Wave::Noise, 0.8},
                    .targets = {{"mix", around(0.5, 0.05)}},
                    .disconnected = {"left_b", "right_b"}};
  c["delay"] = {.input = {Wave::Noise, 3.0},
                .settle = 24576,
                .probe = 4096,
                .base = {{"time", 0.01}, {"feedback", 0.5}, {"drive", 0.3}, {"mix", 0.7}},
                .targets = {{"time", {0.008, 0.011, 0.014, 0.017}},
                            {"feedback", around(0.7, 0.02)},
                            {"low_cut", around(60.0, 2.0)},
                            {"high_cut", around(60.0, 2.0)},
                            {"drive", around(0.9, 0.05)}}};
  c["divider"] = {.input = {Wave::Pulses, 1.0},
                  .probe = 4096,
                  .targets = {{"amount", {3.501, 4.501, 5.501, 6.501}},
                              {"offset", {1.501, 2.501, 3.501, 4.501}}},
                  .disconnected = {"reset"}};
  c["drive"] = {.input = {Wave::Noise, 0.7},
                .settle = 16384,
                .base = {{"model", 6.0}},
                .targets = {{"drive", around(-15.0, 1.0)},
                            {"bias", around(-0.5, 0.02)},
                            {"crush", {2.499, 3.499, 4.499, 5.499}}}};
  c["edge"] = {.input = {Wave::Sine, 2.0},
               .probe = 32768,
               .base = {{"threshold", 0.2}, {"amount", 0.5}},
               .targets = {{"threshold", {-0.8, -0.6, -0.4, -0.2}},
                           {"amount", {0.9, 1.2, 1.5, 1.8}}}};
  c["envelope"] = {.input = {Wave::Gate, 0.8, 6000},
                   .probe = 16000,
                   .base = {{"delay", 0.005},
                            {"attack", 0.02},
                            {"decay", 0.05},
                            {"sustain", 0.4},
                            {"release", 0.05},
                            {"attack_curve", 0.2},
                            {"decay_curve", 0.2},
                            {"release_curve", 0.2},
                            {"velocity_amount", 0.9}},
                   .targets = {{"delay", around(0.02, 0.002)},
                               {"attack", around(0.08, 0.005)},
                               {"decay", around(0.3, 0.01)},
                               {"release", around(0.15, 0.01)},
                               {"attack_curve", around(0.8, 0.02)},
                               {"decay_curve", around(0.8, 0.02)},
                               {"release_curve", around(0.8, 0.02)},
                               {"velocity_amount", around(0.4, 0.02)}}};
  c["eq"] = {.input = {Wave::Noise, 0.9},
             .base = {{"low_gain", 12.0}, {"bell1_gain", 12.0}, {"bell2_gain", 12.0}, {"high_gain", 12.0}},
             .targets = {{"low_freq", around(60.0, 2.0)},
                         {"bell1_freq", around(50.0, 2.0)},
                         {"bell2_freq", around(80.0, 2.0)},
                         {"high_freq", around(100.0, 2.0)},
                         {"bell1_q", around(4.0, 0.2)},
                         {"bell2_q", around(4.0, 0.2)}}};
  c["expression"] = {.input = {Wave::Noise, 0.8},
                     .targets = {{"x", around(1.0, 0.2)}, {"y", around(1.0, 0.2)}},
                     .data = R"({"expr":"a + x + y"})"};
  c["filter"] = {.input = {Wave::Noise, 0.9},
                 .base = {{"response", 6.0}, {"cutoff", 57.0}, {"resonance", 0.7}, {"gain", 6.0}},
                 .targets = {{"cutoff", around(57.0, 2.0)}, {"resonance", around(0.8, 0.02)}}};
  c["follower"] = {.input = {Wave::Noise, 0.8},
                   .probe = 4096,
                   .base = {{"attack", 0.005}, {"release", 0.05}, {"gain", 1.0}},
                   .targets = {{"attack", around(0.01, 0.002)},
                               {"release", around(0.08, 0.01)},
                               {"gain", around(2.0, 0.2)}}};
  c["freq_shifter"] = {.input = {Wave::Noise, 0.8},
                       .settle = 4096,
                       .probe = 4096,
                       .step_at = 4800,
                       .base = {{"shift", 300.0}, {"feedback", 0.5}},
                       .targets = {{"shift", {200.0, 400.0, 600.0, 800.0}}, {"mix", around(0.75, 0.02)}},
                       .still = {"shift"},
                       .phase_rate = {{"shift", same_rate}}};
  c["gate_delay"] = {.input = {Wave::Gate, 1.0, 480},
                     .probe = 16000,
                     .targets = {{"time", around(0.05, 0.005)}}};
  c["gate_length"] = {.input = {Wave::Gate, 1.0, 480},
                      .probe = 16000,
                      .targets = {{"length", around(0.05, 0.005)}}};
  c["lfo"] = {.input = {Wave::Step, 1.0},
              .probe = 4096,
              .base = {{"phase_offset", 0.1}},
              .targets = {{"rate", around(5.0, 0.5)}, {"phase_offset", around(0.5, 0.02)}}};
  c["math"] = {.input = {Wave::Noise, 0.8},
               .targets = {{"value", around(1.0, 0.2)}},
               .disconnected = {"b"}};
  c["mid_side"] = {.input = {Wave::Noise, 0.8},
                   .targets = {{"width", around(1.0, 0.1)}},
                   .disconnected = {"b"}};
  c["mixer"] = {.input = {Wave::Noise, 0.7}};
  c["modal"] = {.input = {Wave::Burst, 256.0, 8},
                .probe = 4096,
                .base = {{"modes", 6.0},
                         {"pitch", 60.0},
                         {"decay", 2.0},
                         {"damping", 1.0},
                         {"tone", 0.3},
                         {"stretch", 0.2},
                         {"position", 0.35},
                         {"width", 0.5},
                         {"b_ratio", 1.5},
                         {"coupling", 1.0}},
                .targets = {{"pitch", {48.0, 54.0, 60.0, 66.0}}, {"decay", around(3.0, 0.2)}},
                .data = kModalTables};
  c["noise"] = {.settle = 2048,
                .probe = 4096,
                .step_at = 4800,
                .targets = {{"color", {0.6, 1.4, 2.2, 2.8}},
                            {"density", around(8000.0, 200.0)},
                            {"rate", {80.0, 84.0, 88.0, 92.0}}},
                .disconnected = {"clock"},
                .still = {"rate"},
                .phase_rate = {{"rate", note_rate}}};
  c["noise"].draws_across_reuse = true;
  c["one_pole"] = {.input = {Wave::Noise, 0.8},
                   .settle = 2048,
                   .base = {{"cutoff", 60.0}},
                   .targets = {{"cutoff", around(65.0, 2.0)}}};
  c["operator"] = {.input = {Wave::Step, 1.0},
                   .base = {{"warp_model", 1.0}, {"warp_amount", 0.5}, {"ratio", 1.5}, {"fine", 20.0}, {"feedback", 0.3}},
                   .targets = {{"ratio", around(2.0, 0.1)}, {"fine", around(50.0, 5.0)}, {"feedback", around(0.7, 0.02)}},
                   .disconnected = {"pitch", "fm", "pm", "sync"}};
  c["pan"] = {.input = {Wave::Noise, 0.8},
              .targets = {{"pan", around(0.2, 0.1)}}};
  c["particles"] = {.input = {Wave::Gate, 1.0, 960},
                    .probe = 4096,
                    .targets = {{"density", around(8000.0, 200.0)},
                                {"decay", around(0.05, 0.002)},
                                {"grain_decay", around(0.03, 0.001)}}};
  c["phaser"] = {.input = {Wave::Noise, 0.8},
                 .settle = 4096,
                 .probe = 8192,
                 .step_at = 9600,
                 .base = {{"center", 57.0},
                          {"feedback", 0.4},
                          {"blend", 0.3},
                          {"rate", 1.0},
                          {"sweep", 24.0},
                          {"stereo_phase", 0.4},
                          {"mix", 0.8}},
                 .targets = {{"rate", {6.0, 8.0, 10.0, 12.0}}, {"center", around(57.0, 2.0)}},
                 .still = {"rate"},
                 .phase_rate = {{"rate", same_rate}}};
  c["quantizer"] = {.input = {Wave::Noise, 12.0},
                    .targets = {{"transpose", {2.501, 4.501, 6.501, 8.501}}},
                    .disconnected = {"trigger"}};
  c["random"] = {.input = {Wave::Noise, 0.8},
                 .draws_across_reuse = true,
                 .base = {{"model", 3.0}, {"rate", 40.0}, {"amount", 0.8}, {"length", 8.0}, {"change", 0.5}},
                 .targets = {{"rate", {20.0, 30.0, 40.0, 50.0}},
                             {"amount", around(0.5, 0.05)},
                             {"length", {2.0, 4.0, 6.0, 8.0}},
                             {"change", around(0.5, 0.05)}},
                 .disconnected = {"clock", "reset"}};
  c["range"] = {.input = {Wave::Noise, 0.8},
                .base = {{"out_low", -0.5}, {"out_high", 1.5}},
                .targets = {{"in_low", around(-2.0, 0.2)},
                            {"in_high", around(2.0, 0.2)},
                            {"out_low", around(-1.5, 0.2)},
                            {"out_high", around(2.5, 0.2)}}};
  c["reverb"] = {.input = {Wave::Noise, 0.8},
                 .settle = 8192,
                 .probe = 16384,
                 .targets = {{"decay", around(4.0, 0.2)}, {"predelay", {0.012, 0.017, 0.022, 0.027}}}};
  c["rhythm"] = {.input = {Wave::Pulses, 1.0},
                 .probe = 4096,
                 .targets = {{"steps", {5.499, 7.499, 9.499, 11.499}},
                             {"hits", {1.499, 2.499, 3.499, 4.499}},
                             {"rotate", {1.501, 2.501, 3.501, 4.501}}},
                 .disconnected = {"reset"}};
  c["route"] = {.input = {Wave::Noise, 0.8},
                .base = {{"model", 1.0}, {"select", 3.5}},
                .targets = {{"select", {1.2, 1.4, 1.6, 1.8}}}};
  c["segments"] = {.input = {Wave::Gate, 0.8, 6000},
                   .probe = 16000,
                   .base = {{"rate", 1.0}, {"velocity_amount", 0.5}},
                   .targets = {{"rate", around(2.0, 0.2)}, {"velocity_amount", around(0.5, 0.05)}}};
  c["select"] = {.input = {Wave::Noise, 0.8},
                 .base = {{"model", 1.0}},
                 .targets = {{"select", {2.5, 3.5, 4.5, 5.5}}},
                 .disconnected = {"in2", "in4", "in6", "in8"}};
  c["sequencer"] = {.input = {Wave::Pulses, 1.0},
                    .probe = 4096,
                    .base = {{"steps", 8.0}, {"gate_length", 0.5}, {"offset", 0.0}},
                    .targets = {{"steps", {2.499, 3.499, 4.499, 5.499}},
                                {"gate_length", {0.2458, 0.3291, 0.7542, 0.8542}},
                                {"offset", around(10.0, 2.0)}},
                    .disconnected = {"reset"}};
  c["slew"] = {.input = {Wave::Gate, 1.0, 4800},
               .probe = 16000,
               .base = {{"rise", 0.04}, {"fall", 0.04}},
               .targets = {{"rise", around(0.05, 0.005)}, {"fall", around(0.05, 0.005)}}};
  c["statistics"] = {.input = {Wave::Noise, 0.8},
                     .probe = 8192,
                     .targets = {{"window", {0.01, 0.02, 0.03, 0.04}}}};
  c["string"] = {.input = {Wave::Burst, 0.8, 64},
                 .settle = 4096,
                 .probe = 4096,
                 .base = {{"pitch", 57.0},
                          {"decay", 2.0},
                          {"brightness", 30.0},
                          {"position", 0.25},
                          {"dispersion", 0.4},
                          {"tension_glide", 0.4}},
                 .targets = {{"pitch", around(57.0, 2.0)},
                             {"decay", around(4.0, 0.3)},
                             {"brightness", around(60.0, 4.0)},
                             {"position", around(0.12, 0.01)},
                             {"dispersion", around(0.7, 0.05)},
                             {"tension_glide", around(0.85, 0.05)},
                             {"buzz", around(0.6, 0.05)}},
                 .still = {"bow_speed", "bow_force"}};
  c["strike"] = {.input = {Wave::Step, 0.8},
                 .probe = 2048,
                 .base = {{"model", 1.0}},
                 .targets = {{"hardness", around(50.0, 2.0)},
                             {"velocity_to_hardness", around(2.0, 0.1)},
                             {"length", {0.005, 0.006, 0.007, 0.008}}}};
  c["table"] = {.input = {Wave::Noise, 0.8},
                .probe = 4096,
                .base = {{"length", 0.05}, {"position_offset", 0.25}},
                .targets = {{"length", around(0.03, 0.005)}, {"position_offset", around(0.5, 0.05)}}};
  c["values"] = {.targets = {{"value1", around(0.5, 0.05)},
                             {"value2", around(0.5, 0.05)},
                             {"value3", around(0.5, 0.05)},
                             {"value4", around(0.5, 0.05)}}};
  c["vca"] = {.input = {Wave::Noise, 0.8}};
  c["wavetable"] = {.input = {Wave::Step, 1.0},
                    .settle = 2048,
                    .probe = 8192,
                    .base = {{"warp_model", 2.0}, {"warp_amount", 0.5}, {"unison", 3.0}, {"detune", 20.0}, {"frame", 0.3}},
                    .targets = {{"frame", {0.6, 1.3, 1.9, 2.6}},
                                {"coarse", around(7.0, 1.0)},
                                {"fine", around(0.25, 0.05)},
                                {"unison", {2.501, 3.501, 4.501, 5.501}},
                                {"detune", around(80.0, 4.0)}},
                    .disconnected = {"pitch", "fm", "pm", "phase"},
                    .data = kWavetable};
  return c;
}

const std::map<std::string, Context>& contexts() {
  static const std::map<std::string, Context> all = make_contexts();
  return all;
}

Context context_for(const std::string& type, const std::string& id) {
  Context c = contexts().at(type);
  if (type == "accumulate" && id == "high") {
    c.input = {Wave::Step, 100.0};
    c.base["low"] = -1.0;
    c.base["high"] = 1.0;
  }
  if (type == "analog_osc" && id == "fm_amount") c.disconnected.erase("fm");
  if (type == "blown" && (id == "breath" || id == "breath_noise")) {
    c.input = {Wave::Noise, 0.3};
    c.settle = 16384;
    c.disconnected.clear();
    c.driven.clear();
    c.base["breath"] = 0.05;
    c.targets["breath"] = around(0.05, 0.01);
    c.targets["breath_noise"] = around(0.5, 0.05);
    c.still = {"breath"};
    c.base["breath_noise"] = id == "breath" ? 0.0 : 0.02;
  }
  if (type == "additive" && id == "harmonics") c.base["centroid"] = 0.2;
  if (type == "blown" && id == "tension") c.base["model"] = 1.0;
  if (type == "chorus" && id == "rate") {
    c.input = {Wave::Bands, 1.0};
    c.base["amount"] = 0.1;
    c.phase_tolerance = 2e-2;
  }
  if (type == "clock" && id == "rate") {
    c.step_at = 4800;
    c.probe = 4096;
    c.by_share = true;
  }
  if (type == "divider" && id == "offset") c.base["amount"] = 8.0;
  if (type == "noise" && id == "rate") c.by_share = true;
  if (type == "random" && id == "change") {
    c.input = {Wave::Noise, 2.0};
    c.probe = 16384;
    c.disconnected = {"reset"};
    c.targets["change"] = around(0.85, 0.03);
  }
  if (type == "random" && id == "length") {
    c.input = {Wave::Noise, 2.0};
    c.probe = 4096;
    c.disconnected = {"reset"};
    c.base["change"] = 0.0;
    c.targets["length"] = {2.499, 3.499, 4.499, 5.499};
  }
  if (type == "random" && id == "rate") {
    c.base["model"] = 3.0;
    c.base["length"] = 2.0;
    c.base["change"] = 0.0;
    c.targets["rate"] = {60.0, 70.0, 80.0, 90.0};
    c.step_at = 1920;
    c.settle = 49152;
    c.probe = 16384;
    c.by_share = true;
    c.still = {"rate", "length", "change"};
    c.phase_rate = {{"rate", [](double r) { return 0.5 * r; }}};
  }
  if (type == "string" && (id == "bow_speed" || id == "bow_force")) {
    c.settle = 32768;
    c.base["decay"] = 0.05;
    c.base["bow_speed"] = -0.5;
    c.base["bow_force"] = 0.1;
    c.still.clear();
  }
  if (type == "wavetable" && id == "detune") c.base["unison"] = 7.0;
  if (type == "wavetable" && id == "unison") c.deaf = {"phase"};
  return c;
}

bool moves_freely(const pmo::ParamInfo& p) { return p.unit != pmo::Unit::Choice && !p.structural && !p.jump; }

struct Case {
  const pmo::RegistryEntry* entry = nullptr;
  int param = 0;
  Context context;
  Lanes target{};
  double from = 0.0;

  const pmo::ModuleInfo& info() const { return *entry->info; }
  const pmo::ParamInfo& tested() const { return info().params[size_t(param)]; }
  int frames() const { return (context.step_at + context.settle + context.probe + 63) & ~63; }
  double tolerance() const {
    return context.phase_rate.contains(tested().id) ? context.phase_tolerance : context.tolerance;
  }
  int probe_at() const { return frames() - context.probe; }
  double base(int p) const {
    const auto at = context.base.find(info().params[size_t(p)].id);
    return at == context.base.end() ? double(info().params[size_t(p)].def) : at->second;
  }
};

Lanes default_targets(const pmo::ParamInfo& p) {
  const double lo = double(p.min), range = double(p.max) - lo;
  const double centre = std::abs(double(p.def) - (lo + 0.25 * range)) > 0.1 * range ? lo + 0.25 * range : lo + 0.6 * range;
  return around(centre, 0.02 * range);
}

Case make_case(const pmo::RegistryEntry& entry, int param) {
  Case c;
  c.entry = &entry;
  c.param = param;
  const std::string id = c.tested().id;
  c.context = context_for(entry.info->type, id);
  const auto at = c.context.targets.find(id);
  c.target = at == c.context.targets.end() ? default_targets(c.tested()) : at->second;
  c.from = double(c.tested().def);
  return c;
}

Signal make_input(const Case& c) {
  Signal x(size_t(c.frames()), 0.0f);
  const Input& in = c.context.input;
  uint64_t state = 0x9E3779B97F4A7C15ull;
  const auto noise = [&] {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return double(state >> 11) / double(1ull << 52) - 1.0;
  };
  for (int i = c.probe_at(); i < c.frames(); ++i) {
    const int j = i - c.probe_at();
    const double t = double(j) / kRate;
    double v = 0.0;
    switch (in.wave) {
      case Wave::Silence: break;
      case Wave::Noise: v = (0.45 + 0.55 * std::abs(std::sin(kTwoPi * 3.0 * t))) * noise(); break;
      case Wave::Bands:
        v = (0.3 + 0.7 * std::abs(std::sin(kTwoPi * 4.0 * t))) * 0.25 *
            (std::sin(kTwoPi * 60.0 * t) + std::sin(kTwoPi * 500.0 * t) + std::sin(kTwoPi * 5000.0 * t));
        break;
      case Wave::Gate: v = j < in.frames ? 1.0 : 0.0; break;
      case Wave::Step: v = 1.0; break;
      case Wave::Burst: v = j < in.frames ? noise() : 0.0; break;
      case Wave::Pulses: v = (j % 120) < 20 ? 1.0 : 0.0; break;
      case Wave::Sine: v = std::sin(kTwoPi * 237.13 * t); break;
    }
    x[size_t(i)] = float(in.amp * v);
  }
  return x;
}

float value_at(double from, double to, int start, int ramp, int frame) {
  if (frame < start) return float(from);
  const int done = frame - start + 1;
  if (done >= ramp) return float(to);
  return float(double(float(from)) + (double(float(to)) - double(float(from))) * double(done) / double(ramp));
}

bool sets_a_phase(const Case& c) { return c.context.phase_rate.contains(c.tested().id); }

double lowest_start(const Case& c) {
  return double(c.tested().min) + (std::string_view(c.info().type) == "noise" ? 1.0 : 0.0);
}

double early_start_value(const Case& c) {
  return sets_a_phase(c) ? std::max(c.from, lowest_start(c)) : c.from;
}

double added_cycles(const Case& c, double from, double target, int start, int ramp) {
  const RateOf& rate = c.context.phase_rate.at(c.tested().id);
  double sum = 0.0;
  for (int i = 0; i < start + ramp; ++i)
    sum += rate(value_at(from, target, start, ramp, i)) - rate(float(target));
  return sum / kRate;
}

double start_value_adding(const Case& c, double target, int start, int ramp, double fraction) {
  double lo = lowest_start(c), hi = c.tested().max;
  const auto added = [&](double from) { return added_cycles(c, from, target, start, ramp) - fraction; };
  double whole = std::round(added(std::clamp(c.from, lo, hi)));
  const double low = added(lo), high = added(hi);
  if (whole == 0.0) whole = high >= 1.0 ? 1.0 : -1.0;
  whole = std::clamp(whole, std::ceil(low), std::floor(high));
  REQUIRE(whole >= low);
  REQUIRE((whole != 0.0 || fraction != 0.0));
  for (int i = 0; i < 60; ++i) {
    const double mid = 0.5 * (lo + hi);
    (added(mid) < whole ? lo : hi) = mid;
  }
  return double(float(0.5 * (lo + hi)));
}

double start_value(const Case& c, double target, int start, int ramp) {
  return sets_a_phase(c) ? start_value_adding(c, target, start, ramp, 0.0) : c.from;
}

double late_start_matching(const Case& c, double target, int late, double early_from, int early, int early_ramp) {
  const double cycles = added_cycles(c, early_from, target, early, early_ramp);
  return start_value_adding(c, target, late, kRampFrames, cycles - std::floor(cycles));
}

double wobble(const Case& c, int p) {
  const pmo::ParamInfo& param = c.info().params[size_t(p)];
  const double small = 0.02 * (double(param.max) - double(param.min));
  const double base = std::abs(c.base(p));
  return base > 0.0 ? std::min(small, 0.1 * base) : small;
}

struct Rendered {
  int from = 0;
  std::vector<std::vector<Signal>> outlets;
};

struct RigPlan {
  Lanes target{};
  Lanes from{};
  std::array<int, 4> start{};
  bool step = false;
  bool others_move = false;
  bool reuse = false;
  bool moves_alone = false;
  int block = 16;
};

Rendered render_rig(const Case& c, const RigPlan& plan) {
  const int total = c.frames();
  pmo::testing::ModuleRig rig(*c.entry, {.lanes = 4, .block = plan.block, .sample_rate = float(kRate), .seed = 29});
  if (!c.context.data.empty()) rig.set_data(c.context.data);
  const Signal input = make_input(c);
  const auto& info = c.info();
  for (size_t i = 0; i < info.inlets.size(); ++i)
    if (!c.context.disconnected.contains(info.inlets[i].id))
      rig.set_inlet(int(i), pmo::testing::LaneSignals(4, input));
  for (int p = 0; p < int(info.params.size()); ++p) {
    const pmo::ParamInfo& param = info.params[size_t(p)];
    pmo::testing::LaneSignals lanes(4, Signal(size_t(total), float(c.base(p))));
    const auto driven = c.context.driven.find(param.id);
    const bool wobbles = plan.others_move && moves_freely(param) && !c.context.still.contains(param.id);
    for (int l = 0; l < 4; ++l) {
      Signal& x = lanes[size_t(l)];
      const double target = plan.target[size_t(l)];
      if (p == c.param) {
        const int start = plan.start[size_t(l)];
        const double from = plan.step ? plan.from[size_t(l)] : target;
        const double depth = plan.moves_alone ? wobble(c, p) : 0.0;
        for (int i = 0; i < total; ++i)
          x[size_t(i)] = std::clamp(value_at(from, target, start, kRampFrames, i) +
                                        float(depth * std::sin(kTwoPi * 40.0 * double(i) / kRate + double(l))),
                                    param.min, param.max);
      } else if (driven != c.context.driven.end()) {
        for (int i = 0; i < total; ++i) x[size_t(i)] = float(driven->second) * input[size_t(i)];
      } else if (wobbles) {
        const double depth = wobble(c, p);
        for (int i = 0; i < total; ++i)
          x[size_t(i)] = std::clamp(
              float(c.base(p) + depth * std::sin(kTwoPi * (3.0 + p) * double(i) / kRate + double(l))), param.min, param.max);
      }
    }
    rig.set_param(p, lanes);
  }
  if (plan.reuse) rig.run(512);
  return {c.probe_at(), std::move(rig.run(total).outlets)};
}

enum class Route { None, Event, Cable, LiveEdit, PatchEdit };

struct EnginePlan {
  double from = 0.0, target = 0.0;
  Route route = Route::None;
  int block = 16;
  int start = 0;
  bool companion_moves = false;
};

int companion_of(const Case& c) {
  for (int p = 0; p < int(c.info().params.size()); ++p) {
    const pmo::ParamInfo& info = c.info().params[size_t(p)];
    if (p != c.param && moves_freely(info) && !c.context.still.contains(info.id) && !c.context.driven.contains(info.id))
      return p;
  }
  return -1;
}

pmo::PatchCable cable(uint32_t from, const char* outlet, uint32_t to, const char* inlet, const char* param,
                      double amount) {
  pmo::PatchCable made;
  made.from.module = from;
  made.from.outlet = outlet;
  made.to.module = to;
  if (inlet) made.to.inlet = inlet;
  if (param) made.to.param = param;
  made.amount = amount;
  return made;
}

enum Id : uint32_t { kIn = 1, kTested, kOut, kLfo };

pmo::Patch patch_for(const Case& c, const EnginePlan& plan) {
  pmo::Patch patch;
  patch.settings.block_size = plan.block;
  patch.settings.polyphony = 1;
  patch.settings.seed = 31;
  patch.settings.safety_limiter = false;
  patch.modules.resize(4);
  const char* types[] = {"audio_in", c.info().type, "audio_out", "lfo"};
  for (uint32_t i = 0; i < 4; ++i) {
    patch.modules[i].id = i + 1;
    patch.modules[i].type = types[i];
  }
  patch.modules[3].params["rate"] = 7.0;
  pmo::PatchModule& tested = patch.modules[1];
  for (int p = 0; p < int(c.info().params.size()); ++p) {
    const char* id = c.info().params[size_t(p)].id;
    tested.params[id] = p == c.param ? plan.from : c.context.driven.contains(id) ? 0.0 : c.base(p);
  }
  if (!c.context.data.empty()) tested.data = pmo::Json::parse(c.context.data);
  for (const pmo::PortInfo& inlet : c.info().inlets)
    if (!c.context.disconnected.contains(inlet.id))
      patch.cables.push_back(cable(kIn, "right", kTested, inlet.id, nullptr, 1.0));
  for (const auto& [id, amount] : c.context.driven)
    if (id != c.tested().id) patch.cables.push_back(cable(kIn, "right", kTested, nullptr, id.c_str(), amount));
  for (size_t o = 0; o < c.info().outlets.size(); ++o)
    patch.cables.push_back(
        cable(kTested, c.info().outlets[o].id, kOut, o % 2 == 0 ? "left" : "right", nullptr, 1.0));
  if (plan.route == Route::Cable)
    patch.cables.push_back(cable(kIn, "left", kTested, nullptr, c.tested().id, plan.target - plan.from));
  const int companion = plan.companion_moves ? companion_of(c) : -1;
  if (companion >= 0) {
    const pmo::ParamInfo& info = c.info().params[size_t(companion)];
    patch.cables.push_back(cable(kLfo, "out", kTested, nullptr, info.id, wobble(c, companion)));
  }
  return patch;
}

Rendered render_engine(const Case& c, const EnginePlan& plan) {
  pmo::PatchEditor editor(patch_for(c, plan), pmo::Registry::global(), kRate);
  pmo::CompileResult built = editor.build();
  REQUIRE_MESSAGE(built.schedule != nullptr, built.error);
  pmo::Engine engine(std::move(built.schedule));
  const int total = c.frames();
  const Signal input = make_input(c);
  Signal step(size_t(total), 0.0f), left = step, right = step;
  std::fill(step.begin() + plan.start, step.end(), 1.0f);
  const auto run = [&](int from, int to, const std::vector<pmo::Event>& events) {
    const float* in[2] = {step.data() + from, input.data() + from};
    float* out[2] = {left.data() + from, right.data() + from};
    engine.process(in, out, to - from, pmo::Transport{}, events);
  };
  const int whole = plan.start / 64 * 64;
  if (whole > 0) run(0, whole, {});
  std::vector<pmo::Event> events;
  if (plan.route == Route::Event) {
    pmo::Event e;
    e.frame = plan.start - whole;
    e.module = kTested;
    e.index = c.param;
    e.value = float(plan.target);
    events.push_back(e);
  }
  if (plan.route == Route::LiveEdit) REQUIRE(engine.post_param(kTested, c.param, float(plan.target)));
  if (plan.route == Route::PatchEdit) {
    REQUIRE(editor.set_parameter(kTested, c.tested().id, plan.target));
    REQUIRE(editor.flush(engine));
  }
  run(whole, total, events);
  Rendered rendered;
  rendered.from = c.probe_at() + kEngineDelay;
  rendered.outlets = {{left}, {right}};
  return rendered;
}

struct Distance {
  double worst = 0.0;
  double limit = 0.0;
};

Distance distance(const Case& c, const Rendered& got, const Rendered& want, size_t outlet, size_t lane) {
  const Signal& a = got.outlets[outlet][lane];
  const Signal& b = want.outlets[outlet][lane];
  Distance d;
  double peak = 0.0;
  int differ = 0;
  for (int i = want.from; i < c.frames(); ++i) {
    const double error = double(std::abs(a[size_t(i)] - b[size_t(i)]));
    d.worst = std::max(d.worst, error);
    peak = std::max(peak, double(std::abs(b[size_t(i)])));
    differ += error > 1e-4;
  }
  if (c.context.by_share) return {double(differ) / double(c.frames() - want.from), 0.1};
  d.limit = 1e-9 + c.tolerance() * peak;
  return d;
}

std::string describe(const Case& c, const std::string& what, size_t outlet, size_t lane, const Distance& d) {
  char text[256];
  std::snprintf(text, sizeof(text), "%s.%s %s outlet %d Lane %d: %.3g, limit %.3g", c.info().type, c.tested().id,
                what.c_str(), int(outlet), int(lane), d.worst, d.limit);
  return text;
}

void check_same(const Case& c, const std::string& what, const Rendered& got, const Rendered& want) {
  for (size_t o = 0; o < want.outlets.size(); ++o)
    for (size_t l = 0; l < want.outlets[o].size(); ++l) {
      const Distance d = distance(c, got, want, o, l);
      CHECK_MESSAGE(d.worst <= d.limit, (describe(c, what, o, l, d)));
    }
}

void check_would_notice(const Case& c, const std::string& what, const Rendered& stale, const Rendered& frozen,
                        const Rendered& want) {
  for (size_t l = 0; l < want.outlets[0].size(); ++l) {
    bool heard = false;
    for (size_t o = 0; o < want.outlets.size(); ++o) {
      if (c.context.deaf.contains(c.info().outlets[o].id)) continue;
      const Distance whole = distance(c, frozen, want, o, l);
      if (whole.worst <= kMargin * whole.limit) continue;
      heard = true;
      const Distance d = distance(c, stale, want, o, l);
      CHECK_MESSAGE(d.worst > kMargin * d.limit, (describe(c, what + " goes unnoticed", o, l, d)));
    }
    CHECK_MESSAGE(heard, (std::string(c.info().type) + "." + c.tested().id + " is silent in Lane " + std::to_string(l)));
  }
}

double cent_of(const Case& c) {
  const std::string type = c.info().type, id = c.tested().id;
  if (c.tested().unit == pmo::Unit::Semitones) return 0.01;
  const bool in_cents = (id == "fine" && type != "wavetable") || (id == "detune" && type != "wavetable") ||
                        (id == "detune" && type == "wavetable");
  return in_cents ? 1.0 : 0.0;
}

std::string while_others(bool move) { return move ? " while the others move" : ""; }

void check_late_changes(const Case& c, bool others_move) {
  const int at = c.context.step_at;
  const std::array<int, 4> late = others_move ? std::array<int, 4>{at + 2, at + 4, at + 12, at + 20}
                                              : std::array<int, 4>{at, at + 6, at + 15, at + 23};
  const Rendered want = render_rig(c, {.target = c.target, .others_move = others_move});
  Lanes from{}, stale = c.target, cent = c.target;
  for (size_t l = 0; l < 4; ++l) {
    from[l] = start_value(c, c.target[l], late[l], kRampFrames);
    stale[l] += (from[l] - c.target[l]) * double(kStaleFrames) / double(kRampFrames);
    cent[l] -= cent_of(c);
  }
  const std::string with = while_others(others_move);
  const Rendered never = render_rig(c, {.target = from, .others_move = others_move});
  check_would_notice(c, "a value three frames old" + with,
                     render_rig(c, {.target = stale, .others_move = others_move}), never, want);
  if (cent_of(c) > 0.0)
    check_would_notice(c, "a cent" + with, render_rig(c, {.target = cent, .others_move = others_move}), never, want);
  check_same(c, "after a late change" + with,
             render_rig(c, {.target = c.target, .from = from, .start = late, .step = true, .others_move = others_move}),
             want);
}

void check_early_changes(const Case& c, bool others_move, bool reuse) {
  const int at = c.context.step_at;
  const std::array<int, 4> early = others_move ? std::array<int, 4>{2, 4, 12, 8} : std::array<int, 4>{0, 6, 15, 14};
  RigPlan reference = {.target = c.target,
                       .start = {at, at, at, at},
                       .step = sets_a_phase(c),
                       .others_move = others_move,
                       .reuse = reuse && c.context.draws_across_reuse};
  Lanes from{};
  for (size_t l = 0; l < 4; ++l) {
    from[l] = early_start_value(c);
    if (reference.step)
      reference.from[l] = late_start_matching(c, c.target[l], at, from[l], early[l], kRampFrames);
  }
  check_same(c, std::string("after a change in the first blocks of a ") + (reuse ? "reused" : "new") + " Lane" +
                    while_others(others_move),
             render_rig(c, {.target = c.target,
                            .from = from,
                            .start = early,
                            .step = true,
                            .others_move = others_move,
                            .reuse = reuse}),
             render_rig(c, reference));
}

void check_lanes(const Case& c) {
  for (const bool others_move : {false, true}) {
    check_late_changes(c, others_move);
    for (const bool reuse : {false, true}) check_early_changes(c, others_move, reuse);
  }
}

void check_engine(Case c) {
  c.context.settle += kEngineSettle;
  const int at = c.context.step_at;
  int turn = 0;
  for (const int block : {1, 16, 64}) {
    const double target = double(float(c.target[size_t(turn++ % 4)]));
    const auto still = [&](double value, bool moves) {
      return render_engine(c, {.from = value, .target = value, .block = block, .start = at, .companion_moves = moves});
    };
    const std::array<Rendered, 2> reference = {still(target, false), still(target, true)};
    const auto check = [&](Route route, const char* name, int start, bool moves) {
      const bool early = start < at;
      const int ramp = route == Route::Cable || route == Route::PatchEdit ? 1 : kRampFrames;
      const double from = early ? early_start_value(c) : start_value(c, target, start, ramp);
      const double reached =
          route == Route::Cable ? double(float(from) + float(target - from)) : target;
      const auto wanted = [&] {
        if (early && sets_a_phase(c))
          return render_engine(c, {.from = late_start_matching(c, reached, at, from, start, ramp),
                                   .target = reached,
                                   .route = Route::Event,
                                   .block = block,
                                   .start = at,
                                   .companion_moves = moves});
        return reached == target ? reference[size_t(moves)] : still(reached, moves);
      };
      const Rendered got = render_engine(c, {.from = from,
                                             .target = target,
                                             .route = route,
                                             .block = block,
                                             .start = start,
                                             .companion_moves = moves});
      check_same(c, std::string(name) + " at block " + std::to_string(block) + " frame " + std::to_string(start), got,
                 wanted());
    };
    for (const int base : {0, at}) {
      for (const int offset : {0, 6, 15}) {
        check(Route::Event, "a Parameter event", base + offset, offset == 6);
        check(Route::Cable, "a Cable step", base + offset, offset == 15);
      }
      check(Route::LiveEdit, "a live edit", base, false);
      check(Route::PatchEdit, "a Patch edit", base, false);
      check(Route::PatchEdit, "a Patch edit beside an LFO", base, true);
    }
  }
}

void check_moving_alone(const Case& c) {
  check_same(c, "moving alone at block 16 against block 1",
             render_rig(c, {.target = c.target, .moves_alone = true}),
             render_rig(c, {.target = c.target, .moves_alone = true, .block = 1}));
}

template <class Visit>
int for_each_parameter(Visit visit) {
  int visited = 0;
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries())
    for (int p = 0; p < int(entry.info->params.size()); ++p) {
      const pmo::ParamInfo& param = entry.info->params[size_t(p)];
      if (param.unit == pmo::Unit::Choice || param.structural) continue;
      const std::string name = std::string(entry.info->type) + "." + param.id;
      if (exclusions().contains(name)) continue;
      REQUIRE_MESSAGE(contexts().contains(entry.info->type), ("no context for " + name));
      visit(make_case(entry, p));
      ++visited;
    }
  return visited;
}

}

TEST_CASE("parameter settle: every Lane reaches its own target and a stale one would be noticed") {
  const int checked = for_each_parameter(check_lanes);
  MESSAGE("checked ", checked, " Parameters");
}

TEST_CASE("parameter settle: a Parameter that moves alone does not depend on the block size") {
  const int checked = for_each_parameter(check_moving_alone);
  MESSAGE("checked ", checked, " Parameters");
}

TEST_CASE("parameter settle: events, Cables and edits reach the target through the Engine") {
  const int checked = for_each_parameter(check_engine);
  MESSAGE("checked ", checked, " Parameters");
}

TEST_CASE("parameter settle: Master of Audio Out reaches its target") {
  for (const int block : {1, 16, 64})
    for (const int offset : {0, 6, 15}) {
      const auto render = [&](double from, bool step) {
        pmo::Patch patch;
        patch.settings.block_size = block;
        patch.settings.polyphony = 1;
        patch.settings.safety_limiter = false;
        patch.modules.resize(2);
        patch.modules[0].id = kIn;
        patch.modules[0].type = "audio_in";
        patch.modules[1].id = kOut;
        patch.modules[1].type = "audio_out";
        patch.modules[1].params["gain"] = from;
        patch.cables = {cable(kIn, "left", kOut, "left", nullptr, 1.0)};
        pmo::CompileResult built = pmo::compile(patch, pmo::Registry::global(), kRate);
        REQUIRE_MESSAGE(built.schedule != nullptr, built.error);
        pmo::Engine engine(std::move(built.schedule));
        Signal ones(1024, 1.0f), left(1024), right(1024);
        const float* in[2] = {ones.data(), ones.data()};
        float* out[2] = {left.data(), right.data()};
        pmo::Event e;
        e.frame = 64 + offset;
        e.module = kOut;
        e.value = -9.0f;
        engine.process(in, out, 1024, pmo::Transport{}, step ? std::vector<pmo::Event>{e} : std::vector<pmo::Event>{});
        return left.back();
      };
      CHECK(render(0.0, true) == render(-9.0, false));
      CHECK(render(0.0, true) != render(-8.9, false));
    }
}
