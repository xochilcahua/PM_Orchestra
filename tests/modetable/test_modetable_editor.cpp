// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <modetable/mode_table_editor.h>
#include <patchbay/patchbay.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <pmo/modetable.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

using pmo::Json;
using pmo::modetable::Mode;
using pmo::modetable::Table;

namespace {

constexpr const char* kOut = PMO_MODETABLE_OUT_DIR;
constexpr const char* kGolden = PMO_MODETABLE_GOLDEN_DIR;
constexpr const char* kFixtures = PMO_MODETABLE_FIXTURES;
constexpr const char* kTables = PMO_MODETABLE_DIR;

std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void spit(const std::string& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f << text;
}

void ensure_out() { std::filesystem::create_directories(kOut); }

Json data_of(const pmo::ui::PatchEditor& ed) {
  const auto doc = Json::parse(ed.save());
  return doc.at("modules").at(0).at("data");
}

std::string parse_error(const Json& candidate) {
  try {
    const auto table = pmo::modetable::parse(candidate);
    return table ? std::string() : std::string("null");
  } catch (const std::exception& e) {
    return e.what();
  }
}

void check_same_modes(const Table& a, const Table& b) {
  REQUIRE(a.modes.size() == b.modes.size());
  CHECK(a.shape == b.shape);
  for (size_t i = 0; i < a.modes.size(); ++i) {
    CAPTURE(i);
    CHECK(a.modes[i].fixed == b.modes[i].fixed);
    CHECK(a.modes[i].ratio == b.modes[i].ratio);
    CHECK(a.modes[i].hz == b.modes[i].hz);
    CHECK(a.modes[i].gain == b.modes[i].gain);
    CHECK(a.modes[i].t60 == b.modes[i].t60);
    CHECK(a.modes[i].k == b.modes[i].k);
  }
}

pmo::gui::UiConfig cfg() {
  pmo::gui::UiConfig c;
  c.width = 1100;
  c.height = 800;
  return c;
}

struct Rig {
  pmo::gui::Ui ui;
  pmo::ui::PatchEditor ed;
  pmo::ui::Patchbay pb;
  pmo::ui::ModeTableEditor me;
  std::string saved;

  Rig() : ui(cfg()), ed(pmo::Registry::global()), pb(ed), me(ed) {
    pb.set_on_save([this](const std::string& s) { saved = s; });
    pb.set_on_open_modetable([this](uint32_t id) { me.open(id); });
    ui.set_scene([this] {
      pb.draw("patchbay");
      me.draw("Mode Table");
    });
    ui.settle();
  }

  void load(const std::string& text) {
    const auto r = ed.load(text);
    REQUIRE_MESSAGE(r.ok, r.error);
    ui.settle();
  }

  void load_file(const std::string& name) {
    load(slurp(std::string(kFixtures) + "/" + name));
  }

  bool has(const std::string& name) const { return ui.widgets().has(name); }

  pmo::gui::Rect rect(const std::string& name) const { return ui.widgets().rect(name); }

  void click(const std::string& name) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
  }

  void open_editor() {
    if (!me.is_open()) {
      click("data/open/Modal#1");
      REQUIRE(me.is_open());
      click("modetable/tab/tables");
    }
  }

  void set_field(const std::string& name, const std::string& text) {
    REQUIRE_MESSAGE(has(name), name);
    ui.click(name);
    ui.settle();
    ui.type_text(text);
    ui.settle();
    ui.key(ImGuiKey_Enter, true);
    ui.step();
    ui.key(ImGuiKey_Enter, false);
    ui.settle();
  }

  void shot(const std::string& name) {
    ensure_out();
    const std::string actual = std::string(kOut) + "/" + name + ".png";
    REQUIRE(ui.write_png(actual));
    const auto gold = pmo::gui::check_golden(ui.image(), std::string(kGolden) + "/" + name + ".png",
                                             std::string(kOut) + "/" + name + "-diff.png", 2);
    CHECK_MESSAGE(gold.ok, gold.message);
  }
};

}

