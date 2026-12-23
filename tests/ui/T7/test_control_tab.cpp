// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <inspector/control_tab.h>
#include <inspector/expose.h>
#include <inspector/inspector.h>
#include <inspector/params_tab.h>
#include <pmo/patch.h>
#include <tad/format.h>
#include <tad/tokens.h>

#include <cmath>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::ControlCurve;
using pmo::ControlWidget;
using pmo::ExposedControl;
using pmo::Json;
using pmo::ParamInfo;
using t7test::Rig;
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
  float heading_h = 0.0f;
  float tabs_h = 0.0f;
  Rect shell{};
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
    heading_h = line_h(label) + 4.0f * s + border;
    tabs_h = 12.0f * s + compact_h + 12.0f * s + hairline;
    const float shell_w = float(kTokens.space.inspector_width) * s;
    shell = {float(width) - shell_w, 0.0f, float(width), float(height)};
    scroll = {shell.x0 + border, tabs_h, shell.x1, shell.y1};
    inner = {scroll.x0 + pad, scroll.y0 + pad, scroll.x1 - pad, scroll.y1 - pad};
  }

  float row_h(float control_h) const {
    return std::max(line_h(micro), control_h) + 10.0f * s + border;
  }
};

Color c_panel(const Rig& rig) { return rig.theme().colors().color.panel; }

}

