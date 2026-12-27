// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <pmo/registry.h>
#include <sequencer/sequencer.h>
#include <sequencer/sequencer_editor.h>
#include <tad/theme.h>

#include <imgui_internal.h>

#include <cmath>
#include <cstdint>
#include <string>

using pmo::Json;

namespace {

pmo::gui::UiConfig cfg() {
  pmo::gui::UiConfig c;
  c.width = 1000;
  c.height = 600;
  c.rasterize = false;
  return c;
}

struct Rig {
  pmo::gui::Ui ui;
  pmo::ui::PatchEditor ed;
  pmo::ui::PatchHistory history;
  pmo::ui::Theme theme;
  pmo::ui::SequencerEditor seq;
  uint32_t id = 0;

  Rig() : ui(cfg()), ed(pmo::Registry::global()), history(ed), seq(ed) {
    seq.set_history(&history);
    seq.set_look({&theme, nullptr});
    id = ed.add_module("sequencer", 100.0, 100.0);
    history.clear();
    ui.set_scene([this] { seq.draw("Sequencer"); });
    ui.settle();
  }

  void open() {
    seq.open(id);
    ui.settle();
  }

  bool has(const std::string& name) const { return ui.widgets().has(name); }
  pmo::gui::Rect rect(const std::string& name) const { return ui.widgets().rect(name); }

  void click(const std::string& name) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
  }

  void double_click(const std::string& name) {
    REQUIRE_MESSAGE(has(name), name);
    const auto r = rect(name);
    ui.click(r.cx(), r.cy());
    ui.click(r.cx(), r.cy());
    ui.settle();
  }

  void tap(ImGuiKey key, bool shift = false) {
    if (shift) ui.key(ImGuiMod_Shift, true);
    ui.key(key, true);
    ui.step();
    ui.key(key, false);
    if (shift) ui.key(ImGuiMod_Shift, false);
    ui.settle();
  }

  void set_field(const std::string& name, const std::string& text) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
    ui.type_text(text);
    ui.settle();
    tap(ImGuiKey_Enter);
  }

  Json step_json(int i) const {
    const Json* d = ed.data_of(id);
    REQUIRE(d != nullptr);
    return d->at("steps").at(size_t(i));
  }

  double param(const std::string& name) const {
    const auto* m = ed.find_module(id);
    REQUIRE(m != nullptr);
    const auto it = m->params.find(name);
    return it != m->params.end() ? it->second : double(ed.param_info(id, name)->def);
  }
};

}

TEST_CASE("sequencer_editor: opens with all controls and closes cleanly") {
  Rig g;
  g.open();
  CHECK(g.seq.is_open());
  CHECK(g.seq.module() == g.id);
  CHECK(g.has("seq/window"));
  CHECK(g.has("seq/close"));
  CHECK(g.has("seq/model"));
  CHECK(g.has("seq/steps"));
  CHECK(g.has("seq/gate_length"));
  CHECK(g.has("seq/offset"));
  CHECK(g.has("seq/clear"));
  CHECK(g.has("seq/field/value"));
  CHECK(g.has("seq/field/length"));
  for (int i = 0; i < 16; ++i) {
    CHECK(g.has("seq/step/" + std::to_string(i)));
    CHECK(g.has("seq/value/" + std::to_string(i)));
    CHECK(g.has("seq/gate/" + std::to_string(i)));
    CHECK(g.has("seq/len/" + std::to_string(i)));
  }
  g.click("seq/close");
  CHECK_FALSE(g.seq.is_open());
}

TEST_CASE("sequencer_editor: mouse controls edit parameters and steps in single undo steps") {
  Rig g;
  g.open();
  g.history.clear();

  g.click("seq/model/1");
  CHECK(g.param("model") == doctest::Approx(1.0));
  CHECK(g.history.undo_depth() == 1);

  g.click("seq/steps/plus");
  CHECK(g.param("steps") == doctest::Approx(9.0));
  CHECK(g.history.undo_depth() == 2);

  g.set_field("seq/gate_length", "0.75");
  CHECK(g.param("gate_length") == doctest::Approx(0.75));
  CHECK(g.history.undo_depth() == 3);

  g.set_field("seq/offset", "-12");
  CHECK(g.param("offset") == doctest::Approx(-12.0));
  CHECK(g.history.undo_depth() == 4);

  g.history.clear();
  const auto val0 = g.rect("seq/value/0");
  g.ui.drag(val0.cx(), val0.cy(), val0.cx(), val0.cy() - val0.h() * 0.25f, 8);
  g.ui.settle();
  CHECK(g.step_json(0).at("value").get<double>() == doctest::Approx(50.0).epsilon(0.05));
  CHECK(g.history.undo_depth() == 1);
  REQUIRE(g.history.undo());
  g.ui.settle();
  CHECK(g.history.last_label() == "EDIT SEQUENCER");
  REQUIRE(g.history.redo());
  g.ui.settle();
  CHECK(g.step_json(0).at("value").get<double>() == doctest::Approx(50.0).epsilon(0.05));
  CHECK(g.history.undo_depth() == 1);
  CHECK_NOTHROW(pmo::sequencer_block::load_sequencer_data(*g.ed.data_of(g.id)));

  g.double_click("seq/value/0");
  CHECK(g.step_json(0).at("value").get<double>() == doctest::Approx(0.0));
  CHECK(g.history.undo_depth() == 2);

  g.click("seq/gate/1");
  CHECK(g.step_json(1).at("gate").get<bool>() == false);
  CHECK(g.history.undo_depth() == 3);

  const auto len2 = g.rect("seq/len/2");
  g.ui.drag(len2.cx(), len2.cy(), len2.cx(), len2.cy() - 35.0f, 8);
  g.ui.settle();
  CHECK(g.step_json(2).at("length").get<int>() >= 3);
  CHECK(g.history.undo_depth() == 4);

  g.click("seq/clear");
  CHECK(g.step_json(1).at("gate").get<bool>() == true);
  CHECK(g.step_json(2).at("length").get<int>() == 1);
  CHECK(g.history.undo_depth() == 5);
}

