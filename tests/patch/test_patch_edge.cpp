// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/module.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <nlohmann/json.hpp>

#include <chrono>
#include <stdexcept>
#include <string>

namespace t9_edge {

struct Base {
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    for (int i = 0; i < io.frames; ++i) io.out(0)[i] = 0.0f;
  }
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::span<const pmo::PortInfo> inlets{};
};

struct Ranges : Base {
  static constexpr const char* shapes[] = {"A", "B", "C"};
  static constexpr pmo::ParamInfo params[] = {{"plain", "Plain", 2.0f, 10.0f, 5.0f, pmo::Unit::Plain},
                                              {"pitch", "Pitch", 0.0f, 127.0f, 60.0f, pmo::Unit::Semitones},
                                              {"level", "Level", -60.0f, 0.0f, -6.0f, pmo::Unit::Decibels},
                                              {"time", "Time", 0.5f, 8.0f, 1.0f, pmo::Unit::Seconds},
                                              {"shape", "Shape", 0.0f, 2.0f, 0.0f, pmo::Unit::Choice, shapes}};
  static constexpr pmo::ModuleInfo info = {"t9_edge_ranges", "Ranges", inlets, outlets, params};
};
PMO_MODULE(Ranges);

struct Loader : Base {
  struct Data {
    float gain = 1.0f;
  };
  static constexpr std::span<const pmo::ParamInfo> params{};
  static constexpr pmo::ModuleInfo info = {"t9_edge_loader", "Loader", inlets, outlets, params};
  static std::shared_ptr<const Data> load(const pmo::Json& j, const pmo::Setup&) {
    if (j == "refuse") throw std::runtime_error("the table has no rows");
    if (j == "null") return nullptr;
    if (j == "weird") throw 42;
    return std::make_shared<const Data>(Data{j.at("gain").get<float>()});
  }
};
PMO_MODULE(Loader);

}

namespace {

using nlohmann::json;

pmo::LoadResult load(const std::string& text, pmo::Patch& p) {
  pmo::LoadResult r;
  REQUIRE_NOTHROW(r = pmo::load_patch(text, pmo::Registry::global(), p));
  return r;
}

std::string patch_with(const std::string& params, const std::string& type = "t9_edge_ranges",
                       const std::string& extra = "") {
  return R"({"format": 1, "modules": [{"id": 1, "type": ")" + type + R"(", "params": )" + params + extra + "}]}";
}

}

TEST_CASE("patch_edge: the registry the tests use is sound") { CHECK(pmo::Registry::global().check().empty()); }

TEST_CASE("patch_edge: a value outside its range is clamped on load, for every non-Choice Unit") {
  pmo::Patch p;
  auto r = load(patch_with(R"({"plain": 99, "pitch": -3, "level": 12.5, "time": 1e30})"), p);
  REQUIRE_MESSAGE(r.ok, r.error);
  const auto& v = p.modules[0].params;
  CHECK(v.at("plain") == 10.0);
  CHECK(v.at("pitch") == 0.0);
  CHECK(v.at("level") == 0.0);
  CHECK(v.at("time") == 8.0);
  CHECK(v.at("shape") == 0.0);

  r = load(patch_with(R"({"plain": -1e30, "pitch": 1000, "level": -61, "time": 0.1})"), p);
  REQUIRE_MESSAGE(r.ok, r.error);
  CHECK(p.modules[0].params.at("plain") == 2.0);
  CHECK(p.modules[0].params.at("pitch") == 127.0);
  CHECK(p.modules[0].params.at("level") == -60.0);
  CHECK(p.modules[0].params.at("time") == 0.5);

  r = load(patch_with(R"({"plain": 2, "pitch": 60.25, "level": 0, "time": 8})"), p);
  REQUIRE_MESSAGE(r.ok, r.error);
  CHECK(p.modules[0].params.at("plain") == 2.0);
  CHECK(p.modules[0].params.at("pitch") == 60.25);
  CHECK(p.modules[0].params.at("time") == 8.0);
}

TEST_CASE("patch_edge: a clamped Patch saves the clamped value, and that reloads unchanged") {
  pmo::Patch p;
  REQUIRE(load(patch_with(R"({"plain": 99})"), p).ok);
  const std::string saved = pmo::save_patch(p);
  pmo::Patch q;
  REQUIRE(load(saved, q).ok);
  CHECK(q.modules[0].params.at("plain") == 10.0);
  CHECK(pmo::save_patch(q) == saved);
}

