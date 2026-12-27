// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/graphic.h>
#include <tad/tokens.h>

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace pmo::ui {

namespace {

constexpr size_t kKeptData = 4;

struct Builder {
  std::string_view type;
  ModuleGraphic (*build)(const GraphicSource&);
  std::unique_ptr<GraphicJob> (*start)(const GraphicSource&) = nullptr;
};

constexpr Builder kBuilders[] = {
    {"envelope", envelope_graphic},
    {"reverb", nullptr, reverb_job},
    {"delay", delay_graphic},
    {"compressor", compressor_graphic},
    {"drive", drive_graphic},
    {"eq", eq_graphic},
    {"blown", blown_graphic},
    {"particles", particles_graphic},
    {"strike", strike_graphic},
    {"modal", modal_graphic},
    {"additive", additive_graphic},
    {"operator", operator_graphic},
    {"wavetable", wavetable_graphic},
    {"analog_osc", analog_osc_graphic},
    {"analog_filter", analog_filter_graphic},
    {"lfo", lfo_graphic},
    {"filter", filter_graphic},
};

class WholeJob final : public GraphicJob {
 public:
  explicit WholeJob(ModuleGraphic graphic) : graphic_(std::move(graphic)) {}
  bool step() override { return true; }
  ModuleGraphic result() override { return std::move(graphic_); }

 private:
  ModuleGraphic graphic_;
};

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

const Builder* builder_of(std::string_view type) {
  for (const Builder& b : kBuilders)
    if (b.type == type) return &b;
  return nullptr;
}

}

float GraphicSource::value(std::string_view param) const {
  const auto it = module.params.find(std::string(param));
  if (it != module.params.end()) return float(it->second);
  for (const ParamInfo& p : entry.info->params)
    if (param == p.id) return p.def;
  return 0.0f;
}

std::string time_caption(double seconds) {
  char text[32];
  const double ms = seconds * 1000.0;
  if (ms >= 1000.0)
    std::snprintf(text, sizeof text, "%.3g S", seconds);
  else
    std::snprintf(text, sizeof text, "%.2g MS", ms);
  if (ms >= 99.5 && ms < 1000.0) std::snprintf(text, sizeof text, "%.0f MS", ms);
  return text;
}

bool module_has_meter(std::string_view type) { return type == "audio_out"; }

bool module_has_scope(std::string_view type) { return type == "scope"; }

bool module_has_level_meter(std::string_view type) { return type == "meter"; }

bool module_has_live_graphic(std::string_view type) { return type == "scope" || type == "meter"; }

bool module_has_graphic(std::string_view type) { return builder_of(type) != nullptr || module_has_scope(type); }

float module_graphic_height(std::string_view type) {
  if (module_has_meter(type)) return float(kTokens.component.graphic_audio_out_height);
  if (module_has_live_graphic(type)) return float(kTokens.component.graphic_height);
  return module_has_graphic(type) ? float(kTokens.component.graphic_height) : 0.0f;
}

std::shared_ptr<const void> load_graphic_data(const PatchModule& module, const RegistryEntry& entry) {
  if (!module.data || entry.load == nullptr) return nullptr;
  std::string error;
  return load_data(entry, *module.data, Setup{kGraphicSampleRate, 64}, error);
}

std::unique_ptr<GraphicJob> start_graphic(const GraphicSource& source) {
  const Builder* builder = builder_of(source.module.type);
  if (builder == nullptr) return std::make_unique<WholeJob>(ModuleGraphic{});
  if (builder->start != nullptr) return builder->start(source);
  return std::make_unique<WholeJob>(builder->build(source));
}

ModuleGraphic build_module_graphic(const GraphicSource& source) {
  const std::unique_ptr<GraphicJob> job = start_graphic(source);
  while (!job->step()) {
  }
  return job->result();
}

GraphicCache::GraphicCache(double budget_ms) : budget_ms_(budget_ms) {}
GraphicCache::~GraphicCache() = default;

bool GraphicCache::Content::same_as(const PatchModule& module, uint64_t patch_seed) const {
  return type == module.type && seed == patch_seed && params == module.params && data == module.data;
}

void GraphicCache::Content::take(const PatchModule& module, uint64_t patch_seed) {
  type = module.type;
  seed = patch_seed;
  params = module.params;
  if (data != module.data) data = module.data;
}

std::shared_ptr<const void> GraphicCache::loaded(const PatchModule& module, const RegistryEntry& entry) {
  if (!module.data || entry.load == nullptr) return nullptr;
  for (const Loaded& known : loaded_)
    if (known.type == module.type && known.source == *module.data) return known.data;
  loaded_.push_front({module.type, *module.data, load_graphic_data(module, entry)});
  if (loaded_.size() > kKeptData) loaded_.pop_back();
  return loaded_.front().data;
}

const ModuleGraphic* GraphicCache::find(uint32_t module) const {
  const auto it = entries_.find(module);
  return it != entries_.end() && it->second.graphic ? &*it->second.graphic : nullptr;
}

bool GraphicCache::advance(Entry& e, const PatchModule& module, uint64_t seed, const RegistryEntry& registered,
                           double budget_ms) {
  const double start = now_ms();
  if (e.job == nullptr) {
    e.wanted.take(module, seed);
    e.job_data = loaded(module, registered);
    const GraphicSource source{module, registered, seed, e.job_data.get()};
    e.job = e.finished && e.finished->reuse(source) ? std::move(e.finished) : start_graphic(source);
  }
  while (!e.job->step())
    if (now_ms() - start >= budget_ms) return false;
  e.graphic = e.job->result();
  e.finished = std::move(e.job);
  e.job_data.reset();
  std::swap(e.drawn, e.wanted);
  e.served = ++served_;
  e.cost_ms = now_ms() - start;
  ++builds_;
  return true;
}

void GraphicCache::update(const Patch& patch, uint64_t revision, const std::vector<const PatchModule*>& shown,
                          const Registry& registry) {
  if (revision != revision_) {
    revision_ = revision;
    std::erase_if(entries_, [&](const auto& entry) {
      return std::none_of(patch.modules.begin(), patch.modules.end(),
                          [&](const PatchModule& m) { return m.id == entry.first; });
    });
  }
  const uint64_t seed = patch.settings.seed;
  struct Stale {
    Entry* entry;
    const PatchModule* module;
    const RegistryEntry* registered;
  };
  std::vector<Stale> stale;
  double spent = 0.0;
  for (const PatchModule* m : shown) {
    if (!module_has_graphic(m->type) || module_has_live_graphic(m->type)) continue;
    const auto known = entries_.find(m->id);
    if (known != entries_.end() && known->second.job == nullptr && known->second.revision == revision) continue;
    const RegistryEntry* registered = registry.find(m->type);
    if (registered == nullptr || registered->info == nullptr) continue;
    Entry& e = entries_[m->id];
    if (e.graphic && e.drawn.type != m->type) {
      e.graphic.reset();
      e.job.reset();
      e.finished.reset();
    }
    if (!e.graphic && e.job == nullptr && (spent == 0.0 || spent < budget_ms_)) {
      const double start = now_ms();
      advance(e, *m, seed, *registered, 0.0);
      spent += std::max(1e-6, now_ms() - start);
    }
    if (e.job == nullptr && e.drawn.same_as(*m, seed))
      e.revision = revision;
    else
      stale.push_back({&e, m, registered});
  }
  std::sort(stale.begin(), stale.end(), [](const Stale& a, const Stale& b) { return a.entry->served < b.entry->served; });
  pending_ = false;
  for (const Stale& s : stale) {
    Entry& e = *s.entry;
    const bool fits = spent == 0.0 || (spent < budget_ms_ && (e.job != nullptr || spent + e.cost_ms <= budget_ms_));
    if (fits) {
      const double start = now_ms();
      advance(e, *s.module, seed, *s.registered, budget_ms_ - spent);
      spent += std::max(1e-6, now_ms() - start);
    }
    if (e.job == nullptr && e.drawn.same_as(*s.module, seed))
      e.revision = revision;
    else
      pending_ = true;
  }
}

}
