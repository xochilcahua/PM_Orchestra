// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <nlohmann/json.hpp>
#include <pmo/analyze/measure.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <wavetable/wavetable.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

using pmo::Json;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::wavetable::FactoryTable;
using pmo::wavetable::Wavetable;

namespace {

constexpr const char* kOut = PMO_WAVETABLE_OUT_DIR;
constexpr const char* kExpectedNames = PMO_WAVETABLE_EXPECTED_NAMES;
constexpr const char* kAnalyzeExe = PMO_ANALYZE_EXE;

std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void spit(const std::string& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f << text;
}

std::vector<std::string> lines(const std::string& path) {
  std::istringstream in(slurp(path));
  std::vector<std::string> out;
  for (std::string line; std::getline(in, line);)
    if (!line.empty()) out.push_back(line);
  return out;
}

double note_of_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

LaneSignals constant(int frames, float value) {
  return LaneSignals(1, std::vector<float>(size_t(frames), value));
}

std::string analyze_json(const std::string& wav) {
  const std::string cmd = "\"" + std::string(kAnalyzeExe) + "\" \"" + wav + "\" --max-peaks 1";
  FILE* pipe = popen(cmd.c_str(), "r");
  REQUIRE(pipe != nullptr);
  std::string out;
  char buf[4096];
  while (size_t n = std::fread(buf, 1, sizeof buf, pipe)) out.append(buf, n);
  const int status = pclose(pipe);
  CHECK(status == 0);
  return out;
}

}

TEST_CASE("wavetable_assets: every factory Wavetable loads, builds Mips and renders cleanly at 220 Hz") {
  std::filesystem::create_directories(kOut);
  const std::vector<std::string> expected = lines(kExpectedNames);
  const auto tables = pmo::wavetable::factory_tables();
  REQUIRE(tables.size() >= 32);
  REQUIRE(tables.size() == expected.size());
  CHECK_FALSE(expected.empty());
  std::string listing = "name\tframes\tsource\n";
  for (size_t i = 0; i < tables.size(); ++i) {
    const FactoryTable& table = tables[i];
    CAPTURE(table.name);
    CHECK(std::string(table.name) == expected[i]);
    CHECK(table.frames >= 1);
    CHECK(table.frames <= pmo::wavetable::kMaxFrames);
    CHECK(table.frame_length == pmo::wavetable::kFrameSize);
    CHECK(table.category != nullptr);
    CHECK(table.source != nullptr);
    if (table.generated_kind >= 0) {
      CHECK(table.pcm == nullptr);
      CHECK(std::string(table.source) == "generated");
    } else {
      CHECK(table.pcm != nullptr);
      CHECK(std::string(table.source).find("8de90bf94376670947369e69de0af6b9fbd19286") != std::string::npos);
    }
    listing += std::string(table.name) + "\t" + std::to_string(table.frames) + "\t" + table.source + "\n";
  }
  for (size_t i = 0; i < tables.size(); ++i)
    for (size_t k = 0; k < i; ++k) CHECK(std::string(tables[i].name) != std::string(tables[k].name));
  spit(std::string(kOut) + "/factory-list.txt", listing);

  for (const FactoryTable& table : tables) {
    CAPTURE(table.name);
    const auto loaded = Wavetable::load(Json{{"factory", table.name}}, pmo::Setup{48000.0f, 16});
    REQUIRE(loaded != nullptr);
    CHECK(loaded->frames == table.frames);
    REQUIRE(loaded->mip.size() == size_t(table.frames) * size_t(pmo::wavetable::kMipFloatsPerFrame));
    for (float x : loaded->mip) {
      REQUIRE(std::isfinite(x));
    }

    constexpr int kFrames = 48000;
    ModuleRig rig = ModuleRig::of<Wavetable>(
        RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 7});
    rig.set_data(Json{{"factory", table.name}}.dump());
    rig.set_param(Wavetable::kCoarse, constant(kFrames, float(note_of_hz(220.0))));
    rig.set_param(Wavetable::kFine, constant(kFrames, 0.0f));
    rig.set_param(Wavetable::kFrame, constant(kFrames, 0.0f));
    rig.set_param(Wavetable::kWarpModel, constant(kFrames, 0.0f));
    rig.set_param(Wavetable::kWarpAmount, constant(kFrames, 0.0f));
    rig.set_param(Wavetable::kQuality, constant(kFrames, 0.0f));
    rig.set_param(Wavetable::kUnison, constant(kFrames, 1.0f));
    rig.set_param(Wavetable::kDetune, constant(kFrames, 0.0f));
    const RigResult r = rig.run(kFrames);
    const auto& out = r.outlets[size_t(Wavetable::kOut)][0];
    const pmo::analyze::ScanResult scan = pmo::analyze::scan_non_finite(out);
    CHECK(scan.nan_count == 0);
    CHECK(scan.pos_inf_count == 0);
    CHECK(scan.neg_inf_count == 0);
    CHECK(scan.denormal_count == 0);
    const pmo::analyze::Levels levels = pmo::analyze::measure_levels(out);
    const double db = 20.0 * std::log10(levels.peak);
    CAPTURE(db);
    CHECK(levels.peak > 0.0);
    CHECK(levels.peak <= 1.0);
    CHECK(db >= -24.0);
    CHECK(db <= 0.0);

    const std::string wav = std::string(kOut) + "/factory_render.wav";
    REQUIRE(r.write_wav(wav, Wavetable::kOut));
    const Json analyzed = Json::parse(analyze_json(wav));
    REQUIRE(analyzed.at("channels").is_array());
    REQUIRE(analyzed.at("channels").size() == 1);
    const Json& ch = analyzed.at("channels").at(0);
    CHECK(ch.at("nan_count") == 0);
    CHECK(ch.at("pos_inf_count") == 0);
    CHECK(ch.at("neg_inf_count") == 0);
    CHECK(ch.at("denormal_count") == 0);
    const double apeak = ch.at("peak").get<double>();
    const double adb = 20.0 * std::log10(apeak);
    CAPTURE(adb);
    CHECK(apeak > 0.0);
    CHECK(apeak <= 1.0);
    CHECK(adb >= -24.0);
    CHECK(adb <= 0.0);
    CHECK(std::fabs(apeak - levels.peak) <= 1e-9);
  }
  std::filesystem::remove(std::string(kOut) + "/factory_render.wav");
}

TEST_CASE("wavetable_assets: an unknown factory name in a Patch is rejected at load") {
  REQUIRE(pmo::Registry::global().find("wavetable") != nullptr);
  const std::string patch =
      R"({"format":1,"settings":{"polyphony":8,"block_size":16,"seed":3,"safety_limiter":false},)"
      R"("modules":[{"id":1,"type":"wavetable","data":{"factory":"no_such_wavetable"},"pos":[20,60]}],)"
      R"("cables":[],"exposed":[]})";
  pmo::Patch out;
  const pmo::LoadResult result = pmo::load_patch(patch, pmo::Registry::global(), out);
  CHECK_FALSE(result.ok);
  CHECK(result.error.find("unknown factory Wavetable \"no_such_wavetable\"") != std::string::npos);
}