TEST_CASE("sequencer_editor: keyboard controls select and edit steps") {
  Rig g;
  g.open();
  g.history.clear();

  g.tap(ImGuiKey_RightArrow);
  g.tap(ImGuiKey_RightArrow);
  g.tap(ImGuiKey_UpArrow);
  CHECK(g.step_json(2).at("value").get<double>() == doctest::Approx(1.0));

  g.tap(ImGuiKey_UpArrow, true);
  CHECK(g.step_json(2).at("value").get<double>() == doctest::Approx(1.1));

  g.tap(ImGuiKey_DownArrow);
  CHECK(g.step_json(2).at("value").get<double>() == doctest::Approx(0.1));

  g.tap(ImGuiKey_Space);
  CHECK(g.step_json(2).at("gate").get<bool>() == false);

  g.tap(ImGuiKey_RightBracket);
  g.tap(ImGuiKey_RightBracket);
  CHECK(g.step_json(2).at("length").get<int>() == 3);

  g.tap(ImGuiKey_LeftBracket);
  CHECK(g.step_json(2).at("length").get<int>() == 2);

  g.tap(ImGuiKey_LeftArrow);
  g.tap(ImGuiKey_UpArrow);
  CHECK(g.step_json(1).at("value").get<double>() == doctest::Approx(1.0));
  CHECK_NOTHROW(pmo::sequencer_block::load_sequencer_data(*g.ed.data_of(g.id)));
}

TEST_CASE("sequencer_editor: field limits reject invalid data and preserve unknown keys") {
  Rig g;
  Json initial = pmo::Json::object();
  initial["custom"] = "kept";
  g.ed.set_data(g.id, initial);
  g.open();
  g.history.clear();

  g.set_field("seq/field/value", "42.5");
  CHECK(g.seq.message().empty());
  CHECK(g.step_json(0).at("value").get<double>() == doctest::Approx(42.5));
  CHECK(g.ed.data_of(g.id)->at("custom") == "kept");

  const std::string before = g.ed.save();
  g.set_field("seq/field/value", "250");
  CHECK_FALSE(g.seq.message().empty());
  CHECK(g.has("seq/message"));
  CHECK(g.ed.save() == before);

  g.set_field("seq/field/length", "17");
  CHECK_FALSE(g.seq.message().empty());
  CHECK(g.ed.save() == before);

  g.set_field("seq/field/length", "2.5");
  CHECK_FALSE(g.seq.message().empty());
  CHECK(g.ed.save() == before);

  g.set_field("seq/field/length", "4");
  CHECK(g.seq.message().empty());
  CHECK(g.step_json(0).at("length").get<int>() == 4);
  CHECK(g.ed.data_of(g.id)->at("custom") == "kept");
}

TEST_CASE("sequencer_editor: undo, reload and module deletion") {
  Rig g;
  g.open();
  g.history.clear();

  g.set_field("seq/field/value", "25");
  CHECK(g.step_json(0).at("value").get<double>() == doctest::Approx(25.0));
  REQUIRE(g.history.undo());
  g.ui.settle();
  CHECK(g.ed.data_of(g.id) == nullptr);

  Json ext = Json::object();
  Json steps = Json::array();
  for (int i = 0; i < 16; ++i) steps.push_back(Json{{"value", i == 0 ? 77.0 : 0.0}, {"gate", true}, {"length", 1}});
  ext["steps"] = steps;
  g.ed.set_data(g.id, ext);
  g.ui.settle();
  g.tap(ImGuiKey_UpArrow);
  CHECK(g.step_json(0).at("value").get<double>() == doctest::Approx(78.0));

  REQUIRE(g.ed.delete_module(g.id));
  g.ui.settle();
  CHECK_FALSE(g.seq.is_open());
}

namespace {

struct Knob {
  int presses = 0;

