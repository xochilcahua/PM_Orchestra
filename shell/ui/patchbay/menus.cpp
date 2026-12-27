// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/menus.h>

#include <patchbay/cable_drop.h>

#include <tad/popup_layer.h>
#include <tad/shortcut.h>
#include <patchbay/bypass.h>
#include <patchbay/module_box.h>
#include <patchbay/param_controls.h>
#include <pmo/registry.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <utility>

namespace pmo::ui {

namespace {

const char* option_key() { return mac_shortcut_symbols() ? "OPTION" : "ALT"; }

std::string upper_text(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string module_label(const PatchEditor& editor, uint32_t id) {
  const PatchModule* m = editor.find_module(id);
  if (m == nullptr) return std::to_string(id);
  if (m->label && !m->label->empty()) return *m->label;
  const ModuleInfo* info = editor.info_of(id);
  if (info != nullptr && info->label != nullptr) return info->label;
  return m->type;
}

std::string base_label(const ModuleInfo& info) {
  return info.label != nullptr ? std::string(info.label) : std::string(info.type);
}

const char* editor_title(const ModuleInfo& info) {
  if (info.type == nullptr) return nullptr;
  const char* title = module_editor_title(info.type);
  return title[0] != '\0' ? title : nullptr;
}

ModuleDensity next_density(ModuleDensity density) {
  if (density == ModuleDensity::Expanded) return ModuleDensity::Compact;
  if (density == ModuleDensity::Compact) return ModuleDensity::Minimal;
  return ModuleDensity::Expanded;
}

bool has_target_capability(const ModuleInfo& info) {
  if (!info.inlets.empty()) return true;
  for (const ParamInfo& p : info.params)
    if (p.unit != Unit::Choice) return true;
  return false;
}

bool can_connect_anchor(const ModuleInfo& info, CableDragAnchor anchor) {
  if (anchor.kind == PortKind::Outlet) return has_target_capability(info);
  return !info.outlets.empty();
}

}

PatchMenuController::PatchMenuController(PatchEditor& editor, PatchBay& bay) : editor_(editor), bay_(bay) {}

std::vector<AddModuleItem> PatchMenuController::add_items(bool connect, CableDragAnchor anchor) const {
  std::vector<AddModuleItem> out;
  const Registry& registry = editor_.registry();
  for (const char* group : palette_group_order()) {
    for (const RegistryEntry& entry : registry.entries()) {
      if (entry.info == nullptr || entry.info->type == nullptr) continue;
      if (std::string_view(palette_group_of(entry.info->type)) != group) continue;
      if (connect && !can_connect_anchor(*entry.info, anchor)) continue;
      AddModuleItem item;
      item.id = entry.info->type;
      item.title = base_label(*entry.info);
      item.group = group;
      item.icon = entry.info->type;
      out.push_back(std::move(item));
    }
  }
  return out;
}

void PatchMenuController::select_module(uint32_t module) {
  std::set<uint32_t> selected = bay_.selected_modules();
  if (!selected.contains(module)) {
    selected.clear();
    selected.insert(module);
    bay_.set_selected_modules(std::move(selected));
  }
  if (bay_.selected_cable() != -1) bay_.set_selected_cable(-1);
}

void PatchMenuController::close_context() { close_context_menu(context_); }
void PatchMenuController::close_add() { close_add_module_modal(add_modal_); }

void PatchMenuController::open_canvas(float x, float y) {
  close_add();
  items_.clear();
  MenuItem add;
  add.label = "ADD MODULE...";
  add.shortcut = "TAB";
  add.on_click = [this] { open_add(ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y); };
  items_.push_back(add);
  MenuItem arrange_all;
  arrange_all.label = "AUTO-ARRANGE ALL";
  arrange_all.shortcut = "SHIFT+A";
  arrange_all.on_click = [this] {
    if (commands_) commands_->auto_arrange_all();
  };
  items_.push_back(arrange_all);
  const size_t selected = bay_.selected_modules().size();
  if (selected >= 2) {
    MenuItem arrange_sel;
    arrange_sel.label = "ARRANGE SELECTED (" + std::to_string(selected) + ")";
    arrange_sel.shortcut = "A";
    arrange_sel.on_click = [this] {
      if (commands_) commands_->auto_arrange_selected();
    };
    items_.push_back(arrange_sel);
  }
  items_.push_back(MenuItem{"", "", false, true, {}});
  MenuItem undo;
  undo.label = "UNDO";
  const std::string command_key = commands_ != nullptr ? commands_->command_key() : "CTRL";
  undo.shortcut = command_key + "+Z";
  undo.on_click = [this] {
    if (commands_) commands_->undo();
  };
  items_.push_back(undo);
  MenuItem redo;
  redo.label = "REDO";
  redo.shortcut = "SHIFT+" + command_key + "+Z";
  redo.on_click = [this] {
    if (commands_) commands_->redo();
  };
  items_.push_back(redo);
  if (commands_ != nullptr && commands_->can_start_new_patch()) {
    items_.push_back(MenuItem{"", "", false, true, {}});
    MenuItem fresh;
    fresh.label = "NEW PATCH";
    fresh.shortcut = command_key + "+N";
    fresh.on_click = [this] { commands_->new_patch(); };
    items_.push_back(fresh);
  }
  open_context_menu(context_, x, y);
}

void PatchMenuController::open_module(uint32_t module, float x, float y) {
  const PatchModule* m = editor_.find_module(module);
  const ModuleInfo* info = editor_.info_of(module);
  if (m == nullptr || info == nullptr) return;
  close_add();
  select_module(module);
  items_.clear();
  const char* title = editor_title(*info);
  if (title != nullptr && on_open_editor_) {
    MenuItem open;
    open.label = std::string("OPEN ") + title + " EDITOR";
    open.shortcut = "I / DBL-CLICK";
    const uint32_t id = module;
    open.on_click = [this, id] { on_open_editor_(id); };
    items_.push_back(open);
    items_.push_back(MenuItem{"", "", false, true, {}});
  }
  if (module_can_bypass(editor_, module)) {
    MenuItem bypass;
    bypass.label = m->bypass.value_or(false) ? "ENABLE MODULE" : "BYPASS MODULE";
    bypass.shortcut = "B";
    const uint32_t id = module;
    bypass.on_click = [this, id] {
      std::set<uint32_t> selected = bay_.selected_modules();
      if (selected.empty()) selected.insert(id);
      const BypassToggle result = toggle_bypass(editor_, history_, selected);
      if (result.changed && on_status_) on_status_(result.message);
    };
    items_.push_back(bypass);
  }
  MenuItem density;
  density.label = "CYCLE VIEW DENSITY";
  const uint32_t id = module;
  density.on_click = [this, id] {
    const PatchModule* current = editor_.find_module(id);
    const ModuleInfo* module_info = editor_.info_of(id);
    if (current == nullptr || module_info == nullptr) return;
    const ModuleDensity current_density = current->density.value_or(ModuleDensity::Expanded);
    if (history_) history_->record("TOGGLE VIEW " + upper_text(module_label(editor_, id)));
    editor_.set_density(id, next_density(current_density));
  };
  items_.push_back(density);
  items_.push_back(MenuItem{"", "", false, true, {}});
  MenuItem dup;
  dup.label = "DUPLICATE";
  dup.shortcut = std::string("SHIFT+D / ") + option_key() + "+DRAG";
  dup.on_click = [this] {
    if (commands_) commands_->duplicate_selected();
  };
  items_.push_back(dup);
  MenuItem del;
  del.label = "DELETE";
  del.shortcut = "DELETE / X";
  del.danger = true;
  del.on_click = [this] {
    if (commands_) commands_->delete_selected();
  };
  items_.push_back(del);
  if (module_extension_) module_extension_(items_, module);
  open_context_menu(context_, x, y);
}

void PatchMenuController::open_cable(size_t index, float x, float y) {
  if (index >= editor_.patch().cables.size()) return;
  close_add();
  bay_.set_selected_cable(int(index));
  const double amount = editor_.patch().cables[index].amount;
  char label[80];
  std::snprintf(label, sizeof label, "INSPECT CABLE (\xC3\x97%.2f)", amount);
  items_.clear();
  MenuItem inspect;
  inspect.label = label;
  inspect.on_click = [this, index] { bay_.set_selected_cable(int(index)); };
  items_.push_back(inspect);
  items_.push_back(MenuItem{"", "", false, true, {}});
  MenuItem disconnect;
  disconnect.label = "DISCONNECT CABLE";
  disconnect.shortcut = "DELETE / X";
  disconnect.danger = true;
  disconnect.on_click = [this, index] {
    if (index >= editor_.patch().cables.size()) return;
    if (history_) history_->record("DISCONNECT CABLE");
    editor_.remove_cable(index);
    bay_.set_selected_cable(-1);
    if (on_status_) on_status_("DISCONNECTED CABLE");
  };
  items_.push_back(disconnect);
  open_context_menu(context_, x, y);
}

void PatchMenuController::open_port(uint32_t module, PortKind kind, std::string_view port, float x, float y) {
  close_add();
  const Patch& patch = editor_.patch();
  items_.clear();
  if (kind == PortKind::Outlet) {
    std::vector<size_t> matches;
    for (size_t i = 0; i < patch.cables.size(); ++i)
      if (patch.cables[i].from.module == module && patch.cables[i].from.outlet == port) matches.push_back(i);
    if (matches.empty()) return;
    MenuItem item;
    item.label = "DISCONNECT " + std::to_string(matches.size()) + " CABLE(S)";
    item.danger = true;
    const uint32_t mod = module;
    std::string outlet(port);
    item.on_click = [this, mod, outlet] {
      const Patch& current = editor_.patch();
      std::vector<size_t> remove;
      for (size_t i = 0; i < current.cables.size(); ++i)
        if (current.cables[i].from.module == mod && current.cables[i].from.outlet == outlet) remove.push_back(i);
      if (remove.empty()) return;
      if (history_) history_->record("DISCONNECT PORT");
      for (auto it = remove.rbegin(); it != remove.rend(); ++it) editor_.remove_cable(*it);
      bay_.set_selected_cable(-1);
      if (on_status_) on_status_("DISCONNECTED PORT");
    };
    items_.push_back(item);
    open_context_menu(context_, x, y);
    return;
  }
  std::vector<size_t> matches;
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    const PatchCable& c = patch.cables[i];
    if (c.to.module != module) continue;
    const bool match = kind == PortKind::Inlet ? (c.to.param.empty() && c.to.inlet == port) : (c.to.param == port);
    if (match) matches.push_back(i);
  }
  if (matches.empty()) return;
  for (size_t i : matches) {
    const PatchCable& c = patch.cables[i];
    MenuItem item;
    item.label = "DISCONNECT " + upper_text(c.from.outlet);
    item.danger = true;
    item.on_click = [this, i] {
      if (i >= editor_.patch().cables.size()) return;
      if (history_) history_->record("DISCONNECT CABLE");
      editor_.remove_cable(i);
      bay_.set_selected_cable(-1);
      if (on_status_) on_status_("DISCONNECTED CABLE");
    };
    items_.push_back(item);
  }
  if (matches.size() > 1) {
    items_.push_back(MenuItem{"", "", false, true, {}});
    MenuItem all;
    all.label = "DISCONNECT ALL (" + std::to_string(matches.size()) + ")";
    all.danger = true;
    const uint32_t mod = module;
    std::string endpoint(port);
    const PortKind port_kind = kind;
    all.on_click = [this, mod, port_kind, endpoint] {
      const Patch& current = editor_.patch();
      std::vector<size_t> remove;
      for (size_t i = 0; i < current.cables.size(); ++i) {
        const PatchCable& c = current.cables[i];
        if (c.to.module != mod) continue;
        const bool match = port_kind == PortKind::Inlet ? (c.to.param.empty() && c.to.inlet == endpoint) : (c.to.param == endpoint);
        if (match) remove.push_back(i);
      }
      if (remove.empty()) return;
      if (history_) history_->record("DISCONNECT PORT");
      for (auto it = remove.rbegin(); it != remove.rend(); ++it) editor_.remove_cable(*it);
      bay_.set_selected_cable(-1);
      if (on_status_) on_status_("DISCONNECTED PORT");
    };
    items_.push_back(all);
  }
  open_context_menu(context_, x, y);
}

void PatchMenuController::open_add(float x, float y, bool connect, CableDragAnchor anchor) {
  close_context();
  add_screen_ = {x, y};
  add_connect_ = connect;
  add_anchor_ = anchor;
  add_items_ = add_items(connect, anchor);
  open_add_module_modal(add_modal_, x - 20.0f, y - 12.0f);
}

bool PatchMenuController::connect_new_module(uint32_t id, CableDragAnchor anchor, bool& connected) {
  connected = false;
  const ModuleInfo* info = editor_.info_of(id);
  if (info == nullptr) return false;
  if (anchor.kind == PortKind::Outlet) {
    for (const PortInfo& inlet : info->inlets) {
      if (editor_.add_cable(anchor.module, anchor.port, id, inlet.id, "")) {
        connected = true;
        return true;
      }
    }
    for (const ParamInfo& param : info->params) {
      if (param.unit == Unit::Choice) continue;
      if (editor_.add_cable(anchor.module, anchor.port, id, "", param.id)) {
        connected = true;
        return true;
      }
    }
  } else {
    const std::string inlet = anchor.kind == PortKind::Inlet ? anchor.port : std::string();
    const std::string param = anchor.kind == PortKind::Parameter ? anchor.port : std::string();
    if (info->outlets.empty()) return false;
    PatchCable cable;
    cable.from = {id, info->outlets.front().id};
    cable.to.module = anchor.module;
    cable.to.inlet = inlet;
    cable.to.param = param;
    connected = editor_.replace_cables(cables_into(editor_.patch(), anchor.module, inlet, param), std::move(cable));
    return connected;
  }
  return false;
}

void PatchMenuController::execute_pick(std::string_view type) {
  const RegistryEntry* entry = editor_.registry().find(type);
  if (entry == nullptr || entry->info == nullptr) return;
  const CanvasPoint wanted = bay_.client_to_world(add_screen_);
  const CanvasPoint world = bay_.place_in_view({wanted.x - kPointerInset.x, wanted.y - kPointerInset.y}, type);
  const double x = double(std::round(world.x));
  const double y = double(std::round(world.y));
  if (!add_connect_) {
    if (commands_ != nullptr) bay_.reveal_module(commands_->add_module(type, x, y));
    return;
  }
  const std::string label = "ADD & CONNECT " + upper_text(base_label(*entry->info));
  uint32_t id = 0;
  bool connected = false;
  if (commands_ == nullptr || history_ == nullptr) return;
  const bool changed = history_->group(label, [&] {
    id = commands_->add_module(type, x, y);
    if (id == 0) return;
    const PatchModule* added = editor_.find_module(id);
    if (added == nullptr) return;
    connect_new_module(id, add_anchor_, connected);
  });
  if (!changed || id == 0) return;
  bay_.reveal_module(id);
  const PatchModule* added = editor_.find_module(id);
  const std::string shown = added != nullptr ? module_label(editor_, id) : std::string(type);
  if (on_status_ && added != nullptr) {
    if (connected) on_status_("ADDED & CONNECTED " + upper_text(shown));
    else on_status_("ADDED " + upper_text(shown));
  }
}

void PatchMenuController::draw(const Rect& viewport, const Theme& theme, const FontSet& fonts) {
  if (!context_.open && !add_modal_.open) return;
  const ImVec2 save_cursor = ImGui::GetCursorScreenPos();
  ImGui::SetNextWindowPos(ImVec2(viewport.x0, viewport.y0));
  ImGui::SetNextWindowSize(ImVec2(viewport.w(), viewport.h()));
  if (add_modal_.open) ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                                      ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing;
  if (ImGui::Begin("##pmo_patchbay_overlay", nullptr, kFlags)) {
    bring_window_to_front();
    if (add_modal_.open && !ImGui::IsWindowFocused()) {
      ImGui::SetWindowFocus();
      add_modal_.request_focus = true;
    }
    if (add_modal_.open) {
      if (!ImGui::IsWindowFocused()) ImGui::SetWindowFocus();
      if (!ImGui::IsAnyItemActive()) add_modal_.request_focus = true;
    }
    if (context_.open) {
      const std::vector<MenuItem> drawn = items_;
      draw_context_menu("patchbay/menu", context_, drawn, theme, fonts, viewport);
    }
    if (add_modal_.open) {
      const std::string picked = draw_add_module_modal("patchbay/add_modal", add_modal_, add_items_, theme, fonts,
                                                       viewport);
      if (!picked.empty()) {
        close_add();
        execute_pick(picked);
      }
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
  ImGui::SetCursorScreenPos(save_cursor);
}

}
