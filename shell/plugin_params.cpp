// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_shell.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace pmo::shell::detail {

bool find_patch_module(pmo::Patch& patch, uint32_t id, pmo::PatchModule*& out) {
  for (pmo::PatchModule& m : patch.modules)
    if (m.id == id) {
      out = &m;
      return true;
    }
  return false;
}

const pmo::RegistryEntry* entry_for(const pmo::PatchModule& module) {
  return pmo::Registry::global().find(module.type);
}

namespace {

struct SlotTarget {
  uint32_t module = 0;
  std::string param;
  const pmo::ParamInfo* info = nullptr;
};

std::optional<SlotTarget> slot_target(const pmo::Patch& patch, int slot) {
  for (const pmo::ExposedControl& control : patch.exposed) {
    if (control.slot != slot) continue;
    const pmo::PatchModule* module = nullptr;
    for (const pmo::PatchModule& m : patch.modules)
      if (m.id == control.module) {
        module = &m;
        break;
      }
    if (module == nullptr) continue;
    const pmo::RegistryEntry* entry = entry_for(*module);
    if (entry == nullptr) continue;
    const int p = pmo::index_of(entry->info->params, control.param);
    if (p < 0) continue;
    return SlotTarget{control.module, control.param, &entry->info->params[size_t(p)]};
  }
  return std::nullopt;
}

float slot_value_in_patch(const pmo::Patch& patch, int slot) {
  if (const std::optional<SlotTarget> target = slot_target(patch, slot)) {
    for (const pmo::PatchModule& module : patch.modules)
      if (module.id == target->module) {
        const auto stored = module.params.find(target->param);
        const float value = stored != module.params.end() && std::isfinite(stored->second)
                                ? float(stored->second)
                                : target->info->def;
        return pmo::slot_from_param(*target->info, value);
      }
  }
  if (patch.unknown.is_object()) {
    const auto at = patch.unknown.find("clap_slots");
    if (at != patch.unknown.end() && at->is_object()) {
      const auto item = at->find(std::to_string(slot));
      if (item != at->end() && item->is_number()) {
        const double v = item->get<double>();
        if (std::isfinite(v)) return float(std::clamp(v, 0.0, 1.0));
      }
    }
  }
  return 0.0f;
}

void store_slot_value(pmo::Patch& patch, int slot, float value) {
  if (!patch.unknown.is_object()) patch.unknown = pmo::Json::object();
  pmo::Json& stored = patch.unknown["clap_slots"];
  if (!stored.is_object()) stored = pmo::Json::object();
  stored[std::to_string(slot)] = double(value);
}

void set_from_slot(pmo::PatchModule& module, const SlotTarget& target, float slot) {
  const auto stored = module.params.find(target.param);
  const double present = stored != module.params.end() && std::isfinite(stored->second) ? stored->second
                                                                                        : double(target.info->def);
  module.params[target.param] = pmo::stored_or_from_slot(*target.info, present, slot);
}

void apply_slot_value(pmo::Patch& patch, int slot, float value) {
  store_slot_value(patch, slot, value);
  const std::optional<SlotTarget> target = slot_target(patch, slot);
  if (!target) return;
  pmo::PatchModule* module = nullptr;
  if (!find_patch_module(patch, target->module, module)) return;
  set_from_slot(*module, *target, value);
}

bool replace_slot(std::atomic<uint64_t>& slot, uint64_t& old, float value) {
  return slot.compare_exchange_strong(old, pmo::SlotState::pack(value, false, pmo::SlotState::count(old)),
                                      std::memory_order_acq_rel, std::memory_order_acquire);
}

float accept_host_value(std::atomic<uint64_t>& slot, uint64_t old) {
  while (!replace_slot(slot, old, pmo::SlotState::value(old))) {
  }
  return pmo::SlotState::value(old);
}

std::optional<float> take_host_value(std::atomic<uint64_t>& slot) {
  const uint64_t old = slot.load(std::memory_order_acquire);
  if (!pmo::SlotState::dirty(old)) return std::nullopt;
  return accept_host_value(slot, old);
}

bool main_set_slot(pmo::Patch& patch, std::atomic<uint64_t>& slot, int index, float value, bool host_wins) {
  uint64_t old = slot.load(std::memory_order_acquire);
  const bool keep_host = host_wins && pmo::SlotState::dirty(old);
  if (!keep_host && replace_slot(slot, old, value)) return pmo::SlotState::value(old) != value;
  apply_slot_value(patch, index, accept_host_value(slot, old));
  return false;
}

bool update_slots_from_patch(Shell* s, pmo::Patch& patch, bool host_wins = false) {
  bool changed = false;
  for (uint32_t i = 0; i < kNumSlots; ++i)
    changed = main_set_slot(patch, s->slots[i], int(i), slot_value_in_patch(patch, int(i)), host_wins) || changed;
  return changed;
}

}