  void draw() {
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize({60.0f, 60.0f});
    ImGui::Begin("Knob", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::InvisibleButton("##knob", {40.0f, 40.0f});
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    pmo::gui::name_rect("knob", {min.x, min.y, max.x, max.y});
    if (ImGui::IsItemHovered()) {
      ImGui::SetKeyOwner(ImGuiKey_UpArrow, ImGui::GetItemID());
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) ++presses;
    }
    ImGui::End();
  }
};

Json sixteen_steps() {
  Json steps = Json::array();
  for (int i = 0; i < 16; ++i) steps.push_back(Json{{"value", 0.123456}, {"gate", true}, {"length", 1}, {"tag", i}});
  return Json{{"steps", steps}, {"custom", "kept"}};
}

}

TEST_CASE("sequencer_editor: a key press over another widget edits only that widget") {
  Rig g;
  Knob knob;
  g.ui.set_scene([&] {
    g.seq.draw("Sequencer");
    knob.draw();
  });
  g.open();
  g.history.clear();

  const auto at = g.rect("knob");
  g.ui.mouse_move(at.cx(), at.cy());
  g.ui.settle();
  g.tap(ImGuiKey_UpArrow);
  CHECK(knob.presses == 1);
  CHECK(g.history.undo_depth() == 0);
}

TEST_CASE("sequencer_editor: an edit touches only the edited field of the edited step") {
  Rig g;
  g.ed.set_data(g.id, sixteen_steps());
  g.open();
  g.history.clear();

  g.click("seq/gate/1");
  Json expected = sixteen_steps();
  expected["steps"][1]["gate"] = false;
  CHECK(*g.ed.data_of(g.id) == expected);
  CHECK(g.history.undo_depth() == 1);
}

TEST_CASE("sequencer_editor: a gesture that changes nothing records no undo step") {
  Rig g;
  g.open();
  g.history.clear();

  g.double_click("seq/value/0");
  g.click("seq/clear");
  g.tap(ImGuiKey_LeftBracket);
  g.set_field("seq/field/value", "0");
  CHECK(g.history.undo_depth() == 0);
  CHECK(g.ed.data_of(g.id) == nullptr);
}

TEST_CASE("sequencer_editor: holding a key is one undo step") {
  Rig g;
  g.open();
  g.history.clear();

  for (const ImGuiKey key : {ImGuiKey_UpArrow, ImGuiKey_RightBracket}) {
    g.ui.key(key, true);
    for (int i = 0; i < 90; ++i) g.ui.step();
    g.ui.key(key, false);
    g.ui.settle();
  }
  CHECK(g.step_json(0).at("value").get<double>() > 2.0);
  CHECK(g.step_json(0).at("length").get<int>() > 2);
  CHECK(g.history.undo_depth() == 2);

  g.tap(ImGuiKey_UpArrow);
  CHECK(g.history.undo_depth() == 3);
}

TEST_CASE("sequencer_editor: an unrelated edit does not cancel a drag") {
  Rig g;
  const uint32_t other = g.ed.add_module("sequencer", 300.0, 100.0);
  g.open();
  g.history.clear();

  const auto val = g.rect("seq/value/0");
  g.ui.mouse_move(val.cx(), val.cy());
  g.ui.step();
  g.ui.mouse_button(0, true);
  g.ui.step();
  g.ui.mouse_move(val.cx(), val.cy() - val.h() * 0.1f);
  g.ui.step();
  const double first = g.step_json(0).at("value").get<double>();
  g.ed.set_param(other, "steps", 5.0);
  g.ui.step();
  g.ui.mouse_move(val.cx(), val.cy() - val.h() * 0.3f);
  g.ui.step();
  g.ui.mouse_button(0, false);
  g.ui.settle();
  CHECK(g.step_json(0).at("value").get<double>() > first + 10.0);
}

TEST_CASE("sequencer_editor: keys do nothing while blocked by an alert") {
  Rig g;
  g.open();
  g.history.clear();

  g.seq.set_keys_blocked(true);
  g.tap(ImGuiKey_UpArrow);
  g.tap(ImGuiKey_Space);
  CHECK(g.history.undo_depth() == 0);
  g.seq.set_keys_blocked(false);
  g.tap(ImGuiKey_UpArrow);
  CHECK(g.history.undo_depth() == 1);
}

TEST_CASE("sequencer_editor: a press that changes nothing ends the previous hold") {
  Rig g;
  Json data = sixteen_steps();
  for (auto& step : data["steps"]) step["value"] = 0.0;
  data["steps"][1]["value"] = 100.0;
  g.ed.set_data(g.id, data);
  g.open();
  g.history.clear();

  g.tap(ImGuiKey_UpArrow);
  CHECK(g.history.undo_depth() == 1);
  g.tap(ImGuiKey_RightArrow);
  g.ui.key(ImGuiKey_UpArrow, true);
  g.ui.step();
  g.ui.key(ImGuiKey_LeftArrow, true);
  g.ui.step();
  g.ui.key(ImGuiKey_LeftArrow, false);
  for (int i = 0; i < 60; ++i) g.ui.step();
  g.ui.key(ImGuiKey_UpArrow, false);
  g.ui.settle();
  CHECK(g.step_json(0).at("value").get<double>() > 2.0);
  CHECK(g.history.undo_depth() == 2);
}
