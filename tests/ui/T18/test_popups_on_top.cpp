// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"
#include "../T8/fake_audio_midi_host.h"

#include <settings/accent_picker.h>
#include <tad/dialogs.h>
#include <tad/focus.h>
#include <tad/popups.h>

using namespace t18test;
using t17test::Harness;

namespace {

struct Shown {
  std::vector<std::string> options;
  std::vector<std::string> icons;
  IconCategory category = IconCategory::Ui;
  int selected = 0;
  Rect viewport{};
};

int wrong_pixels(const WindowRig& rig, const Harness& alone, const Rect& r) {
  int wrong = 0;
  for (int y = int(std::ceil(r.y0)); y < int(r.y1); ++y)
    for (int x = int(std::ceil(r.x0)); x < int(r.x1); ++x) {
      const pmo::gui::Rgba a = rig.px(x, y);
      const pmo::gui::Rgba b = alone.ui().image().at(x, y);
      if (std::abs(a.r - b.r) > 2 || std::abs(a.g - b.g) > 2 || std::abs(a.b - b.b) > 2) ++wrong;
    }
  return wrong;
}

std::vector<const pmo::ModuleInfo*> all_modules() {
  pmo::ensure_builtin_modules();
  std::vector<const pmo::ModuleInfo*> out;
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries()) out.push_back(entry.info);
  return out;
}

int differing_pixels(const WindowRig& a, const WindowRig& b, const Rect& r) {
  int wrong = 0;
  for (int y = int(std::ceil(r.y0)); y < int(r.y1); ++y)
    for (int x = int(std::ceil(r.x0)); x < int(r.x1); ++x) {
      const pmo::gui::Rgba p = a.px(x, y);
      const pmo::gui::Rgba q = b.px(x, y);
      if (std::abs(p.r - q.r) > 2 || std::abs(p.g - q.g) > 2 || std::abs(p.b - q.b) > 2) ++wrong;
    }
  return wrong;
}

void check_same_popup(WindowRig& busy, WindowRig& empty, const std::string& name) {
  CAPTURE(name);
  REQUIRE(busy.has(name));
  REQUIRE(empty.has(name));
  const Rect r = busy.rect(name);
  CHECK(r.x0 == doctest::Approx(empty.rect(name).x0));
  CHECK(r.y0 == doctest::Approx(empty.rect(name).y0));
  CHECK(r.h() == doctest::Approx(empty.rect(name).h()));
  CHECK(differing_pixels(busy, empty, r) == 0);
}

ThemeMode mode_of(WindowRig& rig) { return rig.h().theme().mode(); }

void check_list(WindowRig& rig, const std::string& trigger, const Shown& shown) {
  CAPTURE(trigger);
  const Rect popup = rig.rect(trigger + "/popup");
  const Rect rect = rig.rect(trigger);
  Harness alone(rig.width(), rig.height(), 1.0f, mode_of(rig));
  DropdownState state;
  while (!rig.has(trigger + "/option/" + std::to_string(state.scroll_first))) REQUIRE(++state.scroll_first < 200);
  state.open = true;
  state.active = shown.selected;
  int selected = shown.selected;
  alone.set_scene([&] {
    draw_dropdown("alone", rect, shown.options, &selected, state, alone.theme(), alone.fonts(), shown.viewport, false,
                  shown.icons.empty() ? nullptr : &shown.icons, shown.category);
  });
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  alone.move(mouse.x, mouse.y);
  const Rect want = alone.rect("alone/popup");
  CHECK(want.x0 == doctest::Approx(popup.x0));
  CHECK(want.y0 == doctest::Approx(popup.y0));
  CHECK(want.y1 == doctest::Approx(popup.y1));
  CHECK(wrong_pixels(rig, alone, popup) == 0);
}

bool open_list(WindowRig& rig, const std::string& trigger) {
  const Rect r = rig.rect(trigger);
  if (r.w() <= 0.0f || r.y1 > float(rig.height()) - 10.0f) return false;
  rig.click(trigger);
  rig.settle();
  return rig.has(trigger + "/popup");
}

void close_list(WindowRig& rig, const std::string& trigger) {
  rig.tap(ImGuiKey_Escape);
  REQUIRE_FALSE(rig.has(trigger + "/popup"));
}

std::string slug(std::string text) {
  for (char& ch : text) ch = std::isalnum(static_cast<unsigned char>(ch)) ? char(std::tolower(static_cast<unsigned char>(ch))) : '-';
  return text;
}

