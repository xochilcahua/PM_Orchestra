// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/bypass.h>

#include <patchbay/history.h>
#include <pmo/engine.h>
#include <pmo/registry.h>

#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

namespace {

std::string upper_text(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

}

bool module_can_bypass(const PatchEditor& editor, uint32_t module) {
  const ModuleInfo* info = editor.info_of(module);
  return info != nullptr && info->type != nullptr && pmo::can_bypass(info->type);
}

std::string bypass_module_label(const PatchEditor& editor, uint32_t module) {
  const PatchModule* m = editor.find_module(module);
  if (m == nullptr) return std::to_string(module);
  if (m->label && !m->label->empty()) return *m->label;
  const ModuleInfo* info = editor.info_of(module);
  if (info != nullptr && info->label != nullptr) return info->label;
  return m->type;
}

std::set<std::size_t> bypassed_cables(const Patch& patch) {
  std::set<uint32_t> bypassed;
  for (const PatchModule& m : patch.modules)
    if (m.bypass.value_or(false)) bypassed.insert(m.id);
  std::set<std::size_t> out;
  for (std::size_t i = 0; i < patch.cables.size(); ++i)
    if (bypassed.contains(patch.cables[i].from.module) || bypassed.contains(patch.cables[i].to.module))
      out.insert(i);
  return out;
}

BypassToggle toggle_bypass(PatchEditor& editor, PatchHistory* history, const std::set<uint32_t>& modules) {
  BypassToggle out;
  std::vector<uint32_t> targets;
  bool all_bypassed = true;
  for (const PatchModule& m : editor.patch().modules) {
    if (!modules.contains(m.id) || !module_can_bypass(editor, m.id)) continue;
    targets.push_back(m.id);
    if (!m.bypass.value_or(false)) all_bypassed = false;
  }
  if (targets.empty()) return out;
  const bool next = !all_bypassed;
  auto apply = [&] {
    for (uint32_t id : targets) {
      const PatchModule* m = editor.find_module(id);
      if (m != nullptr && m->bypass.has_value() && *m->bypass == next) continue;
      editor.set_bypass(id, next);
    }
  };
  const char* label = next ? "BYPASS MODULE(S)" : "ENABLE MODULE(S)";
  if (history != nullptr) {
    out.changed = history->group(label, apply);
  } else {
    const std::string before = editor.save();
    apply();
    out.changed = editor.save() != before;
  }
  if (!out.changed) return out;
  out.bypassed = next;
  out.count = targets.size();
  out.module = targets.size() == 1 ? upper_text(bypass_module_label(editor, targets.front()))
                                   : std::to_string(targets.size()) + " MODULES";
  out.message = std::string(next ? "BYPASSED " : "ENABLED ") + out.module;
  return out;
}

}
