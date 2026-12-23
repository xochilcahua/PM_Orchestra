// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/canvas.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/icons.h>

#include <fstream>
#include <iterator>
#include <string>

namespace {

bool overlap(const pmo::gui::Rect& a, const pmo::gui::Rect& b) {
  return a.x0 < b.x1 - 0.01f && a.x1 > b.x0 + 0.01f && a.y0 < b.y1 - 0.01f && a.y1 > b.y0 + 0.01f;
}

}

TEST_CASE("T16 walkthrough fixture uses real registered Modules with icons and no overlapping boxes") {
  pmo::ensure_builtin_modules();
  const std::string path = std::string(PMO_SOURCE_DIR) + "/tests/window/fixtures/window_v14.json";
  std::ifstream in(path, std::ios::binary);
  REQUIRE(in.good());
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  REQUIRE_FALSE(text.empty());
  pmo::Patch patch;
  const pmo::LoadResult loaded = pmo::load_patch(text, pmo::Registry::global(), patch);
  REQUIRE_MESSAGE(loaded.ok, loaded.error);
  REQUIRE(patch.modules.size() == 6);
  for (const pmo::PatchModule& module : patch.modules) {
    REQUIRE(pmo::Registry::global().find(module.type) != nullptr);
    REQUIRE(pmo::Registry::global().find(module.type)->info != nullptr);
    CHECK(module.type != "t_string");
    CHECK(pmo::ui::IconAtlas::instance().find(pmo::ui::IconCategory::Modules, module.type) != nullptr);
  }
  const std::vector<pmo::ui::CanvasBox> boxes = pmo::ui::layout_canvas_boxes(patch, pmo::Registry::global());
  REQUIRE(boxes.size() == patch.modules.size());
  for (size_t a = 0; a < boxes.size(); ++a)
    for (size_t b = a + 1; b < boxes.size(); ++b) {
      INFO("modules " << boxes[a].module << " and " << boxes[b].module);
      CHECK_FALSE(overlap(boxes[a].world, boxes[b].world));
    }
}
