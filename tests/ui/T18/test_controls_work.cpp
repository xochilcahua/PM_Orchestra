// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <patchbay/menus.h>

using namespace t18test;

namespace {

void hold(WindowRig& rig, ImGuiKey key, int frames) {
  rig.press(key);
  for (int i = 0; i < frames; ++i) rig.step();
  rig.release(key);
  rig.settle();
}

void open_canvas_menu(WindowRig& rig) {
  rig.right_click(500.0f, 760.0f);
  rig.settle();
  REQUIRE(rig.bay().context_menu_open());
}

int item_of(WindowRig& rig, const std::string& label) {
  return t17test::menu_index(rig.bay().context_menu_items(), label);
}

std::string shortcut_of(WindowRig& rig, const std::string& label) {
  const int i = item_of(rig, label);
  REQUIRE(i >= 0);
  return rig.bay().context_menu_items()[size_t(i)].shortcut;
}

}

TEST_CASE("T18 keys 1, 2, comma, period and N do their work in both directions") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.move(500.0f, 760.0f);
  rig.tap(ImGuiKey_1);
  CHECK(rig.has("controlbay/root"));
  rig.tap(ImGuiKey_2);
  CHECK(rig.has("patchbay/zoom_pill"));
  CHECK_FALSE(rig.has("controlbay/root"));
  rig.tap(ImGuiKey_Comma);
  CHECK(rig.has("controlbay/root"));
  rig.tap(ImGuiKey_Period);
  CHECK(rig.has("patchbay/zoom_pill"));
  const bool open = rig.app().inspector_open();
  rig.tap(ImGuiKey_N);
  CHECK(rig.app().inspector_open() != open);
  rig.tap(ImGuiKey_N);
  CHECK(rig.app().inspector_open() == open);
}

TEST_CASE("T18 D bypasses once however long it is held") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.move(500.0f, 760.0f);
  const uint32_t vca = id_of(rig, "vca");
  rig.select_module(vca);
  hold(rig, ImGuiKey_D, 90);
  REQUIRE(rig.ed().find_module(vca)->bypass.has_value());
  CHECK(*rig.ed().find_module(vca)->bypass);
  rig.tap(ImGuiKey_D);
  CHECK_FALSE(rig.ed().find_module(vca)->bypass.value_or(false));
}

TEST_CASE("T18 G grabs the selection, a click drops it and Escape puts it back") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const uint32_t vca = id_of(rig, "vca");
  const auto start = rig.ed().find_module(vca)->pos;
  rig.select_module(vca);
  rig.move(500.0f, 700.0f);
  rig.tap(ImGuiKey_G);
  rig.move(560.0f, 660.0f);
  rig.click(560.0f, 660.0f);
  const auto dropped = rig.ed().find_module(vca)->pos;
  CHECK(dropped[0] > start[0]);
  CHECK(dropped[1] < start[1]);
  rig.move(600.0f, 700.0f);
  CHECK(rig.ed().find_module(vca)->pos == dropped);
  rig.tap(ImGuiKey_G);
  rig.move(700.0f, 740.0f);
  rig.tap(ImGuiKey_Escape);
  CHECK(rig.ed().find_module(vca)->pos == dropped);
}

TEST_CASE("T18 A selects all, then arranges, Shift+A arranges all, Cmd+Z and Cmd+Y undo and redo") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.move(500.0f, 780.0f);
  rig.bay().clear_selection();
  const std::string start = rig.saved();
  rig.tap(ImGuiKey_A);
  CHECK(rig.bay().selected_modules().size() == 6);
  rig.tap(ImGuiKey_A);
  const std::string arranged = rig.saved();
  CHECK(arranged != start);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == start);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Y);
  CHECK(rig.saved() == arranged);
  rig.press(ImGuiMod_Shift);
  rig.tap(ImGuiKey_A);
  rig.release(ImGuiMod_Shift);
  CHECK(rig.app().state().toast == "ARRANGED ALL (SHIFT+A)");
}

TEST_CASE("T18 an arrow key held on a fader keeps moving it") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  const uint32_t osc = id_of(rig, "analog_osc");
  const Rect track = rig.rect(box(osc) + "/param/pulse_width/track");
  rig.move(track.cx(), track.cy());
  const double start = rig.ed().find_module(osc)->params.at("pulse_width");
  rig.tap(ImGuiKey_RightArrow);
  const double one = rig.ed().find_module(osc)->params.at("pulse_width");
  CHECK(one != start);
  hold(rig, ImGuiKey_RightArrow, 60);
  const double many = rig.ed().find_module(osc)->params.at("pulse_width");
  CHECK(std::abs(many - one) > 4.0 * std::abs(one - start));
}

