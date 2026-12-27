// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/patch.h>
#include <pmo/registry.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "../T17/harness.h"

using namespace pmo::ui;
using t17test::inside;
using t17test::WindowRig;

namespace {

std::vector<uint32_t> live_modules(const WindowRig& rig) {
  std::vector<uint32_t> ids;
  for (const pmo::PatchModule& m : rig.ed().patch().modules) ids.push_back(m.id);
  return ids;
}

std::string read_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void open_modal(WindowRig& rig, std::mt19937& rng) {
  static const char* queries[] = {"vca", "drive", "zzz", "analog"};
  rig.h().tap(ImGuiKey_Tab);
  if (!rig.bay().add_module_modal_open()) return;
  rig.h().type(queries[rng() % 4]);
  if (rng() % 2 == 0) rig.h().tap(ImGuiKey_Enter);
  else rig.h().tap(ImGuiKey_Escape);
  rig.h().settle();
}

void module_menu(WindowRig& rig, std::mt19937& rng, uint32_t id) {
  const std::string header = "patchbay/box/" + std::to_string(id) + "/header";
  if (!rig.has(header)) return;
  const Rect h = rig.rect(header);
  rig.h().right_click(h.cx(), h.cy());
  rig.h().settle();
  if (!rig.bay().context_menu_open()) return;
  std::vector<size_t> choices;
  const auto items = rig.bay().context_menu_items();
  for (size_t i = 0; i < items.size(); ++i) {
    if (items[i].separator) continue;
    if (items[i].label == "OPEN MODES EDITOR" || items[i].label == "OPEN TABLE EDITOR" ||
        items[i].label == "OPEN BANDS EDITOR" || items[i].label == "OPEN CURVE EDITOR")
      continue;
    choices.push_back(i);
  }
  if (choices.empty()) {
    rig.h().tap(ImGuiKey_Escape);
    return;
  }
  const size_t pick = choices[rng() % choices.size()];
  rig.h().click("patchbay/menu/item/" + std::to_string(pick));
  rig.h().settle();
}

void drag_visible_param(WindowRig& rig, std::mt19937& rng, uint32_t id) {
  if (rig.app().bay() != pmo::ui::chrome::Bay::Patch) rig.h().tap(ImGuiKey_2);
  rig.h().settle();
  const std::string prefix = "patchbay/box/" + std::to_string(id) + "/param/";
  std::vector<std::string> controls;
  for (const std::string& n : rig.h().names())
    if (n.rfind(prefix, 0) == 0 && (n.ends_with("/svg") || n.ends_with("/track"))) controls.push_back(n);
  if (controls.empty()) return;
  const Rect r = rig.rect(controls[rng() % controls.size()]);
  const float dy = float(int(rng() % 31) - 15);
  if (dy == 0.0f) return;
  rig.h().drag(r.cx(), r.cy(), r.cx(), r.cy() + dy, 4);
  rig.h().settle();
}

void drag_control_bay(WindowRig& rig, std::mt19937& rng) {
  if (rig.app().bay() != pmo::ui::chrome::Bay::Control) rig.h().tap(ImGuiKey_1);
  rig.h().settle();
  if (!rig.has("controlbay/control/0/svg")) return;
  const Rect r = rig.rect("controlbay/control/0/svg");
  const float dy = float(int(rng() % 41) - 20);
  if (dy == 0.0f) return;
  rig.h().drag(r.cx(), r.cy(), r.cx(), r.cy() + dy, 4);
  rig.h().settle();
}

void click_file(WindowRig& rig, const char* button) {
  rig.click_file(button);
  rig.h().settle();
  if (rig.has("file/question/confirm")) rig.h().click("file/question/confirm");
  rig.h().settle();
}

void save_load(WindowRig& rig, std::mt19937& rng, const std::string& tmp_file, const std::string& other_patch) {
  if (rng() % 2 == 0) {
    rig.app().set_file_path(tmp_file);
    click_file(rig, "file/save");
    if (!read_file(tmp_file).empty()) {
      rig.app().set_file_path(tmp_file);
      click_file(rig, "file/open");
    }
  } else {
    rig.app().set_file_path(other_patch);
    click_file(rig, "file/open");
  }
}

}

