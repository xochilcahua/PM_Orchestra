// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <curve/curve.h>
#include <curve_edit/curve_edit_editor.h>
#include <patchbay/history.h>
#include <patchbay/patchbay.h>
#include <patchbay/shortcuts.h>
#include <pmo/gui/ui.h>
#include <tad/theme.h>

#include <imgui_internal.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <string>

using pmo::Json;

namespace {

pmo::gui::UiConfig cfg() {
  pmo::gui::UiConfig c;
  c.width = 1100;
  c.height = 760;
  return c;
}

Json data_of(const pmo::ui::PatchEditor& ed, uint32_t id = 1) {
  const Json* d = ed.data_of(id);
  return d != nullptr ? *d : Json::object();
}

double param_of(const pmo::ui::PatchEditor& ed, const char* param, uint32_t id = 1) {
  const pmo::PatchModule* m = ed.find_module(id);
  REQUIRE(m != nullptr);
  const auto it = m->params.find(param);
  return it != m->params.end() ? it->second : double(ed.param_info(id, param)->def);
}

void check_valid(const Json& data) {
  REQUIRE_NOTHROW((void)pmo::curve_block::load_curve_data(data));
}

struct Rig {
  pmo::gui::Ui ui;
  pmo::ui::PatchEditor ed;
  pmo::ui::PatchHistory history;
  pmo::ui::Patchbay pb;
  pmo::ui::CurveEditEditor ce;
  pmo::ui::Theme theme;

  Rig() : ui(cfg()), ed(pmo::Registry::global()), history(ed), pb(ed), ce(ed) {
    ce.set_history(&history);
    ce.set_look({&theme, nullptr});
    pb.set_on_open_curve([this](uint32_t id) { ce.open(id); });
    ui.set_scene([this] {
      pb.draw("patchbay");
      ce.draw("Curve Edit");
    });
    ui.settle();
  }

  void add_curve(const Json* initial = nullptr) {
    const uint32_t id = ed.add_module("curve", 120.0, 120.0);
    REQUIRE(id == 1);
    if (initial != nullptr) REQUIRE(ed.set_data(id, *initial));
    history.clear();
    ui.settle();
  }

  bool has(const std::string& name) const { return ui.widgets().has(name); }
  pmo::gui::Rect rect(const std::string& name) const { return ui.widgets().rect(name); }

  void click(const std::string& name) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
  }

  void double_click(float x, float y) {
    ui.click(x, y);
    ui.mouse_button(0, true);
    ui.step();
    ui.mouse_button(0, false);
    ui.settle();
  }

  void tap(ImGuiKey key, bool shift = false, bool alt = false) {
    if (shift) ui.key(ImGuiMod_Shift, true);
    if (alt) ui.key(ImGuiMod_Alt, true);
    ui.key(key, true);
    ui.step();
    ui.key(key, false);
    if (alt) ui.key(ImGuiMod_Alt, false);
    if (shift) ui.key(ImGuiMod_Shift, false);
    ui.settle();
  }

  void open_editor() {
    if (!ce.is_open()) {
      click("data/open/Curve#1");
      REQUIRE(ce.is_open());
    }
  }

  void set_field(const std::string& name, const std::string& text) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
    ui.type_text(text);
    ui.settle();
    tap(ImGuiKey_Enter);
  }
};

}

TEST_CASE("curve_edit: opens with all named controls and closes via button") {
  Rig g;
  g.add_curve();
  g.open_editor();
  for (const char* name : {"curve_edit/window", "curve_edit/header", "curve_edit/close", "curve_edit/graph",
                           "curve_edit/point/0", "curve_edit/point/1", "curve_edit/model", "curve_edit/outside",
                           "curve_edit/field/x", "curve_edit/field/y", "curve_edit/add", "curve_edit/delete",
                           "curve_edit/reset"}) {
    CAPTURE(name);
    CHECK(g.has(name));
  }
  g.click("curve_edit/close");
  CHECK_FALSE(g.ce.is_open());
  CHECK_FALSE(g.has("curve_edit/window"));
}

