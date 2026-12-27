// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/shortcuts.h>
#include <pmo/gui/golden.h>

#include "harness.h"

using namespace pmo::ui;
using t6btest::WindowRig;
using t6btest::fixture_path;
using t6btest::slurp;

namespace {

PatchShortcutInput base_input() {
  PatchShortcutInput in;
  in.patch_bay_active = true;
  in.current_bay = 1;
  in.can_undo = true;
  in.can_redo = true;
  return in;
}

bool is_action(ImGuiKey key, const PatchShortcutInput& in, PatchShortcutAction action) {
  const PatchShortcutResult r = match_patch_shortcut(int(key), in);
  return r.handled && r.action == action;
}

}

TEST_CASE("T6b shortcuts: match table maps every listed shortcut and ignores text input and unused keys") {
  PatchShortcutInput text = base_input();
  text.text_input = true;
  text.has_selection = true;
  text.selected_count = 1;
  text.primary_has_editor = true;
  text.editor_open = true;
  text.has_clipboard = true;
  for (ImGuiKey key : {ImGuiKey_Tab, ImGuiKey_A, ImGuiKey_X, ImGuiKey_Backspace, ImGuiKey_Delete, ImGuiKey_D,
                       ImGuiKey_I, ImGuiKey_U, ImGuiKey_G, ImGuiKey_Home, ImGuiKey_Escape, ImGuiKey_Z,
                       ImGuiKey_C, ImGuiKey_V, ImGuiKey_1, ImGuiKey_Comma}) {
    const PatchShortcutResult r = match_patch_shortcut(int(key), text);
    CHECK_FALSE(r.handled);
    CHECK(r.action == PatchShortcutAction::None);
  }
  PatchShortcutInput text_ctrl = text;
  text_ctrl.control = true;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Z), text_ctrl).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_C), text_ctrl).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_V), text_ctrl).handled);

  const PatchShortcutInput in = base_input();
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Space), in).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_D), in).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_F5), in).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_B), in).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Z), in).handled);
  CHECK(is_action(ImGuiKey_Tab, in, PatchShortcutAction::AddModule));

  PatchShortcutInput undo = in;
  undo.control = true;
  CHECK(is_action(ImGuiKey_Z, undo, PatchShortcutAction::Undo));
  PatchShortcutInput redo = undo;
  redo.shift = true;
  CHECK(is_action(ImGuiKey_Z, redo, PatchShortcutAction::Redo));
  CHECK(is_action(ImGuiKey_Y, undo, PatchShortcutAction::Redo));
  PatchShortcutInput super_undo = undo;
  super_undo.control = false;
  super_undo.command = true;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Z), super_undo).handled);
  super_undo.keys = ShortcutKeys::ControlOrCommand;
  CHECK(is_action(ImGuiKey_Z, super_undo, PatchShortcutAction::Undo));

  PatchShortcutInput no_undo = undo;
  no_undo.can_undo = false;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Z), no_undo).handled);
  PatchShortcutInput no_redo = redo;
  no_redo.can_redo = false;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Z), no_redo).handled);

  PatchShortcutInput copy = in;
  copy.control = true;
  copy.has_selection = true;
  copy.selected_count = 2;
  CHECK(is_action(ImGuiKey_C, copy, PatchShortcutAction::Copy));
  PatchShortcutInput no_copy = copy;
  no_copy.has_selection = false;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_C), no_copy).handled);
  PatchShortcutInput paste = copy;
  paste.has_clipboard = true;
  CHECK(is_action(ImGuiKey_V, paste, PatchShortcutAction::Paste));
  PatchShortcutInput no_paste = paste;
  no_paste.has_clipboard = false;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_V), no_paste).handled);

  CHECK(is_action(ImGuiKey_X, copy, PatchShortcutAction::Cut));
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_X), no_copy).handled);
  CHECK(is_action(ImGuiKey_D, copy, PatchShortcutAction::Duplicate));
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_D), no_copy).handled);
  CHECK(is_action(ImGuiKey_A, copy, PatchShortcutAction::SelectAll));

  PatchShortcutInput editor = in;
  editor.has_selection = true;
  editor.selected_count = 1;
  editor.primary_has_editor = true;
  CHECK(is_action(ImGuiKey_I, editor, PatchShortcutAction::OpenEditor));
  PatchShortcutInput no_editor = editor;
  no_editor.primary_has_editor = false;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_I), no_editor).handled);
  editor.editor_open = true;
  CHECK(is_action(ImGuiKey_U, editor, PatchShortcutAction::CloseEditor));
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_U), in).handled);

  PatchShortcutInput del = in;
  del.has_selection = true;
  del.selected_count = 1;
  CHECK(is_action(ImGuiKey_Delete, del, PatchShortcutAction::Delete));
  CHECK(is_action(ImGuiKey_Backspace, del, PatchShortcutAction::Delete));
  CHECK(is_action(ImGuiKey_X, del, PatchShortcutAction::Delete));
  PatchShortcutInput cable = in;
  cable.selected_cable = true;
  CHECK(is_action(ImGuiKey_Delete, cable, PatchShortcutAction::Delete));
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Delete), in).handled);

  PatchShortcutInput shift = in;
  shift.has_selection = true;
  shift.selected_count = 1;
  shift.shift = true;
  CHECK(is_action(ImGuiKey_D, shift, PatchShortcutAction::Duplicate));
  CHECK(is_action(ImGuiKey_A, shift, PatchShortcutAction::ArrangeAll));
  PatchShortcutInput grab = in;
  grab.has_selection = true;
  grab.selected_count = 1;
  CHECK(is_action(ImGuiKey_G, grab, PatchShortcutAction::Grab));

  PatchShortcutInput single = in;
  single.has_selection = true;
  single.selected_count = 1;
  CHECK(is_action(ImGuiKey_A, single, PatchShortcutAction::SelectAll));
  single.selected_count = 2;
  CHECK(is_action(ImGuiKey_A, single, PatchShortcutAction::ArrangeSelection));

  CHECK(is_action(ImGuiKey_Home, in, PatchShortcutAction::FitView));
  CHECK(is_action(ImGuiKey_Escape, in, PatchShortcutAction::Escape));

  PatchShortcutInput bays = in;
  CHECK(is_action(ImGuiKey_1, bays, PatchShortcutAction::BayControl));
  CHECK(is_action(ImGuiKey_2, bays, PatchShortcutAction::BayPatch));
  bays.control = true;
  for (const ImGuiKey digit : {ImGuiKey_1, ImGuiKey_2, ImGuiKey_3})
    CHECK_FALSE(match_patch_shortcut(int(digit), bays).handled);
  bays.control = false;
  CHECK(is_action(ImGuiKey_3, bays, PatchShortcutAction::BayPreset));
  CHECK(is_action(ImGuiKey_Period, bays, PatchShortcutAction::CycleNextBay));
  CHECK(is_action(ImGuiKey_Comma, bays, PatchShortcutAction::CyclePrevBay));

  PatchShortcutInput modal = in;
  modal.modal_open = true;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Tab), modal).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Z), modal).handled);
  PatchShortcutInput menu = in;
  menu.menu_open = true;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_A), menu).handled);
}

