// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/history.h>

#include <utility>

namespace pmo::ui {

namespace {

bool same_settings(const pmo::PatchSettings& a, const pmo::PatchSettings& b) {
  return a.polyphony == b.polyphony && a.mono == b.mono && a.legato == b.legato &&
         a.glide_time == b.glide_time && a.note_priority == b.note_priority && a.rate_class == b.rate_class &&
         a.block_size == b.block_size && a.seed == b.seed && a.safety_limiter == b.safety_limiter &&
         a.unknown == b.unknown;
}

bool same_metadata(const pmo::Patch& a, const pmo::Patch& b) {
  return a.name == b.name && a.author == b.author && a.tags == b.tags && a.notes == b.notes && a.unknown == b.unknown;
}

bool same_exposed(const pmo::Patch& a, const pmo::Patch& b) {
  if (a.exposed.size() != b.exposed.size()) return false;
  for (size_t i = 0; i < a.exposed.size(); ++i) {
    const pmo::ExposedControl& x = a.exposed[i];
    const pmo::ExposedControl& y = b.exposed[i];
    if (x.module != y.module || x.param != y.param || x.label != y.label || x.slot != y.slot ||
        x.group != y.group || x.widget != y.widget || x.widget_raw != y.widget_raw || x.curve != y.curve ||
        x.curve_raw != y.curve_raw || x.visible != y.visible || x.unknown != y.unknown)
      return false;
  }
  return true;
}

bool same_module_static(const pmo::PatchModule& a, const pmo::PatchModule& b) {
  return a.id == b.id && a.type == b.type && a.label == b.label && a.bypass == b.bypass &&
         a.density_raw == b.density_raw && a.unknown_params == b.unknown_params && a.unknown == b.unknown;
}

bool same_cable_target(const pmo::PatchCable& a, const pmo::PatchCable& b) {
  return a.from.module == b.from.module && a.from.outlet == b.from.outlet && a.from.unknown == b.from.unknown &&
         a.to.module == b.to.module && a.to.inlet == b.to.inlet && a.to.param == b.to.param &&
         a.to.unknown == b.to.unknown && a.unknown == b.unknown;
}

bool same_cable(const pmo::PatchCable& a, const pmo::PatchCable& b) {
  return same_cable_target(a, b) && a.amount == b.amount;
}

bool same_cables(const pmo::Patch& a, const pmo::Patch& b) {
  if (a.cables.size() != b.cables.size()) return false;
  for (size_t i = 0; i < a.cables.size(); ++i)
    if (!same_cable(a.cables[i], b.cables[i])) return false;
  return true;
}

bool same_engine_modules(const pmo::Patch& a, const pmo::Patch& b) {
  if (a.modules.size() != b.modules.size()) return false;
  for (size_t i = 0; i < a.modules.size(); ++i) {
    const pmo::PatchModule& x = a.modules[i];
    const pmo::PatchModule& y = b.modules[i];
    if (x.id != y.id || x.type != y.type || x.bypass != y.bypass || x.params != y.params || x.data != y.data ||
        x.unknown_params != y.unknown_params || x.unknown != y.unknown)
      return false;
  }
  return true;
}

bool lightweight_eligible(const pmo::Patch& current, const pmo::Patch& target) {
  if (!same_settings(current.settings, target.settings)) return false;
  if (!same_metadata(current, target)) return false;
  if (!same_exposed(current, target)) return false;
  if (current.modules.size() != target.modules.size()) return false;
  if (current.cables.size() != target.cables.size()) return false;
  for (size_t i = 0; i < current.cables.size(); ++i) {
    if (!same_cable_target(current.cables[i], target.cables[i])) return false;
    if (current.cables[i].amount != target.cables[i].amount && target.cables[i].to.param.empty()) return false;
  }
  for (size_t i = 0; i < current.modules.size(); ++i) {
    const pmo::PatchModule& x = current.modules[i];
    const pmo::PatchModule& y = target.modules[i];
    if (!same_module_static(x, y)) return false;
    if (!y.density.has_value() && x.density.has_value()) return false;
    if (!y.data.has_value() && x.data.has_value()) return false;
    if (x.params.size() != y.params.size()) return false;
    for (const auto& [key, value] : y.params) {
      const auto it = x.params.find(key);
      if (it == x.params.end()) return false;
    }
  }
  return true;
}

struct RestoreScope {
  PatchEditor& editor;
  explicit RestoreScope(PatchEditor& target_editor) : editor(target_editor) { editor.set_restoring(true); }
  ~RestoreScope() { editor.set_restoring(false); }
};

void restore_state(PatchEditor& editor, const pmo::Patch& target, const std::string& target_text) {
  if (editor.save() == target_text) return;
  RestoreScope scope(editor);
  const pmo::Patch original = editor.patch();
  if (lightweight_eligible(original, target)) {
    for (size_t i = 0; i < original.modules.size(); ++i) {
      const pmo::PatchModule& from = original.modules[i];
      const pmo::PatchModule& to = target.modules[i];
      if (from.pos != to.pos) editor.move_module(to.id, to.pos[0], to.pos[1]);
      if (from.density != to.density && to.density.has_value()) editor.set_density(to.id, *to.density);
      for (const auto& [key, value] : to.params) {
        const auto it = from.params.find(key);
        if (it == from.params.end() || it->second != value) editor.set_param(to.id, key, value);
      }
      if (from.data != to.data && to.data.has_value()) editor.set_data(to.id, *to.data);
    }
    for (size_t i = 0; i < original.cables.size(); ++i)
      if (original.cables[i].amount != target.cables[i].amount)
        editor.set_cable_amount(i, target.cables[i].amount);
    if (editor.save() == target_text) return;
  }
  editor.replace_patch_silently(target);
  Edit::Kind kind = Edit::PatchOnly;
  if (!same_exposed(original, target)) {
    kind = Edit::Exposed;
  } else if (!same_settings(original.settings, target.settings) || !same_cables(original, target) ||
             !same_engine_modules(original, target)) {
    kind = Edit::Structure;
  }
  if (editor.on_edit) editor.on_edit(Edit{kind, 0, {}, 0.0, true});
}

}

PatchHistory::PatchHistory(PatchEditor& editor, std::size_t limit)
    : editor_(editor), limit_(limit == 0 ? 1 : limit) {}

void PatchHistory::push_entry(std::string_view label, const pmo::Patch& state, const std::string& text) {
  if (!past_.empty() && past_.back().text == text) {
    past_.back().label = std::string(label);
  } else {
    Entry entry;
    entry.label = std::string(label);
    entry.state = state;
    entry.text = text;
    past_.push_back(std::move(entry));
    if (past_.size() > limit_) past_.erase(past_.begin());
  }
  future_.clear();
}

void PatchHistory::record(std::string_view label) {
  if (group_depth_ > 0) return;
  const pmo::Patch& state = editor_.patch();
  push_entry(label, state, editor_.save());
}

bool PatchHistory::group(std::string_view label, const std::function<void()>& body) {
  const pmo::Patch before = editor_.patch();
  const std::string before_text = editor_.save();
  ++group_depth_;
  try {
    body();
  } catch (...) {
    --group_depth_;
    throw;
  }
  --group_depth_;
  const std::string after_text = editor_.save();
  const bool changed = after_text != before_text;
  if (group_depth_ == 0 && changed) push_entry(label, before, before_text);
  return changed;
}

bool PatchHistory::undo() {
  if (group_depth_ > 0) return false;
  while (!past_.empty()) {
    const std::string current_text = editor_.save();
    Entry entry = std::move(past_.back());
    past_.pop_back();
    if (entry.text == current_text) continue;
    Entry future;
    future.label = entry.label;
    future.state = editor_.patch();
    future.text = current_text;
    future_.push_back(std::move(future));
    restore_state(editor_, entry.state, entry.text);
    last_label_ = entry.label;
    return true;
  }
  return false;
}

bool PatchHistory::redo() {
  if (group_depth_ > 0) return false;
  while (!future_.empty()) {
    const std::string current_text = editor_.save();
    Entry entry = std::move(future_.back());
    future_.pop_back();
    if (entry.text == current_text) continue;
    Entry past;
    past.label = entry.label;
    past.state = editor_.patch();
    past.text = current_text;
    past_.push_back(std::move(past));
    if (past_.size() > limit_) past_.erase(past_.begin());
    restore_state(editor_, entry.state, entry.text);
    last_label_ = entry.label;
    return true;
  }
  return false;
}

bool PatchHistory::can_undo() const {
  const std::string current = editor_.save();
  for (auto it = past_.rbegin(); it != past_.rend(); ++it)
    if (it->text != current) return true;
  return false;
}

bool PatchHistory::can_redo() const {
  const std::string current = editor_.save();
  for (auto it = future_.rbegin(); it != future_.rend(); ++it)
    if (it->text != current) return true;
  return false;
}

void PatchHistory::clear() {
  past_.clear();
  future_.clear();
  last_label_.clear();
}

}