TEST_CASE("curve_edit: mouse drag, shift fine drag, and one undo step per drag") {
  Rig g;
  g.add_curve();
  g.open_editor();
  const pmo::gui::Rect plot = g.rect("curve_edit/graph");
  const pmo::gui::Rect p0 = g.rect("curve_edit/point/0");
  g.ui.drag(p0.cx(), p0.cy(), p0.cx() + plot.w() * 0.25f, p0.cy() - plot.h() * 0.25f, 10);
  g.ui.settle();
  CHECK(g.history.undo_depth() == 1);
  const Json d1 = data_of(g.ed);
  check_valid(d1);
  const double x1 = d1.at("points").at(0).at("x").get<double>();
  const double y1 = d1.at("points").at(0).at("y").get<double>();
  CHECK(x1 == doctest::Approx(-0.5).epsilon(0.02));
  CHECK(y1 == doctest::Approx(-0.5).epsilon(0.02));

  g.ui.key(ImGuiMod_Shift, true);
  const pmo::gui::Rect p0_after = g.rect("curve_edit/point/0");
  g.ui.drag(p0_after.cx(), p0_after.cy(), p0_after.cx() + plot.w() * 0.25f, p0_after.cy() - plot.h() * 0.25f, 10);
  g.ui.key(ImGuiMod_Shift, false);
  g.ui.settle();
  CHECK(g.history.undo_depth() == 2);
  const Json d2 = data_of(g.ed);
  check_valid(d2);
  const double dx_fine = d2.at("points").at(0).at("x").get<double>() - x1;
  const double dy_fine = d2.at("points").at(0).at("y").get<double>() - y1;
  CHECK(dx_fine == doctest::Approx(0.05).epsilon(0.015));
  CHECK(dy_fine == doctest::Approx(0.05).epsilon(0.015));
}

TEST_CASE("curve_edit: model and outside switchers update Parameters") {
  Rig g;
  g.add_curve();
  g.open_editor();
  g.click("curve_edit/model/smooth");
  CHECK(param_of(g.ed, "model") == doctest::Approx(1.0));
  g.click("curve_edit/model/step");
  CHECK(param_of(g.ed, "model") == doctest::Approx(2.0));
  g.click("curve_edit/model/linear");
  CHECK(param_of(g.ed, "model") == doctest::Approx(0.0));
  g.click("curve_edit/outside/line");
  CHECK(param_of(g.ed, "outside") == doctest::Approx(1.0));
  g.click("curve_edit/outside/wrap");
  CHECK(param_of(g.ed, "outside") == doctest::Approx(2.0));
  g.click("curve_edit/outside/hold");
  CHECK(param_of(g.ed, "outside") == doctest::Approx(0.0));
  CHECK(g.history.undo_depth() == 6);
}

TEST_CASE("curve_edit: add, double-click insert, right-click delete, reset, and unknown key preservation") {
  Rig g;
  const Json seed{{"custom_key", "keep_me"},
                  {"points", Json::array({Json{{"x", -1.0}, {"y", -1.0}}, Json{{"x", 1.0}, {"y", 1.0}}})}};
  g.add_curve(&seed);
  g.open_editor();

  g.click("curve_edit/add");
  CHECK(data_of(g.ed).at("points").size() == 3);
  CHECK(data_of(g.ed).at("custom_key") == "keep_me");
  check_valid(data_of(g.ed));

  const pmo::gui::Rect plot = g.rect("curve_edit/graph");
  g.double_click(plot.x0 + plot.w() * 0.25f, plot.y0 + plot.h() * 0.25f);
  CHECK(data_of(g.ed).at("points").size() == 4);
  check_valid(data_of(g.ed));

  g.ui.right_click("curve_edit/point/1");
  g.ui.settle();
  CHECK(data_of(g.ed).at("points").size() == 3);
  check_valid(data_of(g.ed));

  g.click("curve_edit/delete");
  CHECK(data_of(g.ed).at("points").size() == 2);
  check_valid(data_of(g.ed));

  g.click("curve_edit/add");
  CHECK(data_of(g.ed).at("points").size() == 3);
  g.click("curve_edit/reset");
  const Json reset = data_of(g.ed);
  CHECK(reset.at("custom_key") == "keep_me");
  REQUIRE(reset.at("points").size() == 2);
  CHECK(reset.at("points").at(0).at("x").get<double>() == doctest::Approx(-1.0));
  CHECK(reset.at("points").at(0).at("y").get<double>() == doctest::Approx(-1.0));
  CHECK(reset.at("points").at(1).at("x").get<double>() == doctest::Approx(1.0));
  CHECK(reset.at("points").at(1).at("y").get<double>() == doctest::Approx(1.0));
}

