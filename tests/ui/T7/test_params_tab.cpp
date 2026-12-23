// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <inspector/expose.h>
#include <inspector/inspector.h>
#include <inspector/params_tab.h>
#include <tad/format.h>
#include <tad/tokens.h>

#include <cmath>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::Json;
using pmo::ParamInfo;
using pmo::PatchModule;
using t7test::Rig;
using t7test::blend;
using t7test::check_px;
using t7test::check_rect_near;
using t7test::inside;
using t7test::line_h;
using t7test::upper;

namespace {

struct Geom {
  const Theme& theme;
  float s = 1.0f;
  float border = 1.0f;
  float hairline = 1.0f;
  float gap = 12.0f;
  float pad = 12.0f;
  float key_w = 88.0f;
  float col_gap = 8.0f;
  float micro = 10.0f;
  float label = 11.0f;
  float compact_h = 0.0f;
  float stepper_h = 0.0f;
  float checkbox_h = 0.0f;
  float input_h = 0.0f;
  float inline_h = 0.0f;
  float heading_h = 0.0f;
  float tabs_h = 0.0f;
  Rect shell{};
  Rect body{};
  Rect tabs{};
  Rect scroll{};
  Rect inner{};

  Geom(const Theme& t, int width, int height) : theme(t) {
    s = theme.scale();
    border = kTokens.stroke.border * s;
    hairline = kTokens.stroke.hairline * s;
    gap = 12.0f * s;
    pad = 12.0f * s;
    key_w = 88.0f * s;
    col_gap = 8.0f * s;
    micro = theme.font_size(FontSize::Micro);
    label = theme.font_size(FontSize::Label);
    compact_h = line_h(micro) + 8.0f * s + 2.0f * border;
    stepper_h = 24.0f * s;
    checkbox_h = line_h(micro);
    input_h = line_h(label) + 10.0f * s + 2.0f * border;
    inline_h = line_h(label) + 2.0f * s;
    heading_h = line_h(label) + 4.0f * s + border;
    tabs_h = 12.0f * s + compact_h + 12.0f * s + hairline;
    const float shell_w = float(kTokens.space.inspector_width) * s;
    shell = {float(width) - shell_w, 0.0f, float(width), float(height)};
    body = {shell.x0 + border, shell.y0, shell.x1, shell.y1};
    tabs = {body.x0, body.y0, body.x1, body.y0 + tabs_h};
    scroll = {body.x0, tabs.y1, body.x1, body.y1};
    inner = {scroll.x0 + pad, scroll.y0 + pad, scroll.x1 - pad, scroll.y1 - pad};
  }

  float row_h(float control_h) const {
    return std::max(line_h(micro), control_h) + 10.0f * s + border;
  }
};

}

