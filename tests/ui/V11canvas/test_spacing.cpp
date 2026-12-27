// SPDX-License-Identifier: GPL-3.0-or-later
#include "fresh.h"

#include <pmo/patch.h>

#include <chrono>
#include <fstream>

using namespace t18test;

namespace {

constexpr const char* kSlider = "inspector/layout_spacing";
const std::string kTrack = std::string(kSlider) + "/track";

using Places = std::vector<ModulePlace>;

Places places(WindowRig& rig) { return module_places(rig.ed().patch()); }

void store_layout_spacing(int percent) {
  AppSettings settings;
  settings.layout_spacing = percent;
  save_user_settings(settings);
}

int stored() { return load_user_settings().settings.layout_spacing; }

struct SpacingRig {
  struct Before {
    explicit Before(int percent) { store_layout_spacing(percent); }
  } before;
  WindowRig rig;
  explicit SpacingRig(int percent = 50, bool rasterize = true)
      : before(percent), rig(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, rasterize) {}
};

struct Drag {
  WindowRig& rig;
  Rect track;
  explicit Drag(WindowRig& r) : rig(r), track(r.rect(kTrack)) {
    rig.move(track.cx(), track.cy());
    rig.ui().mouse_button(0, true);
    rig.step();
  }
  void to(float percent) {
    rig.ui().mouse_move(track.cx() + (percent - 50.0f) / 100.0f * track.w() * 0.95f, track.cy());
    rig.step();
    rig.step();
  }
  void end() {
    rig.ui().mouse_button(0, false);
    rig.settle();
  }
};

void check_no_overlap(WindowRig& rig) {
  const std::vector<CanvasBox>& boxes = rig.bay().current_boxes();
  for (size_t i = 0; i < boxes.size(); ++i)
    for (size_t j = i + 1; j < boxes.size(); ++j) {
      INFO(boxes[i].module << " and " << boxes[j].module);
      CHECK_FALSE(overlaps(boxes[i].world, boxes[j].world));
    }
}

float spread(WindowRig& rig) {
  float right = 0.0f, bottom = 0.0f;
  for (const CanvasBox& box : rig.bay().current_boxes()) {
    right = std::max(right, box.world.x1);
    bottom = std::max(bottom, box.world.y1);
  }
  return right + bottom;
}

pmo::Patch many_modules(int count) {
  pmo::Patch patch;
  const char* types[] = {"analog_osc", "envelope", "filter", "vca", "lfo"};
  for (int i = 0; i < count; ++i) {
    pmo::PatchModule m;
    m.id = uint32_t(i + 1);
    m.type = types[i % 5];
    m.pos = {double(i * 13), double(i * 7)};
    if (i % 3 == 1) m.density = pmo::ModuleDensity::Compact;
    if (i % 3 == 2) m.density = pmo::ModuleDensity::Minimal;
    patch.modules.push_back(m);
  }
  return patch;
}

}

TEST_CASE("Layout Spacing arranges the Patch live, closer and further, in one undo step") {
  SpacingRig s;
  WindowRig& rig = s.rig;
  load_synth(rig);
  REQUIRE(rig.has(kTrack));
  rig.ed().move_module(id_of(rig, "vca"), 777.0, 333.0);
  rig.settle();
  const Places before = places(rig);
  const size_t steps = rig.history().undo_depth();
  Drag drag(rig);
  CHECK(places(rig) == before);
  float last = 0.0f;
  std::set<float> seen;
  for (float percent = 0.0f; percent <= 100.0f; percent += 5.0f) {
    drag.to(percent);
    CAPTURE(percent);
    check_no_overlap(rig);
    CHECK(spread(rig) >= last);
    last = spread(rig);
    seen.insert(last);
  }
  CHECK(seen.size() > 10);
  drag.end();
  CHECK(rig.history().undo_depth() == steps + 1);
  CHECK(rig.v14().settings().layout_spacing == 100);
  CHECK(stored() == 100);
  const Places wide = places(rig);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  rig.settle();
  CHECK(places(rig) == before);
  CHECK(rig.v14().settings().layout_spacing == 100);
  rig.tap(ImGuiKey_Escape);
  rig.commands().auto_arrange_all();
  CHECK(places(rig) == wide);
}

