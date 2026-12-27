// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patch_editor.h>

#include <pmo/engine.h>
#include <pmo/param_map.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace pmo::ui {

namespace {

bool same_params_keys(const std::map<std::string, double>& a, const std::map<std::string, double>& b) {
  if (a.size() != b.size()) return false;
  for (const auto& [key, value] : a) {
    (void)value;
    if (!b.contains(key)) return false;
  }
  return true;
}

bool same_params_values(const std::map<std::string, double>& a, const std::map<std::string, double>& b) {
  if (a.size() != b.size()) return false;
  for (const auto& [key, value] : a) {
    const auto it = b.find(key);
    if (it == b.end() || it->second != value) return false;
  }
  return true;
}

void put_metadata(Patch& patch, const PatchMetadata& metadata) {
  const auto text = [](const std::string& value) {
    return value.empty() ? std::nullopt : std::optional<std::string>(value);
  };
  patch.name = text(metadata.name);
  patch.author = text(metadata.author);
  patch.notes = text(metadata.notes);
  patch.tags = metadata.tags.empty() ? std::nullopt : std::optional(metadata.tags);
}

bool same_settings(const PatchSettings& a, const PatchSettings& b) {
  return a.polyphony == b.polyphony && a.mono == b.mono && a.legato == b.legato && a.glide_time == b.glide_time &&
         a.note_priority == b.note_priority && a.rate_class == b.rate_class && a.block_size == b.block_size &&
         a.seed == b.seed && a.safety_limiter == b.safety_limiter && a.unknown == b.unknown;
}

bool same_metadata(const Patch& a, const Patch& b) {
  return a.name == b.name && a.author == b.author && a.tags == b.tags && a.notes == b.notes;
}

bool same_unknown_ignoring_slots(const Json& a, const Json& b) {
  if (a.is_object() && b.is_object()) {
    size_t na = 0, nb = 0;
    for (const auto& [key, value] : a.items()) {
      if (key == "clap_slots") continue;
      ++na;
      const auto it = b.find(key);
      if (it == b.end() || *it != value) return false;
    }
    for (const auto& [key, value] : b.items()) {
      (void)value;
      if (key == "clap_slots") continue;
      ++nb;
    }
    return na == nb;
  }
  return a == b;
}

bool same_module_structure(const PatchModule& a, const PatchModule& b) {
  return a.id == b.id && a.type == b.type && a.label == b.label && a.bypass == b.bypass && a.density == b.density &&
         a.density_raw == b.density_raw && a.pos == b.pos && a.data == b.data && a.unknown_params == b.unknown_params &&
         a.unknown == b.unknown && same_params_keys(a.params, b.params);
}

bool same_cable_source(const CableSource& a, const CableSource& b) {
  return a.module == b.module && a.outlet == b.outlet && a.unknown == b.unknown;
}

bool same_cable_target(const CableTarget& a, const CableTarget& b) {
  return a.module == b.module && a.inlet == b.inlet && a.param == b.param && a.unknown == b.unknown;
}

bool same_cable(const PatchCable& a, const PatchCable& b) {
  return same_cable_source(a.from, b.from) && same_cable_target(a.to, b.to) && a.amount == b.amount &&
         a.unknown == b.unknown;
}

bool same_cables(const Patch& a, const Patch& b) {
  if (a.cables.size() != b.cables.size()) return false;
  for (size_t i = 0; i < a.cables.size(); ++i)
    if (!same_cable(a.cables[i], b.cables[i])) return false;
  return true;
}

bool same_exposed_control(const ExposedControl& a, const ExposedControl& b) {
  return a.module == b.module && a.param == b.param && a.label == b.label && a.slot == b.slot && a.group == b.group &&
         a.widget == b.widget && a.widget_raw == b.widget_raw && a.curve == b.curve && a.curve_raw == b.curve_raw &&
         a.visible == b.visible && a.unknown == b.unknown;
}

bool same_exposed(const Patch& a, const Patch& b) {
  if (a.exposed.size() != b.exposed.size()) return false;
  for (size_t i = 0; i < a.exposed.size(); ++i)
    if (!same_exposed_control(a.exposed[i], b.exposed[i])) return false;
  return true;
}

bool same_value_shell(const Patch& a, const Patch& b) {
  if (!same_settings(a.settings, b.settings) || !same_metadata(a, b) || !same_exposed(a, b) ||
      !same_unknown_ignoring_slots(a.unknown, b.unknown))
    return false;
  if (a.modules.size() != b.modules.size() || !same_cables(a, b)) return false;
  for (size_t i = 0; i < a.modules.size(); ++i)
    if (!same_module_structure(a.modules[i], b.modules[i])) return false;
  return true;
}

bool same_param_values(const Patch& a, const Patch& b) {
  if (a.modules.size() != b.modules.size()) return false;
  for (size_t i = 0; i < a.modules.size(); ++i)
    if (!same_params_values(a.modules[i].params, b.modules[i].params)) return false;
  return true;
}

}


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