TEST_CASE("modetable_editor: scripted session matches the expected Patch and round-trips") {
  ensure_out();
  Rig g;
  g.load_file("editor.json");
  g.open_editor();
  g.click("modetable/formula/bar");
  g.click("modetable/formula/ends/free");
  g.set_field("modetable/formula/count", "16");
  const Json formula_expected{
      {"format", 1},
      {"formula", Json{{"name", "bar"}, {"ends", "free"}, {"count", 16}}}};
  CHECK(data_of(g.ed) == formula_expected);
  g.shot("formula");

  g.click("modetable/tab/list");
  g.click("modetable/to_list");
  CHECK_FALSE(data_of(g.ed).contains("formula"));
  g.set_field("modetable/ratio/2", "3.25");
  g.set_field("modetable/gain/2", "0.4");
  g.set_field("modetable/t60/2", "1.5");
  g.set_field("modetable/k/2", "7.5");
  g.click("modetable/add_fixed");
  g.set_field("modetable/hz/16", "2443");
  g.set_field("modetable/t60/16", "0.157");
  g.click("modetable/delete/4");
  CHECK(g.me.message().empty());
  g.shot("list");
  g.click("modetable/tab/tables");
  g.click("modetable/shape/cos");
  CHECK(g.me.message().empty());
  g.click("toolbar/save");
  const std::string expected = slurp(std::string(PMO_MODETABLE_EXPECTED));
  CHECK(g.saved == expected);
  CHECK(g.ed.save() == expected);
  pmo::ui::PatchEditor reloaded(pmo::Registry::global());
  REQUIRE(reloaded.load(g.saved).ok);
  CHECK(reloaded.save() == g.saved);
}

TEST_CASE("modetable_editor: formulas preview library ratios and convert one way to a list") {
  struct Case {
    const char* formula;
    const char* ends;
    std::vector<std::pair<const char*, const char*>> fields;
    Json formula_doc;
  };
  const std::vector<Case> cases = {
      {"series", nullptr, {{"count", "12"}, {"step", "2"}, {"power", "1.5"}, {"B", "0.0004"}},
       Json{{"name", "series"}, {"count", 12.0}, {"step", 2.0}, {"power", 1.5}, {"B", 0.0004}}},
      {"bar", "free", {{"count", "16"}},
       Json{{"name", "bar"}, {"ends", "free"}, {"count", 16.0}}},
      {"bar", "clamped", {{"count", "8"}},
       Json{{"name", "bar"}, {"ends", "clamped"}, {"count", 8.0}}},
      {"membrane", nullptr, {{"count", "20"}}, Json{{"name", "membrane"}, {"count", 20.0}}},
      {"rect", nullptr, {{"count", "18"}, {"aspect", "1.5"}, {"power", "0.6"}},
       Json{{"name", "rect"}, {"count", 18.0}, {"aspect", 1.5}, {"power", 0.6}}},
      {"chladni", nullptr, {{"count", "16"}, {"power", "2"}, {"b", "2.5"}},
       Json{{"name", "chladni"}, {"count", 16.0}, {"power", 2.0}, {"b", 2.5}}},
  };
  Rig g;
  g.load_file("editor.json");
  g.open_editor();
  for (const Case& c : cases) {
    CAPTURE(c.formula);
    g.click(std::string("modetable/formula/") + c.formula);
    if (c.ends != nullptr) g.click(std::string("modetable/formula/ends/") + c.ends);
    for (const auto& [key, value] : c.fields)
      g.set_field(std::string("modetable/formula/") + key, value);
    const Json expected_doc{{"format", 1}, {"formula", c.formula_doc}};
    CHECK(data_of(g.ed) == expected_doc);
    const auto expected = pmo::modetable::parse(expected_doc);
    REQUIRE(expected != nullptr);
    const auto shown = pmo::modetable::parse(data_of(g.ed));
    REQUIRE(shown != nullptr);
    check_same_modes(*shown, *expected);
    g.click("modetable/tab/list");
    CHECK(g.has("modetable/preview/0"));
    CHECK(g.has("modetable/preview/" + std::to_string(expected->modes.size() - 1)));
    CHECK(g.has("modetable/to_list"));
    g.click("modetable/to_list");
    const Json listed_doc = data_of(g.ed);
    CHECK_FALSE(listed_doc.contains("formula"));
    CHECK(listed_doc.contains("modes"));
    const auto listed = pmo::modetable::parse(listed_doc);
    REQUIRE(listed != nullptr);
    check_same_modes(*listed, *expected);
    CHECK_FALSE(g.has("modetable/to_list"));
    CHECK_FALSE(g.has("modetable/to_formula"));
    g.click("modetable/tab/tables");
    g.ui.settle();
  }
}

