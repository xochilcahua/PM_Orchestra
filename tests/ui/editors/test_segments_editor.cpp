// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <patchbay/history.h>
#include <patchbay/patchbay.h>
#include <patchbay/shortcuts.h>
#include <pmo/gui/ui.h>
#include <segments/segments.h>
#include <segments/segments_editor.h>
#include <tad/theme.h>

#include <nlohmann/json.hpp>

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
  REQUIRE_NOTHROW((void)pmo::segments_block::load_segments_data(data, pmo::Setup{48000.0f, 64}));
}

struct Rig {
  pmo::gui::Ui ui;
  pmo::ui::PatchEditor ed;
  pmo::ui::PatchHistory history;
  pmo::ui::Patchbay pb;
  pmo::ui::SegmentsEditor se;
  pmo::ui::Theme theme;

  Rig() : ui(cfg()), ed(pmo::Registry::global()), history(ed), pb(ed), se(ed) {
    se.set_history(&history);
    se.set_look({&theme, nullptr});
    pb.set_on_open_segments([this](uint32_t id) { se.open(id); });
    ui.set_scene([this] {
      pb.draw("patchbay");
      se.draw("Segments");
    });
    ui.settle();
  }

  void add_segments(const Json* initial = nullptr) {
    const uint32_t id = ed.add_module("segments", 120.0, 120.0);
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
    if (!se.is_open()) {
      click("data/open/Segments#1");
      REQUIRE(se.is_open());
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

TEST_CASE("segments_editor: opens with all named controls and closes via button") {
  Rig g;
  g.add_segments();
  g.open_editor();
  for (const char* name : {"seg/window", "seg/header", "seg/close", "seg/graph", "seg/point/0", "seg/point/1",
                           "seg/point/2", "seg/point/3", "seg/shape/1", "seg/shape/2", "seg/shape/3", "seg/model",
                           "seg/rate", "seg/velocity_amount", "seg/sustain", "seg/loop_start", "seg/loop_end",
                           "seg/field/time", "seg/field/level", "seg/field/shape", "seg/add", "seg/delete"}) {
    CAPTURE(name);
    CHECK(g.has(name));
  }
  g.click("seg/close");
  CHECK_FALSE(g.se.is_open());
  CHECK_FALSE(g.has("seg/window"));
}

TEST_CASE("segments_editor: point drag locks point 0 time, shift fine drag, shape drag and reset") {
  Rig g;
  g.add_segments();
  g.open_editor();
  const pmo::gui::Rect plot = g.rect("seg/graph");
  const pmo::gui::Rect p0 = g.rect("seg/point/0");
  g.ui.drag(p0.cx(), p0.cy(), p0.cx() + plot.w() * 0.3f, p0.cy() - plot.h() * 0.25f, 10);
  g.ui.settle();
  CHECK(g.history.undo_depth() == 1);
  const Json d0 = data_of(g.ed);
  check_valid(d0);
  CHECK(d0.at("points").at(0).at("time").get<double>() == 0.0);
  CHECK(d0.at("points").at(0).at("level").get<double>() == doctest::Approx(0.25).epsilon(0.03));

  const pmo::gui::Rect p1 = g.rect("seg/point/1");
  const double t1_before = d0.at("points").at(1).at("time").get<double>();
  g.ui.drag(p1.cx(), p1.cy(), p1.cx() + plot.w() * 0.1f, p1.cy() + plot.h() * 0.2f, 10);
  g.ui.settle();
  CHECK(g.history.undo_depth() == 2);
  const Json d1 = data_of(g.ed);
  check_valid(d1);
  CHECK(d1.at("points").at(1).at("time").get<double>() > t1_before);
  CHECK(d1.at("points").at(1).at("level").get<double>() < 0.9);

  const pmo::gui::Rect sh1 = g.rect("seg/shape/1");
  g.ui.drag(sh1.cx(), sh1.cy(), sh1.cx(), sh1.cy() - plot.h() * 0.25f, 10);
  g.ui.settle();
  CHECK(g.history.undo_depth() == 3);
  const Json d2 = data_of(g.ed);
  check_valid(d2);
  CHECK(d2.at("points").at(1).at("shape").get<double>() > 0.1);

  const pmo::gui::Rect sh1_moved = g.rect("seg/shape/1");
  g.double_click(sh1_moved.cx(), sh1_moved.cy());
  CHECK(data_of(g.ed).at("points").at(1).at("shape").get<double>() == 0.0);
  check_valid(data_of(g.ed));
}

TEST_CASE("segments_editor: mode switcher, sliders, steppers, add, delete, and unknown keys") {
  Rig g;
  const Json seed{{"sustain", 2},
                  {"loop_start", 1},
                  {"loop_end", 2},
                  {"extra", 42},
                  {"points", Json::array({Json{{"time", 0.0}, {"level", 0.0}, {"shape", 0.0}},
                                          Json{{"time", 0.1}, {"level", 1.0}, {"shape", 0.0}},
                                          Json{{"time", 0.2}, {"level", 0.5}, {"shape", 0.0}},
                                          Json{{"time", 0.2}, {"level", 0.0}, {"shape", 0.0}}})}};
  g.add_segments(&seed);
  g.open_editor();

  g.click("seg/model/one_shot");
  CHECK(param_of(g.ed, "model") == doctest::Approx(0.0));
  g.click("seg/model/loop");
  CHECK(param_of(g.ed, "model") == doctest::Approx(2.0));
  g.click("seg/model/sustain");
  CHECK(param_of(g.ed, "model") == doctest::Approx(1.0));

  const pmo::gui::Rect rate = g.rect("seg/rate");
  g.ui.drag(rate.cx(), rate.cy(), rate.cx() + 30.0f, rate.cy(), 6);
  g.ui.settle();
  CHECK(param_of(g.ed, "rate") > 1.0);

  const pmo::gui::Rect vel = g.rect("seg/velocity_amount");
  g.ui.drag(vel.x0 + 8.0f, vel.cy() + 6.0f, vel.x1 - 8.0f, vel.cy() + 6.0f, 6);
  g.ui.settle();
  CHECK(param_of(g.ed, "velocity_amount") >= 0.0);

  g.click("seg/sustain/plus");
  CHECK(data_of(g.ed).at("sustain").get<int>() == 3);
  g.click("seg/loop_start/plus");
  CHECK(data_of(g.ed).at("loop_start").get<int>() == 2);
  CHECK(data_of(g.ed).at("loop_end").get<int>() == 3);
  check_valid(data_of(g.ed));

  g.click("seg/add");
  CHECK(data_of(g.ed).at("points").size() == 5);
  CHECK(data_of(g.ed).at("extra") == 42);
  check_valid(data_of(g.ed));

  g.ui.right_click("seg/point/2");
  g.ui.settle();
  CHECK(data_of(g.ed).at("points").size() == 4);
  check_valid(data_of(g.ed));
}

TEST_CASE("segments_editor: keyboard navigation, nudging, S/L/E shortcuts, delete, and shortcut isolation") {
  Rig g;
  g.add_segments();
  g.open_editor();

  g.click("seg/point/0");
  g.tap(ImGuiKey_RightArrow);
  g.tap(ImGuiKey_DownArrow);
  CHECK(data_of(g.ed).at("points").at(1).at("level").get<double>() == doctest::Approx(0.99));
  g.tap(ImGuiKey_DownArrow, true);
  CHECK(data_of(g.ed).at("points").at(1).at("level").get<double>() == doctest::Approx(0.989));
  g.tap(ImGuiKey_RightArrow, false, true);
  CHECK(data_of(g.ed).at("points").at(1).at("time").get<double>() == doctest::Approx(0.02));
  g.tap(ImGuiKey_LeftArrow, true, false);
  CHECK(data_of(g.ed).at("points").at(1).at("time").get<double>() == doctest::Approx(0.019));

  g.tap(ImGuiKey_S);
  CHECK(data_of(g.ed).at("sustain").get<int>() == 1);
  g.tap(ImGuiKey_L);
  CHECK(data_of(g.ed).at("loop_start").get<int>() == 1);
  g.tap(ImGuiKey_RightArrow);
  g.tap(ImGuiKey_RightArrow);
  g.tap(ImGuiKey_E);
  CHECK(data_of(g.ed).at("loop_end").get<int>() == 3);
  check_valid(data_of(g.ed));

  g.tap(ImGuiKey_Delete);
  CHECK(data_of(g.ed).at("points").size() == 3);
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

TEST_CASE("segments_editor: limits, validation, undo, reload, deletion, dark theme") {
  Rig g;
  g.add_segments();
  g.open_editor();

  g.click("seg/point/1");
  const std::string before_bad = g.ed.save();
  g.set_field("seg/field/time", "31");
  CHECK_FALSE(g.se.message().empty());
  CHECK(g.has("seg/message"));
  CHECK(g.ed.save() == before_bad);
  g.set_field("seg/field/level", "1.5");
  CHECK_FALSE(g.se.message().empty());
  CHECK(g.ed.save() == before_bad);
  g.set_field("seg/field/shape", "-2");
  CHECK_FALSE(g.se.message().empty());
  CHECK(g.ed.save() == before_bad);
  g.set_field("seg/field/shape", "0.5");
  CHECK(g.se.message().empty());
  CHECK(data_of(g.ed).at("points").at(1).at("shape").get<double>() == doctest::Approx(0.5));

  for (int i = 0; i < 8; ++i) g.click("seg/add");
  CHECK(data_of(g.ed).at("points").size() == 8);
  check_valid(data_of(g.ed));
  const pmo::gui::Rect plot = g.rect("seg/graph");
  g.double_click(plot.x0 + plot.w() * 0.5f, plot.y0 + plot.h() * 0.5f);
  CHECK(data_of(g.ed).at("points").size() == 8);

  const std::string saved = g.ed.save();
  pmo::ui::PatchEditor reloaded(pmo::Registry::global());
  REQUIRE(reloaded.load(saved).ok);
  CHECK(reloaded.save() == saved);

  REQUIRE(g.history.undo());
  g.ui.settle();
  CHECK(data_of(g.ed).at("points").size() == 7);
  REQUIRE(g.history.redo());
  g.ui.settle();
  CHECK(data_of(g.ed).at("points").size() == 8);

  for (int i = 0; i < 8; ++i) g.click("seg/delete");
  CHECK(data_of(g.ed).at("points").size() == 2);
  check_valid(data_of(g.ed));

  const Json external{{"sustain", 1},
                      {"loop_start", 0},
                      {"loop_end", 1},
                      {"points", Json::array({Json{{"time", 0.0}, {"level", 0.2}, {"shape", 0.0}},
                                              Json{{"time", 0.5}, {"level", 0.8}, {"shape", -0.25}}})}};
  REQUIRE(g.ed.set_data(1, external));
  g.ui.settle();
  CHECK(g.has("seg/point/1"));
  CHECK_FALSE(g.has("seg/point/2"));

  g.theme.set_mode(pmo::ui::ThemeMode::Dark);
  g.ui.settle();
  CHECK(g.has("seg/window"));

  REQUIRE(g.ed.delete_module(1));
  g.ui.settle();
  CHECK_FALSE(g.se.is_open());
  CHECK_FALSE(g.has("seg/window"));
}

namespace {

Json tagged_segments() {
  return Json{{"sustain", 2},
              {"loop_start", 1},
              {"loop_end", 2},
              {"points", Json::array({Json{{"time", 0.0}, {"level", 0.0}, {"shape", 0.0}, {"tag", "a"}},
                                      Json{{"time", 0.5}, {"level", 1.0}, {"shape", 0.0}, {"tag", "b"}},
                                      Json{{"time", 0.5}, {"level", 0.5}, {"shape", 0.0}, {"tag", "c"}},
                                      Json{{"time", 0.5}, {"level", 0.0}, {"shape", 0.0}, {"tag", "d"}}})}};
}

}

TEST_CASE("segments_editor: a double-click inserts a point without drawing past the end") {
  Rig g;
  g.add_segments();
  g.open_editor();

  const auto plot = g.rect("seg/graph");
  const float x = plot.x0 + plot.w() * 0.55f;
  const float y = plot.y0 + plot.h() * 0.1f;
  g.ui.click(x, y);
  g.ui.mouse_button(0, true);
  g.ui.step();
  REQUIRE(data_of(g.ed).at("points").size() == 5);
  for (int i = 0; i < 5; ++i) {
    const std::string name = "seg/point/" + std::to_string(i);
    if (!g.has(name)) continue;
    CAPTURE(name);
    CHECK(g.rect(name).cx() >= plot.x0 - 1.0f);
    CHECK(g.rect(name).cx() <= plot.x1 + 1.0f);
  }
  CHECK_FALSE(g.has("seg/point/4"));
  g.ui.mouse_button(0, false);
  g.ui.settle();
  CHECK(g.has("seg/point/4"));
}

TEST_CASE("segments_editor: adding and deleting points keeps the unknown keys of the others") {
  Rig g;
  const Json initial = tagged_segments();
  g.add_segments(&initial);
  g.open_editor();

  g.click("seg/add");
  Json points = data_of(g.ed).at("points");
  REQUIRE(points.size() == 5);
  CHECK(points.at(0).value("tag", "") == "a");
  CHECK_FALSE(points.at(1).contains("tag"));
  CHECK(points.at(2).value("tag", "") == "b");
  CHECK(points.at(4).value("tag", "") == "d");

  g.click("seg/delete");
  points = data_of(g.ed).at("points");
  REQUIRE(points.size() == 4);
  CHECK(points.at(0).value("tag", "") == "a");
  CHECK(points.at(1).value("tag", "") == "b");
  CHECK(points.at(2).value("tag", "") == "c");
  CHECK(points.at(3).value("tag", "") == "d");
}

TEST_CASE("segments_editor: holding an arrow key is one undo step") {
  Rig g;
  g.add_segments();
  g.open_editor();

  g.ui.key(ImGuiKey_UpArrow, true);
  for (int i = 0; i < 90; ++i) g.ui.step();
  g.ui.key(ImGuiKey_UpArrow, false);
  g.ui.settle();
  CHECK(data_of(g.ed).at("points").at(0).at("level").get<double>() > 0.02);
  CHECK(g.history.undo_depth() == 1);

  g.tap(ImGuiKey_UpArrow);
  CHECK(g.history.undo_depth() == 2);
}

TEST_CASE("segments_editor: a key press over another widget edits only that widget") {
  Rig g;
  g.add_segments();
  g.open_editor();

  const auto rate = g.rect("seg/rate");
  g.ui.mouse_move(rate.cx(), rate.cy());
  g.ui.settle();
  g.tap(ImGuiKey_UpArrow);
  CHECK(param_of(g.ed, "rate") > 1.0);
  CHECK(g.history.undo_depth() == 1);
}

TEST_CASE("segments_editor: opening again starts with fresh sliders") {
  Rig g;
  g.add_segments();
  g.open_editor();

  const auto rate = g.rect("seg/rate");
  g.ui.mouse_move(rate.cx(), rate.cy());
  g.ui.settle();
  g.ui.key(ImGuiKey_Enter, true);
  g.ui.step();
  g.se.close();
  g.ui.key(ImGuiKey_Enter, false);
  g.ui.settle();
  g.history.clear();
  g.se.open(1);
  g.ui.settle();
  g.ui.type_text("5");
  g.ui.settle();
  g.tap(ImGuiKey_Enter);
  CHECK(param_of(g.ed, "rate") == doctest::Approx(1.0));
  CHECK(g.history.undo_depth() == 0);
}
