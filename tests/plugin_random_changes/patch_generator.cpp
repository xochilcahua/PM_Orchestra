// SPDX-License-Identifier: GPL-3.0-or-later
#include "patch_generator.h"

#include <pmo/engine.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace pmo::random_changes {

namespace {

std::string read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  return {std::istreambuf_iterator<char>(in), {}};
}

int pick_block_size(Random& rng, pmo::RateClass rate_class, int polyphony) {
  if (rate_class == pmo::RateClass::High || polyphony > 8) {
    constexpr int kChoices[] = {8, 16, 32, 64};
    return kChoices[rng.index(4)];
  }
  constexpr int kAll[] = {1, 2, 4, 8, 16, 32, 64};
  return kAll[rng.index(7)];
}

pmo::RateClass pick_rate_class(Random& rng) {
  const int r = rng.range(0, 9);
  if (r < 3) return pmo::RateClass::Eco;
  if (r < 8) return pmo::RateClass::Normal;
  return pmo::RateClass::High;
}

pmo::ControlWidget pick_widget(const pmo::ParamInfo& p, Random& rng) {
  if (p.unit == pmo::Unit::Choice)
    return rng.chance(0.5) ? pmo::ControlWidget::Dropdown : pmo::ControlWidget::Switcher;
  constexpr pmo::ControlWidget kWidgets[] = {
      pmo::ControlWidget::Knob,
      pmo::ControlWidget::VerticalSlider,
      pmo::ControlWidget::TickSlider,
  };
  return kWidgets[rng.index(3)];
}

pmo::ControlCurve pick_curve(Random& rng) {
  constexpr pmo::ControlCurve kCurves[] = {
      pmo::ControlCurve::Linear,
      pmo::ControlCurve::Log,
      pmo::ControlCurve::Exp,
  };
  return kCurves[rng.index(3)];
}

pmo::PatchModule make_module(const pmo::RegistryEntry& entry, uint32_t id, Random& rng) {
  pmo::PatchModule m;
  m.id = id;
  m.type = entry.info->type;
  m.pos = {double(rng.range(0, 1200)), double(rng.range(0, 800))};
  if (rng.chance(0.2)) m.label = random_label(rng, entry.info->label);
  if (rng.chance(0.15) && pmo::can_bypass(m.type)) m.bypass = true;
  if (rng.chance(0.25)) {
    constexpr pmo::ModuleDensity kDensities[] = {
        pmo::ModuleDensity::Expanded,
        pmo::ModuleDensity::Compact,
        pmo::ModuleDensity::Minimal,
    };
    m.density = kDensities[rng.index(3)];
  }
  for (const pmo::ParamInfo& p : entry.info->params)
    m.params[p.id] = random_param_value(p, rng);
  return m;
}

}

std::vector<FactoryPresetEntry> load_factory_presets(const std::string& gallery_dir) {
  std::vector<FactoryPresetEntry> presets;
  const std::filesystem::path root(gallery_dir);
  if (!std::filesystem::exists(root)) return presets;
  for (const auto& entry : std::filesystem::directory_iterator(root)) {
    if (!entry.is_directory()) continue;
    const std::filesystem::path patch_path = entry.path() / "patch.json";
    if (!std::filesystem::exists(patch_path)) continue;
    std::string text = read_file(patch_path);
    if (text.empty()) continue;
    presets.push_back({entry.path().filename().string(), std::move(text)});
  }
  std::sort(presets.begin(), presets.end(),
            [](const FactoryPresetEntry& a, const FactoryPresetEntry& b) { return a.name < b.name; });
  return presets;
}

double random_param_value(const pmo::ParamInfo& param, Random& rng) {
  if (param.unit == pmo::Unit::Choice) {
    const int hi = std::max(0, int(param.max));
    if (hi == 0) return 0.0;
    if (rng.chance(0.4)) return rng.chance(0.5) ? 0.0 : double(hi);
    return double(rng.range(0, hi));
  }
  const double lo = double(param.min);
  const double hi = double(param.max);
  if (!(hi > lo)) return lo;
  const int mode = rng.range(0, 19);
  if (mode < 5) return lo;
  if (mode < 10) return hi;
  if (mode < 13) return std::clamp(double(param.def), lo, hi);
  return std::round(rng.uniform(lo, hi) * 10000.0) / 10000.0;
}

double random_cable_amount(Random& rng) {
  const int mode = rng.range(0, 9);
  if (mode < 4) return 1.0;
  if (mode == 4) return 0.0;
  if (mode == 5) return -1.0;
  return std::round(rng.uniform(-2.0, 2.0) * 1000.0) / 1000.0;
}

std::string random_label(Random& rng, const char* prefix) {
  static constexpr const char* kSuffixes[] = {"A", "B", "Warm", "Edge", "Fast", "Main", "Sub", "Loop"};
  const std::string base = prefix != nullptr ? std::string(prefix) : "Item";
  return base + " " + kSuffixes[rng.index(8)] + " " + std::to_string(rng.range(1, 99));
}