TEST_CASE("T7 Patch Inspector: real Parameter table, choices, badges, units and open editor") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  rig.state().bay = InspectorBay::Patch;
  rig.state().selected_modules = {1};
  rig.settle();
  const Geom g(rig.theme(), rig.width(), rig.height());
  const ColorTokens& c = rig.theme().colors().color;

  REQUIRE(rig.has("inspector"));
  check_rect_near(rig.rect("inspector"), g.shell, 0.01f);
  check_rect_near(rig.rect("inspector/tabs"), g.tabs, 0.01f);
  check_rect_near(rig.rect("inspector/scroll"), g.scroll, 0.01f);
  REQUIRE(rig.has("inspector/tabs_switcher"));
  check_rect_near(rig.rect("inspector/tabs_switcher"),
                  {g.inner.x0, g.tabs.y0 + 12.0f, g.inner.x1, g.tabs.y0 + 12.0f + g.compact_h});
  check_px(rig.ui(), int(rig.rect("inspector/tabs_switcher/seg/0").cx()), int(g.tabs.y0 + 16.0f),
           c.button_primary_bg);
  check_px(rig.ui(), int(rig.rect("inspector/tabs_switcher/seg/1").cx()), int(g.tabs.y0 + 16.0f),
           c.button_secondary_bg);
  check_px(rig.ui(), int(g.inner.x0) + 2, int(g.inner.y0) + 2, c.panel);

  REQUIRE(rig.has("inspector/heading"));
  const Rect heading{g.inner.x0, g.inner.y0, g.inner.x1, g.inner.y0 + g.heading_h};
  check_rect_near(rig.rect("inspector/heading"), heading, 0.01f);
  check_px(rig.ui(), int(g.inner.x0) + 10, int(heading.y1) - 1, c.border);
  CHECK_FALSE(rig.has("inspector/open_editor"));

  float y = heading.y1 + g.gap;
  const Rect row_model{g.inner.x0, y, g.inner.x1, y + g.row_h(g.compact_h)};
  check_rect_near(rig.rect("inspector/param/model"), row_model, 0.01f);
  y = row_model.y1;
  const Rect row_cutoff{g.inner.x0, y, g.inner.x1, y + g.row_h(g.inline_h)};
  check_rect_near(rig.rect("inspector/param/cutoff"), row_cutoff, 0.01f);
  y = row_cutoff.y1;
  const Rect row_res{g.inner.x0, y, g.inner.x1, y + g.row_h(g.inline_h)};
  check_rect_near(rig.rect("inspector/param/resonance"), row_res, 0.01f);
  y = row_res.y1;
  const Rect row_drive{g.inner.x0, y, g.inner.x1, y + g.row_h(g.inline_h)};
  check_rect_near(rig.rect("inspector/param/drive"), row_drive, 0.01f);
  const float table_bottom = row_drive.y1;

  const Rect key_model{g.inner.x0, row_model.y0 + 5.0f, g.inner.x0 + g.key_w, row_model.y1 - g.border - 5.0f};
  const Rect val_model{key_model.x1 + g.col_gap, key_model.y0, g.inner.x1, key_model.y1};
  check_rect_near(rig.rect("inspector/param/model/key"), key_model, 0.01f);
  check_rect_near(rig.rect("inspector/param/model/value"), val_model, 0.01f);
  check_rect_near(rig.rect("inspector/param/model/control"), val_model, 0.01f);
  CHECK_FALSE(rig.has("inspector/param/model/control/seg/0"));
  check_px(rig.ui(), int(val_model.x0) + 3, int(val_model.y0) + 3, c.panel);
  check_px(rig.ui(), int(rig.rect("inspector/param/model/key").x0) + 2, int(row_model.y0) + 2, c.panel);

  const Rect cutoff_key{g.inner.x0, row_cutoff.y0 + 5.0f, g.inner.x0 + g.key_w, row_cutoff.y1 - g.border - 5.0f};
  check_rect_near(rig.rect("inspector/param/cutoff/key"), cutoff_key, 0.01f);
  REQUIRE(rig.has("inspector/param/cutoff/badge/modulated"));
  REQUIRE(rig.has("inspector/param/cutoff/badge/exposed"));
  CHECK_FALSE(rig.has("inspector/param/model/badge/modulated"));
  CHECK_FALSE(rig.has("inspector/param/model/badge/exposed"));
  const Rect mod_badge = rig.rect("inspector/param/cutoff/badge/modulated");
  check_px(rig.ui(), int(mod_badge.cx()), int(mod_badge.cy()), c.accent);
  const Rect exp_badge = rig.rect("inspector/param/cutoff/badge/exposed");
  check_px(rig.ui(), int(exp_badge.cx()), int(exp_badge.cy()), c.panel);

  const Rect row_expose{g.inner.x0, table_bottom + g.gap, g.inner.x1, table_bottom + g.gap + g.row_h(g.checkbox_h)};
  check_rect_near(rig.rect("inspector/expose_row"), row_expose, 0.01f);
  REQUIRE(rig.has("inspector/expose"));
  REQUIRE(rig.has("inspector/expose/box"));
  check_px(rig.ui(), int(rig.rect("inspector/expose/box").cx()), int(rig.rect("inspector/expose/box").cy()), c.panel);

  rig.click("inspector/param/cutoff/key");
  CHECK(rig.state().selected_param == "cutoff");
  rig.settle();
  check_px(rig.ui(), int(rig.rect("inspector/expose/box").cx()), int(rig.rect("inspector/expose/box").cy()), c.ink);

  rig.click("inspector/param/model/control");
  REQUIRE(rig.has("inspector/param/model/control/option/2"));
  rig.click("inspector/param/model/control/option/2");
  CHECK(rig.ed().find_module(1)->params.at("model") == 2.0);
  rig.click("inspector/param/model/control");
  REQUIRE(rig.has("inspector/param/model/control/option/0"));
  rig.click("inspector/param/model/control/option/0");
  CHECK(rig.ed().find_module(1)->params.at("model") == 0.0);

  const ParamInfo* cutoff_info = rig.ed().param_info(1, "cutoff");
  const ParamInfo* drive_info = rig.ed().param_info(3, "drive");
  const ParamInfo* rate_info = rig.ed().param_info(2, "rate");
  const ParamInfo* attack_info = rig.ed().param_info(8, "attack");
  const ParamInfo* fine_info = rig.ed().param_info(6, "fine");
  REQUIRE(cutoff_info != nullptr);
  REQUIRE(drive_info != nullptr);
  REQUIRE(rate_info != nullptr);
  REQUIRE(attack_info != nullptr);
  REQUIRE(fine_info != nullptr);
  CHECK(format_param_value(*cutoff_info, 84.0) == "1.05 KHZ");
  CHECK(format_param_value(*drive_info, 6.0) == "6.0 DB");
  CHECK(format_param_value(*rate_info, 2.5) == "2.50 HZ");
  CHECK(format_param_value(*attack_info, 0.01) == "10 MS");
  CHECK(format_param_value(*fine_info, 0.5) == "50 CT");
  double parsed = 0.0;
  CHECK(parse_param_value(*cutoff_info, "880 hz", parsed));
  CHECK(parsed == doctest::Approx(81.0).epsilon(1e-3));
  CHECK(parse_param_value(*fine_info, "25 ct", parsed));
  CHECK(parsed == doctest::Approx(0.25).epsilon(1e-6));
  CHECK_FALSE(parse_param_value(*cutoff_info, "not a number", parsed));

  rig.state().selected_modules = {5};
  rig.state().selected_param.clear();
  rig.settle();
  REQUIRE(rig.has("inspector/open_editor"));
  check_rect_near(rig.rect("inspector/open_editor"),
                  {g.inner.x0, heading.y1 + g.gap, g.inner.x1, heading.y1 + g.gap + g.compact_h}, 0.01f);
  uint32_t opened = 0;
  rig.hooks().open_editor = [&](uint32_t id) { opened = id; };
  rig.click("inspector/open_editor");
  CHECK(opened == 5);
  CHECK(std::string(editor_title_for_module(*rig.ed().info_of(5))) == "MODES");
  CHECK(std::string(editor_title_for_module(*rig.ed().info_of(6))) == "TABLE");
  CHECK(std::string(editor_title_for_module(*rig.ed().info_of(10))) == "BANDS");
  CHECK(std::string(editor_title_for_module(*rig.ed().info_of(9))) == "CURVE");
  CHECK(editor_title_for_module(*rig.ed().info_of(11)) == nullptr);
  CHECK(editor_title_for_module(*rig.ed().info_of(1)) == nullptr);

  rig.state().selected_modules = {5};
  rig.state().open_editor_module = 5;
  rig.settle();
  CHECK_FALSE(rig.has("inspector/open_editor"));
  rig.state().open_editor_module = 0;

  rig.state().selected_modules = {11};
  rig.settle();
  CHECK_FALSE(rig.has("inspector/open_editor"));
  rig.state().selected_modules = {6};
  rig.settle();
  REQUIRE(rig.has("inspector/open_editor"));
  rig.state().selected_modules = {10};
  rig.settle();
  REQUIRE(rig.has("inspector/open_editor"));
  rig.state().selected_modules = {9};
  rig.settle();
  REQUIRE(rig.has("inspector/open_editor"));
}