Shown shown_of(WindowRig& rig, uint32_t module, const pmo::ParamInfo& p, bool icons) {
  Shown out;
  for (const char* option : p.options) out.options.emplace_back(option);
  const pmo::PatchModule* m = rig.ed().find_module(module);
  const auto it = m->params.find(p.id);
  out.selected = int(std::lround(it == m->params.end() ? double(p.def) : it->second));
  out.viewport = rig.h().viewport();
  const bool response = m->type == "filter" && std::string_view(p.id) == "response";
  const bool shape = m->type == "lfo" && std::string_view(p.id) == "shape";
  if (icons && (response || shape)) {
    out.category = response ? IconCategory::Filter : IconCategory::Lfo;
    for (const std::string& option : out.options) out.icons.push_back(slug(option));
  }
  return out;
}

Shown plain(WindowRig& rig, std::vector<std::string> options, int selected) {
  return {std::move(options), {}, IconCategory::Ui, selected, rig.h().viewport()};
}

}

TEST_CASE("T18 every open list in the Inspector and in a Module box hides what is behind it") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    int inspected = 0, boxed = 0;
    for (const pmo::ModuleInfo* info : all_modules()) {
      CAPTURE(info->type);
      bool choice = false;
      for (const pmo::ParamInfo& p : info->params) choice = choice || p.unit == pmo::Unit::Choice;
      if (!choice) continue;
      WindowRig rig(1280, 1300, 1.0f, mode);
      const uint32_t id = rig.ed().add_module(info->type, 80.0f, 60.0f);
      REQUIRE(id != 0);
      REQUIRE(rig.ed().add_module(info->type, 80.0f, 700.0f) != 0);
      rig.settle();
      rig.bay().set_view({0.0f, 0.0f, 1.0f});
      rig.select_module(id);
      const Rect stage = rig.app().stage_rect(float(rig.width()), float(rig.height()), rig.h().theme());
      for (const pmo::ParamInfo& p : info->params) {
        if (p.unit != pmo::Unit::Choice) continue;
        const std::string row = std::string("inspector/param/") + p.id + "/control";
        if (open_list(rig, row)) {
          check_list(rig, row, shown_of(rig, id, p, false));
          close_list(rig, row);
          ++inspected;
        }
        const std::string control = box(id) + "/param/" + p.id;
        if (!rig.has(control)) continue;
        if (open_list(rig, control)) {
          Shown shown = shown_of(rig, id, p, true);
          shown.viewport = stage;
          check_list(rig, control, shown);
          close_list(rig, control);
          ++boxed;
        }
      }
    }
    CHECK(inspected > 5);
    CHECK(boxed > 5);
  }
}

TEST_CASE("T18 the open lists of a Control, of Patch Settings and of Settings hide what is behind them") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    t8test::FakeAudioMidiHost host;
    WindowRig rig(1280, 800, 1.0f, mode, "#C93B2B", 60, true, &host);
    load_synth(rig);
    const uint32_t filter = rig.ed().add_module("analog_filter", 100.0f, 600.0f);
    REQUIRE(filter != 0);
    REQUIRE(rig.ed().expose(filter, "cutoff") >= 0);
    rig.select_module(filter);

    rig.click("inspector/tabs_switcher/seg/1");
    REQUIRE(open_list(rig, "inspector/patch_settings/block"));
    check_list(rig, "inspector/patch_settings/block",
               plain(rig, {"1 SAMPLES", "2 SAMPLES", "4 SAMPLES", "8 SAMPLES", "16 SAMPLES", "32 SAMPLES", "64 SAMPLES"},
                     4));
    close_list(rig, "inspector/patch_settings/block");

    rig.click("inspector/tabs_switcher/seg/2");
    for (const AudioMidiRow& row : host.rows()) {
      const std::string trigger = "settings/app/" + row.key;
      REQUIRE(open_list(rig, trigger));
      Shown shown = plain(rig, {}, 0);
      for (const AudioMidiOption& option : row.options) shown.options.push_back(option.label);
      check_list(rig, trigger, shown);
      close_list(rig, trigger);
    }

    rig.click("inspector/tabs_switcher/seg/0");
    rig.tap(ImGuiKey_1);
    REQUIRE(rig.app().bay() == chrome::Bay::Control);
    REQUIRE(open_list(rig, "inspector/control/curve_control"));
    check_list(rig, "inspector/control/curve_control", plain(rig, {"LINEAR", "LOG", "EXP"}, 0));
    close_list(rig, "inspector/control/curve_control");
    REQUIRE(open_list(rig, "inspector/control/widget_control"));
    close_list(rig, "inspector/control/widget_control");
  }
}