TEST_CASE("T6b shortcuts: Tab add, undo/redo, copy/paste, duplicate, editor, inspector and delete work in the window") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.fit();

  rig.tap(ImGuiKey_Tab);
  REQUIRE(rig.bay().add_module_modal_open());
  CHECK(rig.h().has("patchbay/add_modal"));
  CHECK(rig.h().has("patchbay/add_modal/search"));
  rig.tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.bay().add_module_modal_open());

  const size_t before = rig.ed().patch().modules.size();
  rig.select_module(1);
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_C);
  CHECK(rig.app().state().toast == "COPIED 1 MODULE(S)");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_V);
  CHECK(rig.ed().patch().modules.size() == before + 1);
  CHECK(rig.app().state().toast == "PASTED 1 MODULE(S)");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().modules.size() == before);
  CHECK(rig.app().state().toast == "UNDO: PASTE");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.ed().patch().modules.size() == before + 1);
  CHECK(rig.app().state().toast == "REDO: PASTE");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);

  rig.select_module(3);
  rig.h().tap(ImGuiKey_D);
  CHECK(rig.ed().patch().modules.size() == before);
  rig.h().press(ImGuiMod_Shift);
  rig.tap(ImGuiKey_D);
  rig.h().release(ImGuiMod_Shift);
  rig.h().settle();
  CHECK(rig.ed().patch().modules.size() == before + 1);
  CHECK(rig.app().state().toast == "DUPLICATED VCA 2");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().modules.size() == before);

  rig.select_module(8);
  rig.tap(ImGuiKey_I);
  CHECK(rig.editor_open());
  CHECK(rig.editor_module() == 8);
  REQUIRE_FALSE(rig.editor_opens().empty());
  CHECK(rig.editor_opens().back() == 8);
  rig.tap(ImGuiKey_U);
  CHECK_FALSE(rig.editor_open());
  rig.tap(ImGuiKey_I);
  rig.tap(ImGuiKey_Escape);
  CHECK_FALSE(rig.editor_open());

  CHECK(rig.app().inspector_open());
  rig.tap(ImGuiKey_N);
  CHECK_FALSE(rig.app().inspector_open());
  rig.tap(ImGuiKey_RightBracket);
  CHECK(rig.app().inspector_open());

  rig.select_module(2);
  rig.tap(ImGuiKey_Delete);
  CHECK(rig.ed().find_module(2) == nullptr);
  CHECK(rig.app().state().toast == "DELETED MODULE");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().find_module(2) != nullptr);

  const size_t cables_before = rig.ed().patch().cables.size();
  rig.bay().set_selected_cable(0);
  rig.h().settle();
  rig.tap(ImGuiKey_X);
  CHECK(rig.ed().patch().cables.size() == cables_before - 1);
  CHECK(rig.app().state().toast == "DISCONNECTED CABLE");
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.ed().patch().cables.size() == cables_before);
}

