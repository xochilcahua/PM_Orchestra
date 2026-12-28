// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_rig.h"

#include <laptop_keys.h>
#include <pmo/live_notes.h>

#include <cmath>

using namespace t15test;
using pmo::LiveNotes;
using pmo::gui::KeyCodes;
using pmo::gui::LaptopKeys;

namespace {

struct Held {
  WindowRig& rig;
  float x;
  float y;
  Held(WindowRig& r, float from_x, float from_y) : rig(r), x(from_x), y(from_y) {
    rig.move(x, y);
    rig.ui().mouse_button(0, true);
    rig.step();
  }
  void to(float next_x, float next_y) {
    for (int i = 1; i <= 8; ++i) {
      rig.ui().mouse_move(x + (next_x - x) * float(i) / 8.0f, y + (next_y - y) * float(i) / 8.0f);
      rig.step();
    }
    rig.step();
    x = next_x;
    y = next_y;
  }
  void drop() {
    rig.ui().mouse_button(0, false);
    rig.step();
    rig.settle();
  }
};

struct PlayingRig {
  LiveNotes notes;
  LaptopKeys keys{notes, KeyCodes::Mac};
  WindowRig rig{1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, false, nullptr, HostMode::Standalone};
  PlayingRig() {
    notes.start();
    load_synth(rig);
    rig.app().set_note_keys(&keys);
    keys.set_on(true);
    rig.bay().set_view({0.0f, 0.0f, 0.7f});
    rig.settle();
  }
};

bool on_grid(double v) { return std::abs(std::remainder(v, 24.0)) < 1.0e-6; }

std::vector<std::array<double, 2>> positions(WindowRig& rig) {
  std::vector<std::array<double, 2>> out;
  for (const pmo::PatchModule& m : rig.ed().patch().modules) out.push_back({m.pos[0], m.pos[1]});
  return out;
}

void check_apart(WindowRig& rig, const std::string& prefix, size_t at_least) {
  std::vector<std::string> names;
  for (const std::string& name : rig.h().names())
    if (name.starts_with(prefix) && name.find('/', prefix.size()) == std::string::npos) names.push_back(name);
  CAPTURE(prefix);
  CHECK(names.size() >= at_least);
  for (size_t i = 0; i < names.size(); ++i)
    for (size_t j = i + 1; j < names.size(); ++j) {
      INFO(names[i] << " and " << names[j]);
      CHECK_FALSE(overlaps(rig.rect(names[i]), rig.rect(names[j])));
    }
}

}

TEST_CASE("with Laptop Keys on, a Module is dragged, a held note goes on and undo takes the landing back") {
  PlayingRig p;
  WindowRig& rig = p.rig;
  const uint32_t osc = id_of(rig, "analog_osc");
  const std::string before = rig.saved();
  REQUIRE(p.keys.press(0));
  const Rect title = rig.rect(box(osc) + "/header/title");
  Held drag(rig, title.cx(), title.cy());
  drag.to(title.cx() + 41.0f, title.cy() + 260.0f);
  CHECK(rig.has("patchbay/landing/" + std::to_string(osc)));
  drag.drop();
  CHECK(p.keys.on());
  const auto pos = rig.ed().find_module(osc)->pos;
  CHECK(on_grid(pos[0]));
  CHECK(on_grid(pos[1]));
  CHECK(rig.saved() != before);
  p.keys.release(0);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(rig.saved() == before);
  CHECK(p.keys.on());
}

TEST_CASE("with Laptop Keys on, Escape during a drag cancels the drag first") {
  PlayingRig p;
  WindowRig& rig = p.rig;
  const std::string before = rig.saved();
  const Rect title = rig.rect(box(id_of(rig, "analog_osc")) + "/header/title");
  Held drag(rig, title.cx(), title.cy());
  drag.to(title.cx() + 60.0f, title.cy() + 200.0f);
  rig.tap(ImGuiKey_Escape);
  CHECK(p.keys.on());
  drag.drop();
  CHECK(rig.saved() == before);
}

TEST_CASE("with Laptop Keys on, a Cable is dragged and connects, and Escape cancels only the Cable") {
  PlayingRig p;
  WindowRig& rig = p.rig;
  const uint32_t osc = id_of(rig, "analog_osc");
  const uint32_t vca = id_of(rig, "vca");
  const size_t cables = rig.ed().patch().cables.size();
  const auto from = rig.bay().port_center_screen(osc, PortKind::Outlet, "phase");
  const auto to = rig.bay().port_center_screen(vca, PortKind::Parameter, "gain");
  {
    Held drag(rig, from.x, from.y);
    drag.to(to.x, to.y);
    REQUIRE(rig.bay().cable_drag_active());
    rig.tap(ImGuiKey_Escape);
    CHECK_FALSE(rig.bay().cable_drag_active());
    CHECK(p.keys.on());
    drag.drop();
    CHECK(rig.ed().patch().cables.size() == cables);
  }
  Held drag(rig, from.x, from.y);
  drag.to(to.x, to.y);
  CHECK(rig.has("patchbay/cable_target"));
  drag.drop();
  REQUIRE(rig.ed().patch().cables.size() == cables);
  CHECK(rig.ed().patch().cables.back().from.module == osc);
  CHECK(rig.ed().patch().cables.back().from.outlet == "phase");
  CHECK(rig.ed().patch().cables.back().to.param == "gain");
  CHECK(p.keys.on());
}

