// SPDX-License-Identifier: GPL-3.0-or-later
#include "../T11/graphics_rig.h"

#include <cmath>
#include <random>

using namespace graphictest;

namespace {

bool is_finite(const ModuleGraphic& g) {
  bool finite = true;
  const auto check = [&](float v) { finite = finite && std::isfinite(v); };
  for (const auto& line : g.lines)
    for (const ImVec2& p : line.points) {
      check(p.x);
      check(p.y);
    }
  for (const auto& bar : g.bars)
    for (float v : {bar.x, bar.from, bar.to, bar.width}) check(v);
  for (const auto& h : g.handles) {
    check(h.at.x);
    check(h.at.y);
  }
  return finite;
}

}

TEST_CASE("Graphics: extreme and random settings of every Module draw finite numbers, the Operator its phase within a cycle") {
  std::mt19937 random(7);
  pmo::ensure_builtin_modules();
  for (const pmo::RegistryEntry& e : pmo::Registry::global().entries()) {
    const std::string type = e.info->type;
    if (!pmo::ui::module_has_graphic(type)) continue;
    for (int round = 0; round < 40; ++round) {
      pmo::PatchModule m = sounding(type);
      for (const pmo::ParamInfo& p : e.info->params) {
        const int pick = int(random() % 4);
        double v = pick == 0 ? p.min : pick == 1 ? p.max : p.min + (p.max - p.min) * double(random() % 1000) / 999.0;
        if (p.unit == pmo::Unit::Choice) v = std::round(v);
        m.params[p.id] = v;
      }
      CAPTURE(type);
      CAPTURE(round);
      const ModuleGraphic g = graphic_of(m);
      CHECK(is_finite(g));
      if (type == "operator")
        for (const ImVec2& p : g.lines.at(0).points) {
          CHECK(p.x >= 0.0f);
          CHECK(p.x <= 1.0f);
        }
    }
  }
}

TEST_CASE("Graphics: no setting of the Analog Filter puts a number that is not finite into a graphic") {
  pmo::ensure_builtin_modules();
  const pmo::RegistryEntry& entry = *pmo::Registry::global().find("analog_filter");
  const auto range = [&](const std::string& id) {
    for (const pmo::ParamInfo& p : entry.info->params)
      if (id == p.id) return std::pair{double(p.min), double(p.max)};
    FAIL("no such Parameter");
    return std::pair{0.0, 0.0};
  };
  const auto [first, last] = range("model");
  int bad = 0;
  std::string where;
  for (int model = int(first); model <= int(last); ++model)
    for (int c = 0; c <= 24; ++c)
      for (int r = 0; r <= 8; ++r)
        for (int d = 0; d <= 6; ++d) {
          const auto at = [&](const std::string& id, double share) {
            const auto [low, high] = range(id);
            return low + (high - low) * share;
          };
          pmo::PatchModule m = module_with("analog_filter");
          m.params = {{"model", double(model)}, {"cutoff", at("cutoff", c / 24.0)},
                      {"resonance", at("resonance", r / 8.0)}, {"drive", at("drive", d / 6.0)}};
          if (is_finite(graphic_of(m))) continue;
          ++bad;
          where += " model " + std::to_string(model) + " cutoff " + std::to_string(c) + " resonance " +
                   std::to_string(r) + " drive " + std::to_string(d) + ";";
        }
  CHECK_MESSAGE(bad == 0, bad, where.substr(0, 400));
}