TEST_CASE("T6b shortcuts: bay keys, arrange, select all, grab, Home fit and Space pan") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.fit();

  rig.tap(ImGuiKey_1);
  CHECK(rig.app().bay() == pmo::ui::chrome::Bay::Control);
  rig.tap(ImGuiKey_2);
  CHECK(rig.app().bay() == pmo::ui::chrome::Bay::Patch);
  rig.tap(ImGuiKey_3);
  CHECK(rig.app().bay() == pmo::ui::chrome::Bay::Preset);
  rig.tap(ImGuiKey_Period);
  CHECK(rig.app().bay() == pmo::ui::chrome::Bay::Control);
  rig.tap(ImGuiKey_Comma);
  CHECK(rig.app().bay() == pmo::ui::chrome::Bay::Preset);
  rig.tap(ImGuiKey_2);
  CHECK(rig.app().bay() == pmo::ui::chrome::Bay::Patch);

  rig.bay().set_selected_modules({1, 2});
  rig.h().settle();
  rig.tap(ImGuiKey_A);
  CHECK(rig.app().state().toast == "ARRANGED SELECTED (A)");
  REQUIRE(rig.history().can_undo());
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.app().state().toast == "UNDO: ARRANGE SELECTED");

  rig.select_module(1);
  rig.tap(ImGuiKey_A);
  CHECK(rig.bay().selected_modules().size() == rig.ed().patch().modules.size());
  CHECK(rig.app().state().toast == "SELECTED ALL (10)");
  rig.bay().clear_selection();
  rig.h().settle();

  rig.h().press(ImGuiMod_Shift);
  rig.tap(ImGuiKey_A);
  rig.h().release(ImGuiMod_Shift);
  rig.h().settle();
  CHECK(rig.app().state().toast == "ARRANGED ALL (SHIFT+A)");
  REQUIRE(rig.history().can_undo());
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.app().state().toast == "UNDO: AUTO-ARRANGE ALL");

  rig.select_module(1);
  const pmo::PatchModule* mod = rig.ed().find_module(1);
  const double x0 = mod->pos[0];
  const double y0 = mod->pos[1];
  const Rect b = rig.box_rect(1);
  rig.h().move(b.x0 + 40.0f, b.y0 + 12.0f);
  rig.tap(ImGuiKey_G);
  rig.h().move(b.x0 + 100.0f, b.y0 + 52.0f);
  rig.tap(ImGuiKey_Enter);
  mod = rig.ed().find_module(1);
  CHECK(mod->pos[0] > x0);
  CHECK(mod->pos[1] > y0);
  REQUIRE(rig.history().can_undo());
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.app().state().toast == "UNDO: GRAB MOVE");
  CHECK(rig.ed().find_module(1)->pos[0] == doctest::Approx(x0));
  CHECK(rig.ed().find_module(1)->pos[1] == doctest::Approx(y0));

  rig.bay().set_view({120.0f, 80.0f, 1.6f});
  rig.h().settle();
  rig.tap(ImGuiKey_Home);
  const CanvasView expected = fit_canvas_view(rig.bay().boxes(), Rect{0.0f, 44.0f, 800.0f, 500.0f}, 1.0f);
  CHECK(rig.bay().view().zoom == doctest::Approx(expected.zoom));
  CHECK(rig.bay().view().pan_x == doctest::Approx(expected.pan_x));
  CHECK(rig.bay().view().pan_y == doctest::Approx(expected.pan_y));

  const std::string before_space = rig.saved();
  rig.h().move(600.0f, 420.0f);
  rig.h().tap(ImGuiKey_Space);
  CHECK(rig.saved() == before_space);
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{1});
  CHECK(rig.app().state().toast == "UNDO: GRAB MOVE");

  rig.app().set_inspector_open(false);
  rig.bay().set_view({0.0f, 0.0f, 1.0f});
  rig.h().settle();
  CanvasPoint pan_point{700.0f, 460.0f};
  for (float y = 90.0f; y < 480.0f && rig.bay().hit_test(pan_point).kind != HitKind::Background; y += 20.0f)
    for (float x = 40.0f; x < 760.0f; x += 20.0f) {
      pan_point = {x, y};
      if (rig.bay().hit_test(pan_point).kind == HitKind::Background && rig.bay().hit_test_cable(pan_point) < 0)
        break;
    }
  const CanvasView before_pan = rig.bay().view();
  rig.h().press(ImGuiKey_Space);
  rig.h().drag(pan_point.x, pan_point.y, pan_point.x - 50.0f, pan_point.y - 35.0f, 6);
  rig.h().release(ImGuiKey_Space);
  rig.h().settle();
  CHECK(rig.bay().view().pan_x != doctest::Approx(before_pan.pan_x));
  CHECK(rig.bay().view().pan_y != doctest::Approx(before_pan.pan_y));
}