pmo::SlotCounts slot_counts(const Shell* s) {
  pmo::SlotCounts counts;
  for (uint32_t i = 0; i < kNumSlots; ++i)
    counts[i] = pmo::SlotState::count(s->slots[i].load(std::memory_order_acquire));
  return counts;
}

PatchSnapshot patch_with_automation(const Shell* s) {
  PatchSnapshot snapshot{s->patch, {}};
  for (uint32_t i = 0; i < kNumSlots; ++i) {
    const uint64_t state = s->slots[i].load(std::memory_order_acquire);
    snapshot.counts[i] = pmo::SlotState::count(state);
    if (pmo::SlotState::dirty(state)) apply_slot_value(snapshot.patch, int(i), pmo::SlotState::value(state));
  }
  return snapshot;
}

bool sync_patch_from_slots(Shell* s) {
  bool any = false;
  for (uint32_t i = 0; i < kNumSlots; ++i)
    if (const std::optional<float> value = take_host_value(s->slots[i])) {
      apply_slot_value(s->patch, int(i), *value);
      any = true;
    }
  return any;
}

namespace {

bool post_live(Shell* s, const LiveParam& edit) {
  return edit.slot ? s->engine->post_slot(edit.index, edit.state)
                   : s->engine->post_param(edit.module, edit.index, edit.value);
}

}

bool flush_waiting_params(Shell* s) {
  size_t sent = 0;
  while (sent < s->waiting_params.size() && post_live(s, s->waiting_params[sent])) ++sent;
  s->waiting_params.erase(s->waiting_params.begin(), s->waiting_params.begin() + std::ptrdiff_t(sent));
  if (s->waiting_params.empty()) return true;
  s->main_wanted.store(true, std::memory_order_release);
  return false;
}

namespace {

void push_live(Shell* s, const LiveParam& edit) {
  if (flush_waiting_params(s) && post_live(s, edit)) return;
  std::erase_if(s->waiting_params, [&](const LiveParam& old) {
    return old.slot == edit.slot && old.module == edit.module && old.index == edit.index;
  });
  s->waiting_params.push_back(edit);
  s->main_wanted.store(true, std::memory_order_release);
}

void push_live_param(Shell* s, uint32_t module, int index, float value) {
  push_live(s, {module, index, value, false});
}

void push_live_slot(Shell* s, int slot) {
  push_live(s, {0, slot, 0.0f, true, s->slots[size_t(slot)].load(std::memory_order_acquire)});
}

struct CarriedSlot {
  int slot = 0;
  float slot_value = 0.0f;
  std::optional<SlotTarget> target;
};

std::vector<CarriedSlot> take_dirty_slots(Shell* s, const pmo::Patch& patch) {
  std::vector<CarriedSlot> carried;
  for (uint32_t i = 0; i < kNumSlots; ++i)
    if (const std::optional<float> value = take_host_value(s->slots[i]))
      carried.push_back({int(i), *value, slot_target(patch, int(i))});
  return carried;
}

void carry_slots(pmo::Patch& patch, const std::vector<CarriedSlot>& carried,
                 const pmo::ui::Edit& edit) {
  for (const CarriedSlot& c : carried) {
    if (c.target && edit.kind == pmo::ui::Edit::Parameter && edit.module == c.target->module &&
        edit.param == c.target->param)
      continue;
    store_slot_value(patch, c.slot, c.slot_value);
    pmo::PatchModule* module = nullptr;
    if (c.target && find_patch_module(patch, c.target->module, module))
      set_from_slot(*module, *c.target, c.slot_value);
  }
}

bool same_slot_binding(const pmo::Patch& a, const pmo::Patch& b, int slot) {
  const std::optional<SlotTarget> ta = slot_target(a, slot);
  const std::optional<SlotTarget> tb = slot_target(b, slot);
  return ta && tb && ta->module == tb->module && ta->param == tb->param;
}

}

