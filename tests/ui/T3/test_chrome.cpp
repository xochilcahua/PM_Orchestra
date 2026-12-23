// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <chrome/alert.h>
#include <chrome/app.h>
#include <chrome/inspector_shell.h>
#include <chrome/switcher.h>
#include <chrome/topbar.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <array>
#include <cmath>
#include <string>

#include "app_rig.h"
#include "harness.h"

using namespace pmo::ui;
using namespace pmo::ui::chrome;
using t3test::AppRig;
using t3test::Harness;
using t3test::check_px;
using t3test::check_rect_near;
using t3test::host_begin;
using t3test::host_end;
using t3test::line_h;
using t3test::text_w;
using t3test::upper;

namespace {

void fill_bg(const Theme& theme, int w, int h) {
  ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(0, 0), ImVec2(float(w), float(h)),
                                            to_u32(theme.colors().color.bg));
}

float expected_switcher_width(const Theme& theme, const FontSet& fonts) {
  const float s = theme.scale();
  const float sz = theme.font_size(FontSize::Label);
  const char* labels[] = {"CONTROL", "PATCH", "PRESET"};
  float w = 2.0f * kTokens.stroke.border * s;
  for (int i = 0; i < 3; ++i) {
    w += text_w(fonts.mono_bold, sz, labels[i]);
    w += 24.0f * s;
    if (i < 2) w += kTokens.stroke.border * s;
  }
  return w;
}

float expected_switcher_height(const Theme& theme) {
  const float s = theme.scale();
  return std::ceil(line_h(theme.font_size(FontSize::Label))) + 10.0f * s + 2.0f * kTokens.stroke.border * s;
}

}