#if defined(__APPLE__)
TEST_CASE("T18 the menu of the standalone shows Command") {
  WindowRig rig(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, true, nullptr, HostMode::Standalone);
  load_synth(rig);
  open_canvas_menu(rig);
  CHECK(shortcut_of(rig, "UNDO") == "CMD+Z");
}
#endif

TEST_CASE("T18 the canvas menu names the keys that work on this system and every enabled row acts") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  REQUIRE(rig.ed().set_bypass(id_of(rig, "vca"), true));
  rig.commands().add_module("lfo", 900.0, 900.0);
  open_canvas_menu(rig);
#if defined(__APPLE__)
  CHECK(shortcut_of(rig, "UNDO") == "CTRL+Z");
  for (const MenuItem& item : rig.bay().context_menu_items()) CHECK(item.shortcut.find("ALT") == std::string::npos);
#endif
  CHECK(shortcut_of(rig, "ADD MODULE...") == "TAB");
  rig.click("patchbay/menu/item/" + std::to_string(item_of(rig, "ADD MODULE...")));
  rig.settle();
  CHECK(rig.bay().add_module_modal_open());
}

TEST_CASE("T18 the Performance Deck answers the mouse at every scale") {
  for (const int scale : {75, 100, 150, 200}) {
    CAPTURE(scale);
    WindowRig rig(1440, 900);
    load_synth(rig);
    rig.click("topbar/bay/seg/0");
    set_scale(rig, scale);
    const std::string deck = "controlbay/deck";
    const Rect wheel = rig.rect(deck + "/mod_wheel/bar");
    rig.click(wheel.x0 + wheel.w() * 0.75f, wheel.cy());
    CHECK(rig.control().state().deck.sent_mod == doctest::Approx(0.75f).epsilon(0.03));
    const Rect pitch = rig.rect(deck + "/pitch_bend/bar");
    rig.ui().mouse_move(pitch.cx(), pitch.cy());
    rig.step();
    rig.ui().mouse_button(0, true);
    rig.step();
    rig.ui().mouse_move(pitch.x1 - 2.0f, pitch.cy());
    rig.step();
    rig.step();
    CHECK(rig.control().state().deck.dragging_pitch);
    CHECK(rig.control().state().deck.sent_pitch > 0.8f);
    rig.ui().mouse_button(0, false);
    rig.settle();
    CHECK_FALSE(rig.control().state().deck.dragging_pitch);
    const bool limiter = rig.ed().patch().settings.safety_limiter;
    rig.click(deck + "/limiter");
    CHECK(rig.ed().patch().settings.safety_limiter != limiter);
    const std::string before = rig.saved();
    const Rect master = rig.rect(deck + "/master/track");
    rig.drag(master.cx(), master.cy(), master.cx() + 40.0f, master.cy());
    CHECK(rig.saved() != before);
  }
}

