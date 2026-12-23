// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/commands.h>

#include <patchbay/module_box.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace pmo::ui {

namespace {

std::string upper_text(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string module_base_label(const pmo::ModuleInfo& info) {
  return info.label != nullptr ? std::string(info.label) : std::string(info.type);
}

int count_type(const pmo::Patch& patch, std::string_view type) {
  int n = 0;
  for (const pmo::PatchModule& m : patch.modules)
    if (m.type == type) ++n;
  return n;
}

uint32_t next_module_id(const pmo::Patch& patch) {
  uint32_t id = 0;
  for (const pmo::PatchModule& m : patch.modules) id = std::max(id, m.id);
  return id + 1;
}

double js_round(double value) { return std::floor(value + 0.5); }

std::vector<bool> feedback_flags(const pmo::Patch& patch) {
  std::map<uint32_t, std::vector<uint32_t>> adj;
  for (const pmo::PatchModule& m : patch.modules) adj[m.id];
  auto has_path = [&](uint32_t start, uint32_t target) {
    std::set<uint32_t> visited;
    std::vector<uint32_t> stack{start};
    while (!stack.empty()) {
      const uint32_t cur = stack.back();
      stack.pop_back();
      if (cur == target) return true;
      if (!visited.insert(cur).second) continue;
      const auto it = adj.find(cur);
      if (it == adj.end()) continue;
      for (uint32_t next : it->second) stack.push_back(next);
    }
    return false;
  };
  std::vector<bool> flags(patch.cables.size(), false);
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    const pmo::PatchCable& c = patch.cables[i];
    if (has_path(c.to.module, c.from.module)) {
      flags[i] = true;
    } else {
      adj[c.from.module].push_back(c.to.module);
    }
  }
  return flags;
}

pmo::PatchModule* module_of(pmo::Patch& patch, uint32_t id) {
  for (pmo::PatchModule& m : patch.modules)
    if (m.id == id) return &m;
  return nullptr;
}

double layout_tier(pmo::Patch& work, const std::vector<uint32_t>& tier, const std::vector<bool>& feedback,
                   double spacing, double start_x, double start_y, const pmo::Registry& registry) {
  if (tier.empty()) return start_y;
  std::map<uint32_t, size_t> index_of;
  for (size_t i = 0; i < tier.size(); ++i) index_of[tier[i]] = i;
  std::vector<int> layer(tier.size(), 0);
  for (size_t iter = 0; iter < tier.size(); ++iter) {
    bool changed = false;
    for (size_t i = 0; i < work.cables.size(); ++i) {
      if (feedback[i]) continue;
      const pmo::PatchCable& c = work.cables[i];
      const auto from = index_of.find(c.from.module);
      const auto to = index_of.find(c.to.module);
      if (from == index_of.end() || to == index_of.end()) continue;
      if (layer[to->second] < layer[from->second] + 1) {
        layer[to->second] = layer[from->second] + 1;
        changed = true;
      }
    }
    if (!changed) break;
  }
  int max_layer = 0;
  for (int l : layer) max_layer = std::max(max_layer, l);
  std::vector<std::vector<size_t>> cols(size_t(max_layer + 1));
  for (size_t i = 0; i < tier.size(); ++i) cols[size_t(layer[i])].push_back(i);
  const double col_gap = js_round((28.0 + spacing / 100.0 * 168.0) / 4.0) * 4.0;
  const double row_gap = js_round((16.0 + spacing / 100.0 * 72.0) / 4.0) * 4.0;
  double cur_x = start_x;
  double max_bottom = start_y;
  for (const std::vector<size_t>& col : cols) {
    double cur_y = start_y;
    double col_w = 160.0;
    for (size_t index : col) {
      pmo::PatchModule* m = module_of(work, tier[index]);
      if (m == nullptr) continue;
      const pmo::RegistryEntry* entry = registry.find(m->type);
      if (entry == nullptr || entry->info == nullptr) continue;
      const CanvasSize size =
          module_box_size(*m, *entry->info, m->density.value_or(pmo::ModuleDensity::Expanded));
      col_w = std::max(col_w, double(size.width));
      const double px = js_round(cur_x);
      const double py = js_round(cur_y);
      m->pos = {px, py};
      cur_y += std::ceil((double(size.height) + row_gap) / 4.0) * 4.0;
      max_bottom = std::max(max_bottom, py + double(size.height));
    }
    cur_x += std::ceil((col_w + col_gap) / 4.0) * 4.0;
  }
  return max_bottom;
}

void arrange_all(pmo::Patch& work, double spacing, const pmo::Registry& registry) {
  const std::vector<bool> feedback = feedback_flags(work);
  std::set<uint32_t> tier2;
  uint32_t vmix = 0;
  for (const pmo::PatchModule& m : work.modules)
    if (m.type == "voice_mix") {
      vmix = m.id;
      break;
    }
  if (vmix != 0) {
    std::vector<uint32_t> queue{vmix};
    tier2.insert(vmix);
    while (!queue.empty()) {
      const uint32_t cur = queue.front();
      queue.erase(queue.begin());
      for (size_t i = 0; i < work.cables.size(); ++i) {
        if (feedback[i]) continue;
        const pmo::PatchCable& c = work.cables[i];
        if (c.from.module == cur && !tier2.contains(c.to.module)) {
          tier2.insert(c.to.module);
          queue.push_back(c.to.module);
        }
      }
    }
    for (const pmo::PatchModule& m : work.modules)
      if (m.type == "audio_out") tier2.insert(m.id);
  }
  std::vector<uint32_t> tier1;
  std::vector<uint32_t> second;
  for (const pmo::PatchModule& m : work.modules) {
    if (tier2.contains(m.id)) second.push_back(m.id);
    else tier1.push_back(m.id);
  }
  const double bottom1 = layout_tier(work, tier1, feedback, spacing, 56.0, 56.0, registry);
  if (!second.empty()) {
    const double tier_gap = js_round((28.0 + spacing / 100.0 * 124.0) / 4.0) * 4.0;
    const double y = std::ceil((bottom1 + tier_gap) / 4.0) * 4.0;
    layout_tier(work, second, feedback, spacing, 56.0, y, registry);
  }
}

void arrange_subset(pmo::Patch& work, const std::vector<uint32_t>& subset, double spacing,
                    const pmo::Registry& registry) {
  std::vector<uint32_t> ordered;
  std::set<uint32_t> wanted(subset.begin(), subset.end());
  double ox = 1.0e30;
  double oy = 1.0e30;
  for (const pmo::PatchModule& m : work.modules)
    if (wanted.contains(m.id)) {
      ordered.push_back(m.id);
      ox = std::min(ox, m.pos[0]);
      oy = std::min(oy, m.pos[1]);
    }
  if (ordered.size() < 2) return;
  const std::vector<bool> feedback = feedback_flags(work);
  layout_tier(work, ordered, feedback, spacing, js_round(ox), js_round(oy), registry);
}

}