bool make_random_cable(const pmo::Patch& patch, const pmo::Registry& registry, Random& rng,
                       pmo::PatchCable& out) {
  std::vector<const pmo::PatchModule*> sources;
  std::vector<const pmo::PatchModule*> targets;
  for (const pmo::PatchModule& m : patch.modules) {
    const pmo::RegistryEntry* e = registry.find(m.type);
    if (e == nullptr) continue;
    if (!e->info->outlets.empty()) sources.push_back(&m);
    bool has_param_target = false;
    for (const pmo::ParamInfo& p : e->info->params)
      if (p.unit != pmo::Unit::Choice) has_param_target = true;
    if (!e->info->inlets.empty() || has_param_target) targets.push_back(&m);
  }
  if (sources.empty() || targets.empty()) return false;
  const pmo::PatchModule& from = *sources[rng.index(sources.size())];
  const pmo::PatchModule& to = *targets[rng.index(targets.size())];
  const pmo::RegistryEntry& from_entry = *registry.find(from.type);
  const pmo::RegistryEntry& to_entry = *registry.find(to.type);

  std::vector<const pmo::ParamInfo*> param_targets;
  for (const pmo::ParamInfo& p : to_entry.info->params)
    if (p.unit != pmo::Unit::Choice) param_targets.push_back(&p);

  const bool to_param =
      !param_targets.empty() && (to_entry.info->inlets.empty() || rng.chance(0.35));

  pmo::PatchCable cable;
  cable.from.module = from.id;
  cable.from.outlet = from_entry.info->outlets[rng.index(from_entry.info->outlets.size())].id;
  cable.to.module = to.id;
  if (to_param) {
    cable.to.param = param_targets[rng.index(param_targets.size())]->id;
  } else {
    cable.to.inlet = to_entry.info->inlets[rng.index(to_entry.info->inlets.size())].id;
  }
  cable.amount = random_cable_amount(rng);
  out = std::move(cable);
  return true;
}

pmo::Patch build_random_patch(const pmo::Registry& registry, Random& rng, double host_rate,
                              bool keep_shape, const pmo::PatchSettings* shape_from) {
  const auto entries = registry.entries();
  if (entries.empty()) throw std::runtime_error("Registry is empty");

  pmo::Patch patch;
  if (keep_shape && shape_from != nullptr) {
    patch.settings.polyphony = shape_from->polyphony;
    patch.settings.rate_class = shape_from->rate_class;
    patch.settings.block_size = shape_from->block_size;
  } else {
    constexpr int kPolys[] = {1, 2, 4, 8, 12, 16};
    patch.settings.polyphony = kPolys[rng.index(6)];
    patch.settings.rate_class = pick_rate_class(rng);
    patch.settings.block_size = pick_block_size(rng, patch.settings.rate_class, patch.settings.polyphony);
  }
  patch.settings.mono = rng.chance(0.25);
  patch.settings.legato = rng.chance(0.25);
  patch.settings.glide_time = rng.chance(0.4) ? std::round(rng.uniform(0.0, 0.25) * 1000.0) / 1000.0 : 0.0;
  constexpr pmo::NotePriority kPriorities[] = {
      pmo::NotePriority::Last,
      pmo::NotePriority::Low,
      pmo::NotePriority::High,
  };
  patch.settings.note_priority = kPriorities[rng.index(3)];
  patch.settings.seed = rng.u64();
  patch.settings.safety_limiter = rng.chance(0.75);
  if (rng.chance(0.5)) patch.name = random_label(rng, "Random");

  const int count = rng.range(3, 20);
  uint32_t next_id = 1;
  auto add_type = [&](const char* type) -> bool {
    const pmo::RegistryEntry* e = registry.find(type);
    if (e == nullptr) return false;
    patch.modules.push_back(make_module(*e, next_id++, rng));
    return true;
  };

  if (rng.chance(0.9)) add_type("audio_out");
  if (rng.chance(0.6)) add_type("note_in");
  if (rng.chance(0.4)) add_type("audio_in");
  while (int(patch.modules.size()) < count) {
    const pmo::RegistryEntry& e = entries[rng.index(entries.size())];
    patch.modules.push_back(make_module(e, next_id++, rng));
  }

  const int cable_count = rng.range(std::max(1, count / 2), count * 2);
  for (int i = 0; i < cable_count; ++i) {
    pmo::PatchCable cable;
    if (make_random_cable(patch, registry, rng, cable)) patch.cables.push_back(std::move(cable));
  }

  if (patch.modules.size() >= 2 && rng.chance(0.65)) {
    std::vector<size_t> with_in_out;
    for (size_t i = 0; i < patch.modules.size(); ++i) {
      const pmo::RegistryEntry* e = registry.find(patch.modules[i].type);
      if (e != nullptr && !e->info->inlets.empty() && !e->info->outlets.empty())
        with_in_out.push_back(i);
    }
    if (!with_in_out.empty()) {
      const size_t a = with_in_out[rng.index(with_in_out.size())];
      const size_t b = with_in_out[rng.index(with_in_out.size())];
      const pmo::RegistryEntry* ea = registry.find(patch.modules[a].type);
      const pmo::RegistryEntry* eb = registry.find(patch.modules[b].type);
      pmo::PatchCable c1;
      c1.from = {patch.modules[a].id, ea->info->outlets[0].id};
      c1.to = {patch.modules[b].id, eb->info->inlets[0].id, {}};
      c1.amount = random_cable_amount(rng);
      patch.cables.push_back(c1);
      pmo::PatchCable c2;
      c2.from = {patch.modules[b].id, eb->info->outlets[0].id};
      c2.to = {patch.modules[a].id, ea->info->inlets[0].id, {}};
      c2.amount = random_cable_amount(rng);
      patch.cables.push_back(c2);
    }
  }

  const int expose_target = rng.range(0, 8);
  std::set<std::pair<uint32_t, std::string>> used;
  for (int i = 0; i < expose_target; ++i) {
    const pmo::PatchModule& m = patch.modules[rng.index(patch.modules.size())];
    const pmo::RegistryEntry* e = registry.find(m.type);
    if (e == nullptr || e->info->params.empty()) continue;
    const pmo::ParamInfo& p = e->info->params[rng.index(e->info->params.size())];
    if (!used.emplace(m.id, p.id).second) continue;
    pmo::ExposedControl ex;
    ex.module = m.id;
    ex.param = p.id;
    ex.label = p.label != nullptr ? p.label : p.id;
    ex.slot = i;
    if (rng.chance(0.4)) ex.group = random_label(rng, "Group");
    if (rng.chance(0.4)) ex.widget = pick_widget(p, rng);
    if (rng.chance(0.4)) ex.curve = pick_curve(rng);
    if (rng.chance(0.4)) ex.visible = rng.chance(0.5);
    patch.exposed.push_back(std::move(ex));
  }

  const std::string saved = pmo::save_patch(patch);
  pmo::Patch validated;
  const pmo::LoadResult loaded = pmo::load_patch(saved, registry, validated, float(host_rate));
  if (!loaded.ok) throw std::runtime_error("generated invalid Patch: " + loaded.error);
  return validated;
}