TEST_CASE("Layout Spacing: a click without a drag moves nothing and leaves no undo step") {
  SpacingRig s;
  load_synth(s.rig);
  const Places before = places(s.rig);
  const size_t steps = s.rig.history().undo_depth();
  s.rig.click(kTrack);
  s.rig.settle();
  CHECK(places(s.rig) == before);
  CHECK(s.rig.history().undo_depth() == steps);
  CHECK(stored() == 50);
}

TEST_CASE("Layout Spacing: Escape during a drag brings the positions, the value and the selection back") {
  SpacingRig s;
  WindowRig& rig = s.rig;
  load_synth(rig);
  const uint32_t osc = id_of(rig, "analog_osc");
  rig.select_module(osc);
  rig.settle();
  const Places before = places(rig);
  Drag drag(rig);
  drag.to(90.0f);
  REQUIRE(places(rig) != before);
  rig.tap(ImGuiKey_Escape);
  CHECK(places(rig) == before);
  CHECK(rig.v14().settings().layout_spacing == 50);
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{osc});
  drag.to(10.0f);
  CHECK(places(rig) == before);
  drag.end();
  CHECK(places(rig) == before);
  CHECK(stored() == 50);
  Drag again(rig);
  again.to(20.0f);
  again.end();
  CHECK(places(rig) != before);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  rig.settle();
  CHECK(places(rig) == before);
}

TEST_CASE("Layout Spacing: a cancelled drag and one that ends where it began leave no trace") {
  for (const bool escape : {true, false}) {
    CAPTURE(escape);
    SpacingRig s;
    WindowRig& rig = s.rig;
    pmo::Patch patch = many_modules(6);
    patch.modules[2].pos = {310.25, 77.5};
    REQUIRE(rig.load_text(pmo::save_patch(patch)));
    rig.history().record("EDIT GAIN");
    rig.ed().set_param(4, "gain", 0.25);
    REQUIRE(rig.history().undo());
    rig.settle();
    REQUIRE(rig.history().can_redo());
    REQUIRE_FALSE(rig.app().unsaved());
    const std::string before = rig.saved();
    const size_t undo = rig.history().undo_depth();
    const size_t redo = rig.history().redo_depth();
    const std::filesystem::path file = user_settings_path();
    std::filesystem::remove(file);
    Drag drag(rig);
    drag.to(90.0f);
    REQUIRE(rig.saved() != before);
    if (escape) {
      rig.tap(ImGuiKey_Escape);
    } else {
      rig.ui().mouse_move(drag.track.cx(), drag.track.cy());
      rig.step();
      rig.step();
      REQUIRE(rig.v14().settings().layout_spacing == 50);
    }
    drag.end();
    CHECK(rig.saved() == before);
    CHECK(rig.history().undo_depth() == undo);
    CHECK(rig.history().redo_depth() == redo);
    CHECK_FALSE(rig.app().unsaved());
    CHECK(rig.v14().settings().layout_spacing == 50);
    CHECK_FALSE(std::filesystem::exists(file));
    REQUIRE(rig.history().redo());
    CHECK(rig.ed().find_module(4)->params.at("gain") == 0.25);
  }
}

TEST_CASE("Layout Spacing: a drag that is cut short lets go of the mouse and keeps one step and the value") {
  enum class Cut { Bay, Tab, Inspector, Leave, Patch };
  for (const Cut cut : {Cut::Bay, Cut::Tab, Cut::Inspector, Cut::Leave, Cut::Patch}) {
    CAPTURE(int(cut));
    SpacingRig s;
    WindowRig& rig = s.rig;
    load_synth(rig);
    const size_t steps = rig.history().undo_depth();
    Drag drag(rig);
    drag.to(90.0f);
    REQUIRE(ImGui::GetActiveID() != 0);
    if (cut == Cut::Bay) rig.app().select_bay(chrome::Bay::Preset);
    if (cut == Cut::Tab) rig.inspector().state().tab = InspectorTab::Settings;
    if (cut == Cut::Inspector) rig.app().set_inspector_open(false);
    if (cut == Cut::Leave) rig.v14().leave();
    if (cut == Cut::Patch) REQUIRE(rig.ed().load(pmo::save_patch(many_modules(6))).ok);
    if (cut != Cut::Leave) {
      rig.step();
      rig.step();
    }
    CHECK(ImGui::GetActiveID() == 0);
    CHECK_FALSE(rig.bay().arranging());
    CHECK(rig.history().undo_depth() == steps + 1);
    CHECK(stored() == rig.v14().settings().layout_spacing);
    CHECK(stored() > 80);
    const Places left = places(rig);
    drag.to(10.0f);
    drag.end();
    CHECK(places(rig) == left);
  }
}

