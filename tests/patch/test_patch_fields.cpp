// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/engine.h>
#include <pmo/module.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace c1_patch {

struct Silent {
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = 0.0f;
  }
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
};

struct Osc : Silent {
  static constexpr pmo::PortInfo inlets[] = {{"fm", "FM"}};
  static constexpr const char* shapes[] = {"Sine", "Saw", "Square"};
  static constexpr pmo::ParamInfo params[] = {{"pitch", "Pitch", 0.0f, 127.0f, 60.0f, pmo::Unit::Semitones},
                                              {"shape", "Shape", 0.0f, 2.0f, 0.0f, pmo::Unit::Choice, shapes},
                                              {"level", "Level", -60.0f, 0.0f, -6.0f, pmo::Unit::Decibels}};
  static constexpr pmo::ModuleInfo info = {"t9_osc", "Osc", inlets, outlets, params};
};
PMO_MODULE(Osc);

struct Filter : Silent {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::ParamInfo params[] = {{"cutoff", "Cutoff", 0.0f, 135.0f, 100.0f, pmo::Unit::Semitones},
                                              {"decay", "Decay", 0.001f, 10.0f, 0.5f, pmo::Unit::Seconds},
                                              {"mix", "Mix", 0.0f, 1.0f, 0.25f, pmo::Unit::Plain}};
  static constexpr pmo::ModuleInfo info = {"t9_filter", "Filter", inlets, outlets, params};
};
PMO_MODULE(Filter);

struct Table : Silent {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::ParamInfo params[] = {{"gain", "Gain", 0.0f, 2.0f, 1.0f, pmo::Unit::Plain}};
  static constexpr pmo::ModuleInfo info = {"t9_table", "Table", inlets, outlets, params};
};
PMO_MODULE(Table);

}

namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using nlohmann::ordered_json;

const fs::path kFixtures = PMO_PATCH_FIXTURES;

std::string read_file(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  REQUIRE_MESSAGE(f, "cannot open " << p.string());
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::vector<fs::path> fixture_files() {
  std::vector<fs::path> v;
  for (const auto& e : fs::directory_iterator(kFixtures / "good"))
    if (e.path().extension() == ".json") v.push_back(e.path());
  std::sort(v.begin(), v.end());
  return v;
}

void must_load(const std::string& text, pmo::Patch& p) {
  const pmo::LoadResult r = pmo::load_patch(text, pmo::Registry::global(), p);
  REQUIRE_MESSAGE(r.ok, r.error);
}

ordered_json reversed(const ordered_json& j) {
  if (j.is_array()) {
    ordered_json a = ordered_json::array();
    for (const auto& x : j) a.push_back(reversed(x));
    return a;
  }
  if (!j.is_object()) return j;
  std::vector<std::pair<std::string, ordered_json>> items;
  for (const auto& [k, v] : j.items()) items.emplace_back(k, reversed(v));
  ordered_json o = ordered_json::object();
  for (auto it = items.rbegin(); it != items.rend(); ++it) o[it->first] = it->second;
  return o;
}

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string full_document() {
  return R"({
  "format": 1,
  "name": "Warm Marimba",
  "author": "A. Author",
  "tags": ["percussion", "modal", "warm"],
  "notes": "Line one\nLine two \"quoted\" \\ slash",
  "settings": {"polyphony": 8, "mono": false, "legato": false, "glide_time": 0.0, "note_priority": "last",
               "rate_class": "normal", "block_size": 16, "seed": 1, "safety_limiter": true},
  "modules": [
    {"id": 1, "type": "t9_osc", "label": "OSC 1", "bypass": true, "density": "cmp",
     "params": {"pitch": 60.0, "shape": 1, "level": -6.0}, "pos": [12.5, -4.0]},
    {"id": 2, "type": "t9_filter", "label": "", "bypass": false, "density": "min",
     "params": {"cutoff": 100.0, "decay": 0.5, "mix": 0.25}, "pos": [200.0, 0.0]}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "in"}, "amount": 0.5}
  ],
  "exposed": [
    {"module": 2, "param": "cutoff", "label": "Brightness", "slot": 5,
     "group": "TIMBRE", "widget": "tick", "curve": "EXP", "visible": false},
    {"module": 1, "param": "shape", "label": "Shape", "slot": 0,
     "group": "OSC", "widget": "dropdown", "curve": "LINEAR", "visible": true}
  ]
})";
}