std::vector<ModulePlace> module_places(const Patch& patch) {
  std::vector<ModulePlace> places;
  places.reserve(patch.modules.size());
  for (const PatchModule& m : patch.modules) places.push_back({m.id, m.pos[0], m.pos[1]});
  return places;
}

void PatchEditor::notify(Edit edit) {
  if (restoring_) edit.restored = true;
  const bool outer = notifying_;
  notifying_ = true;
  if (on_edit) on_edit(edit);
  notifying_ = outer;
}

LoadResult PatchEditor::load(std::string_view json) {
  LoadResult r = load_patch(json, *registry_, patch_);
  if (r.ok) {
    message_.clear();
    ++structure_;
    ++edit_;
    ++layout_;
    notify({Edit::Loaded, 0, {}, 0.0, true});
  } else {
    message_ = r.error;
  }
  return r;
}

void PatchEditor::replace_patch(const Patch& patch, bool restored) {
  patch_ = patch;
  ++structure_;
  ++edit_;
  ++layout_;
  notify({Edit::Loaded, 0, {}, 0.0, restored});
}

namespace {

const Json* clap_slots_of(const Patch& patch) {
  if (!patch.unknown.is_object()) return nullptr;
  const auto at = patch.unknown.find("clap_slots");
  return at != patch.unknown.end() && at->is_object() ? &*at : nullptr;
}

}

void PatchEditor::remember_host_values(const Patch& next) {
  const uint64_t serial = ++host_serial_;
  for (size_t i = 0; i < next.modules.size(); ++i) {
    const PatchModule& before = patch_.modules[i];
    for (const auto& [param, value] : next.modules[i].params) {
      const auto old = before.params.find(param);
      if (old != before.params.end() && old->second == value) continue;
      const auto known = std::ranges::find_if(
          host_values_, [&](const HostValue& v) { return v.module == before.id && v.param == param; });
      if (known == host_values_.end())
        host_values_.push_back({before.id, param, value, serial});
      else
        *known = {before.id, param, value, serial};
    }
  }
  const Json* slots = clap_slots_of(next);
  if (slots == nullptr) return;
  const Json* old_slots = clap_slots_of(patch_);
  for (const auto& [slot, value] : slots->items()) {
    if (!value.is_number()) continue;
    if (old_slots != nullptr && old_slots->contains(slot) && old_slots->at(slot) == value) continue;
    const auto known = std::ranges::find_if(host_slots_, [&](const HostSlot& v) { return v.slot == slot; });
    if (known == host_slots_.end())
      host_slots_.push_back({slot, value.get<double>(), serial});
    else
      *known = {slot, value.get<double>(), serial};
  }
}

void PatchEditor::put_host_values(Patch& patch, uint64_t since) const {
  for (const HostValue& v : host_values_) {
    if (v.serial <= since) continue;
    const auto module = std::ranges::find_if(patch.modules, [&](const PatchModule& m) { return m.id == v.module; });
    if (module == patch.modules.end()) continue;
    const PatchModule* present = find_module(v.module);
    if (present != nullptr && present->type != module->type) continue;
    module->params[v.param] = v.value;
  }
  for (const HostSlot& v : host_slots_) {
    if (v.serial <= since) continue;
    if (!patch.unknown.is_object()) patch.unknown = Json::object();
    Json& slots = patch.unknown["clap_slots"];
    if (!slots.is_object()) slots = Json::object();
    slots[v.slot] = v.value;
  }
}

void PatchEditor::replace_patch_silently(const Patch& patch, PatchOrigin origin) {
  const bool same_shell = same_value_shell(patch_, patch);
  if (same_shell) {
    if (same_param_values(patch_, patch) && patch_.unknown == patch.unknown) return;
    if (origin == PatchOrigin::Host) remember_host_values(patch);
    patch_ = patch;
    ++edit_;
    return;
  }
  patch_ = patch;
  if (origin == PatchOrigin::Host && !notifying_) {
    ++host_loads_;
    ++other_patches_;
  }
  ++structure_;
  ++layout_;
  ++edit_;
}

