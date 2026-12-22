// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/modetable.h>

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

using pmo::Json;
using pmo::modetable::Mode;
using pmo::modetable::Table;

std::shared_ptr<const Table> parse(const Json& j) { return pmo::modetable::parse(j); }

Json formula(const char* name, int count = 8) {
  return Json{{"format", 1}, {"name", name}, {"formula", {{"name", name}, {"count", count}}}};
}

void check_ratios(const std::shared_ptr<const Table>& table, const std::vector<double>& expected) {
  REQUIRE(table != nullptr);
  REQUIRE(table->modes.size() >= expected.size());
  for (size_t i = 0; i < expected.size(); ++i) {
    CAPTURE(i);
    CHECK(std::abs(table->modes[i].ratio - expected[i]) <= 0.0001);
    CHECK(table->modes[i].gain == 1.0);
    CHECK(table->modes[i].t60 == 1.0);
    CHECK_FALSE(table->modes[i].fixed);
  }
  for (size_t i = 1; i < table->modes.size(); ++i)
    CHECK(table->modes[i].ratio >= table->modes[i - 1].ratio);
}

void check_shipped_ratios(const std::shared_ptr<const Table>& table, const std::vector<double>& expected) {
  REQUIRE(table != nullptr);
  REQUIRE(table->modes.size() >= expected.size());
  for (size_t i = 0; i < expected.size(); ++i) {
    CAPTURE(i);
    CHECK(std::abs(table->modes[i].ratio - expected[i]) <= 0.0001);
    CHECK_FALSE(table->modes[i].fixed);
  }
}

void check_same_modes(const Table& a, const Table& b) {
  REQUIRE(a.modes.size() == b.modes.size());
  CHECK(a.shape == b.shape);
  for (size_t i = 0; i < a.modes.size(); ++i) {
    CAPTURE(i);
    CHECK(a.modes[i].ratio == b.modes[i].ratio);
    CHECK(a.modes[i].hz == b.modes[i].hz);
    CHECK(a.modes[i].gain == b.modes[i].gain);
    CHECK(a.modes[i].t60 == b.modes[i].t60);
    CHECK(a.modes[i].k == b.modes[i].k);
    CHECK(a.modes[i].fixed == b.modes[i].fixed);
  }
}

Json read_shipped(const std::string& name) {
  std::ifstream in(std::string(PMO_MODETABLE_DIR) + "/" + name + ".json");
  REQUIRE(in.good());
  return Json::parse(in);
}

void reject_leaving_old_table(const Json& bad) {
  auto old = parse(Json{{"modes", {{{"ratio", 1.0}, {"gain", 0.5}, {"t60", 2.0}}}}});
  const Table* before = old.get();
  std::string message;
  try {
    auto replacement = parse(bad);
    if (replacement) old = std::move(replacement);
  } catch (const std::exception& e) {
    message = e.what();
  }
  CHECK_FALSE(message.empty());
  CHECK(old.get() == before);
  REQUIRE(old->modes.size() == 1);
  CHECK(old->modes[0].gain == 0.5);
}

}

TEST_CASE("modetable: series formulas match the worked ratios and k and shape rules") {
  auto harmonic = formula("series", 20);
  harmonic["formula"]["step"] = 1.0;
  harmonic["formula"]["power"] = 1.0;
  harmonic["formula"]["B"] = 0.0;
  auto t = parse(harmonic);
  check_ratios(t, {1, 2, 3, 4, 5});
  CHECK(t->shape == "sin");
  for (size_t i = 0; i < t->modes.size(); ++i) CHECK(t->modes[i].k == double(i + 1));

  harmonic["formula"]["step"] = 2.0;
  check_ratios(parse(harmonic), {1, 3, 5, 7, 9});
  harmonic["formula"]["step"] = 1.0;
  harmonic["formula"]["power"] = 2.0;
  check_ratios(parse(harmonic), {1, 4, 9, 16, 25});
  harmonic["formula"]["power"] = 1.0;
  harmonic["formula"]["B"] = 0.0004;
  t = parse(harmonic);
  check_ratios(t, {1, 2.0012, 3.0048});
  CHECK(std::abs(t->modes[9].ratio - 10.1960) <= 0.0001);
  CHECK(std::abs(t->modes[19].ratio - 21.5364) <= 0.0001);
}