struct BrokenField {
  const char* name;
  std::string text;
  std::vector<std::string> words;
};

}

TEST_CASE("patch_fields: new metadata, Module and Exposed Control fields round-trip to identical JSON") {
  const std::string text = full_document();
  pmo::Patch first, second;
  must_load(text, first);
  const std::string saved = pmo::save_patch(first);
  CHECK(json::parse(saved) == json::parse(text));
  must_load(saved, second);
  CHECK(pmo::save_patch(second) == saved);
  CHECK(pmo::save_patch(first) == saved);
  CHECK(first.name.has_value());
  CHECK(*first.name == "Warm Marimba");
  CHECK(first.author.has_value());
  CHECK(*first.author == "A. Author");
  CHECK(first.tags.has_value());
  CHECK(*first.tags == std::vector<std::string>{"percussion", "modal", "warm"});
  CHECK(first.notes.has_value());
  CHECK(*first.notes == "Line one\nLine two \"quoted\" \\ slash");
  REQUIRE(first.modules.size() == 2);
  CHECK(first.modules[0].label.has_value());
  CHECK(*first.modules[0].label == "OSC 1");
  CHECK(first.modules[0].bypass.has_value());
  CHECK(*first.modules[0].bypass);
  CHECK(first.modules[0].density == pmo::ModuleDensity::Compact);
  CHECK(first.modules[1].label.has_value());
  CHECK(first.modules[1].label->empty());
  CHECK(first.modules[1].bypass.has_value());
  CHECK_FALSE(*first.modules[1].bypass);
  CHECK(first.modules[1].density == pmo::ModuleDensity::Minimal);
  REQUIRE(first.exposed.size() == 2);
  CHECK(first.exposed[0].group.has_value());
  CHECK(*first.exposed[0].group == "TIMBRE");
  CHECK(first.exposed[0].widget == pmo::ControlWidget::TickSlider);
  CHECK(first.exposed[0].curve == pmo::ControlCurve::Exp);
  CHECK(first.exposed[0].visible.has_value());
  CHECK_FALSE(*first.exposed[0].visible);
  CHECK(first.exposed[1].widget == pmo::ControlWidget::Dropdown);
  CHECK(first.exposed[1].curve == pmo::ControlCurve::Linear);
  CHECK(first.exposed[1].visible.has_value());
  CHECK(*first.exposed[1].visible);
}

TEST_CASE("patch_fields: key order is fixed whatever order the new fields are read in") {
  const std::string text = full_document();
  const ordered_json j = ordered_json::parse(text);
  const std::string other = reversed(j).dump(7);
  REQUIRE(other != text);
  pmo::Patch a, b;
  must_load(text, a);
  must_load(other, b);
  CHECK(pmo::save_patch(a) == pmo::save_patch(b));
  const std::string saved = pmo::save_patch(a);
  const auto pos = [&](std::string_view key) { return saved.find(key); };
  CHECK(pos("\n  \"format\"") < pos("\n  \"name\""));
  CHECK(pos("\n  \"name\"") < pos("\n  \"author\""));
  CHECK(pos("\n  \"author\"") < pos("\n  \"tags\""));
  CHECK(pos("\n  \"tags\"") < pos("\n  \"notes\""));
  CHECK(pos("\n  \"notes\"") < pos("\n  \"settings\""));
  CHECK(pos("\n  \"settings\"") < pos("\n  \"modules\""));
  CHECK(pos("\n  \"modules\"") < pos("\n  \"cables\""));
  CHECK(pos("\n  \"cables\"") < pos("\n  \"exposed\""));
}

