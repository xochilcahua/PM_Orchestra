// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/history.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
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
    if (x.pos != y.pos && (std::round(y.pos[0]) != y.pos[0] || std::round(y.pos[1]) != y.pos[1])) return false;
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
    return;
  }
  editor.replace_patch_silently(target, PatchOrigin::Editing);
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

PatchHistory::Entry PatchHistory::snapshot(std::string_view label, bool before_load) const {
  Entry entry{std::string(label), editor_.patch(), editor_.save(), std::nullopt, editor_.host_serial(), before_load};
  if (before_load && current_file_) entry.file = current_file_();
  return entry;
}

void PatchHistory::take_host_values(Entry& entry) const {
  if (entry.other_document || entry.host_serial == editor_.host_serial()) return;
  editor_.put_host_values(entry.state, entry.host_serial);
  entry.text = save_patch(entry.state);
  entry.host_serial = editor_.host_serial();
}

void PatchHistory::take_host_values(std::vector<Entry>& entries) const {
  for (Entry& entry : entries) take_host_values(entry);
}

void PatchHistory::set_aside(std::vector<Entry>& entries) const {
  take_host_values(entries);
  for (Entry& entry : entries) entry.other_document = true;
}

void PatchHistory::bring_back(std::vector<Entry>& entries) const {
  for (auto entry = entries.rbegin(); entry != entries.rend() && !entry->before_load; ++entry) {
    entry->other_document = false;
    entry->host_serial = editor_.host_serial();
  }
}

void PatchHistory::trim() {
  while (past_.size() > limit_) {
    size_t oldest = 0;
    for (size_t i = 1; i + 1 < past_.size() && oldest == 0; ++i) {
      const bool only_looked_at = past_[i].file && past_[i].file->saved_text == past_[i].text;
      if (past_[i - 1].file && only_looked_at) oldest = i;
    }
    past_.erase(past_.begin() + std::ptrdiff_t(oldest));
  }
}

void PatchHistory::push_entry(Entry entry) {
  if (!past_.empty()) take_host_values(past_.back());
  take_host_values(entry);
  if (!past_.empty() && !past_.back().file && past_.back().text == entry.text) past_.pop_back();
  past_.push_back(std::move(entry));
  trim();
  future_.clear();
}

void PatchHistory::record(std::string_view label) {
  if (group_depth_ == 0) push_entry(snapshot(label, false));
}

void PatchHistory::begin(std::string_view label) {
  before_begin_ = Stacks{past_, future_};
  record(label);
}

void PatchHistory::take_back() {
  if (!before_begin_) return;
  past_ = std::move(before_begin_->past);
  future_ = std::move(before_begin_->future);
  before_begin_.reset();
}

bool PatchHistory::group(std::string_view label, const std::function<void()>& body) {
  Entry before = snapshot(label, false);
  ++group_depth_;
  try {
    body();
  } catch (...) {
    --group_depth_;
    throw;
  }
  --group_depth_;
  take_host_values(before);
  const bool changed = editor_.save() != before.text;
  if (group_depth_ == 0 && changed) push_entry(std::move(before));
  return changed;
}

bool PatchHistory::load(std::string_view label, const std::function<bool()>& body) {
  Entry before = snapshot(label, true);
  bool loaded = false;
  if (group_depth_ == 0) {
    set_aside(past_);
    before.other_document = true;
  }
  ++group_depth_;
  try {
    loaded = body();
  } catch (...) {
    --group_depth_;
    if (group_depth_ == 0) bring_back(past_);
    throw;
  }
  --group_depth_;
  if (group_depth_ == 0) {
    if (loaded && !loaded_again(before))
      push_entry(std::move(before));
    else
      bring_back(past_);
  }
  return loaded;
}

bool PatchHistory::loaded_again(const Entry& before) const {
  const bool same_file = !before.file || !current_file_ || before.file->path == current_file_().path;
  return same_file && before.text == editor_.save();
}

bool PatchHistory::leads_elsewhere(const Entry& entry, const std::string& text) const {
  return entry.text != text || (entry.file && current_file_ && entry.file->document != current_file_().document);
}

bool PatchHistory::any_leads_elsewhere(std::vector<Entry>& entries, const std::string& text) const {
  return std::ranges::any_of(entries, [&](Entry& entry) {
    take_host_values(entry);
    return leads_elsewhere(entry, text);
  });
}

bool PatchHistory::step(std::vector<Entry>& from, std::vector<Entry>& to) {
  if (group_depth_ > 0) return false;
  while (!from.empty()) {
    Entry entry = std::move(from.back());
    from.pop_back();
    take_host_values(entry);
    Entry now = snapshot(entry.label, entry.before_load);
    if (!leads_elsewhere(entry, now.text)) {
      if (entry.before_load) bring_back(from);
      continue;
    }
    if (entry.before_load) {
      set_aside(to);
      now.other_document = true;
    }
    to.push_back(std::move(now));
    trim();
    restore_state(editor_, entry.state, entry.text);
    ++restores_;
    if (entry.before_load) bring_back(from);
    last_label_ = entry.label;
    if (entry.file && restore_file_) restore_file_(*entry.file);
    return true;
  }
  return false;
}

bool PatchHistory::undo() { return step(past_, future_); }

bool PatchHistory::redo() { return step(future_, past_); }

bool PatchHistory::can_undo() const {
  return !past_.empty() && any_leads_elsewhere(past_, editor_.saved_json());
}

bool PatchHistory::can_redo() const {
  return !future_.empty() && any_leads_elsewhere(future_, editor_.saved_json());
}

void PatchHistory::clear() {
  past_.clear();
  future_.clear();
  last_label_.clear();
  before_begin_.reset();
}

}
