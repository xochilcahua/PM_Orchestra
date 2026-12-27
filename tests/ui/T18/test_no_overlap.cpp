// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <patchbay/placement.h>

#include <random>

using namespace t18test;
using pmo::ModuleDensity;

namespace {

constexpr ModuleDensity kDensities[] = {ModuleDensity::Expanded, ModuleDensity::Compact, ModuleDensity::Minimal};

void check_no_overlap(const pmo::Patch& patch, const std::string& what) {
  CAPTURE(what);
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(patch, pmo::Registry::global());
  REQUIRE(boxes.size() == patch.modules.size());
  for (size_t i = 0; i < boxes.size(); ++i)
    for (size_t j = i + 1; j < boxes.size(); ++j) {
      CAPTURE(boxes[i].title);
      CAPTURE(boxes[j].title);
      CHECK_FALSE(overlaps(boxes[i].world, boxes[j].world));
    }
}

void check_every_density(const pmo::Patch& patch, const std::string& what) {
  check_no_overlap(patch, what + " as saved");
  pmo::Patch p = patch;
  for (const ModuleDensity density : kDensities) {
    for (pmo::PatchModule& m : p.modules) m.density = density;
    check_no_overlap(p, what + " all at one density");
  }
  std::mt19937 rng(7);
  for (int round = 0; round < 20; ++round) {
    for (pmo::PatchModule& m : p.modules) m.density = kDensities[rng() % 3];
    check_no_overlap(p, what + " at mixed densities");
  }
}

std::vector<std::pair<std::string, std::string>> gallery() {
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& e : std::filesystem::directory_iterator(PMO_GALLERY_DIR))
    if (std::filesystem::exists(e.path() / "patch.json"))
      out.emplace_back(e.path().filename().string(), slurp((e.path() / "patch.json").string()));
  return out;
}

}

TEST_CASE("T18 no two boxes overlap in any starter Patch, at every density") {
  for (const char* name : {"patchbay/starter/synth", "patchbay/starter/effect", "patchbay/starter/midi"}) {
    WindowRig rig(1280, 800);
    rig.click(name);
    REQUIRE(rig.ed().patch().modules.size() > 2);
    check_every_density(rig.ed().patch(), name);
  }
}

TEST_CASE("T18 no two boxes overlap in any gallery Patch, at every density, before and after Auto-arrange") {
  const auto patches = gallery();
  REQUIRE(patches.size() >= 14);
  for (const auto& [name, text] : patches) {
    WindowRig rig(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
    REQUIRE(rig.load_text(text));
    check_every_density(rig.ed().patch(), name);
    pmo::Patch compact = rig.ed().patch();
    for (pmo::PatchModule& m : compact.modules) m.density = ModuleDensity::Minimal;
    rig.ed().replace_patch(compact);
    rig.settle();
    rig.commands().auto_arrange_all();
    check_every_density(rig.ed().patch(), name + " arranged");
  }
}

TEST_CASE("T18 arranging a selection never lays it over the other Modules") {
  for (const auto& [name, text] : gallery()) {
    WindowRig rig(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
    REQUIRE(rig.load_text(text));
    const auto& modules = rig.ed().patch().modules;
    std::set<uint32_t> chosen;
    for (size_t i = 0; i < modules.size(); i += 2) chosen.insert(modules[i].id);
    rig.bay().set_selected_modules(chosen);
    REQUIRE(rig.commands().auto_arrange_selected());
    check_every_density(rig.ed().patch(), name + " half arranged");
  }
}

TEST_CASE("T18 every Module type can be added again and again without covering another box") {
  WindowRig rig(1280, 800, 1.0f, ThemeMode::Light, "#C93B2B", 200, false);
  load_synth(rig);
  int round = 0;
  size_t count = rig.ed().patch().modules.size();
  for (const char* type : {"reverb", "delay", "lfo", "filter", "mixer", "operator", "modal", "envelope", "vca", "eq"}) {
    CAPTURE(type);
    rig.move(300.0f + 40.0f * float(round % 5), 200.0f + 60.0f * float(round % 7));
    rig.tap(ImGuiKey_Tab);
    rig.type(type);
    rig.tap(ImGuiKey_Enter);
    REQUIRE(rig.ed().patch().modules.size() == ++count);
    const uint32_t id = rig.ed().patch().modules.back().id;
    const Rect r = rig.bay().box_rect_screen(id);
    const Rect area = uncovered(rig);
    CHECK(r.x0 >= area.x0);
    CHECK(r.y0 >= area.y0);
    CHECK(r.x1 <= area.x1);
    ++round;
  }
  check_every_density(rig.ed().patch(), "many added");
}