TEST_CASE("patch_fields: every density, widget and curve value round-trips") {
  const std::pair<const char*, pmo::ModuleDensity> densities[] = {
      {"exp", pmo::ModuleDensity::Expanded},
      {"cmp", pmo::ModuleDensity::Compact},
      {"min", pmo::ModuleDensity::Minimal},
  };
  for (const auto& [name, expected] : densities) {
    CAPTURE(name);
    json j = json::parse(full_document());
    j["modules"][0]["density"] = name;
    pmo::Patch p;
    must_load(j.dump(), p);
    REQUIRE(p.modules[0].density.has_value());
    CHECK(*p.modules[0].density == expected);
    const std::string saved = pmo::save_patch(p);
    CHECK(json::parse(saved).at("modules").at(0).at("density") == name);
    pmo::Patch q;
    must_load(saved, q);
    CHECK(pmo::save_patch(q) == saved);
  }

  const std::pair<const char*, pmo::ControlWidget> widgets[] = {
      {"knob", pmo::ControlWidget::Knob},
      {"vslider", pmo::ControlWidget::VerticalSlider},
      {"tick", pmo::ControlWidget::TickSlider},
      {"dropdown", pmo::ControlWidget::Dropdown},
      {"switcher", pmo::ControlWidget::Switcher},
  };
  for (const auto& [name, expected] : widgets) {
    CAPTURE(name);
    json j = json::parse(full_document());
    j["exposed"][0]["widget"] = name;
    pmo::Patch p;
    must_load(j.dump(), p);
    REQUIRE(p.exposed[0].widget.has_value());
    CHECK(*p.exposed[0].widget == expected);
    const std::string saved = pmo::save_patch(p);
    CHECK(json::parse(saved).at("exposed").at(0).at("widget") == name);
    pmo::Patch q;
    must_load(saved, q);
    CHECK(pmo::save_patch(q) == saved);
  }

  const std::pair<const char*, pmo::ControlCurve> curves[] = {
      {"LINEAR", pmo::ControlCurve::Linear},
      {"LOG", pmo::ControlCurve::Log},
      {"EXP", pmo::ControlCurve::Exp},
  };
  for (const auto& [name, expected] : curves) {
    CAPTURE(name);
    json j = json::parse(full_document());
    j["exposed"][0]["curve"] = name;
    pmo::Patch p;
    must_load(j.dump(), p);
    REQUIRE(p.exposed[0].curve.has_value());
    CHECK(*p.exposed[0].curve == expected);
    const std::string saved = pmo::save_patch(p);
    CHECK(json::parse(saved).at("exposed").at(0).at("curve") == name);
    pmo::Patch q;
    must_load(saved, q);
    CHECK(pmo::save_patch(q) == saved);
  }
}

TEST_CASE("patch_fields: fields explicitly set to defaults stay in the saved JSON") {
  json j = json::parse(full_document());
  j["name"] = "";
  j["author"] = "";
  j["tags"] = json::array();
  j["notes"] = "";
  j["modules"][0]["label"] = "";
  j["modules"][0]["bypass"] = false;
  j["modules"][0]["density"] = "exp";
  j["exposed"][0]["group"] = "";
  j["exposed"][0]["widget"] = "knob";
  j["exposed"][0]["curve"] = "LINEAR";
  j["exposed"][0]["visible"] = true;
  pmo::Patch p;
  must_load(j.dump(), p);
  const std::string saved = pmo::save_patch(p);
  CHECK(json::parse(saved) == j);
  CHECK(p.name.has_value());
  CHECK(p.name->empty());
  CHECK(p.author.has_value());
  CHECK(p.author->empty());
  CHECK(p.tags.has_value());
  CHECK(p.tags->empty());
  CHECK(p.notes.has_value());
  CHECK(p.notes->empty());
  REQUIRE(p.modules[0].label.has_value());
  CHECK(p.modules[0].label->empty());
  REQUIRE(p.modules[0].bypass.has_value());
  CHECK_FALSE(*p.modules[0].bypass);
  CHECK(p.modules[0].density == pmo::ModuleDensity::Expanded);
  CHECK(*p.exposed[0].group == "");
  CHECK(*p.exposed[0].widget == pmo::ControlWidget::Knob);
  CHECK(*p.exposed[0].curve == pmo::ControlCurve::Linear);
  REQUIRE(p.exposed[0].visible.has_value());
  CHECK(*p.exposed[0].visible);
  pmo::Patch q;
  must_load(saved, q);
  CHECK(pmo::save_patch(q) == saved);
}

