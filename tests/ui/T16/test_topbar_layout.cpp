// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/patch.h>
#include <pmo/registry.h>

#include <string>
#include <vector>

#include "../T17/harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t17test::WindowRig;

namespace {

bool overlap(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 - 0.01f && a.x1 > b.x0 + 0.01f && a.y0 < b.y1 - 0.01f && a.y1 > b.y0 + 0.01f;
}

bool inside(const Rect& r, const Rect& outer) {
  return r.x0 >= outer.x0 - 0.5f && r.y0 >= outer.y0 - 0.5f && r.x1 <= outer.x1 + 0.5f &&
         r.y1 <= outer.y1 + 0.5f;
}

void prepare(WindowRig& rig) {
  REQUIRE(rig.load_fixture("bypass.json"));
  pmo::Patch p = rig.ed().patch();
  p.name = "A VERY LONG PATCH NAME THAT MUST ELLIPSIZE TO FIT THE TOP BAR AT HIGH SCALE";
  rig.ed().replace_patch(p);
  rig.app().set_file_path("some/really/long/path/used/by/the/top/bar/file/field/at/high/scale.json");
  rig.app().mark_saved();
  rig.app().show_toast("A LONG STATUS MESSAGE THAT MUST ELLIPSIZE OR MOVE WITHOUT OVERLAPPING", ToastKind::Error);
  REQUIRE(rig.ed().set_param(2, "gain", 0.7));
  rig.h().settle();
}

void check_topbar(WindowRig& rig) {
  const Rect top = rig.rect("topbar");
  const Rect view{0.0f, 0.0f, float(rig.width()), float(rig.height())};
  CHECK(inside(top, view));
  std::vector<std::string> names = {"topbar/brand", "topbar/divider", "topbar/name", "file/path", "file/open",
                                    "file/save", "topbar/bay/seg/0", "topbar/bay/seg/1", "topbar/bay/seg/2"};
  if (rig.has("topbar/unsaved")) names.push_back("topbar/unsaved");
  if (rig.has("topbar/toast")) names.push_back("topbar/toast");
  std::vector<std::pair<std::string, Rect>> controls;
  for (const std::string& n : {"topbar/brand", "topbar/divider", "topbar/name", "file/path", "file/open", "file/save",
                                "topbar/bay/seg/0", "topbar/bay/seg/1", "topbar/bay/seg/2"})
    REQUIRE_MESSAGE(rig.has(n), n << " missing at scale " << rig.h().theme().scale_percent());
  for (const std::string& n : names) {
    const Rect r = rig.rect(n);
    INFO("size " << rig.width() << "x" << rig.height() << " scale " << rig.h().theme().scale_percent() << " bay "
                 << int(rig.app().bay()) << " inspector " << rig.app().inspector_open() << " widget " << n);
    CHECK(r.w() > 0.0f);
    CHECK(r.h() > 0.0f);
    CHECK_MESSAGE(inside(r, top), n);
    CHECK_MESSAGE(inside(r, view), n);
    controls.push_back({n, r});
  }
  for (size_t a = 0; a < controls.size(); ++a)
    for (size_t b = a + 1; b < controls.size(); ++b) {
      INFO("size " << rig.width() << "x" << rig.height() << " scale " << rig.h().theme().scale_percent() << " bay "
                   << int(rig.app().bay()) << " inspector " << rig.app().inspector_open() << " pair "
                   << controls[a].first << " and " << controls[b].first);
      CHECK_FALSE(overlap(controls[a].second, controls[b].second));
    }
}

void scroll_to(WindowRig& rig, const std::string& name) {
  const Rect scroll = rig.rect("inspector/scroll");
  for (int i = 0; i < 80; ++i) {
    REQUIRE_MESSAGE(rig.has(name), name);
    const Rect r = rig.rect(name);
    if (r.y0 >= scroll.y0 && r.y1 <= scroll.y1) return;
    const float mid = 0.5f * (r.y0 + r.y1);
    const float scroll_mid = 0.5f * (scroll.y0 + scroll.y1);
    rig.h().wheel(scroll.cx(), scroll.cy(), mid > scroll_mid ? -1.0f : 1.0f);
  }
  FAIL("could not scroll to " << name);
}

}

TEST_CASE("T16 top bar controls never overlap or disappear across scales, sizes, bays and Inspector states") {
  const std::pair<int, int> sizes[] = {{800, 500}, {960, 600}, {1024, 640}, {1280, 720},
                                       {1344, 756}, {1600, 900}, {1920, 1080}};
  for (const auto& size : sizes) {
    WindowRig rig(size.first, size.second, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
    prepare(rig);
    for (int scale = 75; scale <= 200; ++scale) {
      rig.h().theme().set_scale_percent(scale);
      for (const Bay bay : {Bay::Patch, Bay::Control}) {
        for (const bool open : {true, false}) {
          rig.app().select_bay(bay);
          rig.app().set_inspector_open(open);
          rig.h().step();
          check_topbar(rig);
          if (bay == Bay::Control) {
            REQUIRE(rig.has("controlbay/deck"));
            const Rect deck = rig.rect("controlbay/deck");
            CHECK(inside(deck, rig.h().viewport()));
            CHECK(rig.rect("topbar").y1 <= deck.y0 + 0.5f);
          }
        }
      }
    }
  }
}

TEST_CASE("T16 top bar stays intact with an open dialog and the Performance Deck") {
  const std::pair<int, int> sizes[] = {{800, 500}, {1344, 756}};
  for (const auto& size : sizes) {
    for (int scale = 75; scale <= 200; ++scale) {
      WindowRig rig(size.first, size.second, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
      prepare(rig);
      rig.h().theme().set_scale_percent(scale);
      rig.app().set_inspector_open(true);
      rig.h().step();
      check_topbar(rig);
      rig.h().tap(ImGuiKey_Tab);
      REQUIRE(rig.bay().add_module_modal_open());
      rig.h().step();
      check_topbar(rig);
      rig.h().tap(ImGuiKey_Escape);
      rig.h().click("inspector/tabs_switcher/seg/2");
      rig.h().settle();
      REQUIRE(rig.has("settings/app"));
      scroll_to(rig, "settings/app/folder_button");
      rig.h().click("settings/app/folder_button");
      rig.h().settle();
      REQUIRE(rig.has("settings/app/folder_dialog"));
      check_topbar(rig);
      rig.h().tap(ImGuiKey_Escape);
      rig.app().select_bay(Bay::Control);
      rig.h().settle();
      REQUIRE(rig.has("controlbay/deck"));
      check_topbar(rig);
    }
  }
}
