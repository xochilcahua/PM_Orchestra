// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/moduleref/format.h>

#include <string>
#include <vector>

namespace {

using pmo::ModuleInfo;
using pmo::ParamInfo;
using pmo::PortInfo;
using pmo::Unit;

constexpr PortInfo kStereoInlets[] = {{"left", "Left"}, {"right", "Right", 0}, {"pipe", "In | Pipe"}};
constexpr PortInfo kStereoOutlets[] = {{"left", "Left | Out"}, {"right", "Right"}};
constexpr const char* kChoices[] = {"A | B", "Two", "Three"};
constexpr ParamInfo kParams[] = {
    {"model", "Model | Choice", 0.0f, 2.0f, 1.0f, Unit::Choice, kChoices},
    {"gain", "Gain", -1.5f, 2.0f, 0.25f},
    {"time", "Time", 0.0f, 30.0f, 0.01f, Unit::Seconds, {}, pmo::Curve::middle(0.3f)},
};
constexpr ModuleInfo kFake = {"fake", "Fake", kStereoInlets, kStereoOutlets, kParams, "Utilities",
                             "Help | text"};
constexpr ModuleInfo kAlpha = {"alpha", "Alpha", {}, {}, {}, "Voices and I/O", "First."};
constexpr ParamInfo kNumberParams[] = {
    {"seed", "Seed", 0.0f, 16777215.0f, 0.0f},
    {"small", "Small", 0.0f, 0.01f, 0.01f},
    {"negative", "Negative", -1.0f, 0.0f, -0.5f},
};
constexpr ModuleInfo kNumbers = {"numbers", "Numbers", {}, {}, kNumberParams, "Utilities", "Numbers."};

std::string render(std::vector<ModuleInfo> modules) {
  return pmo::moduleref::format_markdown(modules);
}

}

TEST_CASE("moduleref: fake Module lists inlets, outlets, parameters and Choices") {
  const std::string out = render({kFake});
  CAPTURE(out);
  CHECK(out.find("## Fake") != std::string::npos);
  CHECK(out.find("Type: `fake`") != std::string::npos);
  CHECK(out.find("Group: Utilities") != std::string::npos);
  CHECK(out.find("Help | text") != std::string::npos);
  CHECK(out.find("| `left` | Left | |") != std::string::npos);
  CHECK(out.find("| `right` | Right | `left` |") != std::string::npos);
  CHECK(out.find("| `left` | Left \\| Out |") != std::string::npos);
  CHECK(out.find("| `right` | Right |") != std::string::npos);
  CHECK(out.find("| `model` | Model \\| Choice | 0 .. 2 | Choice | 1 | Linear |") != std::string::npos);
  CHECK(out.find("| `gain` | Gain | -1.5 .. 2 | Plain | 0.25 | Linear |") != std::string::npos);
  CHECK(out.find("| `time` | Time | 0 .. 30 | Seconds | 0.01 | 0.3 at the middle |") != std::string::npos);
  CHECK(out.find("0 = A \\| B; 1 = Two; 2 = Three") != std::string::npos);
}

TEST_CASE("moduleref: table cells escape pipes") {
  const std::string out = render({kFake});
  CHECK(out.find("| `pipe` | In \\| Pipe | |") != std::string::npos);
  CHECK(out.find("A \\| B") != std::string::npos);
  CHECK(out.find("Model \\| Choice") != std::string::npos);
  CHECK(out.find("Left \\| Out") != std::string::npos);
}

TEST_CASE("moduleref: stable output ignores input order and repeats exactly") {
  CHECK(render({kFake, kAlpha}) == render({kAlpha, kFake}));
  CHECK(render({kFake, kAlpha}) == render({kFake, kAlpha}));
  const std::string out = render({kFake, kAlpha});
  CHECK(out.find("## Alpha") < out.find("## Fake"));
}

TEST_CASE("moduleref: numbers use the shortest plain decimal form") {
  const std::string out = render({kNumbers});
  CHECK(out.find("| `seed` | Seed | 0 .. 16777215 | Plain | 0 | Linear |") != std::string::npos);
  CHECK(out.find("| `small` | Small | 0 .. 0.01 | Plain | 0.01 | Linear |") != std::string::npos);
  CHECK(out.find("| `negative` | Negative | -1 .. 0 | Plain | -0.5 | Linear |") != std::string::npos);
  CHECK(out.find("e+") == std::string::npos);
}
