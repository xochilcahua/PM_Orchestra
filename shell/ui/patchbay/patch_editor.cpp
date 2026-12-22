// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patch_editor.h>

#include <pmo/param_map.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pmo::ui {

std::string format_param(const ParamInfo& p, double v) {
  char buf[64];
  switch (p.unit) {
    case Unit::Semitones:
      std::snprintf(buf, sizeof buf, "%.1f Hz", 440.0 * std::pow(2.0, (v - 69.0) / 12.0));
      break;
    case Unit::Decibels: std::snprintf(buf, sizeof buf, "%.1f dB", v); break;
    case Unit::Seconds: std::snprintf(buf, sizeof buf, "%.3f s", v); break;
    case Unit::Hertz: std::snprintf(buf, sizeof buf, "%.3f Hz", v); break;
    case Unit::Choice: {
      const int i = int(v + 0.5);
      if (i >= 0 && size_t(i) < p.options.size()) return p.options[size_t(i)];
      std::snprintf(buf, sizeof buf, "%d", i);
      break;
    }
    default: std::snprintf(buf, sizeof buf, "%.3f", v); break;
  }
  return buf;
}

void PatchEditor::notify(Edit edit) {
  if (on_edit) on_edit(edit);
}

LoadResult PatchEditor::load(std::string_view json) {
  LoadResult r = load_patch(json, *registry_, patch_);
  if (r.ok) {
    message_.clear();
    ++structure_;
    ++edit_;
    notify({Edit::Loaded, 0, {}, 0.0});
  } else {
    message_ = r.error;
  }
  return r;
}

void PatchEditor::replace_patch(const Patch& patch) {
  patch_ = patch;
  ++structure_;
  ++edit_;
}

const Json* PatchEditor::data_of(uint32_t id) const {
  const PatchModule* m = find_module(id);
  return m && m->data ? &*m->data : nullptr;
}

PatchModule* PatchEditor::module(uint32_t id) {
  for (auto& m : patch_.modules)
    if (m.id == id) return &m;
  return nullptr;
}
const PatchModule* PatchEditor::find_module(uint32_t id) const {
  for (const auto& m : patch_.modules)
    if (m.id == id) return &m;
  return nullptr;
}
const ModuleInfo* PatchEditor::info_of(uint32_t id) const {
  const PatchModule* m = find_module(id);
  const RegistryEntry* e = m ? registry_->find(m->type) : nullptr;
  return e ? e->info : nullptr;
}
const ParamInfo* PatchEditor::param_info(uint32_t id, std::string_view param) const {
  const ModuleInfo* mi = info_of(id);
  if (!mi) return nullptr;
  const int i = index_of(mi->params, param);
  return i < 0 ? nullptr : &mi->params[size_t(i)];
}

uint32_t PatchEditor::add_module(std::string_view type, double x, double y) {
  const RegistryEntry* e = registry_->find(type);
  if (!e) return 0;
  uint32_t id = 1;
  for (const auto& m : patch_.modules) id = std::max(id, m.id + 1);
  PatchModule m;
  m.id = id;
  m.type = std::string(type);
  for (const ParamInfo& p : e->info->params) m.params[p.id] = std::round(double(p.def) * 1e6) / 1e6;
  m.pos = {x, y};
  patch_.modules.push_back(std::move(m));
  ++structure_;
  ++edit_;
  notify({Edit::Structure, id, {}, 0.0});
  return id;
}

bool PatchEditor::delete_module(uint32_t id) {
  auto it = std::find_if(patch_.modules.begin(), patch_.modules.end(), [&](const PatchModule& m) { return m.id == id; });
  if (it == patch_.modules.end()) return false;
  patch_.modules.erase(it);
  std::erase_if(patch_.cables, [&](const PatchCable& c) { return c.from.module == id || c.to.module == id; });
  std::erase_if(patch_.exposed, [&](const ExposedControl& e) { return e.module == id; });
  ++structure_;
  ++edit_;
  notify({Edit::Structure, id, {}, 0.0});
  return true;
}

void PatchEditor::move_module(uint32_t id, double x, double y) {
  if (PatchModule* m = module(id)) {
    m->pos = {std::round(x), std::round(y)};
    ++edit_;
    notify({Edit::PatchOnly, id, {}, 0.0});
  }
}

bool PatchEditor::set_param(uint32_t id, std::string_view param, double value) {
  PatchModule* m = module(id);
  const ParamInfo* p = param_info(id, param);
  if (!m || !p) return false;
  value = std::clamp(value, double(p->min), double(p->max));
  if (p->unit == Unit::Choice) value = std::round(value);
  m->params[std::string(param)] = value;
  ++edit_;
  notify({Edit::Parameter, id, std::string(param), value});
  return true;
}

bool PatchEditor::set_data(uint32_t id, const Json& data) {
  PatchModule* m = module(id);
  if (!m) return false;
  m->data = data;
  ++edit_;
  notify({Edit::Data, id, {}, 0.0});
  return true;
}