TEST_CASE("Layout Spacing: another command during a drag stays undoable when the drag is cancelled") {
  const std::vector<std::pair<ImGuiKey, ImGuiKey>> commands{
      {ImGuiKey_None, ImGuiKey_B},      {ImGuiKey_None, ImGuiKey_X},      {ImGuiKey_None, ImGuiKey_A},
      {ImGuiMod_Shift, ImGuiKey_A},     {ImGuiMod_Shift, ImGuiKey_D},     {ImGuiMod_Ctrl, ImGuiKey_D},
      {ImGuiMod_Ctrl, ImGuiKey_X},      {ImGuiMod_Ctrl, ImGuiKey_V},      {ImGuiMod_Ctrl, ImGuiKey_Z},
      {ImGuiMod_Ctrl, ImGuiKey_N}};
  for (const auto& [held, key] : commands) {
    CAPTURE(ImGui::GetKeyName(key));
    CAPTURE(int(held));
    SpacingRig s;
    WindowRig& rig = s.rig;
    load_synth(rig);
    rig.bay().set_selected_modules({id_of(rig, "vca"), id_of(rig, "envelope")});
    rig.settle();
    rig.chord(ImGuiMod_Ctrl, ImGuiKey_C);
    const std::string before = rig.saved();
    const size_t steps = rig.history().undo_depth();
    Drag drag(rig);
    drag.to(90.0f);
    if (held == ImGuiKey_None)
      rig.tap(key);
    else
      rig.chord(held, key);
    rig.tap(ImGuiKey_Escape);
    drag.end();
    const std::string after = rig.saved();
    if (after != before) {
      CHECK(rig.history().undo_depth() > steps);
      while (rig.history().undo_depth() > steps) REQUIRE(rig.history().undo());
      CHECK(rig.saved() == before);
    } else {
      CHECK(rig.history().undo_depth() == steps);
    }
  }
}

TEST_CASE("Arranging gives whole positions to Modules that stood between two pixels") {
  for (const bool snap : {true, false}) {
    CAPTURE(snap);
    SpacingRig s;
    WindowRig& rig = s.rig;
    rig.v14().settings().snap_to_grid = snap;
    pmo::Patch patch = many_modules(8);
    for (pmo::PatchModule& m : patch.modules) m.pos = {m.pos[0] + 0.37, m.pos[1] + 0.61};
    const auto whole = [&](const std::set<uint32_t>& moved) {
      for (const ModulePlace& place : places(rig)) {
        if (!moved.empty() && !moved.contains(place.module)) continue;
        CHECK(place.x == std::round(place.x));
        CHECK(place.y == std::round(place.y));
      }
    };
    REQUIRE(rig.load_text(pmo::save_patch(patch)));
    REQUIRE(rig.commands().auto_arrange_all());
    whole({});
    REQUIRE(rig.load_text(pmo::save_patch(patch)));
    REQUIRE(rig.commands().auto_arrange({1, 2, 3}));
    whole({1, 2, 3});
    REQUIRE(rig.load_text(pmo::save_patch(patch)));
    REQUIRE(rig.commands().respace(true));
    whole({});
  }
}

TEST_CASE("Layout Spacing: the stored value is in force before the first draw") {
  store_layout_spacing(90);
  pmo::ensure_builtin_modules();
  PatchEditor editor(pmo::Registry::global());
  Theme theme;
  FontSet fonts;
  ModeTableEditor modes(editor);
  WavetablePicker waves(editor);
  chrome::App app(editor);
  pmo::gui::V14PatchBay view(editor, theme, fonts, modes, waves, app);
  CHECK(view.commands().layout_spacing() == 90);
}

TEST_CASE("Layout Spacing: a double click brings back 50 in one step") {
  SpacingRig s(90);
  WindowRig& rig = s.rig;
  load_synth(rig);
  const size_t steps = rig.history().undo_depth();
  rig.click(kTrack);
  rig.click(kTrack);
  rig.settle();
  CHECK(rig.v14().settings().layout_spacing == 50);
  CHECK(stored() == 50);
  CHECK(rig.history().undo_depth() == steps + 1);
}