TEST_CASE("T6b shortcuts: text fields guard every shortcut and unused keys return unhandled") {
  WindowRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.fit();
  const std::string before = rig.saved();
  const size_t modules_before = rig.ed().patch().modules.size();
  rig.select_module(1);
  const size_t undo_before = rig.history().undo_depth();
  rig.app().select_bay(pmo::ui::chrome::Bay::Preset);
  rig.h().settle();
  REQUIRE(rig.h().has("file/path"));
  rig.h().click("file/path");
  rig.h().type("abc");
  CHECK(rig.h().has("file/path"));
  rig.h().tap(ImGuiKey_N);
  CHECK(rig.app().inspector_open());
  rig.h().tap(ImGuiKey_Delete);
  rig.h().tap(ImGuiKey_Backspace);
  rig.h().tap(ImGuiKey_X);
  rig.h().tap(ImGuiKey_A);
  rig.h().press(ImGuiMod_Shift);
  rig.h().tap(ImGuiKey_D);
  rig.h().release(ImGuiMod_Shift);
  rig.h().settle();
  rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  rig.h().tap(ImGuiKey_Tab);
  CHECK_FALSE(rig.bay().add_module_modal_open());
  CHECK(rig.ed().patch().modules.size() == modules_before);
  CHECK(rig.saved() == before);
  CHECK(rig.history().undo_depth() == undo_before);
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{1});

  PatchShortcutInput in;
  in.patch_bay_active = true;
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_Space), in).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_D), in).handled);
  CHECK_FALSE(match_patch_shortcut(int(ImGuiKey_F1), in).handled);
}
