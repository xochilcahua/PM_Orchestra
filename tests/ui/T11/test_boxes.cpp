// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "graphics_rig.h"

#include <tad/tokens.h>

using namespace graphictest;
using t4btest::Rig;

namespace {

std::vector<std::string> drawn_types() {
  pmo::ensure_builtin_modules();
  std::vector<std::string> types;
  for (const pmo::RegistryEntry& e : pmo::Registry::global().entries())
    if (pmo::ui::module_has_graphic(e.info->type)) types.push_back(e.info->type);
  return types;
}

}

TEST_CASE("Graphics: an expanded box is taller by its graphic, compact and minimal boxes show none") {
  Rig rig(800, 900);
  for (const std::string& type : drawn_types()) {
    INFO(type);
    show(rig, sounding(type));
    REQUIRE(rig.h().has("patchbay/box/1/graphic"));
    const auto frame = rig.h().rect("patchbay/box/1/graphic");
    CHECK(t4btest::inside(frame, rig.h().rect("patchbay/box/1")));
    CHECK(frame.h() == doctest::Approx(pmo::ui::module_graphic_height(type)));
    for (const std::string& name : rig.h().names())
      if (name.rfind("patchbay/box/1/param/", 0) == 0 || name.rfind("patchbay/box/1/port", 0) == 0) {
        INFO(name);
        CHECK_FALSE(t4btest::overlaps(frame, rig.h().rect(name)));
      }
    picture(rig, "box_" + type);
    for (auto density : {pmo::ModuleDensity::Compact, pmo::ModuleDensity::Minimal}) {
      show(rig, sounding(type), density);
      CHECK_FALSE(rig.h().has("patchbay/box/1/graphic"));
    }
  }
}

TEST_CASE("Graphics: curves are built once and again only when that Module changes") {
  pmo::ensure_builtin_modules();
  pmo::ui::PatchEditor ed(pmo::Registry::global());
  const uint32_t a = ed.add_module("envelope", 0, 0);
  const uint32_t b = ed.add_module("envelope", 400, 0);
  pmo::ui::GraphicCache cache;
  const auto look = [&] {
    std::vector<const pmo::PatchModule*> shown;
    for (const pmo::PatchModule& m : ed.patch().modules) shown.push_back(&m);
    cache.update(ed.patch(), ed.edit_revision(), shown, ed.registry());
    for (const pmo::PatchModule* m : shown) REQUIRE(cache.find(m->id) != nullptr);
  };
  look();
  CHECK(cache.builds() == 2);
  for (int i = 0; i < 30; ++i) look();
  CHECK(cache.builds() == 2);
  ed.set_param(a, "attack", 2.0);
  look();
  CHECK(cache.builds() == 3);
  ed.move_module(b, 800, 0);
  look();
  CHECK(cache.builds() == 3);
}

TEST_CASE("Graphics: visible at every zoom, scale and theme, and still when nothing changes") {
  for (auto mode : {pmo::ui::ThemeMode::Light, pmo::ui::ThemeMode::Dark})
    for (const std::string& type : drawn_types())
      for (float zoom : {0.33f, 0.45f, 1.0f}) {
        INFO(type, " at ", zoom);
        Rig rig(800, 500, 1.0f, mode);
        show(rig, sounding(type));
        const auto view = rig.bay().view();
        rig.bay().set_view({view.pan_x, view.pan_y, zoom});
        rig.h().settle();
        const auto& col = rig.h().theme().colors().color;
        const auto frame = rig.h().rect("patchbay/box/1/graphic");
        const auto ground = zoom < 0.36f ? col.panel : col.bg;
        const int ground_pixels = t4btest::count_near(rig.h(), frame, ground, 3);
        const int all_pixels = t4btest::count_near(rig.h(), frame, ground, 255);
        CHECK(all_pixels - ground_pixels > int(frame.w() * 0.25f));
      }
}