TEST_CASE("Layout Spacing: a value being typed survives scrolling out of view and ends with its tab") {
  AppSettings settings;
  settings.layout_spacing = 50;
  save_user_settings(settings);
  WindowRig rig(800, 340);
  pmo::Patch patch;
  patch.modules.emplace_back();
  patch.modules.back().id = 1;
  patch.modules.back().type = "modal";
  REQUIRE(rig.load_text(pmo::save_patch(patch)));
  rig.select_module(1);
  rig.settle();
  const Rect scroll = rig.rect("inspector/scroll");
  const auto to_end = [&](float by) {
    for (int i = 0; i < 40; ++i) rig.wheel(scroll.cx(), scroll.cy(), by);
    rig.settle();
  };
  to_end(-3.0f);
  REQUIRE(rig.has(std::string(kSlider) + "/value"));
  rig.click(std::string(kSlider) + "/value");
  rig.settle();
  REQUIRE(rig.has(std::string(kSlider) + "/edit"));
  rig.type("80");
  to_end(3.0f);
  REQUIRE(rig.rect("inspector/param/modes").y0 >= scroll.y0);
  REQUIRE((!rig.has(kSlider) || rig.rect(kSlider).y0 >= scroll.y1));
  rig.tap(ImGuiKey_Enter);
  rig.settle();
  CHECK(rig.v14().settings().layout_spacing == 80);
  CHECK(stored() == 80);
  to_end(-3.0f);
  rig.click(std::string(kSlider) + "/value");
  rig.settle();
  REQUIRE(rig.has(std::string(kSlider) + "/edit"));
  rig.app().select_bay(chrome::Bay::Preset);
  rig.settle();
  rig.app().select_bay(chrome::Bay::Patch);
  rig.settle();
  to_end(-3.0f);
  CHECK_FALSE(rig.has(std::string(kSlider) + "/edit"));
  CHECK(rig.has(std::string(kSlider) + "/value"));
}

TEST_CASE("Layout Spacing: losing the focus during a drag ends it as one whole undo step") {
  SpacingRig s;
  WindowRig& rig = s.rig;
  load_synth(rig);
  const Places before = places(rig);
  const size_t steps = rig.history().undo_depth();
  Drag drag(rig);
  drag.to(90.0f);
  const Places at_90 = places(rig);
  ImGui::GetIO().AddFocusEvent(false);
  rig.step();
  rig.step();
  ImGui::GetIO().AddFocusEvent(true);
  rig.step();
  drag.to(10.0f);
  CHECK(places(rig) == at_90);
  drag.end();
  CHECK(rig.history().undo_depth() == steps + 1);
  CHECK(stored() == rig.v14().settings().layout_spacing);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  rig.settle();
  CHECK(places(rig) == before);
}

TEST_CASE("Layout Spacing: a Patch that arrives during a drag stays as it is") {
  SpacingRig s;
  WindowRig& rig = s.rig;
  load_synth(rig);
  Drag drag(rig);
  drag.to(90.0f);
  const pmo::Patch other = many_modules(6);
  REQUIRE(rig.ed().load(pmo::save_patch(other)).ok);
  rig.step();
  drag.to(10.0f);
  CHECK(places(rig) == module_places(other));
  drag.end();
  CHECK(places(rig) == module_places(other));
}

TEST_CASE("Layout Spacing stands at the end of the Inspector whatever is selected") {
  SpacingRig s;
  WindowRig& rig = s.rig;
  REQUIRE(rig.has(kTrack));
  Drag drag(rig);
  drag.to(80.0f);
  drag.end();
  CHECK(rig.ed().patch().modules.empty());
  CHECK_FALSE(rig.history().can_undo());
  CHECK(stored() == rig.v14().settings().layout_spacing);
  CHECK(stored() > 60);
  load_synth(rig);
  CHECK(rig.has(kTrack));
  rig.select_module(id_of(rig, "envelope"));
  rig.settle();
  REQUIRE(rig.has(kTrack));
  CHECK(rig.rect(kTrack).y0 > rig.rect("inspector/expose_row").y1);
  rig.bay().set_selected_modules({id_of(rig, "envelope"), id_of(rig, "vca")});
  rig.settle();
  CHECK(rig.has(kTrack));
  rig.bay().set_selected_modules({});
  rig.bay().set_selected_cable(0);
  rig.settle();
  CHECK(rig.has(kTrack));
  picture(rig, "layout-spacing-cable");
  rig.click("inspector/tabs_switcher/seg/2");
  rig.settle();
  CHECK_FALSE(rig.has(kTrack));
  CHECK_FALSE(rig.has("settings/app/spacing"));
}