PatchCommands::PatchCommands(PatchEditor& editor, PatchHistory& history, PatchBay* bay)
    : editor_(editor), history_(history) {
  if (bay != nullptr) set_bay(bay);
}

void PatchCommands::set_bay(PatchBay* bay) {
  bay_ = bay;
  if (bay_ == nullptr) return;
  bay_->set_on_load_starter([this](StarterPatch kind) { load_starter(kind); });
  bay_->set_on_toast([this](std::string_view text) {
    if (suppress_bay_toast_) return;
    message_ = upper_text(text);
    if (on_toast_) on_toast_(message_);
  });
}

void PatchCommands::set_on_toast(std::function<void(std::string_view)> handler) {
  on_toast_ = std::move(handler);
}

void PatchCommands::emit(std::string text) {
  message_ = upper_text(text);
  if (on_toast_) on_toast_(message_);
}

std::vector<uint32_t> PatchCommands::bay_selection() const {
  if (bay_ == nullptr) return {};
  const std::set<uint32_t>& selected = bay_->selected_modules();
  return {selected.begin(), selected.end()};
}

uint32_t PatchCommands::add_module(std::string_view type, double x, double y) {
  const pmo::RegistryEntry* entry = editor_.registry().find(type);
  if (entry == nullptr || entry->info == nullptr) return 0;
  const pmo::ModuleInfo& info = *entry->info;
  const std::string base = module_base_label(info);
  const int existing = count_type(editor_.patch(), type);
  const double px = std::max(24.0, std::round(x));
  const double py = std::max(24.0, std::round(y));
  uint32_t id = 0;
  const bool changed = history_.group("ADD " + upper_text(base), [&] {
    id = editor_.add_module(type, px, py);
    if (id == 0 || existing == 0) return;
    pmo::Patch patch = editor_.patch();
    for (pmo::PatchModule& m : patch.modules)
      if (m.id == id) m.label = base + " " + std::to_string(existing + 1);
    editor_.replace_patch_silently(patch);
    if (editor_.on_edit) editor_.on_edit(Edit{Edit::PatchOnly, id, {}, 0.0});
  });
  if (!changed || id == 0) return 0;
  if (bay_ != nullptr) bay_->set_selected_modules({id});
  std::string shown = base;
  if (const pmo::PatchModule* added = editor_.find_module(id); added != nullptr && added->label)
    shown = *added->label;
  emit("ADDED " + shown);
  return id;
}