TEST_CASE("T18 the open lists of the Control Bay hide what is behind them") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    WindowRig rig(1280, 800, 1.0f, mode);
    load_synth(rig);
    const uint32_t filter = rig.ed().add_module("analog_filter", 100.0f, 600.0f);
    for (const char* param : {"model", "cutoff"}) rig.ed().expose(filter, param);
    const uint32_t second = rig.ed().add_module("filter", 300.0f, 900.0f);
    REQUIRE(rig.ed().expose(second, "response") >= 0);
    const uint32_t lfo = rig.ed().add_module("lfo", 0.0f, 900.0f);
    REQUIRE(lfo != 0);
    REQUIRE(rig.ed().set_param(lfo, "sync", 1.0));
    rig.ed().expose(lfo, "shape");
    rig.settle();
    rig.tap(ImGuiKey_1);
    int opened = 0;
    for (const pmo::ExposedControl control : rig.ed().patch().exposed) {
      const std::string trigger = "controlbay/control/" + std::to_string(control.slot);
      const pmo::ParamInfo* p = rig.ed().param_info(control.module, control.param);
      if (p->unit != pmo::Unit::Choice || !open_list(rig, trigger)) continue;
      check_list(rig, trigger, shown_of(rig, control.module, *p, false));
      close_list(rig, trigger);
      ++opened;
    }
    CHECK(opened >= 2);
    const std::string base = "controlbay/lfo/" + std::to_string(lfo);
    REQUIRE(open_list(rig, base + "/shape"));
    check_list(rig, base + "/shape", shown_of(rig, lfo, *rig.ed().param_info(lfo, "shape"), true));
    close_list(rig, base + "/shape");
    REQUIRE(open_list(rig, base + "/division"));
    close_list(rig, base + "/division");
  }
}

TEST_CASE("T18 menus, the Add list, dialogs and tooltips look the same over a full Patch and over an empty one") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    WindowRig busy(1280, 800, 1.0f, mode);
    WindowRig empty(1280, 800, 1.0f, mode);
    load_synth(busy);
    busy.fit();
    const auto both = [&](const std::function<void(WindowRig&)>& act) {
      act(busy);
      act(empty);
    };
    const Rect zoom = busy.rect("patchbay/zoom_pill");
    both([&](WindowRig& r) { r.move(400.0f, 200.0f); r.tap(ImGuiKey_Tab); });
    check_same_popup(busy, empty, "patchbay/add_modal");
    both([](WindowRig& r) { r.tap(ImGuiKey_Escape); });

    both([&](WindowRig& r) { r.move(zoom.cx(), zoom.cy()); });
    REQUIRE(busy.has("patchbay/zoom_tooltip"));
    const Rect tip = busy.rect("patchbay/zoom_tooltip");
    busy.bay().set_view({tip.cx() - 300.0f, tip.cy() - 300.0f, busy.bay().view().zoom});
    busy.settle();
    empty.bay().set_view(busy.bay().view());
    empty.settle();
    check_same_popup(busy, empty, "patchbay/zoom_tooltip");

    const Rect handle = busy.rect("inspector/handle");
    both([&](WindowRig& r) { r.move(handle.cx(), handle.cy()); });
    check_same_popup(busy, empty, "inspector/handle_tooltip");
  }
}

TEST_CASE("T18 the accent popover and the folder dialog hide the Settings behind them") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    t8test::FakeAudioMidiHost host;
    WindowRig rig(1280, 800, 1.0f, mode, "#C93B2B", 60, true, &host);
    WindowRig plugin(1280, 800, 1.0f, mode);
    const auto both = [&](const std::function<void(WindowRig&)>& act) {
      act(rig);
      act(plugin);
    };
    both([](WindowRig& r) { r.click("inspector/tabs_switcher/seg/2"); });
    rig.click("settings/app/accent");
    REQUIRE(rig.has("settings/app/accent/picker"));
    Harness alone(1280, 800, 1.0f, mode);
    AccentPickerState state;
    open_accent_picker(state, "#C93B2B");
    state.trigger_rect = rig.rect("settings/app/accent");
    alone.set_scene([&] {
      draw_accent_popover("alone", state, "#C93B2B", alone.theme(), alone.fonts(), alone.viewport());
    });
    alone.settle();
    CHECK(wrong_pixels(rig, alone, rig.rect("settings/app/accent/picker")) == 0);
    rig.tap(ImGuiKey_Escape);

    both([](WindowRig& r) { r.click("settings/app/folder_button"); });
    both([](WindowRig& r) { r.move(100.0f, 700.0f); });
    check_same_popup(rig, plugin, "settings/app/folder_dialog");
  }
}