TEST_CASE("modetable_editor: invalid input shows validator messages and keeps the table") {
  ensure_out();
  auto require_invalid = [](Rig& g, const std::string& before, const Json& candidate) {
    const std::string expected = parse_error(candidate);
    REQUIRE_FALSE(expected.empty());
    CHECK(g.me.message() == expected);
    CHECK(g.ed.save() == before);
  };
  {
    Rig g;
    g.load_file("single.json");
    g.open_editor();
    g.click("modetable/tab/list");
    const std::string before = g.ed.save();
    Json candidate = data_of(g.ed);
    candidate["modes"] = Json::array();
    g.click("modetable/delete/0");
    require_invalid(g, before, candidate);
  }
  {
    Rig g;
    g.load_file("invalid.json");
    g.open_editor();
    g.click("modetable/formula/series");
    g.set_field("modetable/formula/count", "64");
    g.click("modetable/tab/list");
    g.click("modetable/to_list");
    const std::string before = g.ed.save();
    Json candidate = data_of(g.ed);
    candidate["modes"].push_back(Json::object());
    g.click("modetable/add_mode");
    require_invalid(g, before, candidate);
  }
  {
    Rig g;
    g.load_file("invalid.json");
    g.open_editor();
    g.click("modetable/tab/list");
    const std::string before = g.ed.save();
    Json candidate = data_of(g.ed);
    candidate["modes"][0]["ratio"] = 0.0;
    g.set_field("modetable/ratio/0", "0");
    require_invalid(g, before, candidate);
    g.shot("error");
  }
  {
    Rig g;
    g.load_file("invalid.json");
    g.open_editor();
    g.click("modetable/tab/list");
    const std::string before = g.ed.save();
    Json candidate = data_of(g.ed);
    candidate["modes"][0]["ratio"] = std::numeric_limits<double>::quiet_NaN();
    g.set_field("modetable/ratio/0", "nan");
    require_invalid(g, before, candidate);
  }
  {
    Rig g;
    g.load_file("invalid.json");
    g.open_editor();
    g.click("modetable/tab/list");
    const std::string before = g.ed.save();
    Json candidate = data_of(g.ed);
    candidate["modes"][0]["hz"] = 440.0;
    g.set_field("modetable/hz/0", "440");
    require_invalid(g, before, candidate);
  }
  {
    Rig g;
    g.load_file("invalid.json");
    g.open_editor();
    g.click("modetable/tab/list");
    const std::string before = g.ed.save();
    Json candidate = data_of(g.ed);
    candidate["modes"][2]["hz"] = 5.0;
    g.set_field("modetable/hz/2", "5");
    require_invalid(g, before, candidate);
  }
  {
    Rig g;
    g.load_file("invalid.json");
    g.open_editor();
    g.click("modetable/tab/list");
    const std::string before = g.ed.save();
    Json candidate = data_of(g.ed);
    candidate["modes"][0]["t60"] = 0.0;
    g.set_field("modetable/t60/0", "0");
    require_invalid(g, before, candidate);
  }
  {
    Rig g;
    g.load_file("invalid.json");
    g.open_editor();
    g.click("modetable/tab/list");
    const std::string before = g.ed.save();
    Json candidate = data_of(g.ed);
    candidate["modes"][0]["ratio"] = 1001.0;
    g.set_field("modetable/ratio/0", "1001");
    require_invalid(g, before, candidate);
  }
}

TEST_CASE("modetable_editor: every shipped table loads by name and value") {
  const char* const ids[] = {"marimba",   "vibraphone", "agogo",     "glass",       "singing_bowl",
                             "bell_simple", "vowel_a",  "vowel_e",   "vowel_i",     "vowel_o",
                             "vowel_u",   "violin_body", "tambourine", "sleigh_bells"};
  Rig g;
  g.load_file("editor.json");
  g.open_editor();
  g.click("modetable/tab/tables");
  for (const char* id : ids) {
    CAPTURE(id);
    const std::string widget = std::string("modetable/shipped/") + id;
    CHECK(g.has(widget));
    g.click(widget);
    CHECK(g.me.message().empty());
    const Json expected = Json::parse(slurp(std::string(kTables) + "/" + id + ".json"));
    CHECK(data_of(g.ed) == expected);
  }
}

