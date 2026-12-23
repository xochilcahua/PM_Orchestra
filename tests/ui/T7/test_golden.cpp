// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <inspector/inspector.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <tad/tokens.h>

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t7test::Rig;
using t7test::inside;
using t7test::overlaps;

namespace {

enum class Page { Patch, Cable, Control };

void configure(Rig& rig, Page page) {
  rig.state().bay = page == Page::Control ? InspectorBay::Control : InspectorBay::Patch;
  rig.state().selected_modules.clear();
  rig.state().selected_cable = -1;
  rig.state().selected_param.clear();
  rig.state().open_editor_module = 0;
  if (page == Page::Patch) {
    rig.state().selected_modules = {1};
  } else if (page == Page::Cable) {
    rig.state().selected_cable = 0;
  } else {
    rig.state().selected_control_slot = 0;
  }
}

void golden_shot(const std::string& name, Page page, int width, int height, float dpi, ThemeMode mode,
                 const char* accent) {
  Rig rig(width, height, dpi, mode, accent);
  REQUIRE(rig.load_fixture("inspector_patch.json"));
  configure(rig, page);
  rig.settle();
  const Rect shell = rig.rect("inspector");
  const Rect scroll = rig.rect("inspector/scroll");
  const Rect inner{scroll.x0 + 12.0f, scroll.y0 + 12.0f, scroll.x1 - 12.0f, scroll.y1 - 12.0f};
  CHECK(rig.panel().content_height() <= inner.h() + 0.01f);
  for (const std::string& n : rig.names()) {
    const Rect r = rig.rect(n);
    INFO("name " << n << " rect " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
    CHECK(r.x0 >= -0.5f);
    CHECK(r.y0 >= -0.5f);
    CHECK(r.x1 <= float(width) + 0.5f);
    CHECK(r.y1 <= float(height) + 0.5f);
    if (n.rfind("inspector/param/", 0) == 0 || n.rfind("inspector/control/", 0) == 0 ||
        n == "inspector/heading" || n == "inspector/expose_row" || n == "inspector/expose" ||
        n == "inspector/expose/box" || n == "inspector/cable/from" || n == "inspector/cable/to" ||
        n.rfind("inspector/cable_amount", 0) == 0 || n == "inspector/disconnect_cable" ||
        n == "inspector/control/heading" || n == "inspector/control/remove") {
      CHECK(inside(r, inner));
    }
  }
  const std::set<std::string> control_rows = {
      "inspector/control/source", "inspector/control/range", "inspector/control/default",
      "inspector/control/slot", "inspector/control/label", "inspector/control/group",
      "inspector/control/widget", "inspector/control/curve", "inspector/control/visible"};
  std::vector<Rect> rows;
  for (const std::string& n : rig.names()) {
    if ((n.rfind("inspector/param/", 0) == 0 && n.find('/', std::string("inspector/param/").size()) == std::string::npos) ||
        control_rows.contains(n))
      rows.push_back(rig.rect(n));
  }
  std::sort(rows.begin(), rows.end(), [](const Rect& a, const Rect& b) { return a.y0 < b.y0; });
  for (size_t i = 1; i < rows.size(); ++i) CHECK_FALSE(overlaps(rows[i - 1], rows[i]));
  CHECK(shell.x1 <= float(width) + 0.01f);
  std::filesystem::create_directories(PMO_EVIDENCE_DIR);
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  REQUIRE(rig.write_png(out));
  const std::string golden = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
  const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
  const auto res = pmo::gui::check_golden(rig.ui().image(), golden, diff, 2);
  CHECK_MESSAGE(res.ok, res.message);
}

}

TEST_CASE("T7 goldens: light Patch, Cable and Control pages at both sizes and 1x/2x plus one dark sample") {
  for (const auto& size : {std::pair<int, int>{800, 500}, std::pair<int, int>{1344, 756}}) {
    const std::string tag = std::to_string(size.first) + "x" + std::to_string(size.second);
    golden_shot("inspector_patch_light_" + tag + "_1x", Page::Patch, size.first, size.second, 1.0f, ThemeMode::Light,
                "#C93B2B");
    golden_shot("inspector_patch_light_" + tag + "_2x", Page::Patch, size.first, size.second, 2.0f, ThemeMode::Light,
                "#C93B2B");
    golden_shot("inspector_cable_light_" + tag + "_1x", Page::Cable, size.first, size.second, 1.0f, ThemeMode::Light,
                "#C93B2B");
    golden_shot("inspector_cable_light_" + tag + "_2x", Page::Cable, size.first, size.second, 2.0f, ThemeMode::Light,
                "#C93B2B");
    golden_shot("inspector_control_light_" + tag + "_1x", Page::Control, size.first, size.second, 1.0f,
                ThemeMode::Light, "#C93B2B");
    golden_shot("inspector_control_light_" + tag + "_2x", Page::Control, size.first, size.second, 2.0f,
                ThemeMode::Light, "#C93B2B");
  }
  golden_shot("inspector_patch_dark_800x500_1x", Page::Patch, 800, 500, 1.0f, ThemeMode::Dark, "#3B6EA5");
}
