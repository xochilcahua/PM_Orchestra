// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../T4b/harness.h"

#include <graphics/graphic.h>
#include <nlohmann/json.hpp>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace graphictest {

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define PMO_T12_SANITIZED 1
#endif
#endif
#ifdef PMO_T12_SANITIZED
inline constexpr double kFrameBudgetMs = 40.0;
#else
inline constexpr double kFrameBudgetMs = 4.0;
#endif


using pmo::ui::GraphicLine;
using pmo::ui::ModuleGraphic;
using Params = std::map<std::string, double>;

inline const pmo::RegistryEntry& entry_for(const std::string& type) {
  pmo::ensure_builtin_modules();
  const pmo::RegistryEntry* entry = pmo::Registry::global().find(type);
  REQUIRE(entry != nullptr);
  return *entry;
}

inline pmo::PatchModule module_with(const std::string& type, const Params& params = {}) {
  pmo::PatchModule m;
  m.id = 1;
  m.type = type;
  for (const pmo::ParamInfo& p : entry_for(type).info->params) m.params[p.id] = double(p.def);
  for (const auto& [id, value] : params) {
    REQUIRE(m.params.count(id) == 1);
    m.params[id] = value;
  }
  return m;
}

inline pmo::PatchModule sounding(const std::string& type) {
  pmo::PatchModule m = module_with(type);
  if (type == "wavetable") m.data = pmo::Json{{"factory", "akwf_epiano"}};
  if (type == "delay") m.params["feedback"] = 0.7;
  if (type == "eq") {
    m.params["low_gain"] = 6.0;
    m.params["bell1_gain"] = -8.0;
    m.params["high_gain"] = 4.0;
  }
  if (type == "compressor") {
    m.params["bands"] = 1.0;
    m.params["low_upper_ratio"] = 2.0;
    m.params["high_gain"] = -6.0;
  }
  return m;
}

inline ModuleGraphic graphic_of(const pmo::PatchModule& m, uint64_t seed = 0) {
  const auto data = pmo::ui::load_graphic_data(m, entry_for(m.type));
  return pmo::ui::build_module_graphic({m, entry_for(m.type), seed, data.get()});
}

inline float drawn_at(const GraphicLine& line, float x) {
  const auto& p = line.points;
  for (size_t i = 1; i < p.size(); ++i)
    if (x <= p[i].x && p[i].x > p[i - 1].x)
      return p[i - 1].y + (p[i].y - p[i - 1].y) * (x - p[i - 1].x) / (p[i].x - p[i - 1].x);
  return p.back().y;
}

struct RealModule {
  const pmo::ModuleInfo& info;
  pmo::PatchModule module;
  int block;
  pmo::testing::ModuleRig rig;
  std::vector<std::pair<int, std::vector<float>>> inlets;

  RealModule(const pmo::PatchModule& m, float sample_rate = 48000.0f, uint64_t seed = 0, int block_size = 16)
      : info(*entry_for(m.type).info),
        module(m),
        block(block_size),
        rig(entry_for(m.type), {1, block_size, sample_rate, seed, m.id}) {
    if (m.data) rig.set_data(m.data->dump());
  }
  void inlet(const char* id, const std::vector<float>& signal) {
    const int index = pmo::index_of(info.inlets, id);
    REQUIRE(index >= 0);
    inlets.push_back({index, signal});
  }
  std::vector<std::vector<float>> run(int frames) {
    const size_t whole = size_t((frames + block - 1) / block * block);
    for (size_t i = 0; i < info.params.size(); ++i)
      rig.set_param(int(i), {std::vector<float>(whole, float(module.params.at(info.params[i].id)))});
    for (auto& [index, signal] : inlets) {
      signal.resize(whole, 0.0f);
      rig.set_inlet(index, {signal});
    }
    std::vector<std::vector<float>> out;
    for (const auto& outlet : rig.run(int(whole)).outlets) out.push_back(outlet[0]);
    return out;
  }
  std::vector<float> outlet(const char* id, int frames) {
    const int index = pmo::index_of(info.outlets, id);
    REQUIRE(index >= 0);
    return run(frames)[size_t(index)];
  }
};

inline void show(t4btest::Rig& rig, pmo::PatchModule m, pmo::ModuleDensity density = pmo::ModuleDensity::Expanded) {
  m.density = density;
  m.pos = {60.0, 80.0};
  pmo::Patch patch;
  patch.modules.push_back(std::move(m));
  rig.ed().replace_patch(patch);
  rig.reset_view();
}

inline void picture(t4btest::Rig& rig, const std::string& name) {
  if (const char* folder = std::getenv("PMO_GRAPHIC_PICTURES"))
    rig.h().write_png(std::string(folder) + "/" + name + ".png");
}

}
