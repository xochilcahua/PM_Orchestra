// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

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

namespace t9_patch {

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

std::string read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  REQUIRE_MESSAGE(f, "cannot open " << p.string());
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::vector<fs::path> json_files(const char* dir) {
  std::vector<fs::path> v;
  for (const auto& e : fs::directory_iterator(kFixtures / dir))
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

struct Broken {
  const char* file;
  std::vector<std::vector<std::string>> words;
};
const std::vector<Broken> kBroken = {
    {"not_json", {{"json"}}},
    {"format_missing", {{"format"}}},
    {"format_unknown", {{"format"}, {"2"}}},
    {"module_type_unknown", {{"no_such_module"}}},
    {"module_id_duplicate", {{"duplicate", "twice", "already", "unique"}, {"7"}}},
    {"cable_to_unknown_module", {{"cable"}, {"99"}}},
    {"cable_to_unknown_inlet", {{"cable"}, {"nope_in"}}},
    {"cable_to_unknown_parameter", {{"cable"}, {"nope_param"}}},
    {"cable_from_unknown_module", {{"cable"}, {"98"}}},
    {"cable_from_inlet", {{"cable"}, {"inlet"}}},
    {"cable_into_choice", {{"cable"}, {"choice"}, {"shape"}}},
    {"parameter_wrong_kind_string", {{"cutoff"}}},
    {"parameter_wrong_kind_bool", {{"mix"}}},
    {"choice_above_range", {{"shape"}, {"3"}}},
    {"choice_below_range", {{"shape"}, {"-1"}}},
    {"slot_above_range", {{"slot"}, {"64"}}},
    {"slot_below_range", {{"slot"}, {"-1"}}},
    {"slot_shared", {{"slot"}, {"5"}}},
    {"non_finite_parameter", {{"finite", "overflow", "range"}}},
    {"non_finite_cable_amount", {{"finite", "overflow", "range"}}},
    {"polyphony_0", {{"polyphony"}, {"0"}}},
    {"polyphony_129", {{"polyphony"}, {"129"}}},
    {"block_size_0", {{"block"}, {"0"}}},
    {"block_size_12", {{"block"}, {"12"}}},
    {"block_size_128", {{"block"}, {"128"}}},
};

}

TEST_CASE("patch_json: ten documents load, save and reload to byte-identical text") {
  const auto files = json_files("good");
  REQUIRE(files.size() == 10);
  for (const auto& f : files) {
    CAPTURE(f.filename().string());
    const std::string text = read(f);
    pmo::Patch first, second;
    must_load(text, first);
    const std::string saved = pmo::save_patch(first);
    must_load(saved, second);
    CHECK(pmo::save_patch(second) == saved);
    CHECK(json::parse(saved) == json::parse(text));
  }
}

TEST_CASE("patch_json: unknown fields at every level survive the round trip") {
  pmo::Patch p, q;
  must_load(read(kFixtures / "good" / "06_unknown_fields.json"), p);
  must_load(pmo::save_patch(p), q);
  const json j = json::parse(pmo::save_patch(q));
  CHECK(j.at("x_top") == json::parse(R"({"nested": [1, {"deep": "kept"}], "none": null})"));
  CHECK(j.at("x_version") == "9.9");
  CHECK(j.at("settings").at("x_tuning").at("a4") == 442);
  CHECK(j.at("modules").at(0).at("x_note") == "hello");
  CHECK(j.at("modules").at(1).at("x_collapsed") == true);
  CHECK(j.at("cables").at(0).at("x_colour") == "red");
  CHECK(j.at("cables").at(0).at("from").at("x_from") == 1.5);
  CHECK(j.at("cables").at(0).at("to").at("x_to") == "t");
  CHECK(j.at("exposed").at(0).at("x_curve") == json::parse("[0, 1]"));
}

TEST_CASE("patch_json: keys are saved in a fixed order, whatever order they were read in") {
  for (const char* name : {"02_chain.json", "03_parameter_cables.json", "10_ids_and_numbers.json"}) {
    CAPTURE(name);
    const std::string text = read(kFixtures / "good" / name);
    const std::string other = reversed(ordered_json::parse(text)).dump(7);
    REQUIRE(other != text);
    pmo::Patch a, b;
    must_load(text, a);
    must_load(other, b);
    CHECK(pmo::save_patch(a) == pmo::save_patch(b));
  }
}

TEST_CASE("patch_json: the data model holds what the document says") {
  pmo::Patch p;
  must_load(read(kFixtures / "good" / "07_settings_low.json"), p);
  CHECK(p.settings.polyphony == 1);
  CHECK(p.settings.mono);
  CHECK(p.settings.legato);
  CHECK(p.settings.glide_time == 0.35);
  CHECK(p.settings.block_size == 1);
  CHECK_FALSE(p.settings.safety_limiter);

  must_load(read(kFixtures / "good" / "10_ids_and_numbers.json"), p);
  CHECK(p.settings.polyphony == 37);
  CHECK(p.settings.seed == 123456789u);
  CHECK(p.settings.safety_limiter);
  REQUIRE(p.modules.size() == 3);
  CHECK(p.modules[0].id == 1000u);
  CHECK(p.modules[1].id == 3u);
  CHECK(p.modules[1].type == "t9_osc");
  REQUIRE(p.cables.size() == 2);
  CHECK(p.cables[1].amount == -123.456);
  REQUIRE(p.exposed.size() == 1);
  CHECK(p.exposed[0].module == 42u);
  CHECK(p.exposed[0].param == "gain");
  CHECK(p.exposed[0].label == "Gain");
  CHECK(p.exposed[0].slot == 12);
}

TEST_CASE("patch_json: a Cable without an amount has Cable Amount 1") {
  json j = json::parse(read(kFixtures / "good" / "09_feedback_and_fan.json"));
  REQUIRE(j["cables"][0]["amount"] == 0.9);
  j["cables"][0].erase("amount");
  pmo::Patch p;
  must_load(j.dump(), p);
  REQUIRE(p.cables.size() == 7);
  CHECK(p.cables[0].amount == 1.0);
}

TEST_CASE("patch_json: the Patch the broken fixtures are built from is itself valid") {
  json j = json::parse(read(kFixtures / "broken" / "polyphony_0.json"));
  j["settings"]["polyphony"] = 8;
  pmo::Patch p;
  must_load(j.dump(), p);
}

TEST_CASE("patch_json: broken documents fail with a specific message and change nothing") {
  REQUIRE(kBroken.size() == json_files("broken").size());
  REQUIRE(kBroken.size() >= 12);
  pmo::Patch p;
  must_load(read(kFixtures / "good" / "06_unknown_fields.json"), p);
  const std::string before = pmo::save_patch(p);
  for (const Broken& b : kBroken) {
    CAPTURE(b.file);
    const std::string text = read(kFixtures / "broken" / (std::string(b.file) + ".json"));
    pmo::LoadResult r;
    REQUIRE_NOTHROW(r = pmo::load_patch(text, pmo::Registry::global(), p));
    CHECK_FALSE(r.ok);
    CAPTURE(r.error);
    for (const auto& group : b.words) {
      const std::string message = lower(r.error);
      CHECK(std::any_of(group.begin(), group.end(),
                        [&](const std::string& w) { return message.find(w) != std::string::npos; }));
    }
    CHECK(pmo::save_patch(p) == before);
  }
}
