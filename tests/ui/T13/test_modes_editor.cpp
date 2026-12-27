// SPDX-License-Identifier: GPL-3.0-or-later
#include "editor_rig.h"

#include <graphics/mode_table.h>
#include <pmo/modetable.h>

#include <cmath>

using namespace editortest;

namespace {

const std::string kModal = patch_with(
    R"({"id": 1, "type": "modal", "pos": [56, 56], "params": {"modes": 2}, "data": {"format": 1, "name": "Mine", "shape": "sin", "keep": 7,
      "modes": [{"ratio": 1, "gain": 1, "t60": 4, "k": 1}, {"ratio": 2, "gain": 0.5, "t60": 2, "k": 2},
                {"ratio": 4, "gain": -0.25, "t60": 1, "k": 3}, {"hz": 3000, "gain": 0.1, "t60": 1, "k": 4}]}},
     {"id": 2, "type": "lfo", "pos": [344, 56]})");

std::string mode(int i) { return "modetable/mode/" + std::to_string(i); }

double number(WindowRig& rig, int i, const char* key) { return data_of(rig).at("modes").at(size_t(i)).at(key).get<double>(); }

void drag_by(WindowRig& rig, const std::string& name, float dx, float dy) {
  const Rect r = rig.rect(name);
  rig.drag(r.cx(), r.y0 + 2.0f, r.cx() + dx, r.y0 + 2.0f + dy, 12);
  rig.settle();
}

}

TEST_CASE("T13 the Mode Table opens on a large graph; the numbers come only when asked for") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  const Rect window = rig.rect("modetable/window"), graph = rig.rect("modetable/graph");
  CHECK(graph.w() > 0.55f * window.w());
  CHECK(graph.h() > 0.5f * window.h());
  CHECK_FALSE(rig.has("modetable/ratio/0"));
  CHECK(rig.has("modetable/shipped/marimba"));
  rig.click("modetable/tab/list");
  CHECK(rig.has("modetable/ratio/0"));
  CHECK_FALSE(rig.has("modetable/graph"));
  rig.click("modetable/tab/tables");
  CHECK(rig.has("modetable/graph"));
}

TEST_CASE("T13 the graph shows every Mode at its own pitch and level") {
  const auto table = pmo::modetable::parse(Json::parse(kModal).at("modules").at(0).at("data"));
  const ModeGraphRange range = mode_graph_range(*table);
  const ModuleGraphic g = mode_table_graphic(*table, range, 2, -1);
  REQUIRE(g.bars.size() == table->modes.size());
  for (size_t i = 0; i < g.bars.size(); ++i) {
    CAPTURE(i);
    const pmo::modetable::Mode& m = table->modes[i];
    const double pitch = range.low * std::pow(range.high / range.low, double(g.bars[i].x));
    const double middle_c = 440.0 * std::exp2(-9.0 / 12.0);
    CHECK(pitch == doctest::Approx(m.fixed ? m.hz / middle_c : m.ratio).epsilon(1e-4));
    const double db = range.top_db - (1.0 - double(g.bars[i].to)) * kModeGraphDb;
    CHECK(db == doctest::Approx(20.0 * std::log10(std::abs(m.gain))).epsilon(1e-3));
    CHECK((g.bars[i].ink == GraphicInk::Muted) == (i >= 2));
  }
}

TEST_CASE("T13 dragging a Mode up changes its level and nothing else, in one undo step") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  const std::string before = rig.saved();
  rig.history().clear();
  drag_by(rig, mode(1), 2.0f, -40.0f);
  CHECK(number(rig, 1, "gain") > 0.55);
  CHECK(number(rig, 1, "ratio") == 2.0);
  CHECK(data_of(rig).at("keep") == 7);
  CHECK(rig.history().undo_depth() == 1);
  const float y = rig.rect(mode(1)).y0;
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  rig.settle();
  CHECK(rig.saved() == before);
  CHECK(rig.rect(mode(1)).y0 > y + 20.0f);
  drag_by(rig, mode(2), 0.0f, 30.0f);
  CHECK(number(rig, 2, "gain") < 0.0);
  CHECK(number(rig, 2, "gain") > -0.25);
  CHECK(number(rig, 1, "gain") == 0.5);
}

TEST_CASE("T13 dragging a Mode sideways changes its pitch, for ratios and fixed Hz") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  rig.history().clear();
  const float x = rig.rect(mode(1)).cx();
  drag_by(rig, mode(1), 60.0f, 3.0f);
  CHECK(number(rig, 1, "ratio") > 2.2);
  CHECK(number(rig, 1, "gain") == 0.5);
  CHECK(rig.history().undo_depth() == 1);
  CHECK(rig.rect(mode(1)).cx() > x + 20.0f);
  drag_by(rig, mode(3), -40.0f, 0.0f);
  CHECK(number(rig, 3, "hz") < 2900.0);
  CHECK_FALSE(data_of(rig).at("modes").at(3).contains("ratio"));
}

TEST_CASE("T13 dragging a Mode of a formula turns it into a list, and one undo brings the formula back") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  rig.click("modetable/formula/bar");
  const std::string formula = rig.saved();
  REQUIRE(data_of(rig).contains("formula"));
  rig.history().clear();
  drag_by(rig, mode(2), 0.0f, 50.0f);
  CHECK_FALSE(data_of(rig).contains("formula"));
  CHECK(data_of(rig).at("modes").size() == 32);
  CHECK(number(rig, 2, "gain") < 0.9);
  CHECK(rig.history().undo_depth() == 1);
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  rig.settle();
  CHECK(rig.saved() == formula);
  CHECK(rig.has("modetable/formula/count"));
}