bool commit_slots_impl(Shell* s, const pmo::Patch& previous, pmo::Patch& target,
                       const pmo::SlotCounts& counts, bool keep_unchanged) {
  bool changed = false;
  for (uint32_t i = 0; i < kNumSlots; ++i) {
    const bool keeps_host = same_slot_binding(previous, target, int(i));
    const float value = slot_value_in_patch(target, int(i));
    const bool unchanged = keep_unchanged && keeps_host && slot_value_in_patch(previous, int(i)) == value;
    uint64_t old = s->slots[i].load(std::memory_order_acquire);
    const auto host_wins = [&] {
      return keeps_host && (unchanged || pmo::SlotState::count(old) != counts[i]);
    };
    while (!host_wins() && !replace_slot(s->slots[i], old, value)) {
    }
    if (pmo::SlotState::value(old) == value) continue;
    if (host_wins())
      apply_slot_value(target, int(i), pmo::SlotState::value(old));
    else
      changed = true;
  }
  return changed;
}

void carry_unchanged_slots(Shell* s, const pmo::Patch& previous, pmo::Patch& restored,
                           const pmo::SlotCounts& counts) {
  for (uint32_t i = 0; i < kNumSlots; ++i) {
    if (!same_slot_binding(previous, restored, int(i))) continue;
    if (slot_value_in_patch(previous, int(i)) != slot_value_in_patch(restored, int(i))) continue;
    const uint64_t state = s->slots[i].load(std::memory_order_acquire);
    if (pmo::SlotState::dirty(state) || pmo::SlotState::count(state) != counts[i])
      apply_slot_value(restored, int(i), pmo::SlotState::value(state));
  }
}

void commit_loaded_slots(Shell* s, const pmo::Patch& previous, pmo::Patch& loaded,
                         const pmo::SlotCounts& counts) {
  commit_slots_impl(s, previous, loaded, counts, false);
}

bool post_live_schedule(Shell* s, std::unique_ptr<pmo::CompiledSchedule> schedule, bool restored,
                        const pmo::SlotCounts& counts) {
  if (restored) s->waiting_params.clear();
  const bool posted =
      flush_waiting_params(s) && s->engine->post_schedule(std::move(schedule), restored, counts);
  s->live_dirty = !posted;
  s->live_reset_pending = !posted && (s->live_reset_pending || restored);
  if (!posted) s->main_wanted.store(true, std::memory_order_release);
  return posted;
}

void Shell::apply_editor_edit(const pmo::ui::Edit& edit) {
  unannounced_edit = true;
  session_started = true;
  if (edit.kind == pmo::ui::Edit::Loaded || edit.restored) identity.remember(current_file(this));
  struct AnnounceGuard {
    Shell* shell;
    ~AnnounceGuard() {
      if (!shell->gui) announce_edit(shell);
    }
  } announce{this};
  const bool loaded = edit.kind == pmo::ui::Edit::Loaded;
  const bool restored = edit.restored || loaded;
  if (loaded) unannounced_params = true;
  const pmo::Patch previous = patch;
  const pmo::SlotCounts counts = slot_counts(this);
  std::vector<CarriedSlot> carried;
  const bool carry = !loaded && (!restored || edit.kind == pmo::ui::Edit::Parameter ||
                                 edit.kind == pmo::ui::Edit::PatchOnly);
  if (carry) carried = take_dirty_slots(this, patch);
  patch = editor.patch();
  if (carry) {
    carry_slots(patch, carried, edit);
    editor.replace_patch_silently(patch);
  }
  if (edit.kind == pmo::ui::Edit::Parameter) {
    const pmo::PatchModule* module = editor.find_module(edit.module);
    const pmo::ModuleInfo* info = editor.info_of(edit.module);
    if (module != nullptr && info != nullptr) {
      const int p = pmo::index_of(info->params, edit.param);
      if (p >= 0) {
        if (engine && active.load(std::memory_order_acquire))
          push_live_param(this, edit.module, p, float(edit.value));
        for (const pmo::ExposedControl& control : patch.exposed) {
          if (control.module != edit.module || control.param != edit.param) continue;
          if (control.slot < 0 || control.slot >= int(kNumSlots)) continue;
          const pmo::ParamInfo& param = info->params[size_t(p)];
          if (main_set_slot(patch, slots[size_t(control.slot)], control.slot,
                            pmo::slot_from_param(param, float(edit.value)), !edit.restored))
            unannounced_params = true;
          if (engine && active.load(std::memory_order_acquire)) push_live_slot(this, control.slot);
        }
        editor.replace_patch_silently(patch);
      }
    }
    return;
  }
  if (edit.kind == pmo::ui::Edit::PatchOnly) return;
  if (!restored) {
    if (update_slots_from_patch(this, patch, true)) unannounced_params = true;
    editor.replace_patch_silently(patch);
  }
  if (patch.settings.polyphony != previous.settings.polyphony) announce_voice_info(this);
  const auto commit_slots = [&] { return commit_slots_impl(this, previous, patch, counts, !loaded); };
  const bool is_active = active.load(std::memory_order_acquire) && engine != nullptr;
  if (!is_active) {
    if (restored) {
      if (commit_slots()) unannounced_params = true;
      editor.replace_patch_silently(patch);
    }
    return;
  }
  if (!matches_active_shape(this, patch.settings)) {
    if (restored) {
      if (commit_slots()) unannounced_params = true;
      editor.replace_patch_silently(patch);
    }
    pending_restart = true;
    request_restart(this);
    return;
  }
  PatchSnapshot snapshot = restored ? PatchSnapshot{patch, counts} : patch_with_automation(this);
  if (restored && !loaded) carry_unchanged_slots(this, previous, snapshot.patch, counts);
  pmo::NodeCache next_cache = node_cache;
  pmo::CompileResult compiled =
      pmo::compile(snapshot.patch, pmo::Registry::global(), sample_rate, &next_cache);
  const bool reset = restored || live_reset_pending;
  if (restored) {
    if (commit_slots()) unannounced_params = true;
    editor.replace_patch_silently(patch);
  }
  if (compiled.schedule != nullptr &&
      post_live_schedule(this, std::move(compiled.schedule), reset, snapshot.counts)) {
    node_cache = std::move(next_cache);
  } else {
    live_dirty = true;
    live_reset_pending = reset;
    if (host != nullptr && host->request_callback != nullptr) host->request_callback(host);
  }
}

