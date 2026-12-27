// SPDX-License-Identifier: GPL-3.0-or-later
#include "rig.h"

#include <map>

using namespace t18test;

namespace {

int expose_some(WindowRig& rig, int wanted, bool envelope) {
  int exposed = 0;
  for (int pass = 0; pass < 8; ++pass)
    for (const pmo::PatchModule& m : std::vector<pmo::PatchModule>(rig.ed().patch().modules)) {
      if (exposed == wanted) return exposed;
      const pmo::ModuleInfo* info = rig.ed().info_of(m.id);
      if (std::string_view(info->type) == "envelope" && envelope) continue;
      if (size_t(pass) < info->params.size() && rig.ed().expose(m.id, info->params[size_t(pass)].id) >= 0) ++exposed;
    }
  return exposed;
}

void check_width(const ControlBayLayout& l, float s) {
  const Rect& content = l.content;
  CHECK(l.deck.x0 == doctest::Approx(content.x0));
  CHECK(l.deck.x1 == doctest::Approx(content.x1));
  std::map<int, std::pair<float, float>> rows;
  for (const ControlBayBoxLayout& box : l.boxes) {
    auto [it, fresh] = rows.try_emplace(int(std::lround(box.rect.y0)), box.rect.x0, box.rect.x1);
    it->second.first = std::min(it->second.first, box.rect.x0);
    it->second.second = std::max(it->second.second, box.rect.x1);
    CHECK(inside(box.rect, {content.x0, l.grid.y0, content.x1, l.grid.y1 + 0.5f}));
    for (const ControlBayBoxLayout& other : l.boxes)
      if (&other != &box) CHECK_FALSE(overlaps(box.rect, other.rect));
    if (box.kind == ControlBayBoxKind::Envelope && box.rect.h() > 260.0f * s) CHECK(box.rect.w() >= 1.3f * box.rect.h());
  }
  size_t row = 0;
  for (const auto& [y, reach] : rows) {
    CAPTURE(y);
    const bool last_of_dense = l.kind == ControlBayLayoutKind::Dense && ++row == rows.size();
    CHECK(reach.first == doctest::Approx(content.x0));
    if (!last_of_dense) CHECK(reach.second == doctest::Approx(content.x1));
  }
  for (const ControlBayItemLayout& item : l.items) CHECK(item.cell.w() > 0.0f);
}

}

TEST_CASE("T18 the Control Bay's panels reach as far as its Performance Deck at every window size") {
  for (const auto& [width, height] : {std::pair{900, 600}, {1280, 800}, {1728, 1084}, {2560, 1400}})
    for (const char* starter : {"patchbay/starter/synth", "patchbay/starter/effect"})
      for (const int count : {1, 2, 3, 5, 12, 30}) {
        const bool synth = std::string_view(starter).ends_with("synth");
        WindowRig rig(width, height, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
        rig.click(starter);
        if (count > 3)
          for (const char* type : {"reverb", "delay", "phaser", "chorus"})
            REQUIRE(rig.ed().add_module(type, 0.0f, 2000.0f) != 0);
        if (count == 5) REQUIRE(rig.ed().add_module("lfo", 0.0f, 3000.0f) != 0);
        REQUIRE(expose_some(rig, count, synth) == count);
        rig.tap(ImGuiKey_1);
        for (const bool open : {true, false}) {
          if (rig.app().inspector_open() != open) rig.tap(ImGuiKey_N);
          rig.settle();
          CAPTURE(width);
          CAPTURE(starter);
          CAPTURE(count);
          CAPTURE(open);
          check_width(rig.control().layout(), 1.0f);
        }
      }
}

TEST_CASE("T18 full screen, Synthesizer starter, one Control: nothing is left empty beside the panels") {
  WindowRig rig(1728, 1084);
  load_synth(rig);
  const uint32_t filter = rig.ed().add_module("analog_filter", 100.0f, 900.0f);
  REQUIRE(rig.ed().expose(filter, "cutoff") >= 0);
  rig.tap(ImGuiKey_1);
  const ControlBayLayout& l = rig.control().layout();
  REQUIRE(l.boxes.size() == 2);
  CHECK(l.boxes[1].rect.x1 == doctest::Approx(l.deck.x1));
  const Rect panel = l.boxes[0].rect;
  CHECK(panel.h() <= 1.6f * panel.w());
  CHECK(l.items[0].cell.w() >= 0.25f * panel.w());
}