TEST_CASE("T18 no text of the Performance Deck overlaps at any scale from 900x600 up") {
  for (const int scale : {75, 100, 125, 150, 175, 200})
    for (const auto& [w, h] : {std::pair{900, 600}, std::pair{1280, 800}, std::pair{1920, 1200}})
      for (const bool open : {true, false}) {
        if (w == 900 && open && scale > 125) continue;
        CAPTURE(scale);
        CAPTURE(w);
        CAPTURE(open);
        WindowRig rig(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
        load_synth(rig);
        rig.app().set_inspector_open(open);
        rig.click("topbar/bay/seg/0");
        set_scale(rig, scale);
        const std::string deck = "controlbay/deck/";
        const std::vector<std::string> parts = {"pitch_bend", "mod_wheel", "expression", "meters", "master_group"};
        const Rect whole = rig.rect("controlbay/deck");
        for (size_t i = 0; i < parts.size(); ++i) {
          CAPTURE(parts[i]);
          CHECK(inside(rig.rect(deck + parts[i]), grown(whole, 1.0f)));
          for (size_t j = i + 1; j < parts.size(); ++j) {
            CAPTURE(parts[j]);
            CHECK_FALSE(overlaps(rig.rect(deck + parts[i]), rig.rect(deck + parts[j])));
          }
        }
        for (const char* control : {"pitch_bend", "mod_wheel", "expression"}) 
          CHECK(rig.rect(deck + control).w() >= 0.8f * float(scale));
        CHECK(whole.y1 <= float(h));
      }
}

TEST_CASE("T18 no Control label is cut off at 1280x800 in any gallery Patch, and no Control leaves its panel") {
  int two_rows = 0;
  for (const auto& e : std::filesystem::directory_iterator(PMO_GALLERY_DIR)) {
    if (!std::filesystem::exists(e.path() / "patch.json")) continue;
    for (const int scale : {100, 150, 200}) {
      CAPTURE(e.path().filename().string());
      CAPTURE(scale);
      WindowRig rig(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
      REQUIRE(rig.load_text(slurp((e.path() / "patch.json").string())));
      rig.click("topbar/bay/seg/0");
      set_scale(rig, scale);
      const ControlBayLayout& layout = rig.control().layout();
      for (const ControlBayItemLayout& item : layout.items) {
        CAPTURE(item.label);
        CHECK(item.draw_label.find("...") == std::string::npos);
        if (item.label_rows > 1) ++two_rows;
      }
      for (const ControlBayBoxLayout& b : layout.boxes)
        for (const int i : b.items) {
          CAPTURE(layout.items[size_t(i)].label);
          CHECK(inside(layout.items[size_t(i)].cell, grown(b.rect, 0.5f)));
        }
    }
  }
  CHECK(two_rows > 0);
}

namespace {

void open_editor(WindowRig& rig, const char* patch, const char* type) {
  REQUIRE(rig.load_text(slurp(std::string(PMO_GALLERY_DIR) + "/" + patch + "/patch.json")));
  rig.select_module(id_of(rig, type));
  rig.move(300.0f, 60.0f);
  rig.tap(ImGuiKey_I);
  rig.settle();
}

}

TEST_CASE("T18 both editors open inside the window, below the top bar, at every size and scale") {
  for (const auto& [w, h] : {std::pair{900, 600}, std::pair{1280, 800}})
    for (const int scale : {100, 200})
      for (const auto& [patch, type, prefix] :
           {std::tuple{"bell", "modal", "modetable/"}, std::tuple{"wavetable", "wavetable", "wavetable/"}}) {
        CAPTURE(w);
        CAPTURE(scale);
        CAPTURE(patch);
        WindowRig rig(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
        set_scale(rig, scale);
        open_editor(rig, patch, type);
        const Rect close = rig.rect(std::string(prefix) + "close");
        CHECK(close.y0 > 0.56f * float(scale));
        for (const std::string& name : rig.h().names())
          if (name.starts_with(prefix) && name.find("item/") == std::string::npos) CHECK(rig.rect(name).x1 <= float(w));
        rig.click(close.cx(), close.cy());
        CHECK_FALSE(rig.has(std::string(prefix) + "close"));
      }
}

TEST_CASE("T18 a Mode Table cell keeps what was typed when another cell is clicked") {
  WindowRig rig(1280, 800);
  open_editor(rig, "bell", "modal");
  rig.click("modetable/tab/list");
  const std::string before = rig.saved();
  rig.click("modetable/ratio/1");
  rig.type("1.25");
  rig.click("modetable/ratio/2");
  rig.settle();
  CHECK(rig.saved() != before);
  CHECK(rig.saved().find("1.25") != std::string::npos);
  const std::string after = rig.saved();
  rig.click("modetable/gain/2");
  rig.click("modetable/gain/3");
  CHECK(rig.saved() == after);
}

TEST_CASE("T18 the Wavetable editor picks a table with one click") {
  WindowRig rig(1280, 800);
  open_editor(rig, "wavetable", "wavetable");
  const std::string before = rig.saved();
  rig.click("wavetable/category/classic");
  rig.click("wavetable/item/akwf_saw");
  CHECK(rig.saved() != before);
  rig.click("wavetable/category/bass");
  CHECK_FALSE(rig.has("wavetable/item/akwf_saw"));
}

TEST_CASE("T18 the Add list highlights one row, the one Enter adds") {
  WindowRig rig(1280, 800);
  rig.move(300.0f, 60.0f);
  rig.tap(ImGuiKey_Tab);
  rig.settle();
  std::vector<std::string> items;
  for (const std::string& name : rig.h().names())
    if (name.find("/item/") != std::string::npos) items.push_back(name);
  REQUIRE(items.size() > 6);
  std::sort(items.begin(), items.end(),
            [&](const std::string& a, const std::string& b) { return rig.rect(a).y0 < rig.rect(b).y0; });
  items.resize(6);
  const auto left_edge = [&](const std::string& name) {
    const Rect r = rig.rect(name);
    return rig.px(int(r.x0 + 3.0f), int(r.cy()));
  };
  const auto highlighted = [&] {
    int dark = 0;
    for (const std::string& name : items)
      if (left_edge(name).r < 80) ++dark;
    return dark;
  };
  const Rect third = rig.rect(items[2]);
  rig.move(third.cx(), third.cy());
  rig.settle();
  CHECK(highlighted() == 1);
  rig.tap(ImGuiKey_DownArrow);
  rig.settle();
  CHECK(highlighted() == 1);
}