TEST_CASE("top bar layout, colours, file controls and bay switcher follow the prototype") {
  Harness h(800, 140);
  TopbarState ts;
  ts.patch_name = "THREE";
  ts.bay = int(Bay::Patch);
  ts.preset_enabled = false;
  std::array<char, 512> path{};
  std::copy_n("three.json", 11, path.begin());
  ts.file_path = path.data();
  ts.file_path_size = int(path.size());
  h.set_scene([&] {
    host_begin(h.width(), h.height());
    fill_bg(h.theme(), h.width(), h.height());
    ts.file_path = path.data();
    draw_topbar("topbar", {0, 0, 800, 44}, ts, true, h.theme(), h.fonts());
    host_end();
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  REQUIRE(h.has("topbar"));
  check_rect_near(h.rect("topbar"), {0, 0, 800, 44}, 0.01f);
  check_px(h.ui(), 4, 2, c.panel);
  check_px(h.ui(), 4, 43, c.border);

  const float brand_w = text_w(h.fonts().ui_bold, 11.0f, "PM ORCHESTRA") + 20.0f;
  const float brand_h = std::ceil(line_h(11.0f)) + 10.0f;
  const Rect brand_exp{16.0f, (44.0f - brand_h) * 0.5f, 16.0f + brand_w, (44.0f + brand_h) * 0.5f};
  check_rect_near(h.rect("topbar/brand"), brand_exp);
  const Rect brand = h.rect("topbar/brand");
  check_px(h.ui(), int(brand.x0) + 2, int(brand.y0) + 2, c.badge_bg);

  const Rect div_exp{brand_exp.x1 + 12.0f, 13.0f, brand_exp.x1 + 13.0f, 31.0f};
  check_rect_near(h.rect("topbar/divider"), div_exp);
  check_px(h.ui(), int(div_exp.x0), 20, c.border_subtle);

  const float name_w = text_w(h.fonts().ui_bold, 13.0f, "THREE");
  const Rect name = h.rect("topbar/name");
  CHECK(name.x0 == doctest::Approx(div_exp.x1 + 12.0f).epsilon(0.01));
  CHECK(name.w() == doctest::Approx(name_w).epsilon(0.02));
  CHECK(name.cy() == doctest::Approx(22.0f).epsilon(0.02));
  CHECK_FALSE(h.has("topbar/unsaved"));

  const float sw_w = expected_switcher_width(h.theme(), h.fonts());
  const float sw_h = expected_switcher_height(h.theme());
  const Rect sw_exp{800.0f - 16.0f - sw_w, (44.0f - sw_h) * 0.5f, 784.0f, (44.0f + sw_h) * 0.5f};
  check_rect_near(h.rect("topbar/bay"), sw_exp);
  const char* labels[] = {"CONTROL", "PATCH", "PRESET"};
  float x = sw_exp.x0 + 1.0f;
  Rect segs[3];
  for (int i = 0; i < 3; ++i) {
    const float w = text_w(h.fonts().mono_bold, 11.0f, labels[i]) + 24.0f + (i < 2 ? 1.0f : 0.0f);
    const Rect exp{x, sw_exp.y0 + 1.0f, x + w, sw_exp.y1 - 1.0f};
    check_rect_near(h.rect("topbar/bay/seg/" + std::to_string(i)), exp);
    segs[i] = h.rect("topbar/bay/seg/" + std::to_string(i));
    x += w;
  }
  CHECK(segs[2].x1 == doctest::Approx(sw_exp.x1 - 1.0f).epsilon(0.01));
  check_px(h.ui(), int(segs[0].x0) + 2, int(segs[0].y0) + 2, c.button_secondary_bg);
  check_px(h.ui(), int(segs[1].x0) + 2, int(segs[1].y0) + 2, c.button_primary_bg);
  check_px(h.ui(), int(segs[2].x0) + 2, int(segs[2].y0) + 2,
           t3test::blend(c.button_secondary_bg, c.panel, 0.42f));

  REQUIRE(h.has("file/path"));
  REQUIRE(h.has("file/open"));
  REQUIRE(h.has("file/save"));
  const Rect p = h.rect("file/path"), o = h.rect("file/open"), sv = h.rect("file/save");
  for (const Rect& r : {p, o, sv}) {
    CHECK(r.y0 >= 0.0f);
    CHECK(r.y1 <= 44.0f);
    CHECK(r.h() >= 22.0f);
    CHECK(r.h() <= 26.0f);
    CHECK(r.x0 >= 0.0f);
    CHECK(r.x1 <= 800.0f);
  }
  CHECK(p.x1 <= o.x0 + 0.5f);
  CHECK(o.x1 <= sv.x0 + 0.5f);
  CHECK(sv.x1 <= sw_exp.x0 - 8.0f);
  CHECK(o.w() == doctest::Approx(text_w(h.fonts().mono_bold, 10.0f, "OPEN") + 20.0f).epsilon(0.02));
  CHECK(sv.w() == doctest::Approx(text_w(h.fonts().mono_bold, 10.0f, "SAVE") + 20.0f).epsilon(0.02));

  h.click("topbar/bay/seg/0");
  CHECK(ts.bay == int(Bay::Control));
  h.click("topbar/bay/seg/2");
  CHECK(ts.bay == int(Bay::Control));
  h.click("topbar/bay/seg/1");
  CHECK(ts.bay == int(Bay::Patch));

  h.click("file/path");
  h.type("saved.json");
  CHECK(std::string(path.data()) == "saved.json");
}

TEST_CASE("bay switcher uses natural segment widths, ignores disabled PRESET and supports keyboard") {
  Harness h(360, 120);
  BaySwitcherState st;
  st.active = int(Bay::Patch);
  st.preset_enabled = false;
  Rect rect{20, 20, 96, 47};
  h.set_scene([&] {
    host_begin(h.width(), h.height());
    fill_bg(h.theme(), h.width(), h.height());
    draw_bay_switcher("bay", rect, st, h.theme(), h.fonts());
    host_end();
  });
  h.settle();
  const float sw_w = expected_switcher_width(h.theme(), h.fonts());
  const float sw_h = expected_switcher_height(h.theme());
  rect = {20, 20, 20 + sw_w, 20 + sw_h};
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  const Rect seg0 = h.rect("bay/seg/0");
  const Rect seg1 = h.rect("bay/seg/1");
  const Rect seg2 = h.rect("bay/seg/2");
  CHECK(seg0.w() == doctest::Approx(text_w(h.fonts().mono_bold, 11.0f, "CONTROL") + 25.0f).epsilon(0.02));
  CHECK(seg1.w() == doctest::Approx(text_w(h.fonts().mono_bold, 11.0f, "PATCH") + 25.0f).epsilon(0.02));
  CHECK(seg2.w() == doctest::Approx(text_w(h.fonts().mono_bold, 11.0f, "PRESET") + 24.0f).epsilon(0.02));
  check_px(h.ui(), int(seg0.x0) + 2, int(seg0.y0) + 2, c.button_secondary_bg);
  check_px(h.ui(), int(seg1.x0) + 2, int(seg1.y0) + 2, c.button_primary_bg);
  check_px(h.ui(), int(seg2.x0) + 2, int(seg2.y0) + 2,
           t3test::blend(c.button_secondary_bg, c.panel, 0.42f));
  h.click("bay/seg/2");
  CHECK(st.active == int(Bay::Patch));
  h.click("bay/seg/0");
  CHECK(st.active == int(Bay::Control));

  Harness k(360, 120);
  BaySwitcherState ks;
  ks.active = int(Bay::Patch);
  Rect krect{20, 20, 20 + sw_w, 20 + sw_h};
  k.set_scene([&] {
    host_begin(k.width(), k.height());
    fill_bg(k.theme(), k.width(), k.height());
    draw_bay_switcher("bay", krect, ks, k.theme(), k.fonts());
    host_end();
  });
  k.settle();
  krect = {20, 20, 20 + expected_switcher_width(k.theme(), k.fonts()), 20 + expected_switcher_height(k.theme())};
  k.settle();
  k.key_tap(ImGuiKey_Tab);
  k.key_tap(ImGuiKey_Enter);
  CHECK(ks.active == int(Bay::Control));
}

TEST_CASE("alert banner uses error and warning colours, dismisses, and ellipsizes long messages") {
  Harness h(800, 140);
  AlertState st;
  show_alert(st, AlertKind::Error, "broken file");
  const float bh = alert_banner_height(h.theme());
  CHECK(bh == doctest::Approx(35.0f).epsilon(0.01));
  const Rect banner{0, 44, 800, 44 + bh};
  h.set_scene([&] {
    host_begin(h.width(), h.height());
    fill_bg(h.theme(), h.width(), h.height());
    const AlertResult r = draw_alert_banner("alert", banner, st, h.theme(), h.fonts());
    if (r.dismissed) clear_alert(st);
    host_end();
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  check_rect_near(h.rect("alert"), banner, 0.01f);
  check_px(h.ui(), 400, 70, c.panel);
  check_px(h.ui(), 400, 78, c.status_error);
  REQUIRE(h.has("alert/icon"));
  check_rect_near(h.rect("alert/icon"), {16, 44 + 7 + 3, 30, 44 + 7 + 17}, 2.0f);
  const Rect dis = h.rect("alert/dismiss");
  const float dw = text_w(h.fonts().mono_bold, 10.0f, "DISMISS") + 14.0f;
  check_rect_near(dis, {784.0f - dw, 51.0f, 784.0f, 71.0f});
  const Rect msg = h.rect("alert/message");
  CHECK(msg.x0 >= 38.0f);
  CHECK(msg.x1 <= dis.x0 - 8.0f);
  h.click("alert/dismiss");
  CHECK_FALSE(h.has("alert"));

  Harness w(800, 140);
  AlertState ws;
  show_alert(ws, AlertKind::Warning, "sample rate changed and will apply after restart");
  w.set_scene([&] {
    host_begin(w.width(), w.height());
    fill_bg(w.theme(), w.width(), w.height());
    draw_alert_banner("alert", {0, 44, 800, 44 + bh}, ws, w.theme(), w.fonts());
    host_end();
  });
  w.settle();
  check_px(w.ui(), 400, 78, w.theme().colors().color.status_warning);
  const Rect m2 = w.rect("alert/message");
  CHECK(m2.x1 <= w.rect("alert/dismiss").x0 - 8.0f);
  h.settle();
}

TEST_CASE("inspector shell places, overlays or reflows, shows shadow and handle, and toggles") {
  const Rect workspace{0, 44, 800, 500};
  const Rect open_shell = inspector_shell_rect(workspace, true, InspectorBehavior::Overlay);
  const Rect closed_shell = inspector_shell_rect(workspace, false, InspectorBehavior::Overlay);
  check_rect_near(open_shell, {520, 44, 800, 500}, 0.01f);
  check_rect_near(closed_shell, {788, 44, 800, 500}, 0.01f);
  check_rect_near(inspector_stage_rect(workspace, true, InspectorBehavior::Overlay), workspace, 0.01f);
  check_rect_near(inspector_stage_rect(workspace, true, InspectorBehavior::Reflow), {0, 44, 520, 500}, 0.01f);
  check_rect_near(inspector_stage_rect(workspace, false, InspectorBehavior::Reflow), {0, 44, 788, 500}, 0.01f);
  const Rect handle_open = inspector_handle_rect(workspace, true, InspectorBehavior::Overlay);
  check_rect_near(handle_open, {498, 44 + (456.0f - 28.0f) * 0.5f, 520, 44 + (456.0f + 28.0f) * 0.5f},
                  0.01f);

  Harness h(800, 500);
  InspectorShellState st;
  st.open = true;
  st.behavior = InspectorBehavior::Overlay;
  h.set_scene([&] {
    host_begin(h.width(), h.height());
    fill_bg(h.theme(), h.width(), h.height());
    InspectorContent content;
    content.tabs_height = 44.0f;
    content.draw_tabs = [&](const Rect& r) {
      ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1),
                                                to_u32(h.theme().colors().color.surface_elevated));
    };
    draw_inspector_shell("inspector", {0, 44, 800, 500}, st, h.theme(), h.fonts(), content);
    host_end();
  });
  h.settle();
  const ColorTokens& c = h.theme().colors().color;
  check_rect_near(h.rect("inspector"), {520, 44, 800, 500}, 0.01f);
  check_rect_near(h.rect("inspector/handle"), {498, 258, 520, 286});
  check_px(h.ui(), 522, 250, c.panel);
  check_px(h.ui(), 520, 250, c.border);
  check_px(h.ui(), 516, 250, t3test::blend(c.shadow_offset, c.bg, 1.0f));
  const Rect ht = h.rect("inspector/handle");
  check_px(h.ui(), int(ht.x0) + 4, int(ht.y0) + 4, c.panel);
  CHECK(h.has("inspector/body"));
  CHECK(h.has("inspector/tabs"));
  CHECK(h.has("inspector/scroll"));
  check_rect_near(h.rect("inspector/tabs"), {521, 44, 800, 88}, 1.0f);
  h.click("inspector/handle");
  REQUIRE_FALSE(st.open);
  h.settle();
  check_rect_near(h.rect("inspector"), {788, 44, 800, 500}, 0.01f);
  check_rect_near(h.rect("inspector/handle"), {766, 258, 788, 286});
  CHECK_FALSE(h.has("inspector/body"));
  CHECK_FALSE(h.has("inspector/tabs"));
  check_px(h.ui(), 790, 250, c.panel);
  check_px(h.ui(), 784, 250, t3test::blend(c.shadow_offset, c.bg, 1.0f));
  h.click("inspector/handle");
  CHECK(st.open);
}

TEST_CASE("app chrome bay switching, inspector keyboard shortcuts, clipping and idle redraw") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    INFO(size.first << "x" << size.second);
    AppRig rig(size.first, size.second);
    rig.load_three();
    rig.app().set_file_path("three.json");
    rig.settle();
    const ColorTokens& c = rig.theme().colors().color;
    REQUIRE(rig.has("topbar"));
    REQUIRE(rig.has("topbar/bay/seg/0"));
    REQUIRE(rig.has("file/path"));
    REQUIRE(rig.has("inspector"));
    check_px(rig.ui(), 4, 2, c.panel);
    check_px(rig.ui(), int(rig.rect("inspector").x1) - 2, 300, c.panel);
    for (const auto& name : rig.ui().widgets().names()) {
      const Rect r = rig.ui().widgets().rect(name);
      INFO("registry " << name << " " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
      CHECK(r.x0 >= -0.5f);
      CHECK(r.y0 >= -0.5f);
      CHECK(r.x1 <= float(size.first) + 0.5f);
      CHECK(r.y1 <= float(size.second) + 0.5f);
    }
    rig.click("topbar/bay/seg/0");
    CHECK(rig.app().bay() == Bay::Control);
    rig.click("topbar/bay/seg/2");
    CHECK(rig.app().bay() == Bay::Control);
    rig.click("topbar/bay/seg/1");
    CHECK(rig.app().bay() == Bay::Patch);

    rig.key_tap(ImGuiKey_N);
    CHECK_FALSE(rig.app().inspector_open());
    CHECK(rig.rect("inspector").w() == doctest::Approx(12.0f).epsilon(0.01));
    rig.key_tap(ImGuiKey_RightBracket);
    CHECK(rig.app().inspector_open());
    CHECK(rig.rect("inspector").w() == doctest::Approx(280.0f).epsilon(0.01));
    rig.click("inspector/handle");
    CHECK_FALSE(rig.app().inspector_open());
    rig.click("inspector/handle");
    CHECK(rig.app().inspector_open());

    const uint64_t h0 = rig.ui().draw_hash();
    int changed = 0;
    for (int i = 0; i < 30; ++i) {
      rig.ui().step();
      if (rig.ui().draw_hash() != h0) ++changed;
    }
    CHECK(changed == 0);
  }

  AppRig small(800, 500);
  small.load_three("A VERY LONG PATCH NAME THAT MUST BE ELLIPSIZED IN THE TOP BAR WITHOUT OVERLAPPING ANY CONTROL");
  small.app().set_file_path("some/really/long/path/to/a/patch/file/that/does/not/fit/in/the/field.json");
  small.app().show_toast("A STATUS MESSAGE THAT IS LONG ENOUGH TO NEED ELLIPSIS AT 800 PIXELS WIDE", ToastKind::Error);
  small.app().show_alert(AlertKind::Error,
                         "This is a deliberately long alert message that must stay inside the banner and not overlap the dismiss button at 800x500.");
  small.app().mark_saved();
  small.ed().set_param(1, "freq", 64.0);
  small.settle();
  REQUIRE(small.has("topbar/unsaved"));
  REQUIRE(small.has("topbar/toast"));
  REQUIRE(small.has("alert"));
  const Rect name = small.rect("topbar/name");
  const Rect dot = small.rect("topbar/unsaved");
  const Rect toast = small.rect("topbar/toast");
  const Rect switcher = small.rect("topbar/bay");
  const Rect open = small.rect("file/open");
  const Rect save = small.rect("file/save");
  const Rect path = small.rect("file/path");
  const Rect brand = small.rect("topbar/brand");
  const Rect divider = small.rect("topbar/divider");
  const Rect msg = small.rect("alert/message");
  const Rect dis = small.rect("alert/dismiss");
  CHECK(brand.x1 <= divider.x0 + 0.5f);
  CHECK(divider.x1 <= name.x0 + 0.5f);
  CHECK(name.x1 <= dot.x0 + 0.5f);
  CHECK(dot.x1 <= path.x0 + 0.5f);
  CHECK(path.x1 <= open.x0 + 0.5f);
  CHECK(open.x1 <= save.x0 + 0.5f);
  CHECK(save.x1 <= toast.x0 + 0.5f);
  CHECK(toast.x1 <= switcher.x0 + 0.5f);
  CHECK(switcher.x1 <= float(small.width()) - 16.0f + 0.5f);
  CHECK(name.w() <= 300.0f + 0.5f);
  CHECK(toast.x0 >= 0.0f);
  CHECK(toast.x1 <= float(small.width()));
  CHECK(msg.x1 <= dis.x0 - 4.0f);
  for (const auto& n : small.ui().widgets().names()) {
    const Rect r = small.ui().widgets().rect(n);
    INFO("registry " << n << " " << r.x0 << " " << r.y0 << " " << r.x1 << " " << r.y1);
    CHECK(r.x0 >= -0.5f);
    CHECK(r.y0 >= -0.5f);
    CHECK(r.x1 <= float(small.width()) + 0.5f);
    CHECK(r.y1 <= float(small.height()) + 0.5f);
  }
  small.click("file/path");
  small.key_tap(ImGuiKey_N);
  CHECK(small.app().inspector_open());
}

TEST_CASE("dark theme chrome uses dark tokens") {
  AppRig rig(800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
  rig.load_three();
  rig.app().set_file_path("three.json");
  rig.settle();
  const ColorTokens& c = rig.theme().colors().color;
  check_px(rig.ui(), 4, 2, c.panel);
  const Rect brand = rig.rect("topbar/brand");
  check_px(rig.ui(), int(brand.x0) + 2, int(brand.y0) + 2, c.badge_bg);
  const Rect seg = rig.rect("topbar/bay/seg/1");
  check_px(rig.ui(), int(seg.x0) + 2, int(seg.y0) + 2, c.button_primary_bg);
  check_px(rig.ui(), int(rig.rect("inspector").x0) + 2, 300, c.panel);
}