bool PatchEditor::add_cable(uint32_t from, std::string_view outlet, uint32_t to, std::string_view inlet,
                            std::string_view param) {
  const ModuleInfo* fi = info_of(from);
  const ModuleInfo* ti = info_of(to);
  if (!fi || !ti || index_of(fi->outlets, outlet) < 0 || (inlet.empty() == param.empty())) {
    message_ = "A Cable runs from an Outlet to an Inlet or a Parameter.";
    return false;
  }
  if (!inlet.empty() && index_of(ti->inlets, inlet) < 0) {
    message_ = "That Module has no such Inlet.";
    return false;
  }
  if (!param.empty()) {
    const ParamInfo* p = param_info(to, param);
    if (!p) {
      message_ = "That Module has no such Parameter.";
      return false;
    }
    if (p->unit == Unit::Choice) {
      message_ = "A Choice takes no Cables.";
      return false;
    }
  }
  PatchCable c;
  c.from.module = from;
  c.from.outlet = std::string(outlet);
  c.to.module = to;
  c.to.inlet = std::string(inlet);
  c.to.param = std::string(param);
  patch_.cables.push_back(std::move(c));
  ++structure_;
  ++edit_;
  notify({Edit::Structure, from, {}, 0.0});
  return true;
}

bool PatchEditor::remove_cable(size_t index) {
  if (index >= patch_.cables.size()) return false;
  patch_.cables.erase(patch_.cables.begin() + std::ptrdiff_t(index));
  ++structure_;
  ++edit_;
  notify({Edit::Structure, 0, {}, 0.0});
  return true;
}

bool PatchEditor::set_cable_amount(size_t index, double amount) {
  if (index >= patch_.cables.size() || patch_.cables[index].to.param.empty() || !std::isfinite(amount)) return false;
  patch_.cables[index].amount = amount;
  ++edit_;
  notify({Edit::Structure, patch_.cables[index].to.module, {}, amount});
  return true;
}

const ExposedControl* PatchEditor::exposed_in_slot(int slot) const {
  for (const auto& e : patch_.exposed)
    if (e.slot == slot) return &e;
  return nullptr;
}

bool PatchEditor::is_exposed(uint32_t id, std::string_view param) const {
  for (const auto& e : patch_.exposed)
    if (e.module == id && e.param == param) return true;
  return false;
}

int PatchEditor::expose(uint32_t id, std::string_view param) {
  const ParamInfo* p = param_info(id, param);
  if (!p) return -1;
  if (is_exposed(id, param)) {
    message_ = "That Parameter is already exposed.";
    return -1;
  }
  int slot = 0;
  while (slot < kControlSlots && exposed_in_slot(slot)) ++slot;
  if (slot == kControlSlots) {
    message_ = "All 64 Control Slots are in use. Unexpose a Parameter first.";
    return -1;
  }
  ExposedControl e;
  e.module = id;
  e.param = std::string(param);
  e.label = p->label;
  e.slot = slot;
  patch_.exposed.push_back(std::move(e));
  ++structure_;
  ++edit_;
  notify({Edit::Exposed, id, std::string(param), double(slot)});
  return slot;
}

bool PatchEditor::unexpose(uint32_t id, std::string_view param) {
  const bool removed =
      std::erase_if(patch_.exposed, [&](const ExposedControl& e) { return e.module == id && e.param == param; }) > 0;
  if (removed) {
    ++structure_;
    ++edit_;
    notify({Edit::Exposed, id, std::string(param), 0.0});
  }
  return removed;
}

bool PatchEditor::set_label(int slot, std::string_view label) {
  for (auto& e : patch_.exposed)
    if (e.slot == slot) {
      e.label = std::string(label);
      ++edit_;
      notify({Edit::PatchOnly, e.module, e.param, double(slot)});
      return true;
    }
  return false;
}

bool PatchEditor::set_slot(int from, int to) {
  if (to < 0 || to >= kControlSlots) {
    message_ = "A Control Slot is 0 to 63.";
    return false;
  }
  for (auto& e : patch_.exposed)
    if (e.slot == from) {
      if (from == to) return true;
      if (const ExposedControl* other = exposed_in_slot(to)) {
        message_ = "Control Slot " + std::to_string(to) + " is already used by \"" + other->label + "\".";
        return false;
      }
      e.slot = to;
      ++structure_;
      ++edit_;
      notify({Edit::Exposed, e.module, e.param, double(to)});
      return true;
    }
  return false;
}

std::optional<float> PatchEditor::slot_value(int slot) const {
  const ExposedControl* e = exposed_in_slot(slot);
  const PatchModule* m = e ? find_module(e->module) : nullptr;
  const ParamInfo* p = e ? param_info(e->module, e->param) : nullptr;
  if (!m || !p) return std::nullopt;
  auto it = m->params.find(e->param);
  return slot_from_param(*p, it == m->params.end() ? p->def : float(it->second));
}

bool PatchEditor::set_slot_value(int slot, float value) {
  const ExposedControl* e = exposed_in_slot(slot);
  const ParamInfo* p = e ? param_info(e->module, e->param) : nullptr;
  if (!p) return false;
  return set_param(e->module, e->param, double(param_from_slot(*p, value)));
}

}