TEST_CASE("curve_edit: keyboard selection, nudging, delete, and shortcut isolation") {
  Rig g;
  const Json seed{{"points", Json::array({Json{{"x", -1.0}, {"y", -0.5}},
                                          Json{{"x", 0.0}, {"y", 0.0}},
                                          Json{{"x", 1.0}, {"y", 0.5}}})}};
  g.add_curve(&seed);
  g.open_editor();

  g.click("curve_edit/point/0");
  g.tap(ImGuiKey_RightArrow);
  g.tap(ImGuiKey_UpArrow);
  CHECK(data_of(g.ed).at("points").at(1).at("y").get<double>() == doctest::Approx(0.01));
  g.tap(ImGuiKey_UpArrow, true);
  CHECK(data_of(g.ed).at("points").at(1).at("y").get<double>() == doctest::Approx(0.011));
  g.tap(ImGuiKey_RightArrow, false, true);
  CHECK(data_of(g.ed).at("points").at(1).at("x").get<double>() == doctest::Approx(0.01));
  g.tap(ImGuiKey_LeftArrow, true, false);
  CHECK(data_of(g.ed).at("points").at(1).at("x").get<double>() == doctest::Approx(0.009));

  g.tap(ImGuiKey_LeftArrow);
  g.tap(ImGuiKey_DownArrow);
  CHECK(data_of(g.ed).at("points").at(0).at("y").get<double>() == doctest::Approx(-0.51));

  g.tap(ImGuiKey_RightArrow);
  g.tap(ImGuiKey_Delete);
  CHECK(data_of(g.ed).at("points").size() == 2);
  check_valid(data_of(g.ed));

  pmo::ui::PatchShortcutInput in;
  in.editor_open = true;
  in.has_selection = true;
  in.selected_count = 1;
  for (ImGuiKey key : {ImGuiKey_Tab, ImGuiKey_Delete, ImGuiKey_Backspace, ImGuiKey_X, ImGuiKey_B, ImGuiKey_D,
                       ImGuiKey_G, ImGuiKey_A, ImGuiKey_Home}) {
    CHECK_FALSE(pmo::ui::match_patch_shortcut(int(key), in).handled);
  }
  in.keys = pmo::ui::ShortcutKeys::ControlOnly;
  in.command = true;
  in.can_undo = true;
  CHECK_FALSE(pmo::ui::match_patch_shortcut(int(ImGuiKey_Z), in).handled);
}

TEST_CASE("curve_edit: limits, field validation, rounding gap, undo, reload, deletion, dark theme") {
  Rig g;
  const Json tight{{"points", Json::array({Json{{"x", -1.0}, {"y", 0.0}}, Json{{"x", -0.9999}, {"y", 0.5}}})}};
  g.add_curve(&tight);
  g.open_editor();
  const pmo::gui::Rect plot = g.rect("curve_edit/graph");
  const pmo::gui::Rect p0 = g.rect("curve_edit/point/0");
  g.ui.drag(p0.cx(), p0.cy(), p0.cx() + plot.w() * 0.5f, p0.cy(), 8);
  g.ui.settle();
  const Json after_tight = data_of(g.ed);
  check_valid(after_tight);
  CHECK(after_tight.at("points").at(1).at("x").get<double>() -
            after_tight.at("points").at(0).at("x").get<double>() >=
        pmo::curve_block::kMinPointGap - 1e-12);

  g.click("curve_edit/point/0");
  const std::string before_bad = g.ed.save();
  g.set_field("curve_edit/field/x", "nan");
  CHECK_FALSE(g.ce.message().empty());
  CHECK(g.has("curve_edit/message"));
  CHECK(g.ed.save() == before_bad);
  g.set_field("curve_edit/field/x", "0");
  CHECK_FALSE(g.ce.message().empty());
  CHECK(g.ed.save() == before_bad);
  g.set_field("curve_edit/field/y", "0.25");
  CHECK(g.ce.message().empty());
  CHECK(data_of(g.ed).at("points").at(0).at("y").get<double>() == doctest::Approx(0.25));

  g.click("curve_edit/reset");
  for (int i = 0; i < 16; ++i) g.click("curve_edit/add");
  CHECK(data_of(g.ed).at("points").size() == 16);
  check_valid(data_of(g.ed));
  g.double_click(plot.x0 + plot.w() * 0.5f, plot.y0 + plot.h() * 0.5f);
  CHECK(data_of(g.ed).at("points").size() == 16);

  const std::string saved = g.ed.save();
  pmo::ui::PatchEditor reloaded(pmo::Registry::global());
  REQUIRE(reloaded.load(saved).ok);
  CHECK(reloaded.save() == saved);

  REQUIRE(g.history.undo());
  g.ui.settle();
  CHECK(data_of(g.ed).at("points").size() == 15);
  REQUIRE(g.history.redo());
  g.ui.settle();
  CHECK(data_of(g.ed).at("points").size() == 16);

  const Json external{{"points", Json::array({Json{{"x", -0.8}, {"y", 0.2}}, Json{{"x", 0.8}, {"y", -0.2}}})}};
  REQUIRE(g.ed.set_data(1, external));
  g.ui.settle();
  CHECK(g.has("curve_edit/point/0"));
  CHECK_FALSE(g.has("curve_edit/point/2"));

  g.theme.set_mode(pmo::ui::ThemeMode::Dark);
  g.ui.settle();
  CHECK(g.has("curve_edit/window"));

  REQUIRE(g.ed.delete_module(1));
  g.ui.settle();
  CHECK_FALSE(g.ce.is_open());
  CHECK_FALSE(g.has("curve_edit/window"));
}