TEST_CASE("patch_fields: old fixtures reopen with every new field absent and save canonically") {
  const auto files = fixture_files();
  REQUIRE(files.size() == 10);
  for (const auto& f : files) {
    CAPTURE(f.filename().string());
    const std::string text = read_file(f);
    pmo::Patch p;
    must_load(text, p);
    CHECK_FALSE(p.name.has_value());
    CHECK_FALSE(p.author.has_value());
    CHECK_FALSE(p.tags.has_value());
    CHECK_FALSE(p.notes.has_value());
    for (const pmo::PatchModule& m : p.modules) {
      CHECK_FALSE(m.label.has_value());
      CHECK_FALSE(m.bypass.has_value());
      CHECK_FALSE(m.density.has_value());
    }
    for (const pmo::ExposedControl& e : p.exposed) {
      CHECK_FALSE(e.group.has_value());
      CHECK_FALSE(e.widget.has_value());
      CHECK_FALSE(e.curve.has_value());
      CHECK_FALSE(e.visible.has_value());
    }
    const std::string saved = pmo::save_patch(p);
    const json j = json::parse(saved);
    CHECK(j == json::parse(text));
    CHECK(j.find("name") == j.end());
    CHECK(j.find("author") == j.end());
    CHECK(j.find("tags") == j.end());
    CHECK(j.find("notes") == j.end());
    for (const json& m : j.at("modules")) {
      CHECK(m.find("label") == m.end());
      CHECK(m.find("bypass") == m.end());
      CHECK(m.find("density") == m.end());
    }
    for (const json& e : j.at("exposed")) {
      CHECK(e.find("group") == e.end());
      CHECK(e.find("widget") == e.end());
      CHECK(e.find("curve") == e.end());
      CHECK(e.find("visible") == e.end());
    }
    pmo::Patch q;
    must_load(saved, q);
    CHECK(pmo::save_patch(q) == saved);
  }
}

TEST_CASE("patch_fields: old fixtures compile to the same schedule after save and reload") {
  for (const char* name : {"01_single_module.json", "02_chain.json", "03_parameter_cables.json",
                           "04_exposed.json", "07_settings_low.json", "09_feedback_and_fan.json"}) {
    CAPTURE(name);
    pmo::Patch p;
    must_load(read_file(kFixtures / "good" / name), p);
    pmo::CompileResult before = pmo::compile(p, pmo::Registry::global(), 48000.0);
    REQUIRE_MESSAGE(before.schedule != nullptr, before.error);
    pmo::Patch q;
    must_load(pmo::save_patch(p), q);
    pmo::CompileResult after = pmo::compile(q, pmo::Registry::global(), 48000.0);
    REQUIRE_MESSAGE(after.schedule != nullptr, after.error);
    CHECK(pmo::dump(*before.schedule) == pmo::dump(*after.schedule));
  }
}

