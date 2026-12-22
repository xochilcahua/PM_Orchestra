// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/registry.h>

#include <string>
#include <string_view>
#include <vector>

namespace {

using pmo::ModuleInfo;
using pmo::ParamInfo;
using pmo::PortInfo;
using pmo::Unit;

constexpr PortInfo kOut[] = {{"out", "Out"}};
constexpr const char* kThree[] = {"Sine", "Saw", "Square"};
constexpr const char* kTwo[] = {"Sine", "Saw"};
constexpr const char* kFour[] = {"Sine", "Saw", "Square", "Tri"};

constexpr ParamInfo kGood[] = {{"shape", "Shape", 0.0f, 2.0f, 1.0f, Unit::Choice, kThree},
                               {"level", "Level", 0.0f, 1.0f, 0.5f}};
constexpr ParamInfo kTooFew[] = {{"shape", "Shape", 0.0f, 2.0f, 1.0f, Unit::Choice, kTwo}};
constexpr ParamInfo kTooMany[] = {{"shape", "Shape", 0.0f, 2.0f, 1.0f, Unit::Choice, kFour}};
constexpr ParamInfo kNone[] = {{"shape", "Shape", 0.0f, 2.0f, 1.0f, Unit::Choice}};
constexpr ParamInfo kLabelledPlain[] = {{"level", "Level", 0.0f, 1.0f, 0.5f, Unit::Plain, kThree}};
constexpr ParamInfo kLabelledSemis[] = {{"pitch", "Pitch", 0.0f, 127.0f, 60.0f, Unit::Semitones, kTwo}};

constexpr ModuleInfo kGoodInfo = {"opt_good", "Good", {}, kOut, kGood};
constexpr ModuleInfo kTooFewInfo = {"opt_too_few", "Too few", {}, kOut, kTooFew};
constexpr ModuleInfo kTooManyInfo = {"opt_too_many", "Too many", {}, kOut, kTooMany};
constexpr ModuleInfo kNoneInfo = {"opt_none", "None", {}, kOut, kNone};
constexpr ModuleInfo kPlainInfo = {"opt_plain", "Plain", {}, kOut, kLabelledPlain};
constexpr ModuleInfo kSemisInfo = {"opt_semis", "Semis", {}, kOut, kLabelledSemis};

std::vector<std::string> problems(const ModuleInfo& info) {
  pmo::Registry r;
  pmo::RegistryEntry e;
  e.info = &info;
  r.add(e);
  return r.check();
}

bool mentions(const std::vector<std::string>& v, std::string_view what) {
  for (const std::string& s : v)
    if (s.find(what) != std::string::npos) return true;
  return false;
}

}

TEST_CASE("module_api_choice_options: labels are readable in index order, and default to none") {
  CHECK(ParamInfo{}.options.empty());
  REQUIRE(kGood[0].options.size() == 3);
  CHECK(std::string_view(kGood[0].options[0]) == "Sine");
  CHECK(std::string_view(kGood[0].options[1]) == "Saw");
  CHECK(std::string_view(kGood[0].options[2]) == "Square");
  CHECK(kGood[1].options.empty());
  static_assert(kGood[0].options.size() == 3);
}

TEST_CASE("module_api_choice_options: a Choice with one label per option passes the startup check") {
  CHECK(problems(kGoodInfo).empty());
}

TEST_CASE("module_api_choice_options: the startup check names a Choice with too few or too many labels") {
  for (const ModuleInfo* info : {&kTooFewInfo, &kTooManyInfo, &kNoneInfo}) {
    CAPTURE(info->type);
    const auto p = problems(*info);
    REQUIRE(p.size() == 1);
    CAPTURE(p[0]);
    CHECK(mentions(p, info->type));
    CHECK(mentions(p, "shape"));
  }
}

TEST_CASE("module_api_choice_options: the startup check names a non-Choice that has labels") {
  for (const ModuleInfo* info : {&kPlainInfo, &kSemisInfo}) {
    CAPTURE(info->type);
    const auto p = problems(*info);
    REQUIRE(p.size() == 1);
    CAPTURE(p[0]);
    CHECK(mentions(p, info->type));
    CHECK((mentions(p, "level") || mentions(p, "pitch")));
  }
}
