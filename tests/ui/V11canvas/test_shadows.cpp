// SPDX-License-Identifier: GPL-3.0-or-later
#include "fresh.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <regex>

#include <tad/shadow.h>

using namespace t18test;

namespace {

using t17test::blend;

Color over(Color top, Color under) { return blend(top, under, float(top.a) / 255.0f); }

bool near_color(pmo::gui::Rgba a, Color b) {
  return std::abs(int(a.r) - int(b.r)) <= 1 && std::abs(int(a.g) - int(b.g)) <= 1 && std::abs(int(a.b) - int(b.b)) <= 1;
}

void check_falls_to_the_bottom_left(WindowRig& rig, const Rect& r, Color ground, float reach) {
  const Color shade = over(rig.h().theme().colors().color.shadow_offset, ground);
  const float mid = reach * 0.5f;
  CHECK(near_color(rig.px(int(r.x0 - mid), int(r.cy())), shade));
  CHECK(near_color(rig.px(int(r.cx()), int(r.y1 + mid)), shade));
  CHECK_FALSE(near_color(rig.px(int(r.x1 + mid), int(r.cy())), shade));
  CHECK_FALSE(near_color(rig.px(int(r.cx()), int(r.y0 - mid - 0.5f)), shade));
}

}

TEST_CASE("V11 the light comes from the top right in the tokens and in the shared function") {
  CHECK(kTokens.shadow.direction.dx == -1);
  CHECK(kTokens.shadow.direction.dy == 1);
  for (const FlatShadow drop : {kTokens.shadow.pressed_flat, kTokens.shadow.element_flat, kTokens.shadow.popover_flat}) {
    CHECK(drop.dx < 0);
    CHECK(drop.dy == -drop.dx);
    const Rect r = shadow_rect({10.0f, 20.0f, 30.0f, 40.0f}, drop, 2.0f);
    CHECK(r.x0 == 10.0f + 2.0f * float(drop.dx));
    CHECK(r.y1 == 40.0f + 2.0f * float(drop.dy));
  }
}

TEST_CASE("V11 cards, Modules, the zoom pill and menus throw their shadow to the bottom left") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    FreshRig rig(1280, 800, 1.0f, mode, "#C93B2B");
    const ColorTokens& c = rig.h().theme().colors().color;
    check_falls_to_the_bottom_left(rig, rig.rect("patchbay/zoom_pill"), c.bg_canvas, 2.0f);
    load_synth(rig);
    rig.bay().set_view({0.0f, 0.0f, 1.0f});
    rig.settle();
    const Rect osc = rig.rect(box(id_of(rig, "analog_osc")));
    const Color shade = over(c.shadow_offset, c.bg_canvas);
    int dark = 0;
    for (int y = int(osc.y0) + 10; y < int(osc.y1); ++y) dark += near_color(rig.px(int(osc.x0) - 1, y), shade) ? 1 : 0;
    CHECK(dark > int(osc.h() * 0.5f));
    for (int y = int(osc.y0) + 3; y < int(osc.y1); ++y) CHECK_FALSE(near_color(rig.px(int(osc.x1) + 1, y), shade));
  }
}

TEST_CASE("V11 the Inspector's shadow never lies on its Handle, and the Handle has its own") {
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark})
    for (const bool open : {true, false})
      for (const bool clicked : {false, true}) {
        CAPTURE(open);
        CAPTURE(clicked);
        FreshRig rig(1280, 800, 1.0f, mode, "#C93B2B");
        rig.app().set_inspector_open(open);
        rig.settle();
        const Rect handle = rig.rect("inspector/handle");
        if (clicked) rig.click(open ? 1200.0f : 1276.0f, 700.0f);
        rig.move(300.0f, 700.0f);
        const ColorTokens& c = rig.h().theme().colors().color;
        for (int x = int(handle.x0) + 2; x < int(handle.x1); ++x) {
          CHECK(rgba_eq(rig.px(x, int(handle.y0) + 3), c.panel));
          CHECK(rgba_eq(rig.px(x, int(handle.y1) - 3), c.panel));
        }
        const Color shade = over(c.shadow_offset, c.bg_canvas);
        CHECK(near_color(rig.px(int(handle.x0) - 1, int(handle.cy())), shade));
        CHECK(near_color(rig.px(int(handle.cx()) - 4, int(handle.y1) + 1), shade));
        const Color twice = over(c.shadow_offset, shade);
        for (int y = int(handle.y0) - 20; y < int(handle.y1) + 20; ++y)
          for (int x = int(handle.x0) - 4; x < int(handle.x1); ++x) CHECK_FALSE(rgba_eq(rig.px(x, y), twice));
      }
}

TEST_CASE("V11 Parameter labels keep the text colour when their Module is selected") {
  FreshRig rig(1280, 800);
  load_synth(rig);
  const uint32_t osc = id_of(rig, "analog_osc");
  rig.ed().set_density(osc, pmo::ModuleDensity::Expanded);
  rig.bay().set_view({0.0f, 0.0f, 1.0f});
  rig.settle();
  rig.bay().reveal_module(osc);
  rig.select_module(osc);
  const Color accent = rig.h().theme().colors().color.accent;
  int labels = 0;
  for (const std::string& name : rig.h().names()) {
    if (!name.starts_with(box(osc) + "/param/") || !name.ends_with("/label")) continue;
    const Rect r = rig.rect(name);
    ++labels;
    for (int y = int(r.y0); y < int(r.y1); ++y)
      for (int x = int(r.x0); x < int(r.x1); ++x) CHECK_FALSE(rgba_eq(rig.px(x, y), accent));
  }
  CHECK(labels > 2);
}

TEST_CASE("V11 no view computes a shadow of its own: only tad/shadow.cpp moves a box by a shadow token") {
  const std::filesystem::path source(PMO_SOURCE_DIR);
  const std::regex offset(R"(\bshadow[\w.]*\.d[xy]\b|\belement_flat\.d[xy]\b|\b\w+_flat\.d[xy]\b)");
  const std::map<std::string, int> other_uses{{"tad/shadow.cpp", 1},       {"tad/theme.cpp", 3},
                                              {"tad/dialogs.cpp", 2},      {"patchbay/canvas.cpp", 1},
                                              {"patchbay/patchbay_draw.cpp", 1}, {"chrome/inspector_shell.cpp", 3},
                                              {"chrome/topbar.cpp", 1}};
  int read = 0;
  for (const char* folder : {"shell/ui", "shell/gui"})
    for (const auto& entry : std::filesystem::recursive_directory_iterator(source / folder)) {
      const std::string extension = entry.path().extension().string();
      if (extension != ".cpp" && extension != ".h" && extension != ".mm") continue;
      const std::string name = std::filesystem::relative(entry.path(), source / folder).generic_string();
      if (name.starts_with("tad/tokens")) continue;
      ++read;
      std::ifstream in(entry.path());
      int fills = 0;
      for (std::string line; std::getline(in, line);) {
        INFO(name << ": " << line);
        CHECK_FALSE(std::regex_search(line, offset));
        if (line.find(".shadow_offset") != std::string::npos) ++fills;
      }
      const auto allowed = other_uses.find(name);
      INFO(name);
      CHECK(fills <= (allowed == other_uses.end() ? 0 : allowed->second));
    }
  CHECK(read > 60);
}