TEST_CASE("patch_fields: unknown fields survive alongside the new fields at every level") {
  json j = json::parse(full_document());
  j["x_top"] = json::parse(R"({"nested": [1, {"deep": "kept"}], "none": null})");
  j["x_version"] = "9.9";
  j["settings"]["x_tuning"] = {{"a4", 442}};
  j["modules"][0]["x_note"] = "hello";
  j["modules"][0]["params"]["zz"] = 7;
  j["modules"][1]["x_collapsed"] = true;
  j["cables"][0]["x_colour"] = "red";
  j["cables"][0]["from"]["x_from"] = 1.5;
  j["cables"][0]["to"]["x_to"] = "t";
  j["exposed"][0]["x_extra"] = json::parse(R"({"keep": [0, 1]})");
  pmo::Patch p, q;
  must_load(j.dump(), p);
  const std::string saved = pmo::save_patch(p);
  must_load(saved, q);
  CHECK(pmo::save_patch(q) == saved);
  const json out = json::parse(saved);
  CHECK(out.at("x_top") == j.at("x_top"));
  CHECK(out.at("x_version") == "9.9");
  CHECK(out.at("settings").at("x_tuning").at("a4") == 442);
  CHECK(out.at("modules").at(0).at("x_note") == "hello");
  CHECK(out.at("modules").at(0).at("params").at("zz") == 7);
  CHECK(out.at("modules").at(1).at("x_collapsed") == true);
  CHECK(out.at("cables").at(0).at("x_colour") == "red");
  CHECK(out.at("cables").at(0).at("from").at("x_from") == 1.5);
  CHECK(out.at("cables").at(0).at("to").at("x_to") == "t");
  CHECK(out.at("exposed").at(0).at("x_extra") == j.at("exposed").at(0).at("x_extra"));
  CHECK(out.at("name") == "Warm Marimba");
  CHECK(out.at("modules").at(0).at("density") == "cmp");
  CHECK(out.at("exposed").at(0).at("curve") == "EXP");
  CHECK(out.at("exposed").at(0).at("visible") == false);
}

TEST_CASE("patch_fields: unknown density, widget and curve values use defaults, keep raw text and round-trip") {
  json j = json::parse(full_document());
  j["modules"][0]["density"] = "ultra";
  j["modules"][1]["density"] = "legacy density";
  j["exposed"][0]["widget"] = "touchpad";
  j["exposed"][1]["widget"] = "dial";
  j["exposed"][0]["curve"] = "SCURVE";
  j["exposed"][1]["curve"] = "linear";
  pmo::Patch p;
  must_load(j.dump(), p);
  CHECK_FALSE(p.modules[0].density.has_value());
  REQUIRE(p.modules[0].density_raw.has_value());
  CHECK(*p.modules[0].density_raw == "ultra");
  CHECK_FALSE(p.modules[1].density.has_value());
  REQUIRE(p.modules[1].density_raw.has_value());
  CHECK(*p.modules[1].density_raw == "legacy density");
  CHECK_FALSE(p.exposed[0].widget.has_value());
  REQUIRE(p.exposed[0].widget_raw.has_value());
  CHECK(*p.exposed[0].widget_raw == "touchpad");
  CHECK_FALSE(p.exposed[1].widget.has_value());
  REQUIRE(p.exposed[1].widget_raw.has_value());
  CHECK(*p.exposed[1].widget_raw == "dial");
  CHECK_FALSE(p.exposed[0].curve.has_value());
  REQUIRE(p.exposed[0].curve_raw.has_value());
  CHECK(*p.exposed[0].curve_raw == "SCURVE");
  CHECK_FALSE(p.exposed[1].curve.has_value());
  REQUIRE(p.exposed[1].curve_raw.has_value());
  CHECK(*p.exposed[1].curve_raw == "linear");
  const std::string saved = pmo::save_patch(p);
  CHECK(json::parse(saved) == j);
  pmo::Patch q;
  must_load(saved, q);
  CHECK(pmo::save_patch(q) == saved);
  CHECK_FALSE(q.modules[0].density.has_value());
  CHECK(*q.modules[0].density_raw == "ultra");
  CHECK_FALSE(q.exposed[0].widget.has_value());
  CHECK(*q.exposed[0].widget_raw == "touchpad");
  CHECK_FALSE(q.exposed[0].curve.has_value());
  CHECK(*q.exposed[0].curve_raw == "SCURVE");
}