TEST_CASE("modetable: bar formulas match the worked ratios and position orders") {
  auto j = formula("bar", 6);
  j["formula"]["ends"] = "free";
  auto t = parse(j);
  check_ratios(t, {1, 2.7565, 5.4039, 8.9330, 13.3443, 18.6379});
  CHECK(t->shape == "cos");
  for (size_t i = 0; i < t->modes.size(); ++i) CHECK(t->modes[i].k == double(i + 2));
  j["formula"]["count"] = 5;
  j["formula"]["ends"] = "clamped";
  t = parse(j);
  check_ratios(t, {1, 6.2669, 17.5475, 34.3861, 56.8426});
  CHECK(t->shape == "sin");
  for (size_t i = 0; i < t->modes.size(); ++i) CHECK(t->modes[i].k == double(i) + 0.5);
}

TEST_CASE("modetable: membrane ships 64 sorted precomputed zeros with the documented orders") {
  auto t = parse(formula("membrane", 64));
  REQUIRE(t->modes.size() == 64);
  check_ratios(t, {1, 1.5933, 2.1355, 2.2954, 2.6531, 2.9173, 3.1555, 3.5001, 3.5985, 3.6475});
  const double k[] = {1, 2, 4, 3, 6, 4, 8, 6, 5, 10};
  CHECK(t->shape == "sin");
  for (size_t i = 0; i < 10; ++i) CHECK(t->modes[i].k == k[i]);
}

TEST_CASE("modetable: rectangular skin and plate formulas match the worked ratios") {
  auto j = formula("rect", 6);
  j["formula"]["aspect"] = 1.28;
  j["formula"]["power"] = 0.5;
  auto t = parse(j);
  check_ratios(t, {1, 1.4619, 1.6920, 2, 2.0080, 2.4280});
  CHECK(t->shape == "sin");
  const double k[] = {1, 2, 2, 3, 3, 4};
  for (size_t i = 0; i < 6; ++i) CHECK(t->modes[i].k == k[i]);
  j["formula"]["power"] = 1.0;
  check_ratios(parse(j), {1, 2.1371, 2.8629, 4, 4.0321, 5.8951});
  j["formula"]["aspect"] = 1.5;
  t = parse(j);
  REQUIRE(t->modes.size() > 1);
  CHECK(std::abs(t->modes[2].ratio - 3.0769) <= 0.0001);
}

TEST_CASE("modetable: Chladni formulas match the worked ratios and k and shape rules") {
  auto j = formula("chladni", 10);
  j["formula"]["power"] = 2.0;
  j["formula"]["b"] = 2.0;
  auto t = parse(j);
  check_ratios(t, {1, 2.25, 4, 4, 6.25, 6.25, 9, 9, 9, 12.25});
  const double k[] = {0, 0, 0, 1, 0, 1, 0, 1, 2, 0};
  CHECK(t->shape == "cos");
  for (size_t i = 0; i < 10; ++i) CHECK(t->modes[i].k == k[i]);
  j["formula"]["count"] = 7;
  j["formula"]["power"] = 1.6;
  check_ratios(parse(j), {1, 1.9131, 3.0314, 3.0314, 4.3322, 4.3322, 5.7995});
}