TEST_CASE("modetable_editor: import and export a table file preserving unknown fields") {
  ensure_out();
  const std::string import_path = std::string(kOut) + "/import_table.json";
  const std::string export_path = std::string(kOut) + "/export_table.json";
  const std::string export_path2 = std::string(kOut) + "/export_table_2.json";
  const Json imported{
      {"format", 1},
      {"name", "Imported"},
      {"shape", "sin"},
      {"custom_top", Json{{"a", 1}, {"b", Json::array({2, 3})}}},
      {"modes",
       Json::array({Json{{"ratio", 1.0},
                         {"gain", 1.0},
                         {"t60", 1.0},
                         {"k", 1.0},
                         {"custom_mode", "keep"}},
                    Json{{"ratio", 2.0},
                         {"gain", 0.5},
                         {"t60", 2.0},
                         {"k", 2.0},
                         {"custom_mode", "keep"}}})}};
  spit(import_path, imported.dump(2) + "\n");
  Rig g;
  g.load_file("editor.json");
  g.open_editor();
  g.set_field("modetable/file_path", import_path);
  g.click("modetable/import");
  CHECK(g.me.message().empty());
  CHECK(data_of(g.ed) == imported);
  g.set_field("modetable/file_path", export_path);
  g.click("modetable/export");
  const Json exported = Json::parse(slurp(export_path));
  CHECK(exported == imported);
  CHECK(exported.at("custom_top").at("a") == 1);
  CHECK(exported.at("modes").at(0).at("custom_mode") == "keep");
  g.set_field("modetable/file_path", export_path);
  g.click("modetable/import");
  g.set_field("modetable/file_path", export_path2);
  g.click("modetable/export");
  CHECK(slurp(export_path2) == slurp(export_path));
}

TEST_CASE("modetable_editor: Table A and Table B wrapper edits stay in their tables") {
  Rig g;
  g.load_file("wrapper.json");
  g.open_editor();
  g.click("modetable/tab/list");
  const Json before = data_of(g.ed);
  g.set_field("modetable/ratio/0", "1.25");
  Json after_a = data_of(g.ed);
  CHECK(after_a.contains("table_a"));
  CHECK(after_a.contains("table_b"));
  CHECK(after_a.at("table_b") == before.at("table_b"));
  CHECK(after_a.at("table_a").at("modes").at(0).at("ratio") == doctest::Approx(1.25));
  g.click("modetable/table_b");
  g.click("modetable/tab/list");
  g.set_field("modetable/ratio/0", "2.5");
  const Json after_b = data_of(g.ed);
  CHECK(after_b.at("table_a") == after_a.at("table_a"));
  CHECK(after_b.at("table_b").at("modes").at(0).at("ratio") == doctest::Approx(2.5));
}

TEST_CASE("modetable_editor: commits keep outside changes made while the editor is open") {
  Rig g;
  g.load_file("wrapper.json");
  g.open_editor();
  g.click("modetable/tab/list");
  Json outside = data_of(g.ed);
  outside["table_b"]["modes"][0]["ratio"] = 9.0;
  outside["external"] = "kept";
  REQUIRE(g.ed.set_data(g.me.module(), outside));
  g.ui.settle();
  g.set_field("modetable/ratio/0", "1.5");
  CHECK(g.me.message().empty());
  const Json after_a = data_of(g.ed);
  CHECK(after_a.at("external") == "kept");
  CHECK(after_a.at("table_b").at("modes").at(0).at("ratio") == doctest::Approx(9.0));
  CHECK(after_a.at("table_a").at("modes").at(0).at("ratio") == doctest::Approx(1.5));

  g.click("modetable/table_b");
  g.click("modetable/tab/list");
  Json outside_b = data_of(g.ed);
  outside_b["table_a"]["modes"][0]["ratio"] = 4.25;
  outside_b["external_b"] = Json::array({1, 2});
  REQUIRE(g.ed.set_data(g.me.module(), outside_b));
  g.ui.settle();
  g.set_field("modetable/ratio/0", "2.5");
  const Json after_b = data_of(g.ed);
  CHECK(after_b.at("external_b") == Json::array({1, 2}));
  CHECK(after_b.at("table_a").at("modes").at(0).at("ratio") == doctest::Approx(4.25));
  CHECK(after_b.at("table_b").at("modes").at(0).at("ratio") == doctest::Approx(2.5));
}

TEST_CASE("modetable_editor: non-numeric formula text is rejected without throwing") {
  Rig g;
  g.load_file("editor.json");
  g.open_editor();
  g.click("modetable/formula/series");
  const std::string before = g.ed.save();
  g.set_field("modetable/formula/count", "many");
  CHECK(g.ed.save() == before);
  g.set_field("modetable/formula/step", "none");
  CHECK(g.me.message() == "modetable: step must be finite");
  CHECK(g.ed.save() == before);
  g.set_field("modetable/formula/count", "8");
  CHECK(g.me.message().empty());
  CHECK(data_of(g.ed).at("formula").at("count") == 8.0);
}