PatchCommands::Clip PatchCommands::extract(const std::vector<uint32_t>& ids) const {
  Clip clip;
  const std::set<uint32_t> wanted(ids.begin(), ids.end());
  const pmo::Patch& patch = editor_.patch();
  for (const pmo::PatchModule& m : patch.modules)
    if (wanted.contains(m.id)) clip.modules.push_back(m);
  if (clip.modules.empty()) return clip;
  std::set<uint32_t> copied;
  for (const pmo::PatchModule& m : clip.modules) copied.insert(m.id);
  for (const pmo::PatchCable& c : patch.cables)
    if (copied.contains(c.from.module) && copied.contains(c.to.module)) clip.cables.push_back(c);
  return clip;
}

CloneResult PatchCommands::append_clone(const Clip& source, double dx, double dy) {
  CloneResult result;
  if (source.modules.empty()) return result;
  pmo::Patch patch = editor_.patch();
  std::map<uint32_t, uint32_t> remap;
  uint32_t next_id = next_module_id(patch);
  for (const pmo::PatchModule& tmpl : source.modules) {
    const pmo::RegistryEntry* entry = editor_.registry().find(tmpl.type);
    if (entry == nullptr || entry->info == nullptr) continue;
    const std::string base = module_base_label(*entry->info);
    const int existing = count_type(patch, tmpl.type);
    pmo::PatchModule clone = tmpl;
    clone.id = next_id++;
    clone.label = base + " " + std::to_string(existing + 1);
    clone.pos = {tmpl.pos[0] + dx, tmpl.pos[1] + dy};
    remap[tmpl.id] = clone.id;
    result.clones.push_back(clone.id);
    result.originals.push_back(tmpl.id);
    patch.modules.push_back(std::move(clone));
  }
  for (const pmo::PatchCable& tmpl : source.cables) {
    const auto from = remap.find(tmpl.from.module);
    const auto to = remap.find(tmpl.to.module);
    if (from == remap.end() || to == remap.end()) continue;
    pmo::PatchCable clone = tmpl;
    clone.from.module = from->second;
    clone.to.module = to->second;
    patch.cables.push_back(std::move(clone));
  }
  if (!result.clones.empty()) {
    editor_.replace_patch_silently(patch);
    if (editor_.on_edit)
      editor_.on_edit(Edit{Edit::Structure, result.clones.front(), {}, 0.0});
  }
  return result;
}

CloneResult PatchCommands::duplicate(const std::vector<uint32_t>& ids, double dx, double dy) {
  const Clip source = extract(ids);
  if (source.modules.empty()) return {};
  CloneResult result;
  const bool changed = history_.group("DUPLICATE", [&] { result = append_clone(source, dx, dy); });
  if (!changed || result.clones.empty()) return {};
  if (bay_ != nullptr)
    bay_->set_selected_modules(std::set<uint32_t>(result.clones.begin(), result.clones.end()));
  std::string message = "DUPLICATED ";
  if (result.clones.size() == 1) {
    const pmo::PatchModule* m = editor_.find_module(result.clones.front());
    if (m != nullptr && m->label) message += *m->label;
    else if (m != nullptr) message += m->type;
  } else {
    message += std::to_string(result.clones.size()) + " MODULES";
  }
  emit(message);
  return result;
}

CloneResult PatchCommands::duplicate_selected() { return duplicate(bay_selection()); }

CloneResult PatchCommands::alt_clone(const std::vector<uint32_t>& ids) {
  const Clip source = extract(ids);
  if (source.modules.empty()) return {};
  CloneResult result;
  const bool changed = history_.group("ALT-DRAG CLONE", [&] { result = append_clone(source, 0.0, 0.0); });
  if (!changed || result.clones.empty()) return {};
  if (bay_ != nullptr)
    bay_->set_selected_modules(std::set<uint32_t>(result.clones.begin(), result.clones.end()));
  return result;
}

CloneResult PatchCommands::alt_clone_selected() { return alt_clone(bay_selection()); }

bool PatchCommands::copy(const std::vector<uint32_t>& ids) {
  Clip clip = extract(ids);
  if (clip.modules.empty()) return false;
  const size_t count = clip.modules.size();
  clipboard_ = std::move(clip);
  emit("COPIED " + std::to_string(count) + " MODULE(S)");
  return true;
}

bool PatchCommands::copy_selected() { return copy(bay_selection()); }

