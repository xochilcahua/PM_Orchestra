// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/engine.h>

#include "bypass.h"

#include <algorithm>
#include <utility>

namespace pmo {

PatchEditor::PatchEditor(const Patch& patch, const Registry& registry, double host_rate)
    : patch_(patch), registry_(&registry), host_rate_(host_rate) {}

const Patch& PatchEditor::patch() const { return patch_; }
bool PatchEditor::dirty() const { return dirty_; }
const std::string& PatchEditor::error() const { return error_; }

CompileResult PatchEditor::build() {
  return compile(patch_, *registry_, host_rate_, &cache_);
}

PatchModule* PatchEditor::find_module(uint32_t id) {
  for (PatchModule& m : patch_.modules)
    if (m.id == id) return &m;
  return nullptr;
}

bool PatchEditor::add_module(const PatchModule& module) {
  if (find_module(module.id) != nullptr) return false;
  patch_.modules.push_back(module);
  dirty_ = true;
  return true;
}

bool PatchEditor::delete_module(uint32_t id) {
  const auto at = std::find_if(patch_.modules.begin(), patch_.modules.end(),
                               [id](const PatchModule& m) { return m.id == id; });
  if (at == patch_.modules.end()) return false;
  patch_.modules.erase(at);
  patch_.cables.erase(
      std::remove_if(patch_.cables.begin(), patch_.cables.end(),
                     [id](const PatchCable& c) { return c.from.module == id || c.to.module == id; }),
      patch_.cables.end());
  patch_.exposed.erase(
      std::remove_if(patch_.exposed.begin(), patch_.exposed.end(),
                     [id](const ExposedControl& e) { return e.module == id; }),
      patch_.exposed.end());
  dirty_ = true;
  return true;
}

bool PatchEditor::add_cable(const PatchCable& cable) {
  const bool from_ok = find_module(cable.from.module) != nullptr;
  const bool to_ok = find_module(cable.to.module) != nullptr;
  if (!from_ok || !to_ok) return false;
  patch_.cables.push_back(cable);
  dirty_ = true;
  return true;
}

bool PatchEditor::delete_cable(std::size_t index) {
  if (index >= patch_.cables.size()) return false;
  patch_.cables.erase(patch_.cables.begin() + std::ptrdiff_t(index));
  dirty_ = true;
  return true;
}

bool PatchEditor::set_parameter(uint32_t module_id, const std::string& param, double value) {
  PatchModule* m = find_module(module_id);
  if (m == nullptr) return false;
  const RegistryEntry* entry = registry_->find(m->type);
  if (entry == nullptr || index_of(entry->info->params, param) < 0) return false;
  m->params[param] = value;
  dirty_ = true;
  return true;
}

bool PatchEditor::set_cable_amount(std::size_t index, double amount) {
  if (index >= patch_.cables.size()) return false;
  patch_.cables[index].amount = amount;
  dirty_ = true;
  return true;
}

bool PatchEditor::set_data(uint32_t module_id, const Json& data) {
  PatchModule* m = find_module(module_id);
  if (m == nullptr) return false;
  m->data = data;
  dirty_ = true;
  return true;
}

bool PatchEditor::set_settings(const PatchSettings& settings) {
  patch_.settings = settings;
  dirty_ = true;
  return true;
}

bool PatchEditor::set_bypass(uint32_t module_id, bool bypass) {
  PatchModule* m = find_module(module_id);
  if (m == nullptr) {
    error_ = "there is no Module with the id " + std::to_string(module_id);
    return false;
  }
  const BypassRule rule = bypass_rule_for(m->type);
  if (rule.kind == BypassKind::Forbidden || rule.kind == BypassKind::Unset) {
    error_ = "Module " + std::to_string(m->id) + " (" + m->type + ") cannot be bypassed";
    return false;
  }
  m->bypass = bypass;
  dirty_ = true;
  return true;
}

bool PatchEditor::flush(Engine& engine) {
  if (!dirty_) return true;
  const SlotCounts counts = engine.slot_counts();
  NodeCache next_cache = cache_;
  CompileResult result = compile(patch_, *registry_, host_rate_, &next_cache);
  if (!result.schedule) {
    error_ = result.error;
    return false;
  }
  if (!engine.post_schedule(std::move(result.schedule), false, counts)) {
    error_ = "the edit queue is full, or the edit changes block size or sample rate and needs a restart";
    return false;
  }
  cache_ = std::move(next_cache);
  dirty_ = false;
  error_.clear();
  return true;
}

void PatchEditor::idle(Engine& engine) {
  flush(engine);
  while (engine.poll_replaced()) {
  }
}

}