TEST_CASE("T7 Patch Inspector: inline value drag, reset, typed entry, invalid input and Wavetable cents") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  rig.state().bay = InspectorBay::Patch;
  rig.state().selected_modules = {1};
  rig.settle();
  const Geom g(rig.theme(), rig.width(), rig.height());
  const ColorTokens& c = rig.theme().colors().color;
  const ParamInfo& cutoff = *rig.ed().param_info(1, "cutoff");
  REQUIRE(rig.has("inspector/param/cutoff/control"));
  const Rect value = rig.rect("inspector/param/cutoff/control");
  CHECK(value.h() == doctest::Approx(g.inline_h).epsilon(0.01));

  const double start_norm = val_to_norm(84.0, 0.0, 127.0, Taper::Fine, false);
  const double expected_norm = std::clamp(start_norm - 20.0 / 140.0, 0.0, 1.0);
  const double expected = norm_to_val(expected_norm, 0.0, 127.0, Taper::Fine, false);
  rig.drag(value.cx(), value.cy(), value.cx(), value.cy() + 20.0f, 0, 10);
  CHECK(rig.ed().find_module(1)->params.at("cutoff") == doctest::Approx(expected).epsilon(1e-3));
  CHECK(format_param_value(cutoff, rig.ed().find_module(1)->params.at("cutoff")) != "1.05 KHZ");

  rig.click(value.cx(), value.cy());
  rig.click(value.cx(), value.cy());
  CHECK(rig.ed().find_module(1)->params.at("cutoff") == doctest::Approx(69.0));

  rig.click(value.cx(), value.cy());
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.has("inspector/param/cutoff/control/edit"));
  rig.type("880 hz");
  rig.key_tap(ImGuiKey_Enter);
  CHECK(rig.ed().find_module(1)->params.at("cutoff") == doctest::Approx(81.0).epsilon(1e-3));
  CHECK_FALSE(rig.has("inspector/param/cutoff/control/edit"));

  rig.click(value.cx(), value.cy());
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.has("inspector/param/cutoff/control/edit"));
  rig.type("garbage");
  rig.key_tap(ImGuiKey_Enter);
  CHECK(rig.ed().find_module(1)->params.at("cutoff") == doctest::Approx(81.0).epsilon(1e-3));
  REQUIRE(rig.has("inspector/param/cutoff/control/edit"));
  const Rect edit = rig.rect("inspector/param/cutoff/control/edit");
  check_px(rig.ui(), int(edit.x0), int(edit.cy()), c.status_error);
  for (int i = 0; i < 35; ++i) rig.ui().step();
  rig.settle();
  CHECK_FALSE(rig.has("inspector/param/cutoff/control/edit"));
  CHECK(rig.ed().find_module(1)->params.at("cutoff") == doctest::Approx(81.0).epsilon(1e-3));

  rig.click(value.cx(), value.cy());
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.has("inspector/param/cutoff/control/edit"));
  rig.type("100");
  rig.key_tap(ImGuiKey_Escape);
  CHECK(rig.ed().find_module(1)->params.at("cutoff") == doctest::Approx(81.0).epsilon(1e-3));
  CHECK_FALSE(rig.has("inspector/param/cutoff/control/edit"));

  rig.click(value.cx(), value.cy());
  rig.key_tap(ImGuiKey_Backspace);
  CHECK(rig.ed().find_module(1)->params.at("cutoff") == doctest::Approx(69.0));

  rig.state().selected_modules = {6};
  rig.state().selected_param.clear();
  rig.settle();
  REQUIRE(rig.has("inspector/param/fine/control"));
  const Rect fine_value = rig.rect("inspector/param/fine/control");
  rig.click(fine_value.cx(), fine_value.cy());
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.has("inspector/param/fine/control/edit"));
  rig.type("25 ct");
  rig.key_tap(ImGuiKey_Enter);
  CHECK(rig.ed().find_module(6)->params.at("fine") == doctest::Approx(0.25).epsilon(1e-6));
  CHECK(format_param_value(*rig.ed().param_info(6, "fine"), 0.25) == "25 CT");

  rig.state().selected_modules = {5};
  rig.state().selected_param.clear();
  rig.settle();
  REQUIRE(rig.has("inspector/param/modes/control/plus"));
  CHECK(rig.ed().find_module(5)->params.at("modes") == 31.0);
  rig.click("inspector/param/modes/control/plus");
  CHECK(rig.ed().find_module(5)->params.at("modes") == 32.0);
  rig.click("inspector/param/modes/control/minus");
  CHECK(rig.ed().find_module(5)->params.at("modes") == 31.0);

  rig.state().selected_modules = {2};
  rig.state().selected_param.clear();
  rig.settle();
  REQUIRE(rig.has("inspector/param/shape/control"));
  CHECK_FALSE(rig.has("inspector/param/shape/control/seg/0"));
  rig.click("inspector/param/shape/control");
  REQUIRE(rig.has("inspector/param/shape/control/option/3"));
  rig.click("inspector/param/shape/control/option/3");
  CHECK(rig.ed().find_module(2)->params.at("shape") == 3.0);

  rig.state().selected_modules = {7};
  rig.state().selected_param.clear();
  rig.settle();
  REQUIRE(rig.has("inspector/param/slope/control/seg/1"));
  rig.click("inspector/param/slope/control/seg/1");
  CHECK(rig.ed().find_module(7)->params.at("slope") == 1.0);

  const uint32_t osc = rig.ed().add_module("analog_osc", 0.0, 0.0);
  REQUIRE(osc > 0);
  rig.state().selected_modules = {osc};
  rig.state().selected_param.clear();
  rig.settle();
  REQUIRE(rig.has("inspector/param/unison/control/plus"));
  CHECK(rig.ed().find_module(osc)->params.at("unison") == 0.0);
  rig.click("inspector/param/unison/control/plus");
  CHECK(rig.ed().find_module(osc)->params.at("unison") == 1.0);
}

