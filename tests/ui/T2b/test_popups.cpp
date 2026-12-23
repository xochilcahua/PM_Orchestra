// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <tad/popups.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t2btest::Harness;
using t2btest::Rect;
using t2btest::check_px;
using t2btest::check_px_near;
using t2btest::count_color;

TEST_CASE("buttons draw variant tokens, ignore disabled clicks and activate by keyboard") {
  Harness h(360, 160);
  int clicks = 0;
  h.set_scene([&] {
    if (draw_button("btn/primary", {10, 10, 90, 36}, "PRIMARY", ButtonVariant::Primary, h.theme(), h.fonts()))
      ++clicks;
    if (draw_button("btn/secondary", {100, 10, 180, 36}, "SECONDARY", ButtonVariant::Secondary, h.theme(), h.fonts()))
      ++clicks;
    if (draw_button("btn/accent", {190, 10, 260, 36}, "ACCENT", ButtonVariant::Accent, h.theme(), h.fonts()))
      ++clicks;
    if (draw_button("btn/disabled", {270, 10, 350, 36}, "DISABLED", ButtonVariant::Disabled, h.theme(), h.fonts()))
      ++clicks;
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("btn/primary"));
  CHECK(h.rect("btn/primary").x0 == 10);
  CHECK(h.rect("btn/disabled").x1 == 350);
  check_px(h, 14, 16, c.button_primary_bg);
  check_px(h, 104, 16, c.button_secondary_bg);
  check_px(h, 194, 16, c.accent);
  check_px(h, 274, 16, c.button_disabled_bg);
  h.click("btn/primary");
  CHECK(clicks == 1);
  h.click("btn/accent");
  CHECK(clicks == 2);
  h.click("btn/disabled");
  CHECK(clicks == 2);

  Harness k(200, 120);
  int key_clicks = 0;
  k.set_scene([&] {
    if (draw_button("k/btn", {20, 20, 140, 52}, "APPLY", ButtonVariant::Primary, k.theme(), k.fonts()))
      ++key_clicks;
  });
  k.settle();
  k.key_tap(ImGuiKey_Tab);
  const Rect r = k.rect("k/btn");
  const Rect ring{r.x0 - 3, r.y0 - 3, r.x1 + 3, r.y1 + 3};
  CHECK(count_color(k, ring, c.accent) > 0);
  k.key_tap(ImGuiKey_Enter);
  CHECK(key_clicks == 1);
}

TEST_CASE("checkboxes toggle by click, Space and Enter and show checked and disabled states") {
  Harness h(280, 150);
  bool unchecked = false, checked = true, disabled = false;
  h.set_scene([&] {
    draw_checkbox("cb/unchecked", {16, 16, 250, 36}, "UNCHECKED", &unchecked, h.theme(), h.fonts());
    draw_checkbox("cb/checked", {16, 46, 250, 66}, "CHECKED", &checked, h.theme(), h.fonts());
    draw_checkbox("cb/disabled", {16, 76, 250, 96}, "DISABLED", &disabled, h.theme(), h.fonts(), true);
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("cb/unchecked/box"));
  const Rect ub = h.rect("cb/unchecked/box");
  const Rect cb = h.rect("cb/checked/box");
  CHECK(ub.w() == 13.0f);
  CHECK(ub.h() == 13.0f);
  check_px(h, int(ub.cx()), int(ub.cy()), c.panel);
  check_px(h, int(cb.cx()), int(cb.cy()), c.ink);
  h.click("cb/unchecked");
  CHECK(unchecked);
  h.click("cb/checked");
  CHECK_FALSE(checked);
  h.click("cb/disabled");
  CHECK_FALSE(disabled);

  Harness k(200, 100);
  bool value = false;
  k.set_scene([&] { draw_checkbox("k/cb", {20, 20, 180, 44}, "LEGATO", &value, k.theme(), k.fonts()); });
  k.settle();
  k.key_tap(ImGuiKey_Tab);
  const Rect kr = k.rect("k/cb");
  CHECK(count_color(k, {kr.x0 - 3, kr.y0 - 3, kr.x1 + 3, kr.y1 + 3}, c.accent) > 0);
  k.key_tap(ImGuiKey_Space);
  CHECK(value);
  k.key_tap(ImGuiKey_Enter);
  CHECK_FALSE(value);
}

TEST_CASE("switchers select active segment by click or keyboard and ignore disabled") {
  Harness h(320, 140);
  int active = 0;
  int disabled_active = 0;
  h.set_scene([&] {
    draw_switcher("sw/main", {20, 20, 280, 48}, {"LOW", "MID", "HIGH"}, &active, h.theme(), h.fonts());
    draw_switcher("sw/disabled", {20, 80, 280, 112}, {"A", "B"}, &disabled_active, h.theme(), h.fonts(), true, true);
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("sw/main/seg/0"));
  REQUIRE(h.has("sw/main/seg/2"));
  const Rect s0 = h.rect("sw/main/seg/0");
  const Rect s1 = h.rect("sw/main/seg/1");
  CHECK(s0.w() == s1.w());
  check_px(h, int(s0.cx()), int(s0.y0) + 4, c.button_primary_bg);
  h.click("sw/main/seg/1");
  CHECK(active == 1);
  check_px(h, int(s1.cx()), int(s1.y0) + 4, c.button_primary_bg);
  check_px(h, int(s0.cx()), int(s0.y0) + 4, c.button_secondary_bg);
  h.click("sw/disabled/seg/1");
  CHECK(disabled_active == 0);

  Harness k(320, 100);
  int ka = 0;
  k.set_scene([&] { draw_switcher("k/sw", {20, 20, 280, 48}, {"LOW", "MID", "HIGH"}, &ka, k.theme(), k.fonts()); });
  k.settle();
  k.key_tap(ImGuiKey_Tab);
  k.key_tap(ImGuiKey_Tab);
  k.key_tap(ImGuiKey_Enter);
  CHECK(ka == 1);
}

TEST_CASE("steppers clamp bounds, type valid numbers and choices, reject invalid input") {
  Harness h(380, 240);
  int number = 2;
  int choice = 1;
  int disabled = 3;
  StepperState number_state;
  StepperState choice_state;
  StepperState disabled_state;
  const std::vector<std::string> choices{"1/4", "1/8", "1/16"};
  h.set_scene([&] {
    draw_stepper("st/number", {16, 16, 216, 46}, &number, 1, 5, number_state, h.theme(), h.fonts());
    draw_stepper("st/choice", {16, 86, 216, 116}, &choice, 0, 2, choice_state, h.theme(), h.fonts(), &choices);
    draw_stepper("st/disabled", {16, 156, 216, 186}, &disabled, 1, 7, disabled_state, h.theme(), h.fonts(), nullptr, true)
        ;
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("st/number/minus"));
  REQUIRE(h.has("st/number/val"));
  const Rect nv = h.rect("st/number/val");
  check_px(h, int(nv.x0) + 3, int(nv.y0) + 2, c.panel);
  h.click("st/number/plus");
  CHECK(number == 3);
  h.click("st/number/minus");
  CHECK(number == 2);
  h.click("st/number/minus");
  CHECK(number == 1);
  h.click("st/number/minus");
  CHECK(number == 1);
  for (int i = 0; i < 6; ++i) h.click("st/number/plus");
  CHECK(number == 5);
  h.click("st/number/plus");
  CHECK(number == 5);

  h.click("st/number/val");
  REQUIRE(h.has("st/number/input"));
  h.type("4");
  h.key_tap(ImGuiKey_Enter);
  CHECK(number == 4);
  CHECK_FALSE(number_state.editing);

  h.click("st/number/val");
  h.type("9");
  h.key_tap(ImGuiKey_Enter);
  CHECK(number == 4);
  CHECK(number_state.invalid);
  CHECK_FALSE(number_state.editing);

  h.click("st/number/val");
  h.type("abc");
  h.key_tap(ImGuiKey_Enter);
  CHECK(number == 4);
  CHECK(number_state.invalid);

  h.click("st/number/val");
  h.type("3");
  h.key_tap(ImGuiKey_Escape);
  CHECK(number == 4);
  CHECK_FALSE(number_state.editing);
  CHECK_FALSE(number_state.invalid);

  h.click("st/choice/plus");
  CHECK(choice == 2);
  h.click("st/choice/minus");
  CHECK(choice == 1);
  h.click("st/choice/val");
  h.type("1/4");
  h.key_tap(ImGuiKey_Enter);
  CHECK(choice == 0);
  CHECK_FALSE(choice_state.invalid);
  h.click("st/choice/val");
  h.type("bogus");
  h.key_tap(ImGuiKey_Enter);
  CHECK(choice == 0);
  CHECK(choice_state.invalid);

  h.click("st/disabled/plus");
  CHECK(disabled == 3);
  h.click("st/disabled/val");
  CHECK_FALSE(disabled_state.editing);

  Harness k(260, 120);
  int kv = 2;
  StepperState ks;
  k.set_scene([&] { draw_stepper("k/st", {20, 20, 220, 50}, &kv, 1, 5, ks, k.theme(), k.fonts()); });
  k.settle();
  k.key_tap(ImGuiKey_Tab);
  k.key_tap(ImGuiKey_Enter);
  CHECK(kv == 1);
  k.key_tap(ImGuiKey_Tab);
  k.key_tap(ImGuiKey_Enter);
  REQUIRE(k.has("k/st/input"));
  k.type("4");
  k.key_tap(ImGuiKey_Enter);
  CHECK(kv == 4);
}

TEST_CASE("dropdowns open, select, scroll twenty entries, close on Escape and ignore disabled") {
  const std::vector<std::string> shapes{"SINE", "TRIANGLE", "SAW", "SQUARE", "S&H", "SMOOTH"};
  {
    Harness h(480, 420);
    int selected = 1;
    DropdownState st;
    h.set_scene([&] {
      draw_dropdown("dd", {20, 20, 200, 46}, shapes, &selected, st, h.theme(), h.fonts(), {0, 0, 480, 420});
    });
    h.settle();
    const ColorTokens& c = h.theme().colors().color;
    REQUIRE(h.has("dd"));
    CHECK(h.rect("dd").w() == 180.0f);
    check_px(h, 23, 23, c.panel);
    CHECK_FALSE(st.open);
    CHECK_FALSE(h.has("dd/popup"));
    h.click("dd");
    CHECK(st.open);
    REQUIRE(h.has("dd/popup"));
    CHECK_FALSE(h.has("dd/scrollbar"));
    REQUIRE(h.has("dd/option/3"));
    check_px(h, int(h.rect("dd/popup").x0) + 2, int(h.rect("dd/popup").y0) + 2, c.panel);
    const Rect raw = h.rect("dd/option/1");
    check_px(h, int(raw.x0) + 3, int(raw.y0) + 3, c.button_primary_bg);
    h.click("dd/option/3");
    CHECK(selected == 3);
    CHECK_FALSE(st.open);
    CHECK_FALSE(h.has("dd/popup"));
  }
  {
    Harness h(480, 420);
    int selected = 1;
    DropdownState st;
    h.set_scene([&] {
      draw_dropdown("dd", {20, 20, 200, 46}, shapes, &selected, st, h.theme(), h.fonts(), {0, 0, 480, 420});
    });
    h.settle();
    h.key_tap(ImGuiKey_Tab);
    h.key_tap(ImGuiKey_Enter);
    CHECK(st.open);
    h.key_tap(ImGuiKey_DownArrow);
    h.key_tap(ImGuiKey_UpArrow);
    h.key_tap(ImGuiKey_DownArrow);
    h.key_tap(ImGuiKey_DownArrow);
    h.key_tap(ImGuiKey_DownArrow);
    h.key_tap(ImGuiKey_Enter);
    CHECK(selected == 4);
    CHECK_FALSE(st.open);
    h.key_tap(ImGuiKey_Enter);
    CHECK(st.open);
    h.key_tap(ImGuiKey_Escape);
    CHECK_FALSE(st.open);
    CHECK(selected == 4);
  }
  {
    Harness h(480, 420);
    std::vector<std::string> opts;
    for (int i = 0; i < 20; ++i) opts.push_back("ENTRY " + std::to_string(i));
    int selected = 0;
    DropdownState st;
    h.set_scene([&] {
      draw_dropdown("dd20", {20, 20, 200, 46}, opts, &selected, st, h.theme(), h.fonts(), {0, 0, 480, 420});
    });
    h.settle();
    h.key_tap(ImGuiKey_Tab);
    h.key_tap(ImGuiKey_Enter);
    for (int i = 0; i < 19; ++i) h.key_tap(ImGuiKey_DownArrow);
    CHECK(st.active == 19);
    CHECK(st.scroll_first > 0);
    REQUIRE(h.has("dd20/option/19"));
    CHECK_FALSE(h.has("dd20/option/0"));
    const Rect pop = h.rect("dd20/popup");
    const Rect last = h.rect("dd20/option/19");
    CHECK(pop.h() <= 220.5f);
    CHECK(last.y0 >= pop.y0);
    CHECK(last.y1 <= pop.y1 + 0.5f);
    h.key_tap(ImGuiKey_Enter);
    CHECK(selected == 19);
  }
  {
    Harness h(480, 220);
    int selected = 0;
    DropdownState st;
    h.set_scene([&] {
      draw_dropdown("dd/dis", {20, 20, 200, 46}, shapes, &selected, st, h.theme(), h.fonts(), {0, 0, 480, 220},
                   true);
    });
    h.settle();
    h.click("dd/dis");
    CHECK_FALSE(st.open);
    CHECK_FALSE(h.has("dd/dis/popup"));
  }
}

TEST_CASE("context menus clamp, invoke callbacks and support keyboard and outside clicks") {
  Harness h(640, 360);
  int chosen = -1;
  ContextMenuState cm;
  std::vector<MenuItem> items = {
      {"ADD MODULE", "SHIFT+D", false, false, [&] { chosen = 0; }},
      {"", "", false, true, nullptr},
      {"BYPASS MODULE", "D", false, false, [&] { chosen = 2; }},
      {"DELETE MODULE", "X", true, false, [&] { chosen = 3; }},
  };
  bool ever_triggered = false;
  auto scene = [&] {
    if (draw_context_menu("ctx", cm, items, h.theme(), h.fonts(), {0, 0, 640, 360})) ever_triggered = true;
  };
  h.set_scene(scene);
  open_context_menu(cm, 100, 100);
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("ctx"));
  REQUIRE(h.has("ctx/item/0"));
  REQUIRE(h.has("ctx/sep/1"));
  REQUIRE(h.has("ctx/item/3"));
  CHECK_FALSE(h.has("ctx/item/1"));
  const Rect menu = h.rect("ctx");
  CHECK(menu.w() >= 215.0f);
  check_px(h, int(menu.x0) + 2, int(menu.y0) + 2, c.panel);
  const Rect sep = h.rect("ctx/sep/1");
  check_px(h, int(sep.cx()), int(sep.cy()), c.border_subtle);
  const Rect danger = h.rect("ctx/item/3");
  CHECK(count_color(h, danger, c.status_error) > 0);
  h.click("ctx/item/3");
  CHECK(chosen == 3);
  CHECK_FALSE(cm.open);
  CHECK(ever_triggered);

  chosen = -1;
  open_context_menu(cm, 100, 100);
  h.settle();
  h.key_tap(ImGuiKey_DownArrow);
  h.key_tap(ImGuiKey_Enter);
  CHECK(chosen == 2);
  CHECK_FALSE(cm.open);

  chosen = -1;
  open_context_menu(cm, 100, 100);
  h.settle();
  h.key_tap(ImGuiKey_Escape);
  CHECK_FALSE(cm.open);
  CHECK(chosen == -1);

  open_context_menu(cm, 100, 100);
  h.settle();
  h.click(500, 300);
  CHECK_FALSE(cm.open);

  open_context_menu(cm, 630, 350);
  h.settle();
  const Rect clamped = h.rect("ctx");
  CHECK(clamped.x0 >= 0.0f);
  CHECK(clamped.y0 >= 0.0f);
  CHECK(clamped.x1 <= 640.0f);
  CHECK(clamped.y1 <= 360.0f);
}

TEST_CASE("tooltips hover, hide on pointer down, clamp and wrap lines") {
  Harness h(400, 300);
  TooltipState tip;
  Rect target{40, 40, 120, 80};
  const std::string text = "FREEZE: LOCKS UNMODULATED\nPARAMETERS TO CONSTANTS";
  h.set_scene([&] {
    const Rect vp{0, 0, 400, 300};
    draw_tooltip("tip", tip, target, text, h.theme(), h.fonts(), vp);
  });
  h.settle();
  CHECK_FALSE(tip.visible);
  CHECK_FALSE(h.has("tip"));
  h.move(60, 60);
  REQUIRE(tip.visible);
  REQUIRE(h.has("tip"));
  const ColorTokens& c = h.theme().colors().color;
  const Rect tr = h.rect("tip");
  check_px(h, int(tr.x0) + 2, int(tr.y0) + 2, c.panel);
  CHECK(tr.x0 >= 0.0f);
  CHECK(tr.y0 >= 0.0f);
  CHECK(tr.x1 <= 400.0f);
  CHECK(tr.y1 <= 300.0f);
  h.move(200, 200);
  CHECK_FALSE(tip.visible);
  CHECK_FALSE(h.has("tip"));
  h.move(60, 60);
  REQUIRE(tip.visible);
  h.ui().mouse_button(0, true);
  h.ui().step();
  CHECK_FALSE(tip.visible);
  h.ui().mouse_button(0, false);
  h.ui().settle();

  Harness edge(400, 300);
  TooltipState corner;
  Rect corner_target{350, 250, 395, 295};
  edge.set_scene([&] {
    draw_tooltip("tip", corner, corner_target, "CLAMPED TOOLTIP TEXT", edge.theme(), edge.fonts(),
                 {0, 0, 400, 300});
  });
  edge.settle();
  edge.move(390, 290);
  REQUIRE(corner.visible);
  const Rect cr = edge.rect("tip");
  CHECK(cr.x0 >= 0.0f);
  CHECK(cr.y0 >= 0.0f);
  CHECK(cr.x1 <= 400.0f);
  CHECK(cr.y1 <= 300.0f);

  Harness placed(400, 300);
  TooltipState box;
  placed.set_scene([&] { draw_tooltip_box("tip2", box, placed.theme(), placed.fonts()); });
  place_tooltip(box, "LINE ONE\nLINE TWO", 100, 100, placed.theme(), placed.fonts(), {0, 0, 400, 300});
  placed.settle();
  REQUIRE(placed.has("tip2"));
  const Rect br = placed.rect("tip2");
  CHECK(br.w() > 20.0f);
  CHECK(br.h() > 20.0f);
}


TEST_CASE("stepper edit field fills between minus and plus and centres its text") {
  Harness h(340, 110);
  int value = 8;
  StepperState st;
  st.editing = true;
  st.invalid = true;
  st.buffer = "99";
  h.set_scene([&] {
    draw_stepper("st/edit", {20, 20, 260, 50}, &value, 1, 64, st, h.theme(), h.fonts());
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  const Rect r = h.rect("st/edit");
  REQUIRE(h.has("st/edit/input"));
  const Rect field = h.rect("st/edit/input");
  CHECK(field.x0 == doctest::Approx(r.x0 + 24.0f));
  CHECK(field.x1 == doctest::Approx(r.x1 - 24.0f));
  CHECK(field.y0 == doctest::Approx(r.y0));
  CHECK(field.y1 == doctest::Approx(r.y1));
  int top = 0, bottom = 0, left = 0, right = 0;
  for (int y = int(r.y0); y < int(r.y1); ++y) {
    for (int x = int(r.x0); x < int(r.x1); ++x) {
      const auto p = h.px(x, y);
      if (!t2btest::rgba_eq(p, c.status_error)) continue;
      if (y <= int(r.y0) + 1 && x >= int(field.x0) && x <= int(field.x1)) ++top;
      if (y >= int(r.y1) - 2 && x >= int(field.x0) && x <= int(field.x1)) ++bottom;
      if (x <= int(field.x0) + 1 && y >= int(field.y0) && y <= int(field.y1)) ++left;
      if (x >= int(field.x1) - 2 && y >= int(field.y0) && y <= int(field.y1)) ++right;
    }
  }
  CHECK(top > int(field.w() * 0.8f));
  CHECK(bottom > int(field.w() * 0.8f));
  CHECK(left > int(field.h() * 0.6f));
  CHECK(right > int(field.h() * 0.6f));
  int n = 0, minx = 100000, maxx = -1, miny = 100000, maxy = -1;
  for (int y = int(field.y0) + 4; y < int(field.y1) - 4; ++y) {
    for (int x = int(field.x0) + 4; x < int(field.x1) - 4; ++x) {
      const auto p = h.px(x, y);
      if (int(p.r) - int(p.g) > 40 && int(p.r) - int(p.b) > 40) {
        ++n;
        minx = std::min(minx, x);
        maxx = std::max(maxx, x);
        miny = std::min(miny, y);
        maxy = std::max(maxy, y);
      }
    }
  }
  REQUIRE(n > 4);
  CHECK(std::abs(0.5f * float(minx + maxx) - field.cx()) <= 3.5f);
  CHECK(std::abs(0.5f * float(miny + maxy) - field.cy()) <= 4.0f);
}

TEST_CASE("dropdowns with overflow show a scrollbar thumb that tracks scrolling") {
  std::vector<std::string> options;
  for (int i = 0; i < 20; ++i) options.push_back("ENTRY " + std::to_string(i));
  Harness h(480, 420);
  int selected = 0;
  DropdownState st;
  h.set_scene([&] {
    draw_dropdown("dd", {20, 20, 200, 46}, options, &selected, st, h.theme(), h.fonts(), {0, 0, 480, 420});
  });
  h.settle();
  h.click("dd");
  REQUIRE(st.open);
  REQUIRE(h.has("dd/scrollbar"));
  REQUIRE(h.has("dd/scrollbar/thumb"));
  const Rect pop = h.rect("dd/popup");
  const Rect sb = h.rect("dd/scrollbar");
  const Rect thumb = h.rect("dd/scrollbar/thumb");
  CHECK(sb.x0 >= pop.x0);
  CHECK(sb.x1 <= pop.x1);
  CHECK(sb.y0 >= pop.y0);
  CHECK(sb.y1 <= pop.y1);
  CHECK(sb.w() >= 6.0f);
  CHECK(sb.w() <= 10.0f);
  CHECK(sb.h() > 20.0f);
  CHECK(thumb.h() >= 8.0f);
  CHECK(thumb.h() < sb.h());
  CHECK(thumb.y0 >= sb.y0 - 0.5f);
  CHECK(thumb.y1 <= sb.y1 + 0.5f);
  const ColorTokens& c = h.theme().colors().color;
  check_px(h, int(thumb.cx()), int(thumb.cy()), c.border_subtle);
  check_px(h, int(sb.cx()), int(sb.y1) - 2, c.bg);
  const float before_y0 = thumb.y0;
  for (int i = 0; i < 19; ++i) h.key_tap(ImGuiKey_DownArrow);
  CHECK(st.active == 19);
  const Rect after = h.rect("dd/scrollbar/thumb");
  CHECK(after.y0 > before_y0 + 1.0f);
  CHECK(after.y0 >= sb.y0 - 0.5f);
  CHECK(after.y1 <= sb.y1 + 0.5f);
}