TEST_CASE("patch_fields: editing an unknown enum field saves the canonical value and leaves other raw values") {
  json j = json::parse(full_document());
  j["modules"][0]["density"] = "ultra";
  j["exposed"][0]["widget"] = "touchpad";
  j["exposed"][0]["curve"] = "SCURVE";
  j["exposed"][1]["widget"] = "dial";
  j["exposed"][1]["curve"] = "other";
  pmo::Patch p;
  must_load(j.dump(), p);
  p.modules[0].density = pmo::ModuleDensity::Compact;
  p.exposed[0].widget = pmo::ControlWidget::Switcher;
  p.exposed[0].curve = pmo::ControlCurve::Log;
  const std::string saved = pmo::save_patch(p);
  const json out = json::parse(saved);
  CHECK(out.at("modules").at(0).at("density") == "cmp");
  CHECK(out.at("exposed").at(0).at("widget") == "switcher");
  CHECK(out.at("exposed").at(0).at("curve") == "LOG");
  CHECK(out.at("exposed").at(1).at("widget") == "dial");
  CHECK(out.at("exposed").at(1).at("curve") == "other");
  CHECK(out.at("modules").at(0).find("density_raw") == out.at("modules").at(0).end());
  CHECK(out.at("exposed").at(0).find("widget_raw") == out.at("exposed").at(0).end());
  CHECK(out.at("exposed").at(0).find("curve_raw") == out.at("exposed").at(0).end());
  pmo::Patch q;
  must_load(saved, q);
  CHECK(q.modules[0].density == pmo::ModuleDensity::Compact);
  CHECK_FALSE(q.modules[0].density_raw.has_value());
  CHECK(q.exposed[0].widget == pmo::ControlWidget::Switcher);
  CHECK_FALSE(q.exposed[0].widget_raw.has_value());
  CHECK(q.exposed[0].curve == pmo::ControlCurve::Log);
  CHECK_FALSE(q.exposed[0].curve_raw.has_value());
  CHECK_FALSE(q.exposed[1].widget.has_value());
  CHECK(*q.exposed[1].widget_raw == "dial");
  CHECK_FALSE(q.exposed[1].curve.has_value());
  CHECK(*q.exposed[1].curve_raw == "other");
  CHECK(pmo::save_patch(q) == saved);
}

TEST_CASE("patch_fields: metadata with another JSON type loads and is kept as unknown data") {
  json j = json::parse(full_document());
  j["name"] = "Kept";
  j["author"] = 123;
  j["tags"] = true;
  j["notes"] = json::parse(R"({"text": "kept"})");
  pmo::Patch p;
  must_load(j.dump(), p);
  REQUIRE(p.name.has_value());
  CHECK(*p.name == "Kept");
  CHECK_FALSE(p.author.has_value());
  CHECK_FALSE(p.tags.has_value());
  CHECK_FALSE(p.notes.has_value());
  REQUIRE(p.unknown.is_object());
  REQUIRE(p.unknown.contains("author"));
  CHECK(p.unknown.at("author") == 123);
  REQUIRE(p.unknown.contains("tags"));
  CHECK(p.unknown.at("tags") == true);
  REQUIRE(p.unknown.contains("notes"));
  CHECK(p.unknown.at("notes") == json::parse(R"({"text": "kept"})"));
  CHECK_FALSE(p.unknown.contains("name"));
  const std::string saved = pmo::save_patch(p);
  CHECK(json::parse(saved) == j);
  pmo::Patch q;
  must_load(saved, q);
  CHECK(pmo::save_patch(q) == saved);
  CHECK(*q.name == "Kept");
  CHECK_FALSE(q.author.has_value());
  CHECK(q.unknown.at("author") == 123);

  json mixed = json::parse(full_document());
  mixed["tags"] = json::array({"ok", 3, nullptr});
  pmo::Patch r;
  must_load(mixed.dump(), r);
  CHECK_FALSE(r.tags.has_value());
  REQUIRE(r.unknown.contains("tags"));
  CHECK(r.unknown.at("tags") == json::array({"ok", 3, nullptr}));
  const std::string mixed_saved = pmo::save_patch(r);
  CHECK(json::parse(mixed_saved) == mixed);
  pmo::Patch s;
  must_load(mixed_saved, s);
  CHECK(pmo::save_patch(s) == mixed_saved);

  json all_bad = json::parse(full_document());
  all_bad["name"] = 7;
  all_bad["author"] = true;
  all_bad["tags"] = "not an array";
  all_bad["notes"] = nullptr;
  pmo::Patch t;
  must_load(all_bad.dump(), t);
  CHECK_FALSE(t.name.has_value());
  CHECK_FALSE(t.author.has_value());
  CHECK_FALSE(t.tags.has_value());
  CHECK_FALSE(t.notes.has_value());
  const std::string all_bad_saved = pmo::save_patch(t);
  CHECK(json::parse(all_bad_saved) == all_bad);
  pmo::Patch u;
  must_load(all_bad_saved, u);
  CHECK(pmo::save_patch(u) == all_bad_saved);
}

