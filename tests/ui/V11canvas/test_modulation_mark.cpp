// SPDX-License-Identifier: GPL-3.0-or-later
#include "fresh.h"

#include <patchbay/port_help.h>
#include <pmo/patch.h>

using namespace t18test;

namespace {

void load_modulated(WindowRig& rig) {
  pmo::Patch patch;
  const auto add = [&](uint32_t id, const char* type, double x, double y) {
    pmo::PatchModule m;
    m.id = id;
    m.type = type;
    m.pos = {x, y};
    patch.modules.push_back(m);
  };
  add(1, "lfo", 20.0, 20.0);
  add(2, "envelope", 20.0, 330.0);
  add(3, "vca", 420.0, 20.0);
  add(4, "vca", 420.0, 330.0);
  const auto cable = [&](uint32_t from, const char* outlet, uint32_t to) {
    pmo::PatchCable c;
    c.from = {from, outlet};
    c.to.module = to;
    c.to.param = "gain";
    patch.cables.push_back(c);
  };
  cable(1, "out", 3);
  cable(1, "out", 4);
  cable(2, "out", 4);
  pmo::ExposedControl control;
  control.module = 3;
  control.param = "gain";
  control.label = "GAIN";
  patch.exposed.push_back(control);
  REQUIRE(rig.load_text(pmo::save_patch(patch)));
  REQUIRE(rig.ed().patch().cables.size() == 3);
}

}

TEST_CASE("no square stands beside a label and the modulation mark says MODULATED BY and the source") {
  FreshRig rig(1280, 800);
  load_modulated(rig);
  rig.select_module(3);
  for (const std::string& name : rig.h().names()) CHECK_FALSE(name.find("exposed") != std::string::npos);
  const std::string one = pmo::ui::modulation_help(rig.ed(), 3, "gain");
  CHECK(one.starts_with("MODULATED BY LFO"));
  const std::string two = pmo::ui::modulation_help(rig.ed(), 4, "gain");
  CHECK(two.find(", ADSR") != std::string::npos);
  CHECK(pmo::ui::modulation_help(rig.ed(), 1, "rate").empty());

  const std::string tip = "patchbay/modulation_tooltip";
  for (const uint32_t id : {3u, 4u}) {
    const Rect mark = rig.rect(box(id) + "/param/gain/badge/modulated");
    REQUIRE(mark.w() > 0.0f);
    CHECK_FALSE(rig.has(tip));
    rig.move(mark.cx(), mark.cy());
    rig.settle();
    CHECK(rig.has(tip));
    picture(rig, "modulated-by-" + std::to_string(id));
    rig.move(mark.cx(), mark.cy() - 60.0f);
    rig.settle();
    CHECK_FALSE(rig.has(tip));
  }
  const Rect row = rig.rect("inspector/param/gain/badge/modulated");
  rig.move(row.cx(), row.cy());
  rig.settle();
  CHECK(rig.has("inspector/modulation_tooltip"));
  picture(rig, "modulated-by-inspector");
  rig.move(row.cx(), row.cy() - 60.0f);
  rig.settle();
  CHECK_FALSE(rig.has("inspector/modulation_tooltip"));
}

TEST_CASE("the modulation mark says nothing through a Module that lies over it") {
  FreshRig rig(1280, 800);
  load_modulated(rig);
  const Rect mark = rig.rect(box(3) + "/param/gain/badge/modulated");
  rig.ed().move_module(4, 400.0, 100.0);
  rig.settle();
  REQUIRE(rig.box_rect(4).contains(mark.cx(), mark.cy()));
  rig.move(mark.cx(), mark.cy());
  rig.settle();
  CHECK_FALSE(rig.has("patchbay/modulation_tooltip"));
}

TEST_CASE("a modulation mark scrolled out of the Inspector says nothing, and none stays after another selection") {
  FreshRig rig(800, 340);
  load_modulated(rig);
  pmo::Patch patch = rig.ed().patch();
  patch.modules[1].type = "modal";
  patch.cables.pop_back();
  pmo::PatchCable cable;
  cable.from = {1, "out"};
  cable.to.module = 2;
  cable.to.param = "pitch";
  patch.cables.push_back(cable);
  REQUIRE(rig.load_text(pmo::save_patch(patch)));
  rig.select_module(2);
  const std::string name = "inspector/param/pitch/badge/modulated";
  const Rect scroll = rig.rect("inspector/scroll");
  const std::string tip = "inspector/modulation_tooltip";
  rig.move(rig.rect(name).cx(), rig.rect(name).cy());
  rig.settle();
  REQUIRE(rig.has(tip));
  rig.bay().set_selected_modules({});
  rig.settle();
  CHECK_FALSE(rig.has(tip));
  rig.select_module(3);
  CHECK_FALSE(rig.has(tip));
  rig.select_module(2);
  bool outside = false;
  for (int i = 0; i < 120; ++i) {
    rig.wheel(scroll.cx(), scroll.cy(), -0.1f);
    rig.settle();
    if (!rig.has(name)) break;
    const Rect mark = rig.rect(name);
    if (mark.y1 + mark.w() * 0.5f > scroll.y0) continue;
    outside = true;
    rig.move(mark.cx(), mark.y1 + mark.w() * 0.5f);
    rig.settle();
    CHECK_FALSE(rig.has(tip));
  }
  CHECK(outside);
}