TEST_CASE("T7 Patch Inspector: real disabled rules follow Module type ids, Choice indices and Modal Table B") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));

  auto control_edits = [&](uint32_t module, const char* param) {
    rig.state().selected_modules = {module};
    rig.state().selected_param.clear();
    rig.settle();
    REQUIRE(rig.has(std::string("inspector/param/") + param + "/control"));
    const Rect r = rig.rect(std::string("inspector/param/") + param + "/control");
    rig.click(r.cx(), r.cy());
    rig.key_tap(ImGuiKey_Enter);
    return rig.has(std::string("inspector/param/") + param + "/control/edit");
  };

  rig.state().bay = InspectorBay::Patch;
  CHECK(control_edits(4, "length") == false);
  rig.state().selected_modules = {4};
  rig.settle();
  rig.click("inspector/param/model/control/seg/1");
  CHECK(control_edits(4, "length") == true);
  rig.key_tap(ImGuiKey_Escape);

  rig.state().selected_modules = {7};
  rig.settle();
  CHECK(control_edits(7, "gain") == false);
  rig.state().selected_modules = {7};
  rig.settle();
  rig.click("inspector/param/response/control");
  REQUIRE(rig.has("inspector/param/response/control/option/6"));
  rig.click("inspector/param/response/control/option/6");
  CHECK(control_edits(7, "gain") == true);
  rig.key_tap(ImGuiKey_Escape);

  rig.state().selected_modules = {3};
  rig.settle();
  CHECK(control_edits(3, "crush") == false);
  rig.state().selected_modules = {3};
  rig.settle();
  rig.click("inspector/param/model/control");
  REQUIRE(rig.has("inspector/param/model/control/option/6"));
  rig.click("inspector/param/model/control/option/6");
  CHECK(control_edits(3, "crush") == true);
  rig.key_tap(ImGuiKey_Escape);

  rig.state().selected_modules = {2};
  rig.settle();
  CHECK(control_edits(2, "rate") == false);
  rig.state().selected_modules = {2};
  rig.settle();
  REQUIRE(rig.has("inspector/param/division/control"));
  rig.click("inspector/param/division/control");
  REQUIRE(rig.has("inspector/param/division/control/option/2"));
  rig.key_tap(ImGuiKey_Escape);
  rig.click("inspector/param/sync/control/seg/0");
  CHECK(control_edits(2, "rate") == true);
  rig.key_tap(ImGuiKey_Escape);
  CHECK(control_edits(2, "division") == false);

  rig.state().selected_modules = {5};
  rig.settle();
  CHECK(control_edits(5, "b_ratio") == false);
  CHECK(control_edits(5, "coupling") == false);
  Json data = Json::parse(R"({"format":1,"name":"Bar","modes":[{"ratio":1,"gain":1,"t60":1}],"table_b":{"format":1,"name":"B","modes":[{"ratio":1,"gain":1,"t60":1}]}})");
  CHECK(rig.ed().set_data(5, data));
  CHECK(control_edits(5, "b_ratio") == true);
  rig.key_tap(ImGuiKey_Escape);
  CHECK(control_edits(5, "coupling") == true);
  rig.key_tap(ImGuiKey_Escape);

  Rig rules(800, 500);
  REQUIRE(rules.load_fixture("inspector_patch.json"));
  CHECK_FALSE(is_param_disabled(rules.ed(), 1, "cutoff"));
  CHECK(is_param_disabled(rules.ed(), 4, "length"));
  CHECK(is_param_disabled(rules.ed(), 7, "gain"));
  CHECK(is_param_disabled(rules.ed(), 3, "crush"));
  CHECK(is_param_disabled(rules.ed(), 2, "rate"));
  CHECK_FALSE(is_param_disabled(rules.ed(), 2, "division"));
}