TEST_CASE("T13 choosing a table keeps Table B, and choosing it again is no undo step") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  rig.click("modetable/table_b");
  rig.click("modetable/shipped/marimba");
  const Json b = data_of(rig).at("table_b");
  rig.click("modetable/table_a");
  rig.click("modetable/shipped/glass");
  CHECK(data_of(rig).at("name") == "Glass");
  REQUIRE(data_of(rig).contains("table_b"));
  CHECK(data_of(rig).at("table_b") == b);
  rig.history().clear();
  rig.click("modetable/shipped/glass");
  CHECK(rig.history().undo_depth() == 0);
}

TEST_CASE("T13 an empty Table B says so, and NONE empties it again") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  const Json before = data_of(rig);
  rig.click("modetable/table_b");
  CHECK_FALSE(rig.has(mode(0)));
  CHECK(rig.has("modetable/empty"));
  CHECK(data_of(rig) == before);
  rig.click("modetable/shipped/bell_simple");
  CHECK(rig.has(mode(0)));
  rig.click("modetable/none");
  CHECK(data_of(rig) == before);
  CHECK(rig.has("modetable/empty"));
}

TEST_CASE("T13 arrow keys move through the tables and load them") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  rig.click("modetable/shipped/marimba");
  rig.history().clear();
  rig.tap(ImGuiKey_DownArrow);
  rig.settle();
  CHECK(data_of(rig).at("name") == "Vibraphone");
  rig.tap(ImGuiKey_DownArrow);
  rig.settle();
  CHECK(data_of(rig).at("name") == "Agogo");
  rig.tap(ImGuiKey_UpArrow);
  rig.settle();
  CHECK(data_of(rig).at("name") == "Vibraphone");
  CHECK(rig.history().undo_depth() == 3);
}

TEST_CASE("T13 Escape, U and the button leave the editor; a lost Module closes it") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  rig.tap(ImGuiKey_Escape);
  rig.settle();
  CHECK_FALSE(rig.has("modetable/window"));
  rig.tap(ImGuiKey_I);
  rig.settle();
  REQUIRE(rig.has("modetable/window"));
  rig.tap(ImGuiKey_U);
  rig.settle();
  CHECK_FALSE(rig.has("modetable/window"));
  rig.tap(ImGuiKey_I);
  rig.settle();
  rig.click("modetable/close");
  rig.settle();
  CHECK_FALSE(rig.has("modetable/window"));
  rig.tap(ImGuiKey_I);
  rig.settle();
  REQUIRE(rig.ed().delete_module(1));
  rig.settle();
  CHECK_FALSE(rig.has("modetable/window"));
}

TEST_CASE("T13 the editor stays beside the Inspector, inside the window, and cuts no text") {
  for (const auto& [w, h, scale] : {std::tuple{1344, 756, 100}, std::tuple{800, 500, 100}, std::tuple{1280, 800, 75},
                                    std::tuple{1280, 800, 150}, std::tuple{900, 600, 200}})
    for (const char* view : {"modetable/tab/tables", "modetable/tab/list"}) {
      CAPTURE(w);
      CAPTURE(scale);
      CAPTURE(view);
      WindowRig rig(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
      set_scale(rig, scale);
      open_editor(rig, kModal);
      for (const char* formula : {"", "modetable/formula/series"}) {
        if (*formula != 0 && std::string(view) == "modetable/tab/tables" && w >= 1280) rig.click(formula);
        rig.click(view);
        const Rect window = rig.rect("modetable/window");
        CHECK(window.y1 <= float(h));
        CHECK(window.x0 >= 0.0f);
        if (w >= 1280 && scale <= 100) CHECK(window.x1 <= rig.rect("inspector/handle").x0);
        check_whole(rig, "modetable/", "/text");
      }
    }
}

TEST_CASE("T13 pictures of the Mode Table editor") {
  for (const bool dark : {false, true}) {
    WindowRig rig(1280, 800, 1.0f, dark ? ThemeMode::Dark : ThemeMode::Light, dark ? "#3B6EA5" : "#C93B2B");
    FakePanel fake;
    rig.v14().set_file_panel(fake.panel());
    const std::string tone = dark ? "_dark" : "_light";
    open_editor(rig, kModal);
    rig.click("modetable/shipped/violin_body");
    rig.move(5.0f, 790.0f);
    check_picture(rig, "modes" + tone);
    rig.click("modetable/formula/series");
    rig.move(5.0f, 790.0f);
    check_picture(rig, "modes_formula" + tone);
    rig.click("modetable/shipped/marimba");
    rig.click("modetable/tab/list");
    rig.move(5.0f, 790.0f);
    check_picture(rig, "modes_numbers" + tone);
  }
}

TEST_CASE("T13 a typed number is kept when a cell in an earlier row is clicked next") {
  WindowRig rig(1280, 800);
  open_editor(rig, kModal);
  rig.click("modetable/tab/list");
  rig.click("modetable/gain/2");
  rig.type("0.5");
  rig.click("modetable/gain/0");
  rig.settle();
  CHECK(data_of(rig)["modes"][2]["gain"] == 0.5);
}
