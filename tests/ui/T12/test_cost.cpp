// SPDX-License-Identifier: GPL-3.0-or-later
#include "../T11/graphics_rig.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace graphictest;

namespace {

double milliseconds(const std::function<void()>& work) {
  const auto start = std::chrono::steady_clock::now();
  work();
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

std::vector<const pmo::PatchModule*> all_of(const pmo::Patch& patch) {
  std::vector<const pmo::PatchModule*> shown;
  for (const pmo::PatchModule& m : patch.modules) shown.push_back(&m);
  return shown;
}

void add(pmo::Patch& patch, pmo::PatchModule m) {
  m.id = uint32_t(patch.modules.size()) + 1;
  m.density = pmo::ModuleDensity::Expanded;
  m.pos = {30.0 + 290.0 * double(patch.modules.size() % 4), 30.0 + 480.0 * double(patch.modules.size() / 4)};
  patch.modules.push_back(std::move(m));
}

bool same(const ModuleGraphic& a, const ModuleGraphic& b) {
  if (a.lines.size() != b.lines.size() || a.bars.size() != b.bars.size()) return false;
  for (size_t i = 0; i < a.lines.size(); ++i) {
    if (a.lines[i].points.size() != b.lines[i].points.size()) return false;
    for (size_t p = 0; p < a.lines[i].points.size(); ++p)
      if (a.lines[i].points[p].x != b.lines[i].points[p].x || a.lines[i].points[p].y != b.lines[i].points[p].y)
        return false;
  }
  return true;
}

}

TEST_CASE("Graphics cost: changes are spread over frames, none starves, and the last value is drawn exactly") {
  pmo::ensure_builtin_modules();
  pmo::Patch patch;
  for (int i = 0; i < 3; ++i) add(patch, module_with("reverb"));
  add(patch, module_with("blown"));
  add(patch, module_with("envelope"));
  pmo::ui::GraphicCache cache(0.0);
  uint64_t revision = 1;
  for (int i = 0; i < 1000 && (i == 0 || cache.pending()); ++i)
    cache.update(patch, revision, all_of(patch), pmo::Registry::global());
  CHECK(cache.builds() == 5);
  CHECK_FALSE(cache.pending());
  const auto change = [&](double share) {
    for (pmo::PatchModule& m : patch.modules)
      m.params[m.type == "envelope" ? "attack" : m.type == "blown" ? "breath" : "size"] = share;
    ++revision;
  };
  const std::vector<ModuleGraphic> before = [&] {
    std::vector<ModuleGraphic> drawn;
    for (const pmo::PatchModule& m : patch.modules) drawn.push_back(*cache.find(m.id));
    return drawn;
  }();
  size_t most = 0;
  for (int frame = 0; frame < 400; ++frame) {
    change(0.2 + 0.001 * frame);
    const size_t builds = cache.builds();
    cache.update(patch, revision, all_of(patch), pmo::Registry::global());
    most = std::max(most, cache.builds() - builds);
    CHECK(cache.pending());
  }
  CHECK(most == 1);
  for (size_t i = 0; i < patch.modules.size(); ++i)
    CHECK_FALSE(same(*cache.find(patch.modules[i].id), before[i]));
  int frames = 0;
  for (; cache.pending() && frames < 1000; ++frames)
    cache.update(patch, revision, all_of(patch), pmo::Registry::global());
  CHECK(frames < 1000);
  for (const pmo::PatchModule& m : patch.modules) CHECK(same(*cache.find(m.id), graphic_of(m)));
  const size_t builds = cache.builds();
  cache.update(patch, revision, all_of(patch), pmo::Registry::global());
  CHECK(cache.builds() == builds);
}

TEST_CASE("Graphics cost: the first graphic of a Reverb is spread over frames, cheap ones are there at once") {
  pmo::ensure_builtin_modules();
  pmo::Patch patch;
  add(patch, module_with("reverb"));
  patch.modules[0].params = {{"model", 1.0}, {"decay", 60.0}};
  add(patch, module_with("envelope"));
  pmo::ui::GraphicCache cache(1.0);
  int frames = 0;
  do {
    cache.update(patch, 1, all_of(patch), pmo::Registry::global());
    if (frames == 0) CHECK(cache.find(1) == nullptr);
    if (frames >= 1) CHECK(cache.find(2) != nullptr);
    ++frames;
  } while (cache.pending() && frames < 1000);
  CHECK(frames > 3);
  REQUIRE(cache.find(1) != nullptr);
  CHECK(same(*cache.find(1), pmo::ui::build_module_graphic(
                                 {patch.modules[0], *pmo::Registry::global().find("reverb"), patch.settings.seed})));
}

TEST_CASE("Graphics cost: a Patch that appears builds its graphics within the budget of each frame") {
  pmo::ensure_builtin_modules();
  const auto longest_update = [](const std::string& what, const pmo::Patch& patch) {
    double longest = 0.0, whole = 0.0;
    int frames = 0;
    pmo::ui::GraphicCache cache;
    do {
      const double ms = milliseconds([&] { cache.update(patch, 1, all_of(patch), pmo::Registry::global()); });
      longest = std::max(longest, ms);
      whole += ms;
      ++frames;
    } while (cache.pending() && frames < 1000);
    CHECK_FALSE(cache.pending());
    for (const pmo::PatchModule& m : patch.modules)
      if (pmo::ui::module_has_graphic(m.type) && !pmo::ui::module_has_live_graphic(m.type))
        CHECK(cache.find(m.id) != nullptr);
    std::cout << "FIRST " << what << ": longest update " << longest << " ms of " << whole << " in " << frames << "\n";
    return std::pair{longest, whole};
  };
  const auto quickest = [&](const std::string& what, const pmo::Patch& patch) {
    auto best = longest_update(what, patch);
    for (int i = 0; i < 4; ++i) best = std::min(best, longest_update(what, patch));
    return best;
  };
  for (const auto& folder : std::filesystem::directory_iterator(std::string(PMO_SOURCE_DIR) + "/gallery")) {
    std::ifstream in(folder.path() / "patch.json");
    if (!in) continue;
    pmo::Patch patch;
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    REQUIRE(pmo::load_patch(text, pmo::Registry::global(), patch).ok);
    CHECK(quickest(folder.path().filename().string(), patch).first < 6.0);
  }
  pmo::Patch reverbs;
  for (int i = 0; i < 4; ++i) {
    add(reverbs, module_with("reverb"));
    reverbs.modules.back().params = {{"model", 1.0}, {"decay", 60.0}};
  }
  CHECK(quickest("four Reverbs", reverbs).first < 6.0);
  pmo::Patch every;
  for (const pmo::RegistryEntry& e : pmo::Registry::global().entries())
    if (pmo::ui::module_has_graphic(e.info->type))
      for (int i = 0; i < 3; ++i) add(every, sounding(e.info->type));
  CHECK(quickest("three of every Module", every).first < 6.0);
}

TEST_CASE("Graphics cost: Mix of a Reverb redraws at once, from the tail already played") {
  pmo::ensure_builtin_modules();
  pmo::Patch patch;
  add(patch, module_with("reverb"));
  pmo::ui::GraphicCache cache(0.0);
  uint64_t revision = 1;
  for (int i = 0; i < 1000 && (i == 0 || cache.pending()); ++i)
    cache.update(patch, revision, all_of(patch), pmo::Registry::global());
  for (double mix : {0.0, 0.3, 1.0}) {
    patch.modules[0].params["mix"] = mix;
    cache.update(patch, ++revision, all_of(patch), pmo::Registry::global());
    CHECK_FALSE(cache.pending());
    CHECK(same(*cache.find(1), graphic_of(patch.modules[0])));
  }
}

TEST_CASE("Graphics cost: nothing is computed for a Module that is collapsed or out of view") {
  t4btest::Rig rig(800, 700);
  for (int hidden : {0, 1, 2}) {
    INFO("case ", hidden);
    show(rig, module_with("reverb"), hidden == 1 ? pmo::ModuleDensity::Compact : pmo::ModuleDensity::Expanded);
    if (hidden == 2) rig.bay().set_view({5000.0f, 0.0f, 1.0f});
    for (int i = 0; i < 200; ++i) rig.h().step();
    const size_t builds = rig.bay().graphic_builds();
    for (int i = 0; i < 40; ++i) {
      rig.ed().set_param(1, "decay", 5.0 + 0.1 * i);
      rig.h().step();
    }
    CHECK((rig.bay().graphic_builds() > builds) == (hidden == 0));
    if (hidden != 0) CHECK_FALSE(rig.bay().take_graphics_pending());
  }
}

TEST_CASE("Graphics cost: a frame while a knob is dragged and while the host automates many") {
  const auto worst_frame = [](const std::string& what, pmo::Patch patch, const std::vector<std::string>& knobs) {
    {
      t4btest::Rig rig(1200, 1000);
      rig.bay().set_graphics_budget(3.0);
      rig.ed().replace_patch(patch);
      rig.bay().set_view({0.0f, 0.0f, 0.7f});
      for (int i = 0; i < 30; ++i) rig.h().step();
      std::vector<double> times;
      for (int frame = 0; frame < 240; ++frame) {
        for (size_t i = 0; i < knobs.size(); ++i) {
          const pmo::ParamInfo* p = rig.ed().param_info(uint32_t(i) + 1, knobs[i]);
          REQUIRE(p != nullptr);
          rig.ed().set_param(uint32_t(i) + 1, knobs[i], p->min + (p->max - p->min) * (0.5 + 0.4 * std::sin(frame * 0.05)));
        }
        times.push_back(milliseconds([&] { rig.h().step(); }));
      }
      std::vector<double> still;
      for (int i = 0; i < 300; ++i) rig.h().step();
      for (int i = 0; i < 100; ++i) still.push_back(milliseconds([&] { rig.h().step(); }));
      std::sort(times.begin(), times.end());
      std::sort(still.begin(), still.end());
      std::cout << "FRAME " << what << ": still " << still[50] << " ms, moving median " << times[120] << ", 95 % "
                << times[228] << ", worst " << times.back() << "\n";
      CHECK(times[120] - still[50] <= 2.0 * kFrameBudgetMs);
    }
  };
  const std::pair<const char*, Params> expensive[] = {
      {"blown", {{"pitch", 0.0}}},
      {"reverb", {{"model", 1}, {"decay", 60.0}}},
      {"modal", {{"modes", 63}}},
      {"operator", {{"feedback", 1.0}, {"warp_model", 5}, {"quality", 2}, {"ratio", 0.0625}}},
      {"wavetable", {{"warp_model", 3}, {"unison", 7}}}};
  const std::map<std::string, std::string> knob = {
      {"blown", "breath"}, {"reverb", "size"}, {"modal", "position"}, {"operator", "feedback"}, {"wavetable", "frame"}};
  pmo::Patch many;
  std::vector<std::string> knobs;
  for (const auto& [type, params] : expensive) {
    pmo::PatchModule m = sounding(type);
    for (const auto& [id, value] : params) m.params[id] = value;
    pmo::Patch one;
    add(one, m);
    worst_frame(type, one, {knob.at(type)});
    for (int i = 0; i < 2; ++i) {
      add(many, m);
      knobs.push_back(knob.at(type));
    }
  }
  worst_frame("ten automated together", many, knobs);
}

TEST_CASE("Graphics cost: one recompute of every Module over many settings") {
  pmo::ensure_builtin_modules();
  for (const pmo::RegistryEntry& e : pmo::Registry::global().entries()) {
    const std::string type = e.info->type;
    if (!pmo::ui::module_has_graphic(type)) continue;
    pmo::PatchModule m = sounding(type);
    const auto data = pmo::ui::load_graphic_data(m, e);
    std::vector<std::pair<double, std::string>> costs;
    const auto measure = [&](const std::string& what) {
      double best = 1e9;
      for (int i = 0; i < 3; ++i)
        best = std::min(best, milliseconds([&] { pmo::ui::build_module_graphic({m, e, 0, data.get()}); }));
      costs.push_back({best, what});
    };
    measure("default");
    const double usual = costs[0].first;
    uint32_t state = 7;
    for (int round = 0; round < 40; ++round) {
      std::string what;
      for (const pmo::ParamInfo& p : e.info->params) {
        state = state * 1664525u + 1013904223u;
        const double spots[] = {double(p.min), double(p.max), double(p.def), 0.5 * (double(p.min) + double(p.max))};
        m.params[p.id] = spots[(state >> 16) % 4];
        if (p.unit == pmo::Unit::Choice) m.params[p.id] = std::round(m.params[p.id]);
        what += std::string(p.id) + "=" + std::to_string(m.params[p.id]).substr(0, 6) + " ";
      }
      measure(what);
    }
    const auto worst = *std::max_element(costs.begin(), costs.end());
    std::cout << "COST " << type << ": usual " << usual << " ms, worst " << worst.first << " ms  " << worst.second << "\n";
  }
}