TEST_CASE("modetable: position weights are sin cos and none") {
  for (double x : {0.0, 0.1, 0.25, 0.5, 0.75, 1.0}) {
    for (double k : {0.5, 1.0, 2.0, 7.0}) {
      CAPTURE(x);
      CAPTURE(k);
      CHECK(std::abs(pmo::modetable::position_weight("sin", k, x) -
                     std::sin(3.14159265358979323846 * k * x)) <= 1.0e-12);
      CHECK(std::abs(pmo::modetable::position_weight("cos", k, x) -
                     std::cos(3.14159265358979323846 * k * x)) <= 1.0e-12);
      CHECK(pmo::modetable::position_weight("none", k, x) == 1.0);
    }
  }
}

TEST_CASE("modetable: save and load preserve every Mode value and unknown fields") {
  Json j{{"format", 1},
         {"name", "future"},
         {"shape", "none"},
         {"future_top", {{"x", 42}}},
         {"modes", {{{"ratio", 1.25},
                      {"gain", -0.375},
                      {"t60", 0.25},
                      {"k", 7},
                      {"future_mode", "kept"}},
                     {{"hz", 2443.0}, {"gain", 0.2}, {"t60", 0.157}, {"k", 4}}}}};
  auto a = parse(j);
  const Json saved = pmo::modetable::save(*a);
  CHECK(saved["future_top"] == j["future_top"]);
  CHECK(saved["modes"][0]["future_mode"] == "kept");
  auto b = parse(saved);
  check_same_modes(*a, *b);
  CHECK(pmo::modetable::save(*b) == saved);
}

TEST_CASE("modetable: formula to list is one-way and identical Mode by Mode") {
  auto j = formula("series", 16);
  j["formula"]["step"] = 1.0;
  j["formula"]["power"] = 1.0;
  j["formula"]["B"] = 0.0004;
  j["formula"]["future_formula"] = 9;
  j["future_top"] = "kept";
  auto a = parse(j);
  auto b = pmo::modetable::to_list(*a);
  check_same_modes(*a, *b);
  const Json saved = pmo::modetable::save(*b);
  CHECK(saved.contains("modes"));
  CHECK_FALSE(saved.contains("formula"));
  CHECK(saved["future_top"] == "kept");
  check_same_modes(*a, *parse(saved));
}

TEST_CASE("modetable: malformed tables are rejected with a message and leave the old table") {
  reject_leaving_old_table(Json::object());
  reject_leaving_old_table(Json{{"modes", Json::array()}});
  Json too_many{{"modes", Json::array()}};
  for (int i = 0; i < 65; ++i) too_many["modes"].push_back({{"ratio", 1.0}});
  reject_leaving_old_table(too_many);
  reject_leaving_old_table(Json{{"modes", {{{"ratio", 0.0}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"ratio", 0.009}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"ratio", 1000.1}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"ratio", std::numeric_limits<double>::quiet_NaN()}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"ratio", 1.0}, {"hz", 440.0}, {"t60", 1.0}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"hz", 9.9}, {"t60", 1.0}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"hz", 20000.1}, {"t60", 1.0}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"hz", 440.0}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"hz", 440.0}, {"t60", 0.0}}}}});
  reject_leaving_old_table(Json{{"modes", {{{"ratio", 1.0}, {"t60", -1.0}}}}});
}