TEST_CASE("T7 Control Inspector: real Control fields, source/range/default, slot conflict and layout") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  rig.state().bay = InspectorBay::Control;
  rig.state().selected_control_slot = 0;
  rig.settle();
  const Geom g(rig.theme(), rig.width(), rig.height());
  const ColorTokens& c = rig.theme().colors().color;
  REQUIRE(rig.ed().exposed_in_slot(0) != nullptr);
  const ExposedControl& ctrl = *rig.ed().exposed_in_slot(0);
  const ParamInfo& cutoff = *rig.ed().param_info(1, "cutoff");

  CHECK(control_slot_label(0) == "00 / 63");
  CHECK(control_slot_label(5) == "05 / 63");
  CHECK(control_slot_label(63) == "63 / 63");
  CHECK(control_heading_text(ctrl) == "CONTROL: CUTOFF");
  CHECK(control_source_text(rig.ed(), ctrl) == "ANALOG FILTER.CUTOFF");
  CHECK(control_range_text(rig.ed(), ctrl) ==
        format_param_value(cutoff, 0.0) + " \xE2\x80\x93 " + format_param_value(cutoff, 127.0));
  CHECK(control_default_text(rig.ed(), ctrl) == format_param_value(cutoff, 69.0));
  const ExposedDefaults defaults = exposed_defaults(rig.ed(), ctrl);
  CHECK(defaults.group == "TIMBRE");
  CHECK(defaults.widget == ControlWidget::Knob);
  CHECK(defaults.curve == ControlCurve::Exp);
  CHECK(defaults.visible);

  const Rect heading{g.inner.x0, g.inner.y0, g.inner.x1, g.inner.y0 + g.heading_h};
  REQUIRE(rig.has("inspector/control/heading"));
  check_rect_near(rig.rect("inspector/control/heading"), heading, 0.01f);
  check_px(rig.ui(), int(g.inner.x0) + 10, int(heading.y1) - 1, c.border);

  float y = heading.y1 + g.gap;
  struct RowExpect {
    const char* id;
    float control_h;
  };
  const RowExpect rows[] = {
      {"source", line_h(g.label)}, {"range", line_h(g.label)}, {"default", line_h(g.label)},
      {"slot", g.stepper_h},       {"label", g.input_h},       {"group", g.input_h},
      {"widget", g.compact_h},     {"curve", g.compact_h},     {"visible", g.checkbox_h},
  };
  Rect row_rects[9];
  for (int i = 0; i < 9; ++i) {
    const Rect row{g.inner.x0, y, g.inner.x1, y + g.row_h(rows[i].control_h)};
    row_rects[i] = row;
    const std::string base = std::string("inspector/control/") + rows[i].id;
    check_rect_near(rig.rect(base), row, 0.01f);
    const Rect key{g.inner.x0, row.y0 + 5.0f, g.inner.x0 + g.key_w, row.y1 - g.border - 5.0f};
    check_rect_near(rig.rect(base + "/key"), key, 0.01f);
    const Rect value{key.x1 + g.col_gap, key.y0, g.inner.x1, key.y1};
    check_rect_near(rig.rect(base + "/value"), value, 0.01f);
    y = row.y1;
  }
  const float table_bottom = y;
  const Rect remove{g.inner.x0, table_bottom + g.gap, g.inner.x1, table_bottom + g.gap + g.compact_h};
  check_rect_near(rig.rect("inspector/control/remove"), remove, 0.01f);
  check_px(rig.ui(), int(remove.x0) + 3, int(remove.y0) + 3, c.accent);

  REQUIRE(rig.has("inspector/control/slot_stepper"));
  REQUIRE(rig.has("inspector/control/slot_stepper/plus"));
  REQUIRE(rig.has("inspector/control/slot_stepper/minus"));
  REQUIRE(rig.has("inspector/control/label_input"));
  REQUIRE(rig.has("inspector/control/group_input"));
  REQUIRE(rig.has("inspector/control/widget_control"));
  REQUIRE(rig.has("inspector/control/curve_control"));
  REQUIRE(rig.has("inspector/control/visible_check"));
  REQUIRE(rig.has("inspector/control/visible_check/box"));
  check_rect_near(rig.rect("inspector/control/slot_stepper"), rig.rect("inspector/control/slot/value"), 0.01f);
  check_rect_near(rig.rect("inspector/control/widget_control"), rig.rect("inspector/control/widget/value"), 0.01f);
  check_rect_near(rig.rect("inspector/control/curve_control"), rig.rect("inspector/control/curve/value"), 0.01f);
  check_rect_near(rig.rect("inspector/control/label_input"), rig.rect("inspector/control/label/value"), 0.01f);
  check_rect_near(rig.rect("inspector/control/group_input"), rig.rect("inspector/control/group/value"), 0.01f);
  check_px(rig.ui(), int(rig.rect("inspector/control/visible_check/box").cx()),
           int(rig.rect("inspector/control/visible_check/box").cy()), c.ink);
  check_px(rig.ui(), int(rig.rect("inspector/control/widget_control").x0) + 2,
           int(rig.rect("inspector/control/widget_control").y0) + 2, c.panel);
  check_px(rig.ui(), int(rig.rect("inspector/control/widget_control").x1) - 2,
           int(rig.rect("inspector/control/widget_control").y0) + 2, c.panel);

  std::vector<std::string> errors;
  rig.hooks().error = [&](std::string_view s) { errors.emplace_back(s); };
  const std::string before = rig.ed().save();
  rig.click("inspector/control/slot_stepper/plus");
  CHECK(rig.state().selected_control_slot == 0);
  CHECK(rig.ed().exposed_in_slot(0) != nullptr);
  CHECK(rig.ed().exposed_in_slot(1) != nullptr);
  CHECK(rig.ed().save() == before);
  CHECK(rig.panel().last_error() == "Control Slot 1 is already used by \"RATE\".");
  REQUIRE(errors.size() == 1);
  CHECK(errors.back() == rig.panel().last_error());
  rig.settle();
  check_px(rig.ui(), int(rig.rect("inspector/control/visible_check/box").cx()),
           int(rig.rect("inspector/control/visible_check/box").cy()), c.ink);

  rig.click("inspector/control/slot_stepper/val");
  REQUIRE(rig.has("inspector/control/slot_stepper/input"));
  rig.type("5");
  rig.key_tap(ImGuiKey_Enter);
  CHECK(rig.state().selected_control_slot == 5);
  CHECK(rig.ed().exposed_in_slot(5) != nullptr);
  CHECK(rig.ed().exposed_in_slot(5)->param == "cutoff");
  CHECK(rig.ed().exposed_in_slot(0) == nullptr);
  rig.settle();
  REQUIRE(rig.has("inspector/control/heading"));
  const ExposedControl* moved = rig.ed().exposed_in_slot(5);
  REQUIRE(moved != nullptr);
  CHECK(control_heading_text(*moved) == "CONTROL: CUTOFF");

  const std::string moved_save = rig.ed().save();
  rig.click("inspector/control/slot_stepper/val");
  rig.type("64");
  rig.key_tap(ImGuiKey_Enter);
  CHECK(rig.state().selected_control_slot == 5);
  CHECK(rig.ed().exposed_in_slot(5) != nullptr);
  CHECK(rig.ed().save() == moved_save);

  for (const std::string& name : rig.names()) {
    CHECK(name.find("spacing") == std::string::npos);
    CHECK(name.find("visualizer") == std::string::npos);
    CHECK(name.find("viz") == std::string::npos);
  }
  for (int i = 0; i < 9; ++i) {
    CHECK(inside(row_rects[i], g.inner));
    if (i > 0) CHECK_FALSE(t7test::overlaps(row_rects[i - 1], row_rects[i]));
  }
  CHECK(inside(remove, g.inner));
}