namespace {

uint32_t pr_count(const clap_plugin_t*) { return kNumSlots; }
bool pr_get_info(const clap_plugin_t*, uint32_t i, clap_param_info_t* info) {
  if (i >= kNumSlots) return false;
  std::memset(info, 0, sizeof(*info));
  info->id = kSlotIdBase + i;
  info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE |
                CLAP_PARAM_IS_MODULATABLE_PER_NOTE_ID | CLAP_PARAM_IS_MODULATABLE_PER_KEY |
                CLAP_PARAM_IS_MODULATABLE_PER_CHANNEL;
  info->cookie = nullptr;
  std::snprintf(info->name, sizeof(info->name), "Slot %u", i + 1);
  info->module[0] = '\0';
  info->min_value = 0.0;
  info->max_value = 1.0;
  info->default_value = 0.0;
  return true;
}
bool pr_get_value(const clap_plugin_t* p, clap_id id, double* v) {
  uint32_t i;
  if (!slot_index(id, i)) return false;
  *v = double(pmo::SlotState::value(self(p)->slots[i].load(std::memory_order_relaxed)));
  return true;
}
bool pr_value_to_text(const clap_plugin_t*, clap_id id, double v, char* out, uint32_t n) {
  uint32_t i;
  if (!slot_index(id, i)) return false;
  std::snprintf(out, n, "%.3f", v);
  return true;
}
bool pr_text_to_value(const clap_plugin_t*, clap_id id, const char* text, double* v) {
  uint32_t i;
  if (!slot_index(id, i)) return false;
  double d;
  if (std::sscanf(text, "%lf", &d) != 1 || !std::isfinite(d)) return false;
  *v = std::clamp(d, 0.0, 1.0);
  return true;
}

void flush_engine(Shell* s, pmo::Event* events, size_t count) {
  if (!s->engine) return;
  const float* in[2] = {nullptr, nullptr};
  float* out[2] = {nullptr, nullptr};
  pmo::Transport transport{};
  s->callback_offset = 0;
  s->callback_frames = 0;
  s->engine->process(in, out, 0, transport, std::span<const pmo::Event>(events, count));
  request_main_if_pending(s);
}

void pr_flush(const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out) {
  Shell* s = self(p);
  if (in == nullptr) return;
  const uint32_t n = in->size(in);
  s->out_events = out;
  for (uint32_t i = 0; i < n; ++i) {
    const clap_event_header_t* h = in->get(in, i);
    pmo::Event mapped[128];
    const size_t count = map_event(s, h, mapped, 128);
    if (count > 0) flush_engine(s, mapped, count);
  }
  s->out_events = nullptr;
}

}

const clap_plugin_params_t kParams = {pr_count,         pr_get_info,     pr_get_value,
                                      pr_value_to_text, pr_text_to_value, pr_flush};

}