TEST_CASE("patch_fields: broken new field values fail with a specific message and change nothing") {
  std::vector<BrokenField> cases;
  const auto add = [&](const char* name, json j, std::vector<std::string> words) {
    cases.push_back({name, j.dump(), std::move(words)});
  };
  {
    json j = json::parse(full_document());
    j["modules"][0]["label"] = json::array();
    add("module_label_array", j, {"label"});
  }
  {
    json j = json::parse(full_document());
    j["modules"][0]["bypass"] = "yes";
    add("module_bypass_string", j, {"bypass"});
  }
  {
    json j = json::parse(full_document());
    j["modules"][0]["bypass"] = 1;
    add("module_bypass_number", j, {"bypass"});
  }
  {
    json j = json::parse(full_document());
    j["modules"][0]["density"] = 1;
    add("module_density_number", j, {"density"});
  }
  {
    json j = json::parse(full_document());
    j["exposed"][0]["group"] = 4;
    add("exposed_group_number", j, {"group"});
  }
  {
    json j = json::parse(full_document());
    j["exposed"][0]["widget"] = 2;
    add("exposed_widget_number", j, {"widget"});
  }
  {
    json j = json::parse(full_document());
    j["exposed"][0]["curve"] = 1;
    add("exposed_curve_number", j, {"curve"});
  }
  {
    json j = json::parse(full_document());
    j["exposed"][0]["visible"] = "yes";
    add("exposed_visible_string", j, {"visible"});
  }
  {
    json j = json::parse(full_document());
    j["exposed"][0]["visible"] = 1;
    add("exposed_visible_number", j, {"visible"});
  }

  pmo::Patch p;
  must_load(full_document(), p);
  const std::string before = pmo::save_patch(p);
  for (const BrokenField& b : cases) {
    CAPTURE(b.name);
    pmo::LoadResult r;
    REQUIRE_NOTHROW(r = pmo::load_patch(b.text, pmo::Registry::global(), p));
    CHECK_FALSE(r.ok);
    CAPTURE(r.error);
    CHECK_FALSE(r.error.empty());
    const std::string message = lower(r.error);
    for (const std::string& word : b.words) {
      const std::string needle = lower(word);
      CHECK_MESSAGE(message.find(needle) != std::string::npos, "missing word " << word << " in " << r.error);
    }
    CHECK(pmo::save_patch(p) == before);
  }
}

TEST_CASE("patch_fields: load_patch refuses forbidden Bypass without changing the Patch") {
  pmo::ensure_builtin_modules();
  pmo::Patch p;
  must_load(full_document(), p);
  const std::string before = pmo::save_patch(p);
  for (const char* type : {"audio_in", "audio_out", "note_in", "voice_mix"}) {
    CAPTURE(type);
    const std::string bad =
        std::string(R"({"format":1,"modules":[{"id":1,"type":")") + type + R"(","bypass":true}]})";
    pmo::LoadResult r;
    REQUIRE_NOTHROW(r = pmo::load_patch(bad, pmo::Registry::global(), p));
    CHECK_FALSE(r.ok);
    CAPTURE(r.error);
    CHECK(r.error.find("cannot be bypassed") != std::string::npos);
    CHECK(pmo::save_patch(p) == before);
    pmo::Patch allowed;
    const std::string good =
        std::string(R"({"format":1,"modules":[{"id":1,"type":")") + type + R"(","bypass":false}]})";
    const pmo::LoadResult ok = pmo::load_patch(good, pmo::Registry::global(), allowed);
    CHECK_MESSAGE(ok.ok, ok.error);
  }
}
