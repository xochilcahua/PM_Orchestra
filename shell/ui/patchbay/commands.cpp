// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/commands.h>

#include <patchbay/module_box.h>
#include <patchbay/placement.h>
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

using BoxSizes = std::map<uint32_t, CanvasSize>;

std::vector<ModulePlace> whole_places(const pmo::Patch& patch, const std::set<uint32_t>& only = {}) {
  std::vector<ModulePlace> places = module_places(patch);
  if (!only.empty()) std::erase_if(places, [&](const ModulePlace& place) { return !only.contains(place.module); });
  for (ModulePlace& place : places) {
    place.x = std::round(place.x);
    place.y = std::round(place.y);
  }
  return places;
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
                   double spacing, double start_x, double start_y, const BoxSizes& sizes, double step) {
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
  const auto up = [step](double v) { return std::ceil(v / step) * step; };
  double cur_x = start_x;
  double max_bottom = start_y;
  for (const std::vector<size_t>& col : cols) {
    double cur_y = start_y;
    double col_w = 160.0;
    for (size_t index : col) {
      pmo::PatchModule* m = module_of(work, tier[index]);
      if (m == nullptr) continue;
      const auto found = sizes.find(m->id);
      if (found == sizes.end()) continue;
      const CanvasSize size = found->second;
      col_w = std::max(col_w, double(size.width));
      const double px = js_round(cur_x);
      const double py = js_round(cur_y);
      m->pos = {px, py};
      cur_y += up(double(size.height) + row_gap);
      max_bottom = std::max(max_bottom, py + double(size.height));
    }
    cur_x += up(col_w + col_gap);
  }
  return max_bottom;
}

void arrange_all(pmo::Patch& work, double spacing, const BoxSizes& sizes, bool snap) {
  const double step = snap ? double(kCanvasGridMinor) : 4.0;
  const double origin = snap ? 2.0 * step : 56.0;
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
  const double bottom1 = layout_tier(work, tier1, feedback, spacing, origin, origin, sizes, step);
  if (!second.empty()) {
    const double tier_gap = js_round((28.0 + spacing / 100.0 * 124.0) / 4.0) * 4.0;
    const double y = std::ceil((bottom1 + tier_gap) / step) * step;
    layout_tier(work, second, feedback, spacing, origin, y, sizes, step);
  }
}