TEST_CASE("curve_edit: adding and deleting points keeps the unknown keys of the others") {
  Rig g;
  const Json initial{{"points", Json::array({Json{{"x", -1.0}, {"y", -1.0}, {"tag", "a"}},
                                             Json{{"x", 0.0}, {"y", 0.5}, {"tag", "b"}},
                                             Json{{"x", 1.0}, {"y", 1.0}, {"tag", "c"}}})}};
  g.add_curve(&initial);
  g.open_editor();

  g.click("curve_edit/add");
  Json points = data_of(g.ed).at("points");
  REQUIRE(points.size() == 4);
  CHECK(points.at(0).value("tag", "") == "a");
  CHECK_FALSE(points.at(1).contains("tag"));
  CHECK(points.at(2).value("tag", "") == "b");
  CHECK(points.at(3).value("tag", "") == "c");

  g.click("curve_edit/delete");
  points = data_of(g.ed).at("points");
  REQUIRE(points.size() == 3);
  CHECK(points.at(0).value("tag", "") == "a");
  CHECK(points.at(1).value("tag", "") == "b");
  CHECK(points.at(2).value("tag", "") == "c");
}

TEST_CASE("curve_edit: holding an arrow key is one undo step") {
  Rig g;
  g.add_curve();
  g.open_editor();

  g.ui.key(ImGuiKey_UpArrow, true);
  for (int i = 0; i < 90; ++i) g.ui.step();
  g.ui.key(ImGuiKey_UpArrow, false);
  g.ui.settle();
  CHECK(data_of(g.ed).at("points").at(0).at("y").get<double>() > -0.98);
  CHECK(g.history.undo_depth() == 1);

  g.tap(ImGuiKey_UpArrow);
  CHECK(g.history.undo_depth() == 2);
}

TEST_CASE("curve_edit: a key press over another widget edits only that widget") {
  Rig g;
  int presses = 0;
  g.ui.set_scene([&] {
    g.pb.draw("patchbay");
    g.ce.draw("Curve Edit");
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize({60.0f, 60.0f});
    ImGui::Begin("Knob", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::InvisibleButton("##knob", {40.0f, 40.0f});
    if (ImGui::IsItemHovered()) {
      ImGui::SetKeyOwner(ImGuiKey_UpArrow, ImGui::GetItemID());
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) ++presses;
    }
    ImGui::End();
  });
  g.add_curve();
  g.ce.open(1);
  g.ui.settle();

  g.ui.mouse_move(20.0f, 20.0f);
  g.ui.settle();
  g.tap(ImGuiKey_UpArrow);
  CHECK(presses == 1);
  CHECK(g.history.undo_depth() == 0);
}

TEST_CASE("curve_edit: idle frames do not recompute the curve") {
  Rig g;
  g.add_curve();
  g.open_editor();

  const int built = g.ce.curve_builds();
  REQUIRE(built > 0);
  for (int i = 0; i < 10; ++i) g.ui.step();
  CHECK(g.ce.curve_builds() == built);
  g.click("curve_edit/model/smooth");
  CHECK(g.ce.curve_builds() == built + 1);
  g.click("curve_edit/add");
  CHECK(g.ce.curve_builds() > built + 1);
}