std::string make_damaged_state(const std::string& valid_state, Random& rng, std::string& description) {
  const int kind = rng.range(0, 5);
  if (kind == 0) {
    const size_t cut = valid_state.empty() ? 0 : rng.index(valid_state.size());
    description = "truncated(" + std::to_string(cut) + "/" + std::to_string(valid_state.size()) + ")";
    return valid_state.substr(0, cut);
  }
  if (kind == 1) {
    std::string out = valid_state;
    if (!out.empty()) {
      const int flips = rng.range(1, std::min<int>(16, int(out.size())));
      for (int i = 0; i < flips; ++i)
        out[rng.index(out.size())] = static_cast<char>(rng.range(0, 255));
      description = "mutated_bytes(" + std::to_string(flips) + ")";
    } else {
      description = "empty";
    }
    return out;
  }
  if (kind == 2) {
    description = "bad_format";
    nlohmann::json doc = nlohmann::json::parse(valid_state);
    doc["format"] = rng.chance(0.5) ? 2 : 0;
    return doc.dump();
  }
  if (kind == 3) {
    description = "unknown_module_type";
    nlohmann::json doc = nlohmann::json::parse(valid_state);
    doc["modules"].push_back({{"id", 999999}, {"type", "no_such_module_type"}});
    return doc.dump();
  }
  if (kind == 4) {
    description = "invalid_settings";
    nlohmann::json doc = nlohmann::json::parse(valid_state);
    if (rng.chance(0.5))
      doc["settings"]["block_size"] = 12;
    else
      doc["settings"]["polyphony"] = 0;
    return doc.dump();
  }
  description = "forbidden_bypass";
  nlohmann::json doc = nlohmann::json::parse(valid_state);
  constexpr const char* kForbidden[] = {"audio_in", "audio_out", "note_in", "voice_mix"};
  bool marked = false;
  if (doc.contains("modules") && doc["modules"].is_array()) {
    for (auto& m : doc["modules"]) {
      const std::string type = m.value("type", "");
      if (!pmo::can_bypass(type)) {
        m["bypass"] = true;
        marked = true;
        break;
      }
    }
    if (!marked) {
      doc["modules"].push_back({{"id", 999998}, {"type", kForbidden[rng.index(4)]}, {"bypass", true}});
    }
  }
  return doc.dump();
}

}