void arrange_subset(pmo::Patch& work, const std::vector<uint32_t>& subset, double spacing,
                    const BoxSizes& sizes, const pmo::Registry& registry, bool snap) {
  const double step = snap ? double(kCanvasGridMinor) : 4.0;
  const auto near = [&](double v) { return snap ? js_round(v / step) * step : js_round(v); };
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
  layout_tier(work, ordered, feedback, spacing, near(ox), near(oy), sizes, step);
  move_clear_of_others(work, wanted, registry, float(step));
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

bool PatchCommands::snap_to_grid() const { return bay_ == nullptr || bay_->snap_to_grid(); }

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
  const double px = std::round(x);
  const double py = std::round(y);
  uint32_t id = 0;
  const bool changed = history_.group("ADD " + upper_text(base), [&] {
    id = editor_.add_module(type, px, py);
    if (id == 0 || existing == 0) return;
    pmo::Patch patch = editor_.patch();
    for (pmo::PatchModule& m : patch.modules)
      if (m.id == id) m.label = base + " " + std::to_string(existing + 1);
    editor_.replace_patch_silently(patch, PatchOrigin::Editing);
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

CloneResult PatchCommands::append_clone(const Clip& source, double dx, double dy, bool beside) {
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
    if (beside)
      place_group_free(patch, {result.clones.begin(), result.clones.end()}, editor_.registry(),
                       bay_ != nullptr ? bay_->visible_world() : Rect{},
                       snap_to_grid() ? kCanvasGridMinor : 1.0f);
    editor_.replace_patch_silently(patch, PatchOrigin::Editing);
    if (editor_.on_edit)
      editor_.on_edit(Edit{Edit::Structure, result.clones.front(), {}, 0.0});
  }
  return result;
}

CloneResult PatchCommands::duplicate(const std::vector<uint32_t>& ids, double dx, double dy) {
  const Clip source = extract(ids);
  if (source.modules.empty()) return {};
  CloneResult result;
  const bool changed = history_.group("DUPLICATE", [&] { result = append_clone(source, dx, dy, true); });
  if (!changed || result.clones.empty()) return {};
  if (bay_ != nullptr)
    bay_->set_selected_modules(std::set<uint32_t>(result.clones.begin(), result.clones.end()));
  if (bay_ != nullptr) bay_->reveal_module(result.clones.front());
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
  const bool changed = history_.group("ALT-DRAG CLONE", [&] { result = append_clone(source, 0.0, 0.0, false); });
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
  const bool changed = history_.group("PASTE", [&] { result = append_clone(clipboard_, 32.0, 32.0, true); });
  if (!changed || result.clones.empty()) return {};
  clipboard_ = extract(result.clones);
  if (bay_ != nullptr)
    bay_->set_selected_modules(std::set<uint32_t>(result.clones.begin(), result.clones.end()));
  if (bay_ != nullptr) bay_->reveal_module(result.clones.front());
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

std::map<uint32_t, CanvasSize> PatchCommands::box_sizes() const {
  BoxSizes sizes;
  for (const pmo::PatchModule& m : editor_.patch().modules) sizes[m.id] = module_reserved_size(m, editor_.registry());
  const auto collect = [&](const std::vector<CanvasBox>& boxes) {
    for (const CanvasBox& box : boxes) {
      CanvasSize& size = sizes[box.module];
      size.width = std::max(size.width, box.world.w());
      size.height = std::max(size.height, box.world.h());
    }
  };
  if (bay_ != nullptr)
    collect(bay_->current_boxes());
  else
    collect(layout_canvas_boxes(editor_.patch(), editor_.registry()));
  return sizes;
}

std::vector<ModulePlace> PatchCommands::arranged() const {
  pmo::Patch work = editor_.patch();
  arrange_all(work, layout_spacing_, box_sizes(), snap_to_grid());
  return whole_places(work);
}

bool PatchCommands::auto_arrange_all() {
  if (editor_.patch().modules.empty()) return false;
  const std::vector<ModulePlace> places = arranged();
  history_.group("AUTO-ARRANGE ALL", [&] { editor_.move_modules(places); });
  emit("ARRANGED ALL (SHIFT+A)");
  return true;
}

bool PatchCommands::respace(bool new_step) {
  const std::vector<ModulePlace> places = arranged();
  if (places == module_places(editor_.patch())) return false;
  if (new_step) history_.begin("LAYOUT SPACING");
  return editor_.move_modules(places);
}

bool PatchCommands::auto_arrange(const std::vector<uint32_t>& ids) {
  pmo::Patch work = editor_.patch();
  const std::set<uint32_t> wanted(ids.begin(), ids.end());
  const auto present = std::ranges::count_if(work.modules, [&](const pmo::PatchModule& m) { return wanted.contains(m.id); });
  if (present < 2) return false;
  arrange_subset(work, ids, layout_spacing_, box_sizes(), editor_.registry(), snap_to_grid());
  history_.group("ARRANGE SELECTED", [&] { editor_.move_modules(whole_places(work, wanted)); });
  emit("ARRANGED SELECTED (A)");
  return true;
}

bool PatchCommands::auto_arrange_selected() { return auto_arrange(bay_selection()); }

void PatchCommands::new_patch() {
  if (on_new_patch_) on_new_patch_();
}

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
  suppress_bay_toast_ = true;
  bay_->set_on_load_starter({});
  history_.load(std::string("LOAD STARTER ") + action, [this, kind] {
    bay_->load_starter(kind);
    if (on_starter_loaded_) on_starter_loaded_();
    return true;
  });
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