TEST_CASE("modetable: every shipped table loads and validates with its documented frequencies") {
  const std::vector<std::string> names = {"marimba", "vibraphone", "agogo", "glass",
      "singing_bowl", "bell_simple", "vowel_a", "vowel_e", "vowel_i", "vowel_o", "vowel_u",
      "violin_body", "tambourine", "sleigh_bells"};
  for (const std::string& name : names) {
    CAPTURE(name);
    auto t = parse(read_shipped(name));
    REQUIRE(t != nullptr);
    REQUIRE(!t->modes.empty());
    CHECK(t->modes.size() <= 64);
  }
  check_shipped_ratios(parse(read_shipped("marimba")), {1, 3.99, 10.65});
  auto marimba = parse(read_shipped("marimba"));
  REQUIRE(marimba->modes.size() == 4);
  CHECK(marimba->modes[3].fixed);
  CHECK(marimba->modes[3].hz == 2443.0);
  check_shipped_ratios(parse(read_shipped("vibraphone")), {1, 2.01, 3.9, 14.37});
  auto agogo = parse(read_shipped("agogo"));
  check_shipped_ratios(agogo, {1, 4.08, 6.669});
  REQUIRE(agogo->modes.size() == 4);
  CHECK(agogo->modes[3].hz == 3725.0);
  check_shipped_ratios(parse(read_shipped("glass")), {1, 2.32, 4.25, 6.63, 9.38});
  check_shipped_ratios(parse(read_shipped("singing_bowl")),
               {0.9961, 1.0039, 2.9792, 2.9933, 5.7045, 5.7045, 8.9982, 9.0155, 12.8074,
                12.8330, 17.2808, 21.9760});
  check_shipped_ratios(parse(read_shipped("bell_simple")), {0.5, 1, 1.2, 1.5, 2});

  const std::array<double, 5> vowel_hz = {600, 1040, 2250, 2450, 2750};
  const std::array<double, 5> vowel_gain = {1, 0.4467, 0.3548, 0.3548, 0.1};
  auto vowel = parse(read_shipped("vowel_a"));
  REQUIRE(vowel->modes.size() == 5);
  for (size_t i = 0; i < 5; ++i) {
    CHECK(vowel->modes[i].fixed);
    CHECK(vowel->modes[i].hz == vowel_hz[i]);
    CHECK(std::abs(vowel->modes[i].gain - vowel_gain[i]) <= 0.0001);
  }
  CHECK(std::abs(vowel->modes[0].t60 - 2.2 / 60.0) <= 0.0001);
  CHECK(std::abs(vowel->modes[1].t60 - 2.2 / 70.0) <= 0.0001);
  for (const char* name : {"vowel_e", "vowel_i", "vowel_o", "vowel_u"}) {
    auto t = parse(read_shipped(name));
    REQUIRE(t->modes.size() == 5);
    for (const Mode& m : t->modes) CHECK(m.fixed);
  }

  auto violin = parse(read_shipped("violin_body"));
  const double violin_hz[] = {525.7, 1080.7, 2270.5, 2327.3, 3518.2};
  const double violin_t60[] = {0.0405, 0.0075, 0.0063, 0.0023, 0.0022};
  REQUIRE(violin->modes.size() == 5);
  for (size_t i = 0; i < 5; ++i) {
    CHECK(violin->modes[i].hz == violin_hz[i]);
    CHECK(std::abs(violin->modes[i].t60 - violin_t60[i]) <= 0.00001);
  }
  auto tambourine = parse(read_shipped("tambourine"));
  const double tamb_hz[] = {2300, 5600, 8100};
  const double tamb_gain[] = {0.1, 0.8, 1};
  const double tamb_t60[] = {0.0038, 0.0156, 0.0156};
  REQUIRE(tambourine->modes.size() == 3);
  for (size_t i = 0; i < 3; ++i) {
    CHECK(tambourine->modes[i].hz == tamb_hz[i]);
    CHECK(tambourine->modes[i].gain == tamb_gain[i]);
    CHECK(std::abs(tambourine->modes[i].t60 - tamb_t60[i]) <= 0.00001);
  }
  auto sleigh = parse(read_shipped("sleigh_bells"));
  const double sleigh_hz[] = {2500, 5300, 6500, 8300, 9800};
  const double sleigh_gain[] = {1, 1, 1, 0.5, 0.3};
  REQUIRE(sleigh->modes.size() == 5);
  for (size_t i = 0; i < 5; ++i) {
    CHECK(sleigh->modes[i].hz == sleigh_hz[i]);
    CHECK(sleigh->modes[i].gain == sleigh_gain[i]);
    CHECK(std::abs(sleigh->modes[i].t60 - 0.0156) <= 0.00001);
  }
}