TEST_CASE("T7 Control Inspector: rename label, group, widget, curve and visible edit real Patch fields") {
  Rig rig(800, 500);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  rig.state().bay = InspectorBay::Control;
  rig.state().selected_control_slot = 5;
  REQUIRE(rig.ed().set_slot(0, 5));
  rig.settle();

  rig.click("inspector/control/label_input");
  rig.type("Brightness");
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.ed().exposed_in_slot(5) != nullptr);
  CHECK(rig.ed().exposed_in_slot(5)->label == "Brightness");
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(0).at("label") == "Brightness");
  rig.settle();
  CHECK(control_heading_text(*rig.ed().exposed_in_slot(5)) == "CONTROL: BRIGHTNESS");

  rig.click("inspector/control/label_input");
  rig.type("Nope");
  rig.key_tap(ImGuiKey_Escape);
  CHECK(rig.ed().exposed_in_slot(5)->label == "Brightness");

  rig.click("inspector/control/group_input");
  rig.type("tone");
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.ed().exposed_in_slot(5)->group.has_value());
  CHECK(*rig.ed().exposed_in_slot(5)->group == "TONE");
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(0).at("group") == "TONE");

  rig.click("inspector/control/group_input");
  rig.key_tap(ImGuiKey_Backspace);
  rig.key_tap(ImGuiKey_Enter);
  CHECK(*rig.ed().exposed_in_slot(5)->group == "MACRO");

  rig.click("inspector/control/widget_control");
  REQUIRE(rig.has("inspector/control/widget_control/option/2"));
  rig.click("inspector/control/widget_control/option/2");
  CHECK(rig.ed().exposed_in_slot(5)->widget == ControlWidget::TickSlider);
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(0).at("widget") == "tick");

  rig.click("inspector/control/curve_control");
  REQUIRE(rig.has("inspector/control/curve_control/option/1"));
  rig.click("inspector/control/curve_control/option/1");
  CHECK(rig.ed().exposed_in_slot(5)->curve == ControlCurve::Log);
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(0).at("curve") == "LOG");

  rig.click("inspector/control/visible_check");
  REQUIRE(rig.ed().exposed_in_slot(5)->visible.has_value());
  CHECK_FALSE(*rig.ed().exposed_in_slot(5)->visible);
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(0).at("visible") == false);
  rig.settle();
  check_px(rig.ui(), int(rig.rect("inspector/control/visible_check/box").cx()),
           int(rig.rect("inspector/control/visible_check/box").cy()), c_panel(rig));
  rig.click("inspector/control/visible_check");
  CHECK(*rig.ed().exposed_in_slot(5)->visible);
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(0).at("visible") == true);

  rig.state().selected_control_slot = 2;
  rig.settle();
  CHECK_FALSE(rig.ed().exposed_in_slot(2)->group.has_value());
  CHECK_FALSE(rig.ed().exposed_in_slot(2)->widget.has_value());
  CHECK_FALSE(rig.ed().exposed_in_slot(2)->curve.has_value());
  CHECK_FALSE(rig.ed().exposed_in_slot(2)->visible.has_value());
  const ExposedDefaults d2 = exposed_defaults(rig.ed(), *rig.ed().exposed_in_slot(2));
  CHECK(d2.group == "Drive");
  CHECK(d2.widget == ControlWidget::Knob);
  CHECK(d2.curve == ControlCurve::Linear);
  CHECK(d2.visible);
  rig.click("inspector/control/group_input");
  rig.click(100.0f, 100.0f);
  rig.settle();
  CHECK_FALSE(rig.ed().exposed_in_slot(2)->group.has_value());
  rig.click("inspector/control/group_input");
  rig.type("body");
  rig.key_tap(ImGuiKey_Enter);
  REQUIRE(rig.ed().exposed_in_slot(2)->group.has_value());
  CHECK(*rig.ed().exposed_in_slot(2)->group == "BODY");
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(2).at("group") == "BODY");

  rig.click("inspector/control/widget_control");
  REQUIRE(rig.has("inspector/control/widget_control/option/2"));
  rig.click("inspector/control/widget_control/option/2");
  CHECK(rig.ed().exposed_in_slot(2)->widget == ControlWidget::TickSlider);
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(2).at("widget") == "tick");

  rig.state().selected_control_slot = 7;
  rig.settle();
  CHECK(exposed_defaults(rig.ed(), *rig.ed().exposed_in_slot(7)).widget == ControlWidget::Dropdown);
  rig.click("inspector/control/widget_control");
  REQUIRE(rig.has("inspector/control/widget_control/option/1"));
  rig.click("inspector/control/widget_control/option/1");
  CHECK(rig.ed().exposed_in_slot(7)->widget == ControlWidget::Switcher);
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(3).at("widget") == "switcher");

  rig.state().selected_control_slot = 8;
  rig.settle();
  const ExposedDefaults raw_defaults = exposed_defaults(rig.ed(), *rig.ed().exposed_in_slot(8));
  CHECK(raw_defaults.widget == ControlWidget::Knob);
  CHECK(raw_defaults.curve == ControlCurve::Linear);
  rig.click("inspector/control/widget_control");
  REQUIRE(rig.has("inspector/control/widget_control/option/1"));
  rig.click("inspector/control/widget_control/option/1");
  CHECK(rig.ed().exposed_in_slot(8)->widget == ControlWidget::VerticalSlider);
  CHECK_FALSE(rig.ed().exposed_in_slot(8)->widget_raw.has_value());
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(4).at("widget") == "vslider");
  rig.click("inspector/control/curve_control");
  REQUIRE(rig.has("inspector/control/curve_control/option/2"));
  rig.click("inspector/control/curve_control/option/2");
  CHECK(rig.ed().exposed_in_slot(8)->curve == ControlCurve::Exp);
  CHECK_FALSE(rig.ed().exposed_in_slot(8)->curve_raw.has_value());
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(4).at("curve") == "EXP");

  rig.state().selected_control_slot = 1;
  rig.settle();
  check_px(rig.ui(), int(rig.rect("inspector/control/visible_check/box").cx()),
           int(rig.rect("inspector/control/visible_check/box").cy()), c_panel(rig));
  rig.click("inspector/control/visible_check");
  CHECK(*rig.ed().exposed_in_slot(1)->visible);
  CHECK(Json::parse(rig.ed().save()).at("exposed").at(1).at("visible") == true);

  rig.state().selected_control_slot = 5;
  rig.settle();
  rig.click("inspector/control/remove");
  CHECK(rig.ed().exposed_in_slot(5) == nullptr);
  CHECK(rig.panel().last_toast() == "REMOVED FROM CONTROL BAY");
  rig.settle();
  CHECK(rig.has("inspector/control/heading"));
  CHECK(rig.ed().patch().exposed.front().slot == 1);
}

