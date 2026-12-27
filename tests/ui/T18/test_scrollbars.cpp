// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

using namespace t18test;

namespace {

void check_scrollbar(WindowRig& rig, const std::string& name) {
  REQUIRE(rig.has(name));
  const Rect track = rig.rect(name);
  const Rect thumb = rig.rect(name + "/thumb");
  REQUIRE(thumb.h() < track.h());
  CHECK(thumb.y0 == doctest::Approx(track.y0));
  const float dy = (track.h() - thumb.h()) * 0.5f;
  rig.drag(thumb.cx(), thumb.cy(), thumb.cx(), thumb.cy() + dy);
  rig.settle();
  CHECK(rig.rect(name + "/thumb").y0 - thumb.y0 == doctest::Approx(dy).epsilon(0.05));
  const Rect mid = rig.rect(name + "/thumb");
  rig.drag(mid.cx(), mid.cy(), mid.cx(), mid.cy() + 5000.0f);
  rig.settle();
  CHECK(rig.rect(name + "/thumb").y1 == doctest::Approx(track.y1).epsilon(0.01));
  rig.click(track.cx(), track.y0 + 2.0f);
  rig.settle();
  CHECK(rig.rect(name + "/thumb").y0 == doctest::Approx(track.y0).epsilon(0.02));
}

void expose_all(WindowRig& rig) {
  for (const pmo::PatchModule& m : rig.ed().patch().modules)
    for (const pmo::ParamInfo& p : rig.ed().info_of(m.id)->params) rig.ed().expose(m.id, p.id);
  rig.settle();
}

}

TEST_CASE("T18 the Inspector scrollbar follows the mouse") {
  WindowRig rig(900, 600);
  load_synth(rig);
  rig.select_module(id_of(rig, "envelope"));
  rig.app().set_inspector_open(true);
  set_scale(rig, 150);
  rig.settle();
  check_scrollbar(rig, "inspector/scrollbar");
}

TEST_CASE("T18 the Control Bay scrollbar follows the mouse") {
  WindowRig rig(900, 600);
  load_synth(rig);
  expose_all(rig);
  rig.click("topbar/bay/seg/0");
  rig.settle();
  check_scrollbar(rig, "controlbay/scrollbar");
  CHECK_FALSE(overlaps(rig.rect("controlbay/scrollbar"), rig.rect("inspector/handle")));
}

TEST_CASE("T18 panels scroll as far as the fingers move") {
  WindowRig rig(900, 600);
  load_synth(rig);
  expose_all(rig);
  rig.click("topbar/bay/seg/0");
  rig.settle();
  const Rect content = rig.rect("controlbay/content");
  const float before = rig.control().state().scroll_y;
  rig.wheel(content.cx(), content.cy(), -2.0f);
  CHECK(rig.control().state().scroll_y - before == doctest::Approx(40.0f));
}

TEST_CASE("T18 the Add Module list keeps the place it was scrolled to") {
  WindowRig rig(1280, 800);
  rig.move(300.0f, 300.0f);
  rig.tap(ImGuiKey_Tab);
  REQUIRE(rig.bay().add_module_modal_open());
  std::string first;
  float top = 0.0f;
  for (const std::string& name : rig.h().names())
    if (name.starts_with("patchbay/add_modal/item/") && (first.empty() || rig.rect(name).y0 < top)) {
      first = name;
      top = rig.rect(name).y0;
    }
  REQUIRE_FALSE(first.empty());
  const Rect r = rig.rect(first);
  rig.wheel(r.cx(), r.cy() + 60.0f, -6.0f);
  rig.settle();
  CHECK_FALSE(rig.has(first));
}

TEST_CASE("T18 a slow swipe scrolls an open dropdown row by row") {
  DropdownState state;
  int selected = 0;
  std::vector<std::string> options;
  for (int i = 0; i < 40; ++i) options.push_back("OPTION " + std::to_string(i));
  t17test::Harness h(400, 300);
  h.set_scene([&] {
    draw_dropdown("dd", {20.0f, 20.0f, 200.0f, 44.0f}, options, &selected, state, h.theme(), h.fonts(), h.viewport());
  });
  h.settle();
  h.click("dd");
  REQUIRE(state.open);
  const Rect popup = h.rect("dd/popup");
  for (int i = 0; i < 5; ++i) h.wheel(popup.cx(), popup.cy(), -0.1f);
  CHECK(state.scroll_first == 0);
  for (int i = 0; i < 40; ++i) h.wheel(popup.cx(), popup.cy(), -0.1f);
  CHECK(state.scroll_first >= 2);
  CHECK(state.scroll_first <= 5);
  const Rect track = h.rect("dd/scrollbar");
  h.drag(track.cx(), h.rect("dd/scrollbar/thumb").cy(), track.cx(), track.y1 + 50.0f);
  h.settle();
  CHECK(state.open);
  CHECK(h.has("dd/option/39"));
}

TEST_CASE("T18 an opened dropdown shows its chosen option") {
  DropdownState state;
  int selected = 35;
  std::vector<std::string> options;
  for (int i = 0; i < 40; ++i) options.push_back("OPTION " + std::to_string(i));
  t17test::Harness h(400, 300);
  h.set_scene([&] {
    draw_dropdown("dd", {20.0f, 20.0f, 200.0f, 44.0f}, options, &selected, state, h.theme(), h.fonts(), h.viewport());
  });
  h.settle();
  h.click("dd");
  CHECK(h.has("dd/option/35"));
}