TEST_CASE("T7 Patch Inspector: expose and unexpose use first free slot, all-64 error and C1 defaults") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  rig.state().bay = InspectorBay::Patch;
  rig.state().selected_modules = {3};
  rig.state().selected_param = "bias";
  rig.settle();
  REQUIRE(rig.has("inspector/expose"));
  std::vector<std::string> errors, toasts;
  rig.hooks().error = [&](std::string_view s) { errors.emplace_back(s); };
  rig.hooks().toast = [&](std::string_view s) { toasts.emplace_back(s); };
  rig.click("inspector/expose");
  REQUIRE(rig.ed().exposed_in_slot(3) != nullptr);
  CHECK(rig.ed().exposed_in_slot(3)->module == 3);
  CHECK(rig.ed().exposed_in_slot(3)->param == "bias");
  CHECK(rig.ed().exposed_in_slot(3)->label == "Bias");
  CHECK_FALSE(rig.ed().exposed_in_slot(3)->group.has_value());
  CHECK_FALSE(rig.ed().exposed_in_slot(3)->widget.has_value());
  CHECK_FALSE(rig.ed().exposed_in_slot(3)->curve.has_value());
  CHECK_FALSE(rig.ed().exposed_in_slot(3)->visible.has_value());
  REQUIRE(rig.panel().last_toast() == "EXPOSED TO SLOT 03 / 63");
  CHECK(toasts.size() == 1);
  CHECK(toasts.back() == "EXPOSED TO SLOT 03 / 63");
  const Json saved = Json::parse(rig.ed().save());
  const Json& exposed = saved.at("exposed");
  bool found = false;
  for (const Json& e : exposed) {
    if (e.at("slot") == 3) {
      found = true;
      CHECK(e.at("module") == 3);
      CHECK(e.at("param") == "bias");
      CHECK(e.at("label") == "Bias");
      CHECK_FALSE(e.contains("group"));
      CHECK_FALSE(e.contains("widget"));
      CHECK_FALSE(e.contains("curve"));
      CHECK_FALSE(e.contains("visible"));
    }
  }
  CHECK(found);

  rig.click("inspector/expose");
  CHECK(rig.ed().exposed_in_slot(3) == nullptr);
  CHECK(rig.panel().last_toast() == "REMOVED FROM CONTROL BAY");
  rig.settle();
  check_px(rig.ui(), int(rig.rect("inspector/expose/box").cx()), int(rig.rect("inspector/expose/box").cy()),
           rig.theme().colors().color.panel);

  rig.state().selected_modules = {3};
  rig.state().selected_param = "level";
  rig.settle();
  rig.click("inspector/expose");
  CHECK(rig.ed().exposed_in_slot(3) != nullptr);
  CHECK(rig.ed().exposed_in_slot(3)->param == "level");
  CHECK(rig.panel().last_toast() == "EXPOSED TO SLOT 03 / 63");

  rig.state().selected_modules = {1};
  rig.state().selected_param = "cutoff";
  rig.settle();
  check_px(rig.ui(), int(rig.rect("inspector/expose/box").cx()), int(rig.rect("inspector/expose/box").cy()),
           rig.theme().colors().color.ink);
  rig.click("inspector/expose");
  CHECK(rig.ed().exposed_in_slot(0) == nullptr);
  CHECK(rig.panel().last_toast() == "REMOVED FROM CONTROL BAY");

  Rig full(800, 500);
  REQUIRE(full.load_fixture("full64.json"));
  REQUIRE(full.ed().patch().exposed.size() == 64);
  full.state().bay = InspectorBay::Patch;
  full.state().selected_modules = {17};
  full.state().selected_param = "gain";
  full.settle();
  std::vector<std::string> full_errors;
  full.hooks().error = [&](std::string_view s) { full_errors.emplace_back(s); };
  const std::string before = full.ed().save();
  REQUIRE(full.has("inspector/expose"));
  full.click("inspector/expose");
  CHECK(full.ed().patch().exposed.size() == 64);
  CHECK(full.ed().save() == before);
  CHECK(full.panel().last_error() == "All 64 Control Slots are in use. Unexpose a Parameter first.");
  REQUIRE(full_errors.size() == 1);
  CHECK(full_errors.back() == full.panel().last_error());
  full.settle();
  check_px(full.ui(), int(full.rect("inspector/expose/box").cx()), int(full.rect("inspector/expose/box").cy()),
           full.theme().colors().color.panel);
}