TEST_CASE("T7 Control Inspector: empty state, old Patch defaults and unchanged round trip") {
  Rig empty(800, 500);
  REQUIRE(empty.load_fixture("inspector_patch.json"));
  std::vector<std::pair<uint32_t, std::string>> remove;
  for (const ExposedControl& e : empty.ed().patch().exposed) remove.emplace_back(e.module, e.param);
  for (const auto& item : remove) empty.ed().unexpose(item.first, item.second);
  empty.state().bay = InspectorBay::Control;
  empty.settle();
  REQUIRE(empty.has("inspector/control_empty"));
  CHECK_FALSE(empty.has("inspector/control/heading"));
  CHECK_FALSE(empty.has("inspector/control/remove"));
  const Rect note = empty.rect("inspector/control_empty");
  CHECK(note.h() > 20.0f);
  CHECK(note.w() > 100.0f);

  Rig old(800, 500);
  REQUIRE(old.load_fixture("old_patch.json"));
  const std::string first = old.ed().save();
  const Json doc = Json::parse(first);
  for (const Json& m : doc.at("modules")) {
    CHECK_FALSE(m.contains("label"));
    CHECK_FALSE(m.contains("bypass"));
    CHECK_FALSE(m.contains("density"));
  }
  REQUIRE(doc.at("exposed").size() == 1);
  const Json& e = doc.at("exposed").at(0);
  CHECK(e.at("module") == 1);
  CHECK(e.at("param") == "cutoff");
  CHECK(e.at("label") == "Brightness");
  CHECK(e.at("slot") == 4);
  CHECK_FALSE(e.contains("group"));
  CHECK_FALSE(e.contains("widget"));
  CHECK_FALSE(e.contains("curve"));
  CHECK_FALSE(e.contains("visible"));
  CHECK_FALSE(doc.contains("name"));
  CHECK_FALSE(doc.contains("author"));
  CHECK_FALSE(doc.contains("tags"));
  CHECK_FALSE(doc.contains("notes"));

  old.state().bay = InspectorBay::Control;
  old.state().selected_control_slot = 4;
  old.settle();
  REQUIRE(old.has("inspector/control/heading"));
  const ExposedControl& ctrl = *old.ed().exposed_in_slot(4);
  CHECK(control_heading_text(ctrl) == "CONTROL: BRIGHTNESS");
  CHECK(control_source_text(old.ed(), ctrl) == "ANALOG FILTER.CUTOFF");
  const ExposedDefaults defaults = exposed_defaults(old.ed(), ctrl);
  CHECK(defaults.group == "Analog Filter");
  CHECK(defaults.widget == ControlWidget::Knob);
  CHECK(defaults.curve == ControlCurve::Linear);
  CHECK(defaults.visible);
  const ColorTokens& c = old.theme().colors().color;
  check_px(old.ui(), int(old.rect("inspector/control/visible_check/box").cx()),
           int(old.rect("inspector/control/visible_check/box").cy()), c.ink);
  CHECK(old.ed().save() == first);

  PatchEditor second(pmo::Registry::global());
  REQUIRE(second.load(first).ok);
  CHECK(second.save() == first);
  CHECK(second.save() == old.ed().save());

  CHECK(set_exposed_group(old.ed(), 4, "TONE"));
  CHECK(set_exposed_widget(old.ed(), 4, ControlWidget::VerticalSlider));
  CHECK(set_exposed_curve(old.ed(), 4, ControlCurve::Log));
  CHECK(set_exposed_visible(old.ed(), 4, false));
  CHECK(old.ed().exposed_in_slot(4)->group == "TONE");
  CHECK(old.ed().exposed_in_slot(4)->widget == ControlWidget::VerticalSlider);
  CHECK(old.ed().exposed_in_slot(4)->curve == ControlCurve::Log);
  CHECK(old.ed().exposed_in_slot(4)->visible == false);
  CHECK_FALSE(set_exposed_group(old.ed(), 99, "X"));
  CHECK_FALSE(set_exposed_widget(old.ed(), 99, ControlWidget::Knob));
  CHECK_FALSE(set_exposed_curve(old.ed(), 99, ControlCurve::Exp));
  CHECK_FALSE(set_exposed_visible(old.ed(), 99, true));

  const ExposeResult ok = expose_param(old.ed(), 2, "attack");
  CHECK(ok.ok);
  CHECK(ok.slot == 0);
  const ExposeResult dup = expose_param(old.ed(), 2, "attack");
  CHECK_FALSE(dup.ok);
  CHECK(dup.slot == -1);
  CHECK(dup.error == "That Parameter is already exposed.");
  CHECK(unexpose_param(old.ed(), 2, "attack"));
  CHECK_FALSE(unexpose_param(old.ed(), 2, "attack"));
}