TEST_CASE("Layout Spacing: menus and shortcuts arrange with the stored value and opening a Patch arranges nothing") {
  for (const int percent : {0, 50, 100}) {
    CAPTURE(percent);
    SpacingRig s(percent);
    WindowRig& rig = s.rig;
    const pmo::Patch patch = many_modules(9);
    const std::filesystem::path file = fresh_dir("layout_open") / "many.json";
    std::ofstream(file, std::ios::binary) << pmo::save_patch(patch);
    rig.app().request_load(file);
    rig.settle();
    CHECK(places(rig) == module_places(patch));
    rig.chord(ImGuiMod_Shift, ImGuiKey_A);
    rig.settle();
    const Places by_keys = places(rig);
    check_no_overlap(rig);
    CHECK_FALSE(rig.commands().respace(true));
    CHECK(places(rig) == by_keys);
  }
}

TEST_CASE("Layout Spacing: 30 Modules with feedback in every density never overlap and follow the hand") {
  SpacingRig s(50, false);
  WindowRig& rig = s.rig;
  pmo::Patch patch = many_modules(30);
  const auto cable = [&](uint32_t from, const char* outlet, uint32_t to, const char* inlet) {
    pmo::PatchCable c;
    c.from = {from, outlet};
    c.to.module = to;
    c.to.inlet = inlet;
    patch.cables.push_back(c);
  };
  for (uint32_t i = 1; i + 5 <= 30; i += 5) {
    cable(i, "out", i + 2, "in");
    cable(i + 2, "lp", i + 3, "in");
    cable(i + 3, "out", i + 2, "in");
  }
  REQUIRE(rig.ed().load(pmo::save_patch(patch)).ok);
  rig.settle();
  const size_t steps = rig.history().undo_depth();
  const Places before = places(rig);
  Drag drag(rig);
  std::vector<double> times;
  for (int percent = 0; percent <= 100; percent += 2) {
    const auto start = std::chrono::steady_clock::now();
    rig.commands().set_layout_spacing(percent);
    drag.to(float(percent));
    times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    check_no_overlap(rig);
  }
  std::ranges::sort(times);
  MESSAGE("two frames per change: median " << times[times.size() / 2] << " ms, slowest " << times.back() << " ms");
  CHECK(times[times.size() / 2] < 33.0);
  drag.end();
  CHECK(rig.history().undo_depth() == steps + 1);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  rig.settle();
  CHECK(places(rig) == before);
}

TEST_CASE("UI Scale 75 and 200: nothing overlaps in Settings, Inspector and Control Bay") {
  for (const int scale : {75, 200}) {
    CAPTURE(scale);
    AppSettings settings;
    settings.ui_scale = scale;
    save_user_settings(settings);
    WindowRig rig(1728, 1080, float(scale) / 100.0f);
    REQUIRE(rig.h().theme().scale_percent() == scale);
    load_synth(rig);
    rig.select_module(id_of(rig, "analog_osc"));
    rig.settle();
    const auto apart = [&](const std::string& prefix) {
      std::vector<std::pair<std::string, Rect>> found;
      for (const std::string& name : rig.h().names())
        if (name.starts_with(prefix) && name.find('/', prefix.size()) == std::string::npos)
          found.push_back({name, rig.rect(name)});
      for (size_t i = 0; i < found.size(); ++i)
        for (size_t j = i + 1; j < found.size(); ++j) {
          INFO(found[i].first << " and " << found[j].first);
          CHECK_FALSE(overlaps(found[i].second, found[j].second));
        }
      return found.size();
    };
    rig.click("inspector/tabs_switcher/seg/2");
    rig.settle();
    CHECK(apart("settings/app/row/") >= 7);
    rig.click("inspector/tabs_switcher/seg/1");
    rig.settle();
    CHECK(apart("inspector/patch_settings/row/") >= 5);
  }
}