CloneResult PatchCommands::paste() {
  if (clipboard_.modules.empty()) return {};
  CloneResult result;
  const bool changed = history_.group("PASTE", [&] { result = append_clone(clipboard_, 32.0, 32.0); });
  if (!changed || result.clones.empty()) return {};
  clipboard_ = extract(result.clones);
  if (bay_ != nullptr)
    bay_->set_selected_modules(std::set<uint32_t>(result.clones.begin(), result.clones.end()));
  emit("PASTED " + std::to_string(result.clones.size()) + " MODULE(S)");
  return result;
}

bool PatchCommands::delete_modules(const std::vector<uint32_t>& ids) {
  const std::set<uint32_t> wanted(ids.begin(), ids.end());
  std::vector<uint32_t> targets;
  for (const pmo::PatchModule& m : editor_.patch().modules)
    if (wanted.contains(m.id)) targets.push_back(m.id);
  if (targets.empty()) return false;
  const size_t count = targets.size();
  const bool changed = history_.group("DELETE " + std::to_string(count) + " MODULE(S)", [&] {
    for (uint32_t id : targets) editor_.delete_module(id);
  });
  if (!changed) return false;
  if (bay_ != nullptr) {
    std::set<uint32_t> remaining = bay_->selected_modules();
    for (uint32_t id : targets) remaining.erase(id);
    bay_->set_selected_modules(remaining);
  }
  emit(count == 1 ? "DELETED MODULE" : "DELETED " + std::to_string(count) + " MODULES");
  return true;
}

bool PatchCommands::delete_selected() { return delete_modules(bay_selection()); }

bool PatchCommands::auto_arrange_all(double spacing) {
  const pmo::Patch original = editor_.patch();
  if (original.modules.empty()) return false;
  pmo::Patch work = original;
  arrange_all(work, spacing, editor_.registry());
  history_.group("AUTO-ARRANGE ALL", [&] {
    for (const pmo::PatchModule& m : work.modules) {
      const pmo::PatchModule* before = editor_.find_module(m.id);
      if (before != nullptr && (before->pos[0] != m.pos[0] || before->pos[1] != m.pos[1]))
        editor_.move_module(m.id, m.pos[0], m.pos[1]);
    }
  });
  emit("ARRANGED ALL (SHIFT+A)");
  return true;
}

bool PatchCommands::auto_arrange(const std::vector<uint32_t>& ids, double spacing) {
  const pmo::Patch original = editor_.patch();
  const std::set<uint32_t> wanted(ids.begin(), ids.end());
  size_t present = 0;
  for (const pmo::PatchModule& m : original.modules)
    if (wanted.contains(m.id)) ++present;
  if (present < 2) return false;
  pmo::Patch work = original;
  arrange_subset(work, ids, spacing, editor_.registry());
  history_.group("ARRANGE SELECTED", [&] {
    for (const pmo::PatchModule& m : work.modules) {
      if (!wanted.contains(m.id)) continue;
      const pmo::PatchModule* before = editor_.find_module(m.id);
      if (before != nullptr && (before->pos[0] != m.pos[0] || before->pos[1] != m.pos[1]))
        editor_.move_module(m.id, m.pos[0], m.pos[1]);
    }
  });
  emit("ARRANGED SELECTED (A)");
  return true;
}

bool PatchCommands::auto_arrange_selected(double spacing) { return auto_arrange(bay_selection(), spacing); }

bool PatchCommands::grab_selected(CanvasPoint screen) {
  if (bay_ == nullptr || bay_->selected_modules().empty()) return false;
  history_.record("GRAB MOVE");
  bay_->start_grab_selected(screen);
  return true;
}

void PatchCommands::load_starter(StarterPatch kind) {
  if (bay_ == nullptr) return;
  const char* action = kind == StarterPatch::Synthesizer   ? "SYNTH"
                       : kind == StarterPatch::AudioEffect ? "EFFECT"
                                                           : "MIDI";
  history_.record(std::string("LOAD STARTER ") + action);
  suppress_bay_toast_ = true;
  bay_->set_on_load_starter({});
  bay_->load_starter(kind);
  bay_->set_on_load_starter([this](StarterPatch next) { load_starter(next); });
  suppress_bay_toast_ = false;
  const std::string name = editor_.patch().name.value_or("PATCH");
  emit("LOADED " + upper_text(name));
}

bool PatchCommands::undo() {
  if (!history_.undo()) return false;
  emit("UNDO: " + std::string(history_.last_label()));
  return true;
}

bool PatchCommands::redo() {
  if (!history_.redo()) return false;
  emit("REDO: " + std::string(history_.last_label()));
  return true;
}

}