void PatchEditor::replace_patch_from_host(const Patch& patch, bool same_patch) {
  const uint64_t before = edit_;
  replace_patch_silently(patch, PatchOrigin::Editing);
  if (edit_ == before) return;
  ++host_loads_;
  if (!same_patch) ++other_patches_;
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
  ++layout_;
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
  ++layout_;
  notify({Edit::Structure, id, {}, 0.0});
  return true;
}

void PatchEditor::move_module(uint32_t id, double x, double y) {
  if (PatchModule* m = module(id)) {
    m->pos = {std::round(x), std::round(y)};
    ++edit_;
    ++layout_;
    notify({Edit::PatchOnly, id, {}, 0.0});
  }
}

bool PatchEditor::move_modules(const std::vector<ModulePlace>& places) {
  bool moved = false;
  for (const ModulePlace& place : places) {
    PatchModule* m = module(place.module);
    const std::array<double, 2> to{place.x, place.y};
    if (m == nullptr || m->pos == to) continue;
    m->pos = to;
    moved = true;
  }
  if (!moved) return false;
  ++edit_;
  ++layout_;
  notify({Edit::PatchOnly, 0, {}, 0.0});
  return true;
}

bool PatchEditor::set_density(uint32_t id, ModuleDensity density) {
  PatchModule* m = module(id);
  if (!m) return false;
  m->density = density;
  m->density_raw.reset();
  ++edit_;
  ++layout_;
  notify({Edit::PatchOnly, id, {}, 0.0});
  return true;
}

bool PatchEditor::set_param(uint32_t id, std::string_view param, double value) {
  PatchModule* m = module(id);
  const ParamInfo* p = param_info(id, param);
  if (!m || !p) return false;
  value = std::clamp(value, double(p->min), double(p->max));
  if (p->unit == Unit::Choice) value = std::round(value);
  m->params[std::string(param)] = value;
  if (patch_.unknown.is_object()) {
    const auto slots_at = patch_.unknown.find("clap_slots");
    if (slots_at != patch_.unknown.end() && slots_at->is_object()) {
      for (const ExposedControl& control : patch_.exposed) {
        if (control.module != id || control.param != param) continue;
        if (control.slot < 0 || control.slot >= kControlSlots) continue;
        (*slots_at)[std::to_string(control.slot)] = double(slot_from_param(*p, float(value)));
      }
    }
  }
  ++edit_;
  ++layout_;
  notify({Edit::Parameter, id, std::string(param), value});
  return true;
}

bool PatchEditor::set_data(uint32_t id, const Json& data) {
  PatchModule* m = module(id);
  if (!m) return false;
  m->data = data;
  ++edit_;
  ++layout_;
  notify({Edit::Data, id, {}, 0.0});
  return true;
}

bool PatchEditor::set_bypass(uint32_t id, bool bypass) {
  PatchModule* m = module(id);
  const ModuleInfo* info = info_of(id);
  if (!m || !info || info->type == nullptr || !pmo::can_bypass(info->type)) {
    message_ = "Module " + std::to_string(id) + " cannot be bypassed";
    return false;
  }
  if (m->bypass.has_value() && *m->bypass == bypass) return true;
  m->bypass = bypass;
  ++structure_;
  ++edit_;
  ++layout_;
  notify({Edit::Structure, id, {}, bypass ? 1.0 : 0.0});
  return true;
}

CableCheck PatchEditor::check_cable(uint32_t from, std::string_view outlet, uint32_t to, std::string_view inlet,
                                    std::string_view param) const {
  CableCheck check;
  const ModuleInfo* fi = info_of(from);
  const ModuleInfo* ti = info_of(to);
  if (!fi || !ti || index_of(fi->outlets, outlet) < 0 || (inlet.empty() == param.empty())) {
    check.reason = "A Cable runs from an Outlet to an Inlet or a Parameter.";
    return check;
  }
  if (!inlet.empty() && index_of(ti->inlets, inlet) < 0) {
    check.reason = "That Module has no such Inlet.";
    return check;
  }
  if (!param.empty()) {
    const ParamInfo* p = param_info(to, param);
    if (!p) {
      check.reason = "That Module has no such Parameter.";
      return check;
    }
    if (p->unit == Unit::Choice) {
      check.reason = "A Choice takes no Cables.";
      return check;
    }
  }
  check.ok = true;
  return check;
}

