// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/shortcuts.h>

#include <patchbay/bypass.h>
#include <patchbay/param_controls.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <string>

namespace pmo::ui {

namespace {

PatchShortcutResult handled(PatchShortcutAction action) {
  PatchShortcutResult result;
  result.handled = true;
  result.prevent_default = true;
  result.action = action;
  return result;
}

constexpr int kBays = 3;

uint32_t primary_module(const PatchBay* bay) {
  if (bay == nullptr) return 0;
  const std::set<uint32_t>& selected = bay->selected_modules();
  if (selected.empty()) return 0;
  return *selected.begin();
}

bool primary_has_editor(const PatchBay* bay) {
  if (bay == nullptr) return false;
  for (uint32_t id : bay->selected_modules()) {
    const ModuleInfo* info = bay->module_info(id);
    if (info != nullptr && module_has_editor(info->type)) return true;
  }
  return false;
}

int cycle_bay(int current, int delta) { return (current + delta + kBays) % kBays; }

}

PatchShortcutResult match_patch_shortcut(int imgui_key, const PatchShortcutInput& in) {
  if (in.text_input || in.modal_open || in.menu_open) return {};
  const ImGuiKey key = ImGuiKey(imgui_key);
  const bool chord = shortcut_held({in.control, in.command}, in.keys);
  const bool plain = !in.control && !in.command && !in.alt && !in.shift;

  if (chord && !in.alt) {
    if (key == ImGuiKey_Z) {
      if (in.shift) {
        if (in.can_redo) return handled(PatchShortcutAction::Redo);
        return {};
      }
      if (in.can_undo) return handled(PatchShortcutAction::Undo);
      return {};
    }
    if (key == ImGuiKey_Y) {
      if (in.can_redo) return handled(PatchShortcutAction::Redo);
      return {};
    }
    if (key == ImGuiKey_C && in.patch_bay_active && in.has_selection) return handled(PatchShortcutAction::Copy);
    const bool canvas = in.patch_bay_active && !in.editor_open && !in.shift;
    if (key == ImGuiKey_X && canvas && in.has_selection) return handled(PatchShortcutAction::Cut);
    if (key == ImGuiKey_D && canvas && in.has_selection) return handled(PatchShortcutAction::Duplicate);
    if (key == ImGuiKey_A && canvas) return handled(PatchShortcutAction::SelectAll);
    if (key == ImGuiKey_V && in.patch_bay_active && in.has_clipboard) return handled(PatchShortcutAction::Paste);
    return {};
  }

  if (in.control || in.command || in.alt) return {};

  if (key == ImGuiKey_1) return handled(PatchShortcutAction::BayControl);
  if (key == ImGuiKey_2) return handled(PatchShortcutAction::BayPatch);
  if (key == ImGuiKey_3) return handled(PatchShortcutAction::BayPreset);
  if (!in.shift && key == ImGuiKey_Comma) return handled(PatchShortcutAction::CyclePrevBay);
  if (!in.shift && key == ImGuiKey_Period) return handled(PatchShortcutAction::CycleNextBay);

  if (key == ImGuiKey_Tab && in.patch_bay_active && !in.editor_open) return handled(PatchShortcutAction::AddModule);
  if (!in.shift && key == ImGuiKey_I && in.patch_bay_active && !in.editor_open && in.selected_count >= 1 &&
      in.primary_has_editor)
    return handled(PatchShortcutAction::OpenEditor);
  if (!in.shift && key == ImGuiKey_U && in.editor_open) return handled(PatchShortcutAction::CloseEditor);

  if (!in.shift && in.patch_bay_active && !in.editor_open &&
      (key == ImGuiKey_Backspace || key == ImGuiKey_Delete || key == ImGuiKey_X)) {
    if (in.selected_cable || in.has_selection) return handled(PatchShortcutAction::Delete);
    return {};
  }
  if (in.shift && key == ImGuiKey_D && in.patch_bay_active && !in.editor_open && in.has_selection)
    return handled(PatchShortcutAction::Duplicate);
  if (!in.shift && (key == ImGuiKey_B || key == ImGuiKey_D) && in.patch_bay_active && !in.editor_open && in.has_selection)
    return handled(PatchShortcutAction::ToggleBypass);
  if (!in.shift && key == ImGuiKey_G && in.patch_bay_active && !in.editor_open && in.has_selection)
    return handled(PatchShortcutAction::Grab);
  if (key == ImGuiKey_A && in.patch_bay_active && !in.editor_open) {
    if (in.shift) return handled(PatchShortcutAction::ArrangeAll);
    if (in.selected_count >= 2) return handled(PatchShortcutAction::ArrangeSelection);
    return handled(PatchShortcutAction::SelectAll);
  }
  if (!in.shift && key == ImGuiKey_Home && in.patch_bay_active && !in.editor_open)
    return handled(PatchShortcutAction::FitView);
  if (plain && key == ImGuiKey_Escape) return handled(PatchShortcutAction::Escape);
  return {};
}

bool handle_patch_shortcuts(PatchShortcutContext& context) {
  if (context.bay == nullptr) return false;
  ImGuiIO& io = ImGui::GetIO();
  PatchShortcutInput input;
  input.text_input = io.WantTextInput;
  input.keys = context.keys;
  input.control = held_keys(io).control;
  input.shift = io.KeyShift;
  input.alt = io.KeyAlt;
  input.command = held_keys(io).command;
  input.patch_bay_active = context.patch_bay_active;
  input.editor_open = context.editor_open ? context.editor_open() : false;
  input.modal_open = context.bay->add_module_modal_open();
  input.menu_open = context.bay->context_menu_open() || (context.extra_menu_open && context.extra_menu_open());
  input.has_selection = !context.bay->selected_modules().empty();
  input.selected_cable = context.bay->selected_cable() >= 0;
  input.has_clipboard = context.commands != nullptr && context.commands->has_clipboard();
  input.primary_has_editor = primary_has_editor(context.bay);
  input.can_undo = context.history != nullptr && context.history->can_undo();
  input.can_redo = context.history != nullptr && context.history->can_redo();
  input.selected_count = context.bay->selected_modules().size();
  input.current_bay = context.current_bay;

  constexpr std::array<ImGuiKey, 20> keys{
      ImGuiKey_Tab,      ImGuiKey_Z,    ImGuiKey_Y,    ImGuiKey_C,     ImGuiKey_V,      ImGuiKey_I,
      ImGuiKey_U,        ImGuiKey_Backspace, ImGuiKey_Delete, ImGuiKey_X, ImGuiKey_B, ImGuiKey_D,  ImGuiKey_G,
      ImGuiKey_A,        ImGuiKey_Home, ImGuiKey_Escape, ImGuiKey_1,  ImGuiKey_2,     ImGuiKey_3,
      ImGuiKey_Comma};
  const ImGuiKey period = ImGuiKey_Period;
  const ImGuiID canvas_tab = ImHashStr("pmo_canvas_tab");
  const ImGuiID tab_owner = ImGui::GetKeyOwner(ImGuiKey_Tab);
  if (input.patch_bay_active && !input.editor_open && !input.text_input &&
      (tab_owner == ImGuiKeyOwner_NoOwner || tab_owner == canvas_tab))
    ImGui::SetKeyOwner(ImGuiKey_Tab, canvas_tab);
  auto pressed = [&](ImGuiKey key) {
    const ImGuiID owner = ImGui::GetKeyOwner(key);
    if (owner != ImGuiKeyOwner_NoOwner && owner != canvas_tab) return false;
    return ImGui::IsKeyPressed(key, ImGuiInputFlags_None, ImGuiKeyOwner_Any);
  };
  PatchShortcutResult result;
  for (ImGuiKey key : keys) {
    if (!pressed(key)) continue;
    result = match_patch_shortcut(int(key), input);
    if (result.handled) break;
  }
  if (!result.handled && pressed(period)) result = match_patch_shortcut(int(period), input);
  if (!result.handled) return false;
  if (result.action == PatchShortcutAction::None) return false;
  if (result.action == PatchShortcutAction::Undo || result.action == PatchShortcutAction::Redo) {
    if (context.on_history_shortcut) context.on_history_shortcut();
    if (ImGui::IsAnyMouseDown() || (context.bay != nullptr && context.bay->drag_active())) return false;
  }

  auto switch_bay = [&](int bay) {
    if (!context.switch_bay) return false;
    context.switch_bay(bay);
    context.current_bay = bay;
    return true;
  };

  switch (result.action) {
    case PatchShortcutAction::AddModule:
      context.bay->open_add_module_modal(CanvasPoint{io.MousePos.x, io.MousePos.y});
      return true;
    case PatchShortcutAction::Undo:
      if (context.commands) return context.commands->undo();
      if (context.history && context.history->undo()) {
        if (context.status) context.status("UNDO: " + std::string(context.history->last_label()));
        return true;
      }
      return false;
    case PatchShortcutAction::Redo:
      if (context.commands) return context.commands->redo();
      if (context.history && context.history->redo()) {
        if (context.status) context.status("REDO: " + std::string(context.history->last_label()));
        return true;
      }
      return false;
    case PatchShortcutAction::Copy:
      return context.commands && context.commands->copy_selected();
    case PatchShortcutAction::Cut:
      return context.commands && context.commands->copy_selected() && context.commands->delete_selected();
    case PatchShortcutAction::Paste:
      return context.commands && !context.commands->paste().clones.empty();
    case PatchShortcutAction::OpenEditor: {
      const uint32_t id = primary_module(context.bay);
      if (id == 0 || !context.open_editor) return false;
      context.open_editor(id);
      return true;
    }
    case PatchShortcutAction::CloseEditor:
      if (!context.close_editor) return false;
      context.close_editor();
      return true;
    case PatchShortcutAction::Delete: {
      const int cable = context.bay->selected_cable();
      if (cable >= 0) {
        if (context.editor == nullptr) return false;
        if (context.history) context.history->record("DISCONNECT CABLE");
        context.editor->remove_cable(size_t(cable));
        context.bay->set_selected_cable(-1);
        if (context.status) context.status("DISCONNECTED CABLE");
        return true;
      }
      return context.commands && context.commands->delete_selected();
    }
    case PatchShortcutAction::Duplicate:
      return context.commands && !context.commands->duplicate_selected().clones.empty();
    case PatchShortcutAction::Grab:
      return context.commands && context.commands->grab_selected(CanvasPoint{io.MousePos.x, io.MousePos.y});
    case PatchShortcutAction::ArrangeSelection:
      return context.commands && context.commands->auto_arrange_selected();
    case PatchShortcutAction::SelectAll:
      context.bay->select_all();
      if (context.status) context.status("SELECTED ALL (" + std::to_string(context.bay->selected_modules().size()) + ")");
      return true;
    case PatchShortcutAction::ArrangeAll:
      return context.commands && context.commands->auto_arrange_all();
    case PatchShortcutAction::FitView:
      context.bay->fit_view();
      return true;
    case PatchShortcutAction::ToggleBypass: {
      if (context.editor == nullptr) return false;
      const BypassToggle result = toggle_bypass(*context.editor, context.history, context.bay->selected_modules());
      if (!result.changed) return false;
      if (context.status) context.status(result.message);
      return true;
    }
    case PatchShortcutAction::Escape:
      if (context.bay->context_menu_open()) context.bay->close_context_menu();
      else if (context.bay->add_module_modal_open()) context.bay->close_add_module_modal();
      else if (input.editor_open && context.close_editor) context.close_editor();
      else if (!context.stop_note_keys || !context.stop_note_keys()) {
        context.bay->clear_selection();
        context.bay->set_selected_cable(-1);
      }
      return true;
    case PatchShortcutAction::BayControl: return switch_bay(0);
    case PatchShortcutAction::BayPatch: return switch_bay(1);
    case PatchShortcutAction::BayPreset: return switch_bay(2);
    case PatchShortcutAction::CyclePrevBay: return switch_bay(cycle_bay(context.current_bay, -1));
    case PatchShortcutAction::CycleNextBay: return switch_bay(cycle_bay(context.current_bay, 1));
    case PatchShortcutAction::None: return false;
  }
  return false;
}

}