TEST_CASE("with Laptop Keys on, the UI Scale drop-down opens, Escape closes it first, and a choice rescales") {
  PlayingRig p;
  WindowRig& rig = p.rig;
  rig.click("inspector/tabs_switcher/seg/2");
  rig.settle();
  rig.click("settings/app/ui_scale");
  rig.settle();
  REQUIRE(rig.has("settings/app/ui_scale/option/4"));
  rig.tap(ImGuiKey_Escape);
  rig.settle();
  CHECK_FALSE(rig.has("settings/app/ui_scale/option/4"));
  CHECK(p.keys.on());
  rig.click("settings/app/ui_scale");
  rig.settle();
  rig.click("settings/app/ui_scale/option/4");
  rig.settle();
  CHECK(rig.h().theme().scale_percent() == 125);
  CHECK(p.keys.on());
}

TEST_CASE("loading a preset never moves its Modules, with snap on") {
  PresetRig p(fresh_folder("joined_load"));
  for (const FactoryPreset& preset : factory_presets()) {
    CAPTURE(std::string(preset.id));
    pmo::Patch wanted;
    REQUIRE(pmo::load_patch(std::string(preset.text), pmo::Registry::global(), wanted).ok);
    p.open_bay();
    if (!p.shows("factory/" + std::string(preset.id))) continue;
    p.click("factory/" + std::string(preset.id));
    CHECK_FALSE(p.rig.app().file_question_open());
    REQUIRE(p.rig.ed().patch().modules.size() == wanted.modules.size());
    p.rig.settle();
    const auto now = positions(p.rig);
    for (size_t i = 0; i < now.size(); ++i) {
      CHECK(now[i][0] == wanted.modules[i].pos[0]);
      CHECK(now[i][1] == wanted.modules[i].pos[1]);
    }
  }
}

TEST_CASE("the Preset Bay at 75 and 200 percent UI Scale: nothing overlaps") {
  const fs::path folder = fresh_folder("joined_spacing");
  for (const char* name : {"One", "Two", "Three", "Four", "Five", "Six"})
    write_file(folder / (std::string(name) + ".json"), named_patch(name, {"Bass", "Pad"}, "Somebody"));
  for (const int scale : {75, 200}) {
    CAPTURE(scale);
    PresetRig p(folder, 1600, 1000, 1.0f, ThemeMode::Light, std::getenv("PMO_V11_PICTURES") != nullptr);
    set_scale(p.rig, scale);
    p.open_bay();
    const std::string tag = std::to_string(scale);
    const auto picture = [&](const char* what) {
      if (const char* out = std::getenv("PMO_V11_PICTURES"))
        p.rig.h().write_png(std::string(out) + "/preset-" + what + "-" + tag + ".png");
    };
    const std::vector<std::string> bar{"preset/search", "preset/filter", "file/path", "file/new", "file/open", "file/save",
                                       "file/save_as"};
    for (size_t i = 0; i < bar.size(); ++i)
      for (size_t j = i + 1; j < bar.size(); ++j)
        CHECK_FALSE(overlaps(p.rig.rect(bar[i]), p.rig.rect(bar[j])));
    check_apart(p.rig, "preset/card/factory/", scale == 200 ? 4 : 8);
    const Rect search = p.rig.rect("preset/search");
    CHECK(search.h() == doctest::Approx(30.0f * float(scale) / 100.0f).epsilon(0.02));
    const float gap = p.rig.rect("preset/filter").x0 - search.x1;
    CHECK(std::abs(gap - 12.0f * float(scale) / 100.0f) <= 1.0f);
    p.shows("factory/bell");
    p.rig.click("preset/card/factory/bell");
    p.rig.settle();
    check_apart(p.rig, "preset/info/", 4);
    picture("info");
    p.rig.click("preset/filter");
    p.rig.settle();
    check_apart(p.rig, "preset/filter_item/", 2);
    picture("filter");
    p.rig.tap(ImGuiKey_Escape);
    p.rig.settle();
    p.rig.click("inspector/tabs_switcher/seg/1");
    p.rig.settle();
    check_apart(p.rig, "preset/create/", 4);
    picture("create");
  }
}

TEST_CASE("the visible key names: P opens the Inspector, B bypasses, Control in a host and Command in the Mac standalone") {
  const std::string hint = pmo::ui::canvas_zoom_tooltip();
  CHECK(hint.find("P: Inspector") != std::string::npos);
  CHECK(hint.find("N: Inspector") == std::string::npos);
  WindowRig host(1280, 800);
  CHECK(host.commands().command_key() == "CTRL");
  WindowRig alone(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, false, nullptr, HostMode::Standalone);
#ifdef __APPLE__
  CHECK(alone.commands().command_key() == "CMD");
#else
  CHECK(alone.commands().command_key() == "CTRL");
#endif
}