bool PatchEditor::add_cable(uint32_t from, std::string_view outlet, uint32_t to, std::string_view inlet,
                            std::string_view param) {
  PatchCable c;
  c.from.module = from;
  c.from.outlet = std::string(outlet);
  c.to.module = to;
  c.to.inlet = std::string(inlet);
  c.to.param = std::string(param);
  return replace_cables({}, std::move(c));
}

bool PatchEditor::replace_cables(const std::set<size_t>& gone, PatchCable cable) {
  const CableCheck check =
      check_cable(cable.from.module, cable.from.outlet, cable.to.module, cable.to.inlet, cable.to.param);
  if (!check.ok) {
    message_ = check.reason;
    return false;
  }
  for (auto at = gone.rbegin(); at != gone.rend(); ++at)
    if (*at < patch_.cables.size()) patch_.cables.erase(patch_.cables.begin() + std::ptrdiff_t(*at));
  const uint32_t from = cable.from.module;
  patch_.cables.push_back(std::move(cable));
  ++structure_;
  ++edit_;
  ++layout_;
  notify({Edit::Structure, from, {}, 0.0});
  return true;
}

bool PatchEditor::remove_cable(size_t index) {
  if (index >= patch_.cables.size()) return false;
  patch_.cables.erase(patch_.cables.begin() + std::ptrdiff_t(index));
  ++structure_;
  ++edit_;
  ++layout_;
  notify({Edit::Structure, 0, {}, 0.0});
  return true;
}

bool PatchEditor::set_cable_amount(size_t index, double amount) {
  if (index >= patch_.cables.size() || !std::isfinite(amount)) return false;
  patch_.cables[index].amount = amount;
  ++edit_;
  ++layout_;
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
  ++layout_;
  notify({Edit::Exposed, id, std::string(param), double(slot)});
  return slot;
}

bool PatchEditor::unexpose(uint32_t id, std::string_view param) {
  const bool removed =
      std::erase_if(patch_.exposed, [&](const ExposedControl& e) { return e.module == id && e.param == param; }) > 0;
  if (removed) {
    ++structure_;
    ++edit_;
    ++layout_;
    notify({Edit::Exposed, id, std::string(param), 0.0});
  }
  return removed;
}

bool PatchEditor::set_label(int slot, std::string_view label) {
  for (auto& e : patch_.exposed)
    if (e.slot == slot) {
      e.label = std::string(label);
      ++edit_;
      ++layout_;
      notify({Edit::PatchOnly, e.module, e.param, double(slot)});
      return true;
    }
  return false;
}

const std::string& PatchEditor::saved_json() const {
  if (saved_json_revision_ != edit_) {
    saved_json_ = save_patch(patch_);
    saved_json_revision_ = edit_;
  }
  return saved_json_;
}

std::string PatchEditor::save_with(const PatchMetadata& metadata) const {
  Patch patch = patch_;
  put_metadata(patch, metadata);
  return save_patch(patch);
}

void PatchEditor::set_metadata(const PatchMetadata& metadata) {
  put_metadata(patch_, metadata);
  ++edit_;
  notify({Edit::PatchOnly, 0, {}, 0.0});
}

bool PatchEditor::set_exposed_group(int slot, std::string_view group) {
  for (auto& e : patch_.exposed)
    if (e.slot == slot) {
      e.group = std::string(group);
      ++edit_;
      ++layout_;
      notify({Edit::PatchOnly, e.module, e.param, double(slot)});
      return true;
    }
  return false;
}

bool PatchEditor::set_exposed_widget(int slot, ControlWidget widget) {
  for (auto& e : patch_.exposed)
    if (e.slot == slot) {
      e.widget = widget;
      e.widget_raw.reset();
      ++edit_;
      ++layout_;
      notify({Edit::PatchOnly, e.module, e.param, double(slot)});
      return true;
    }
  return false;
}

bool PatchEditor::set_exposed_curve(int slot, ControlCurve curve) {
  for (auto& e : patch_.exposed)
    if (e.slot == slot) {
      e.curve = curve;
      e.curve_raw.reset();
      ++edit_;
      ++layout_;
      notify({Edit::PatchOnly, e.module, e.param, double(slot)});
      return true;
    }
  return false;
}

bool PatchEditor::set_exposed_visible(int slot, bool visible) {
  for (auto& e : patch_.exposed)
    if (e.slot == slot) {
      e.visible = visible;
      ++edit_;
      ++layout_;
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
      ++layout_;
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

bool PatchEditor::set_safety_limiter(bool on) {
  patch_.settings.safety_limiter = on;
  ++edit_;
  ++layout_;
  notify({Edit::Structure, 0, {}, on ? 1.0 : 0.0});
  return true;
}

}