TEST_CASE("T16 lost work: 2,000 fixed-seed random UI actions round-trip save/reload and undo to the first Patch") {
  const auto started = std::chrono::steady_clock::now();
  const std::string dir = std::string(PMO_TEST_TMP_DIR) + "/t16_lost_work";
  std::filesystem::create_directories(dir);
  const std::string other_patch = std::string(PMO_FIXTURES_DIR) + "/reopen.json";
  const auto seeds = {uint32_t{0x5EED1234u}, uint32_t{0xC0FFEEu}};
  int total = 0;
  int edits = 0;
  for (uint32_t seed : seeds) {
    WindowRig rig(800, 500, 1.0f, ThemeMode::Light, "#C93B2B", 3000, false);
    REQUIRE(rig.load_fixture("bypass.json"));
    rig.h().settle();
    const std::string first = rig.saved();
    const std::string tmp_file = dir + "/state_" + std::to_string(seed) + ".json";
    std::mt19937 rng(seed);
    std::string timeline_tip = first;
    for (int step = 0; step < 1000; ++step) {
      const std::string before = rig.saved();
      const size_t undo_before = rig.history().undo_depth();
      const size_t redo_before = rig.history().redo_depth();
      const auto ids = live_modules(rig);
      if (!ids.empty()) rig.select_module(ids[rng() % ids.size()]);
      const uint32_t roll = rng() % 26;
      const uint32_t action = roll < 20 ? roll : uint32_t(9 + (roll % 2) * 7);
      switch (action) {
        case 0: {
          const auto ids = live_modules(rig);
          if (!ids.empty()) rig.select_module(ids[rng() % ids.size()]);
          break;
        }
        case 1: rig.h().tap(ImGuiKey_D); break;
        case 2: rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Z); break;
        case 3: rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_Y); break;
        case 4:
          rig.h().press(ImGuiMod_Shift);
          rig.h().tap(ImGuiKey_D);
          rig.h().release(ImGuiMod_Shift);
          rig.h().settle();
          break;
        case 5: rig.h().tap(ImGuiKey_Delete); break;
        case 6: rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_C); break;
        case 7: rig.h().chord(ImGuiMod_Ctrl, ImGuiKey_V); break;
        case 8: open_modal(rig, rng); break;
        case 9: {
          const auto ids = live_modules(rig);
          if (!ids.empty()) module_menu(rig, rng, ids[rng() % ids.size()]);
          break;
        }
        case 10:
          rig.h().press(ImGuiMod_Shift);
          rig.h().tap(ImGuiKey_A);
          rig.h().release(ImGuiMod_Shift);
          rig.h().settle();
          break;
        case 11: rig.h().tap(ImGuiKey_A); break;
        case 12: rig.h().tap(ImGuiKey_Home); break;
        case 13: rig.h().tap(ImGuiKey_1); break;
        case 14: rig.h().tap(ImGuiKey_2); break;
        case 15: drag_control_bay(rig, rng); break;
        case 16: {
          const auto ids = live_modules(rig);
          if (!ids.empty()) drag_visible_param(rig, rng, ids[rng() % ids.size()]);
          break;
        }
        case 17: module_menu(rig, rng, 2); break;
        case 18: save_load(rig, rng, tmp_file, other_patch); break;
        case 19:
          if (rig.bay().context_menu_open()) rig.bay().close_context_menu();
          if (rig.bay().add_module_modal_open()) rig.bay().close_add_module_modal();
          if (rig.has("modetable/close")) rig.h().click("modetable/close");
          if (rig.has("wavetable/close")) rig.h().click("wavetable/close");
          rig.h().tap(ImGuiKey_Escape);
          break;
      }
      rig.h().settle();
      const std::string saved = rig.saved();
      if (saved != before) ++edits;
      if (rig.history().redo_depth() == 0) timeline_tip = saved;
      pmo::Patch reloaded;
      const pmo::LoadResult load = pmo::load_patch(saved, pmo::Registry::global(), reloaded);
      REQUIRE_MESSAGE(load.ok, load.error);
      REQUIRE(pmo::save_patch(reloaded) == saved);
      const bool history_unchanged =
          rig.history().undo_depth() == undo_before && rig.history().redo_depth() == redo_before;
      if (saved != before || !history_unchanged) {
        while (rig.history().undo()) {}
        REQUIRE(rig.saved() == first);
        while (rig.history().redo()) {}
        REQUIRE(rig.saved() == timeline_tip);
      }
      ++total;
    }
  }
  CHECK(total == 2000);
  CHECK(edits > 500);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
  std::printf("BENCH t16_lost_work actions=%d edits=%d ms=%.1f\n", total, edits, ms);
}