TEST_CASE("T7 Patch Inspector: cable, feedback, multi, empty, bypass slot and no spacing or visualizer rows") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  const Geom g(rig.theme(), rig.width(), rig.height());
  const ColorTokens& c = rig.theme().colors().color;
  rig.state().bay = InspectorBay::Patch;
  rig.state().selected_modules = {1};
  rig.settle();
  const Rect heading{g.inner.x0, g.inner.y0, g.inner.x1, g.inner.y0 + g.heading_h};
  const float table_bottom = heading.y1 + g.gap + g.row_h(g.compact_h) + 3.0f * g.row_h(g.inline_h);
  const Rect expose_without{g.inner.x0, table_bottom + g.gap, g.inner.x1,
                            table_bottom + g.gap + g.row_h(g.checkbox_h)};
  check_rect_near(rig.rect("inspector/expose_row"), expose_without, 0.01f);

  uint32_t bypass_module = 0;
  float bypass_y = 0.0f;
  rig.hooks().bypass_row = [&](uint32_t module, float x, float y, float width, const Theme&, const FontSet&) {
    bypass_module = module;
    bypass_y = y;
    pmo::gui::name_rect("inspector/test_bypass", {x, y, x + width, y + 24.0f});
    return 24.0f;
  };
  rig.settle();
  CHECK(bypass_module == 1);
  REQUIRE(rig.has("inspector/test_bypass"));
  const Rect bypass = rig.rect("inspector/test_bypass");
  CHECK(bypass.y0 == doctest::Approx(table_bottom + g.gap));
  CHECK(bypass_y == doctest::Approx(table_bottom + g.gap));
  const Rect expose_with{g.inner.x0, bypass.y1 + g.gap, g.inner.x1, bypass.y1 + g.gap + g.row_h(g.checkbox_h)};
  check_rect_near(rig.rect("inspector/expose_row"), expose_with, 0.01f);
  rig.hooks().bypass_row = nullptr;
  rig.settle();
  check_rect_near(rig.rect("inspector/expose_row"), expose_without, 0.01f);

  rig.state().selected_modules = {1, 2};
  rig.settle();
  REQUIRE(rig.has("inspector/heading"));
  check_rect_near(rig.rect("inspector/heading"), heading, 0.01f);
  CHECK_FALSE(rig.has("inspector/param/cutoff"));
  CHECK_FALSE(rig.has("inspector/expose_row"));
  CHECK_FALSE(rig.has("inspector/empty"));

  rig.state().selected_modules.clear();
  rig.settle();
  REQUIRE(rig.has("inspector/empty"));
  CHECK_FALSE(rig.has("inspector/heading"));
  const Rect empty = rig.rect("inspector/empty");
  CHECK(empty.x0 == doctest::Approx(g.inner.x0));
  CHECK(empty.x1 == doctest::Approx(g.inner.x1));
  CHECK(empty.y0 == doctest::Approx(g.inner.y0));
  CHECK(empty.h() > 30.0f);
  check_px(rig.ui(), int(empty.x0) + 3, int(empty.y0) + 3, c.bg);
  check_px(rig.ui(), int(empty.x0), int(empty.cy()), c.border_subtle);

  rig.state().selected_cable = 0;
  rig.settle();
  CHECK(cable_is_feedback(rig.ed().patch(), 0) == false);
  CHECK(cable_kind_label(rig.ed().patch(), 0) == "AUDIO");
  CHECK(cable_from_text(rig.ed(), rig.ed().patch().cables[0]) == "ANALOG FILTER.OUT");
  CHECK(cable_to_text(rig.ed(), rig.ed().patch().cables[0]) == "DRIVE.IN");
  REQUIRE(rig.has("inspector/heading"));
  check_rect_near(rig.rect("inspector/heading"), heading, 0.01f);
  REQUIRE(rig.has("inspector/cable/from"));
  REQUIRE(rig.has("inspector/cable/to"));
  REQUIRE(rig.has("inspector/cable_amount"));
  REQUIRE(rig.has("inspector/cable_amount/track"));
  REQUIRE(rig.has("inspector/cable_amount/value"));
  REQUIRE(rig.has("inspector/disconnect_cable"));
  const Rect from_row{g.inner.x0, heading.y1 + g.gap, g.inner.x1,
                      heading.y1 + g.gap + g.row_h(line_h(g.label))};
  check_rect_near(rig.rect("inspector/cable/from"), from_row, 0.01f);
  const Rect to_row{g.inner.x0, from_row.y1, g.inner.x1, from_row.y1 + g.row_h(line_h(g.label))};
  check_rect_near(rig.rect("inspector/cable/to"), to_row, 0.01f);
  const Rect amount{rig.rect("inspector/cable_amount")};
  check_rect_near(amount, {g.inner.x0, to_row.y1 + g.gap, g.inner.x1,
                           to_row.y1 + g.gap + (15.0f + 3.0f + 18.0f) * g.s}, 0.01f);
  const Rect disconnect{g.inner.x0, amount.y1 + g.gap, g.inner.x1, amount.y1 + g.gap + g.compact_h};
  check_rect_near(rig.rect("inspector/disconnect_cable"), disconnect, 0.01f);
  CHECK(rig.ed().patch().cables[0].amount == doctest::Approx(1.0));

  rig.click("inspector/cable_amount/value");
  REQUIRE(rig.has("inspector/cable_amount/edit"));
  rig.type("0.5");
  rig.key_tap(ImGuiKey_Enter);
  CHECK(rig.ed().patch().cables[0].amount == doctest::Approx(0.5));
  const Rect track = rig.rect("inspector/cable_amount/track");
  rig.click(track.cx(), track.cy());
  rig.key_tap(ImGuiKey_Backspace);
  CHECK(rig.ed().patch().cables[0].amount == doctest::Approx(1.0));

  rig.state().selected_cable = 2;
  rig.settle();
  CHECK(cable_is_feedback(rig.ed().patch(), 2));
  CHECK(cable_kind_label(rig.ed().patch(), 2) == "FEEDBACK");
  rig.state().selected_cable = 1;
  rig.settle();
  CHECK(cable_is_feedback(rig.ed().patch(), 1) == false);
  CHECK(cable_kind_label(rig.ed().patch(), 1) == "MOD");

  rig.state().selected_cable = 0;
  rig.settle();
  rig.click("inspector/disconnect_cable");
  CHECK(rig.ed().patch().cables.size() == 3);
  CHECK(rig.state().selected_cable == -1);
  CHECK(rig.panel().last_toast() == "DISCONNECTED CABLE");
  rig.settle();
  REQUIRE(rig.has("inspector/empty"));

  for (const std::string& name : rig.names()) {
    CHECK(name.find("spacing") == std::string::npos);
    CHECK(name.find("visualizer") == std::string::npos);
    CHECK(name.find("viz") == std::string::npos);
  }
}