TEST_CASE("patch_edge: a Choice outside its options is still refused, not clamped") {
  pmo::Patch p;
  CHECK_FALSE(load(patch_with(R"({"shape": 3})"), p).ok);
  CHECK_FALSE(load(patch_with(R"({"shape": -1})"), p).ok);
  CHECK_FALSE(load(patch_with(R"({"shape": 0.5})"), p).ok);
}

TEST_CASE("patch_edge: unknown keys inside params survive a round trip") {
  pmo::Patch p;
  const auto r = load(patch_with(R"({"plain": 4, "zz": {"k": [1, 2, {"deep": null}]}, "aa": "text", "mm": 1.5})"), p);
  REQUIRE_MESSAGE(r.ok, r.error);
  CHECK(p.modules[0].params.at("plain") == 4.0);
  CHECK(p.modules[0].params.count("zz") == 0);
  CHECK(p.modules[0].unknown_params.size() == 3);

  const std::string saved = pmo::save_patch(p);
  const json j = json::parse(saved);
  const json& params = j.at("modules").at(0).at("params");
  CHECK(params.at("zz") == json::parse(R"({"k": [1, 2, {"deep": null}]})"));
  CHECK(params.at("aa") == "text");
  CHECK(params.at("mm") == 1.5);
  CHECK(params.at("plain") == 4);

  pmo::Patch q;
  REQUIRE(load(saved, q).ok);
  CHECK(pmo::save_patch(q) == saved);
  CHECK(q.modules[0].unknown_params == p.modules[0].unknown_params);
}

TEST_CASE("patch_edge: a Module whose load() fails makes load_patch fail, and the Patch stays as it was") {
  pmo::Patch p;
  REQUIRE(load(patch_with("{}", "t9_edge_loader", R"(, "data": {"gain": 2})"), p).ok);
  const std::string before = pmo::save_patch(p);

  struct Case {
    const char* data;
    const char* word;
  };
  const Case cases[] = {{R"("refuse")", "no rows"}, {R"("null")", nullptr}, {R"("weird")", nullptr},
                        {R"({"nogain": 1})", nullptr}, {R"({"gain": "loud"})", nullptr}};
  for (const Case& c : cases) {
    CAPTURE(c.data);
    const auto r = load(patch_with("{}", "t9_edge_loader", std::string(R"(, "data": )") + c.data), p);
    CHECK_FALSE(r.ok);
    CAPTURE(r.error);
    CHECK_FALSE(r.error.empty());
    if (c.word) CHECK(r.error.find(c.word) != std::string::npos);
    CHECK(pmo::save_patch(p) == before);
  }
}

namespace {
std::string nested(int n) {
  return R"({"format": 1, "x": )" + std::string(n, '[') + std::string(n, ']') + "}";
}
}

TEST_CASE("patch_edge: saving a Patch with 40,000 unknown keys is not quadratic") {
  pmo::Patch p;
  p.unknown = pmo::Json::object();
  for (int i = 0; i < 40000; ++i) p.unknown["k" + std::to_string(i)] = i;
  const auto t0 = std::chrono::steady_clock::now();
  const std::string saved = pmo::save_patch(p);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  CAPTURE(seconds);
  CHECK(saved.size() > 40000);
  CHECK(seconds < 1.0);
  const json j = json::parse(saved);
  CHECK(j.at("k0") == 0);
  CHECK(j.at("k39999") == 39999);
}

TEST_CASE("patch_edge: a document nested more than 100 levels deep is refused with a message") {
  pmo::Patch p;
  REQUIRE(load(patch_with(R"({"plain": 7})"), p).ok);
  const std::string before = pmo::save_patch(p);

  pmo::Patch ok;
  const auto fine = load(nested(98), ok);
  CHECK_MESSAGE(fine.ok, fine.error);

  for (int n : {100, 101, 1000, 2000000}) {
    CAPTURE(n);
    const auto r = load(nested(n), p);
    CHECK_FALSE(r.ok);
    CAPTURE(r.error);
    CHECK_FALSE(r.error.empty());
    CHECK(pmo::save_patch(p) == before);
  }
  std::string deep = R"({"a":)";
  std::string text = R"({"format": 1, "modules": [{"id": 1, "type": "t9_edge_ranges", "params": )";
  for (int i = 0; i < 120; ++i) text += R"({"a":)";
  text += "1";
  for (int i = 0; i < 120; ++i) text += "}";
  text += "}]}";
  CHECK_FALSE(load(text, p).ok);
  CHECK(pmo::save_patch(p) == before);
}