namespace {

bool nothing_focused() { return ImGui::GetCurrentContext()->NavId == 0 || !focus_ring_visible(); }

void check_quiet(WindowRig& rig, const std::string& what, const std::string& opener = {}) {
  CAPTURE(what);
  rig.settle();
  rig.move(3.0f, float(rig.height()) - 3.0f);
  for (const std::string& name : rig.h().names()) {
    if (name == opener) continue;
    const Rect r = rig.rect(name);
    if (r.w() < 8.0f || r.h() < 8.0f || r.w() > 400.0f) continue;
    CAPTURE(name);
    CHECK_FALSE(ring_around(rig, r));
  }
  if (opener.empty()) CHECK(nothing_focused());
}

}

TEST_CASE("T18 Tab on the canvas only opens the Add list, and closing any popup leaves no focus ring") {
  WindowRig rig(1280, 800);
  load_synth(rig);
  rig.fit();
  const Rect stage = uncovered(rig);
  const ImVec2 bare(stage.x0 + 20.0f, stage.y0 + 20.0f);
  const auto click_canvas = [&] { rig.click(bare.x, bare.y); };

  click_canvas();
  rig.tap(ImGuiKey_Tab);
  REQUIRE(rig.has("patchbay/add_modal"));
  const Rect search = rig.rect("patchbay/add_modal/search");
  CHECK_FALSE(ring_around(rig, search));
  const Color accent = rig.h().theme().colors().color.accent;
  for (int d = -3; d <= 3; ++d) CHECK_FALSE(pixel_is(rig, int(search.cx()), int(search.y1) + d, accent));
  rig.type("filter");
  rig.tap(ImGuiKey_Enter);
  REQUIRE(rig.ed().patch().modules.size() == 7);
  check_quiet(rig, "Add list, Return");

  for (const ImGuiKey key : {ImGuiKey_Escape, ImGuiKey_Tab}) {
    click_canvas();
    rig.tap(ImGuiKey_Tab);
    REQUIRE(rig.has("patchbay/add_modal"));
    rig.tap(ImGuiKey_DownArrow);
    rig.tap(key);
    REQUIRE_FALSE(rig.has("patchbay/add_modal"));
    check_quiet(rig, "Add list, closed by a key");
  }
  rig.tap(ImGuiKey_Tab);
  rig.click(bare.x + 700.0f, bare.y);
  REQUIRE_FALSE(rig.has("patchbay/add_modal"));
  check_quiet(rig, "Add list, click outside");

  for (const bool by_key : {true, false}) {
    rig.right_click(bare.x, bare.y);
    REQUIRE(rig.has("patchbay/menu"));
    rig.tap(ImGuiKey_DownArrow);
    if (by_key) rig.tap(ImGuiKey_Escape);
    else rig.click(bare.x + 600.0f, bare.y);
    REQUIRE_FALSE(rig.has("patchbay/menu"));
    check_quiet(rig, "Context menu");
  }

  const uint32_t filter = rig.ed().add_module("analog_filter", 100.0f, 600.0f);
  rig.select_module(filter);
  for (const std::string& trigger : {std::string("inspector/param/model/control"), box(filter) + "/param/model"}) {
    if (!open_list(rig, trigger)) continue;
    rig.tap(ImGuiKey_DownArrow);
    rig.tap(ImGuiKey_Tab);
    CHECK(rig.has(trigger + "/popup"));
    CHECK_FALSE(rig.has("patchbay/add_modal"));
    rig.tap(ImGuiKey_Enter);
    REQUIRE_FALSE(rig.has(trigger + "/popup"));
    check_quiet(rig, trigger + ", Return", trigger);
    click_canvas();
    rig.select_module(filter);
    REQUIRE(open_list(rig, trigger));
    rig.click(trigger + "/option/0");
    REQUIRE_FALSE(rig.has(trigger + "/popup"));
    check_quiet(rig, trigger + ", click", trigger);
  }

  FakePanel panel;
  rig.v14().set_file_panel(panel.panel());
  const std::filesystem::path other = fresh_dir("question") / "other.json";
  std::ofstream(other) << rig.saved();
  rig.app().set_file_path(other.string());
  rig.app().request_save();
  rig.settle();
  REQUIRE(rig.app().file_question_open());
  rig.tap(ImGuiKey_Escape);
  REQUIRE_FALSE(rig.app().file_question_open());
  check_quiet(rig, "File question");
}
