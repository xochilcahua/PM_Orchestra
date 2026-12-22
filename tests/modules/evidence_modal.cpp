// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

#include "modal/modal.h"

namespace {

using pmo::Json;
using pmo::modal::Modal;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

LaneSignals impulse(int frames) {
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  const float hit[] = {1.0f, 0.5f, 0.25f, 0.125f};
  for (size_t i = 0; i < 4; ++i) in[0][i] = hit[i];
  return in;
}

LaneSignals repeated_impulses(int frames) {
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  const float hit[] = {1.0f, 0.5f, 0.25f, 0.125f};
  for (int base = 0; base < frames; base += 24000)
    for (size_t i = 0; i < 4; ++i) in[0][size_t(base) + i] = hit[i];
  return in;
}

LaneSignals constant(int frames, float value) { return LaneSignals(1, std::vector<float>(size_t(frames), value)); }

bool render(const std::string& path, const Json& table, int modes, int frames, int sweep) {
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  rig.set_inlet(Modal::kIn, sweep ? repeated_impulses(frames) : impulse(frames));
  rig.set_data(table.dump());
  rig.set_param(Modal::kModes, constant(frames, float(modes - 1)));
  rig.set_param(Modal::kPitch, constant(frames, 57.0f));
  rig.set_param(Modal::kDecay, constant(frames, 2.0f));
  rig.set_param(Modal::kPosition, constant(frames, 0.137f));
  if (sweep) {
    LaneSignals values(1, std::vector<float>(size_t(frames)));
    for (int i = 0; i < frames; ++i) {
      const double u = double(i) / double(frames - 1);
      const double triangle = u < 0.5 ? 2.0 * u : 2.0 - 2.0 * u;
      if (sweep == 1) values[0][size_t(i)] = float(triangle);
      if (sweep == 2) values[0][size_t(i)] = float(-0.5 + triangle);
      if (sweep == 3) values[0][size_t(i)] = float(3.0 * triangle);
    }
    rig.set_param(sweep == 1 ? Modal::kPosition : (sweep == 2 ? Modal::kStretch : Modal::kDamping), values);
  }
  return rig.run(frames).write_wav(path, Modal::kLeft);
}

Json shipped(const std::string& name) {
  std::ifstream in(std::string(PMO_MODETABLE_DIR) + "/" + name + ".json");
  return Json::parse(in);
}

Json with_table_b(Json a, const Json& b) {
  a["table_b"] = b;
  return a;
}

Json one_mode(double ratio, double gain, double t60, const char* shape) {
  return Json{{"format", 1}, {"shape", shape}, {"modes", {{{"ratio", ratio}, {"gain", gain}, {"t60", t60}}}}};
}

LaneSignals hits(int frames, int period) {
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  const float hit[] = {100.0f, 50.0f, 25.0f, 12.5f};
  for (int base = 0; base < frames; base += period)
    for (size_t i = 0; i < 4; ++i) in[0][size_t(base) + i] = hit[i];
  return in;
}

LaneSignals loud_impulse(int frames) {
  LaneSignals in = impulse(frames);
  for (float& x : in[0]) x *= 100.0f;
  return in;
}

bool render_coupling(const std::string& dir) {
  const int frames = 144000;
  const Json bar_a{{"format", 1}, {"formula", {{"name", "bar"}, {"ends", "free"}, {"count", 16}}}};
  const Json bar_b{{"format", 1}, {"formula", {{"name", "bar"}, {"ends", "free"}, {"count", 16}}}};
  const Json membrane{{"format", 1}, {"formula", {{"name", "membrane"}, {"count", 16}}}};
  auto render_static = [&](const std::string& path, const Json& a, const Json& b, float b_ratio,
                           float coupling, float position) {
    ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
    rig.set_inlet(Modal::kIn, loud_impulse(frames));
    rig.set_data(with_table_b(a, b).dump());
    rig.set_param(Modal::kModes, constant(frames, 15.0f));
    rig.set_param(Modal::kPitch, constant(frames, 57.0f));
    rig.set_param(Modal::kDecay, constant(frames, 2.0f));
    rig.set_param(Modal::kPosition, constant(frames, position));
    rig.set_param(Modal::kBRatio, constant(frames, b_ratio));
    rig.set_param(Modal::kCoupling, constant(frames, coupling));
    return rig.run(frames).write_wav(path, Modal::kLeft);
  };
  bool ok = true;
  ok = render_static(dir + "/coupled_bars.wav", bar_a, bar_b, 1.5f, 0.5f, 0.137f) && ok;
  ok = render_static(dir + "/bar_membrane.wav", bar_a, membrane, 1.25f, 0.6f, 0.25f) && ok;
  const int sweep_frames = 480000;
  ModuleRig rig = ModuleRig::of<Modal>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 34});
  rig.set_inlet(Modal::kIn, hits(sweep_frames, 12000));
  const Json a = one_mode(1.0, 1.0, 1.0, "none");
  const Json b = one_mode(1.0, -0.3, 0.2, "none");
  rig.set_data(with_table_b(a, b).dump());
  rig.set_param(Modal::kModes, constant(sweep_frames, 0.0f));
  rig.set_param(Modal::kPitch, constant(sweep_frames, 57.0f));
  rig.set_param(Modal::kDecay, constant(sweep_frames, 4.0f));
  LaneSignals coupling(1, std::vector<float>(size_t(sweep_frames)));
  for (int i = 0; i < sweep_frames; ++i)
    coupling[0][size_t(i)] = float(double(i) / double(sweep_frames - 1));
  rig.set_param(Modal::kCoupling, coupling);
  ok = rig.run(sweep_frames).write_wav(dir + "/sweep_coupling.wav", Modal::kLeft) && ok;
  return ok;
}

}

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) return 2;
  const std::string dir = argv[1];
  if (argc == 3) {
    if (std::string(argv[2]) != "coupling") return 2;
    return render_coupling(dir) ? 0 : 1;
  }
  const std::vector<std::pair<std::string, Json>> formulas = {
      {"series", Json{{"format", 1}, {"formula", {{"name", "series"}, {"step", 1.0}, {"power", 1.0}, {"B", 0.0004}, {"count", 16}}}}},
      {"bar_free", Json{{"format", 1}, {"formula", {{"name", "bar"}, {"ends", "free"}, {"count", 16}}}}},
      {"bar_clamped", Json{{"format", 1}, {"formula", {{"name", "bar"}, {"ends", "clamped"}, {"count", 16}}}}},
      {"membrane", Json{{"format", 1}, {"formula", {{"name", "membrane"}, {"count", 16}}}}},
      {"rect_skin", Json{{"format", 1}, {"formula", {{"name", "rect"}, {"aspect", 1.28}, {"power", 0.5}, {"count", 16}}}}},
      {"rect_plate", Json{{"format", 1}, {"formula", {{"name", "rect"}, {"aspect", 1.28}, {"power", 1.0}, {"count", 16}}}}},
      {"chladni", Json{{"format", 1}, {"formula", {{"name", "chladni"}, {"power", 1.6}, {"b", 2.0}, {"count", 16}}}}}};
  bool ok = true;
  for (const auto& [name, table] : formulas)
    ok = render(dir + "/formula_" + name + ".wav", table, 16, 144000, 0) && ok;
  const std::vector<std::string> tables = {"marimba", "vibraphone", "agogo", "glass",
      "singing_bowl", "bell_simple", "vowel_a", "vowel_e", "vowel_i", "vowel_o", "vowel_u",
      "violin_body", "tambourine", "sleigh_bells"};
  for (const std::string& name : tables) {
    const Json table = shipped(name);
    const int modes = int(table.at("modes").size());
    ok = render(dir + "/table_" + name + ".wav", table, modes, 144000, 0) && ok;
  }
  const Json harmonic = formulas.front().second;
  ok = render(dir + "/sweep_position.wav", harmonic, 16, 480000, 1) && ok;
  ok = render(dir + "/sweep_stretch.wav", harmonic, 16, 480000, 2) && ok;
  ok = render(dir + "/sweep_damping.wav", harmonic, 16, 480000, 3) && ok;
  return ok ? 0 : 1;
}
