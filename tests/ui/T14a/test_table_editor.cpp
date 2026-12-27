// SPDX-License-Identifier: GPL-3.0-or-later
#include "editor_rig.h"

#include <graphics/table_names.h>
#include <wavetable/wavetable.h>

#include <chrono>
#include <iostream>
#include <set>

using namespace editortest;

namespace {

const std::string kWavetable = patch_with(
    R"({"id": 1, "type": "wavetable", "pos": [56, 56], "data": {"factory": "akwf_epiano"}},
     {"id": 2, "type": "lfo", "pos": [344, 56]})");

double data_again_ms() {
  pmo::PatchModule m;
  m.type = "wavetable";
  m.data = Json{{"factory", "sync_sweep"}};
  const auto start = std::chrono::steady_clock::now();
  load_graphic_data(m, *pmo::Registry::global().find("wavetable"));
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

double frame_of(WindowRig& rig) {
  const auto& params = rig.ed().find_module(1)->params;
  const auto it = params.find("frame");
  return it == params.end() ? 0.0 : it->second;
}

}

TEST_CASE("T14a every factory Wavetable has its own short readable name") {
  std::set<std::string> names;
  for (const pmo::wavetable::FactoryTable& t : pmo::wavetable::factory_tables()) {
    const std::string name = table_name(t.name);
    CAPTURE(std::string(t.name));
    CHECK(name.find("akwf") == std::string::npos);
    CHECK(name.find('_') == std::string::npos);
    CHECK(name.size() <= 18);
    CHECK(names.insert(name).second);
  }
  CHECK(names.size() == 37);
}

TEST_CASE("T14a the Wavetable editor shows the wave large and the tables by name with a preview") {
  WindowRig rig(1280, 800);
  open_editor(rig, kWavetable);
  const Rect window = rig.rect("wavetable/window"), graph = rig.rect("wavetable/graph");
  CHECK(graph.w() > 0.5f * window.w());
  CHECK(graph.h() > 0.5f * window.h());
  CHECK(rig.has("wavetable/item/akwf_epiano/preview"));
  rig.click("wavetable/category/bass");
  CHECK(rig.has("wavetable/item/akwf_dbass"));
  CHECK_FALSE(rig.has("wavetable/item/akwf_epiano"));
}

TEST_CASE("T14a a preview is the middle Frame of its table") {
  for (const pmo::wavetable::FactoryTable& t : pmo::wavetable::factory_tables()) {
    CAPTURE(std::string(t.name));
    pmo::PatchModule m;
    m.id = 1;
    m.type = "wavetable";
    m.data = Json{{"factory", t.name}};
    pmo::ensure_builtin_modules();
    const auto data = load_graphic_data(m, *pmo::Registry::global().find("wavetable"));
    const auto& table = *static_cast<const pmo::wavetable::WavetableData*>(data.get());
    const GraphicLine line = table_preview(t);
    REQUIRE(line.points.size() > 24);
    for (const ImVec2& p : line.points) {
      float low = 1e9f, high = -1e9f;
      for (int step = -8; step <= 8; ++step) {
        const float at = std::clamp(p.x + float(step) / 4096.0f, 0.0f, 0.9999f);
        const float v = pmo::wavetable::read_frame_raw(table, table.frames / 2, at);
        low = std::min(low, v);
        high = std::max(high, v);
      }
      CHECK(2.0f * p.y - 1.0f >= low - 0.02f);
      CHECK(2.0f * p.y - 1.0f <= high + 0.02f);
    }
  }
}

TEST_CASE("T14a dragging across the wave or the strip scrubs the Frames in one undo step") {
  WindowRig rig(1280, 800);
  open_editor(rig, kWavetable);
  rig.history().clear();
  const Rect graph = rig.rect("wavetable/graph");
  rig.drag(graph.cx(), graph.cy(), graph.cx() + 0.2f * graph.w(), graph.cy(), 12);
  rig.settle();
  CHECK(frame_of(rig) == doctest::Approx(0.2 * 15.0).epsilon(0.05));
  CHECK(rig.history().undo_depth() == 1);
  const Rect strip = rig.rect("wavetable/frames");
  rig.click(strip.x1 - 1.0f, strip.cy());
  rig.settle();
  CHECK(frame_of(rig) == doctest::Approx(15.0).epsilon(0.02));
  CHECK(rig.history().undo_depth() == 2);
  rig.click(strip.x0 + 1.0f, strip.cy());
  rig.settle();
  CHECK(frame_of(rig) == doctest::Approx(0.0).scale(1.0).epsilon(0.05));
  rig.chord(ImGuiMod_Ctrl, ImGuiKey_Z);
  CHECK(frame_of(rig) == doctest::Approx(15.0).epsilon(0.02));
}

TEST_CASE("T14a one click chooses, arrow keys move on, the same table again is no undo step") {
  WindowRig rig(1280, 800);
  open_editor(rig, kWavetable);
  rig.click("wavetable/category/winds");
  rig.history().clear();
  rig.click("wavetable/item/akwf_altosax");
  CHECK(data_of(rig) == Json{{"factory", "akwf_altosax"}});
  rig.click("wavetable/item/akwf_altosax");
  CHECK(rig.history().undo_depth() == 1);
  rig.tap(ImGuiKey_DownArrow);
  rig.settle();
  CHECK(data_of(rig) == Json{{"factory", "akwf_clarinett"}});
  rig.tap(ImGuiKey_DownArrow);
  rig.settle();
  CHECK(data_of(rig) == Json{{"factory", "akwf_flute"}});
  CHECK(rig.history().undo_depth() == 3);
}

TEST_CASE("T14a the list opens at the table in use, and a lost Module closes the editor") {
  WindowRig rig(1280, 800);
  open_editor(rig, patch_with(R"({"id": 1, "type": "wavetable", "pos": [56, 56], "data": {"factory": "sync_sweep"}})"));
  const Rect list = rig.rect("wavetable/list"), item = rig.rect("wavetable/item/sync_sweep");
  CHECK(item.y0 >= list.y0 - 1.0f);
  CHECK(item.y1 <= list.y1 + 1.0f);
  REQUIRE(rig.ed().delete_module(1));
  rig.settle();
  CHECK_FALSE(rig.has("wavetable/window"));
}

TEST_CASE("T14a the editor cuts no text at any size") {
  for (const auto& [w, h, scale] : {std::tuple{1344, 756, 100}, std::tuple{800, 500, 100}, std::tuple{1280, 800, 75},
                                    std::tuple{1280, 800, 150}, std::tuple{900, 600, 200}}) {
    CAPTURE(w);
    CAPTURE(scale);
    WindowRig rig(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 60, false);
    set_scale(rig, scale);
    open_editor(rig, kWavetable);
    CHECK(rig.rect("wavetable/window").y1 <= float(h));
    check_whole(rig, "wavetable/", "/item/");
  }
}

TEST_CASE("T14a the time to load and draw another table") {
  pmo::ensure_builtin_modules();
  double worst = 0.0;
  std::string slowest;
  for (const pmo::wavetable::FactoryTable& t : pmo::wavetable::factory_tables()) {
    pmo::PatchModule m;
    m.type = "wavetable";
    m.data = Json{{"factory", t.name}};
    const auto start = std::chrono::steady_clock::now();
    const auto data = load_graphic_data(m, *pmo::Registry::global().find("wavetable"));
    CHECK(data != nullptr);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    if (ms > worst) slowest = t.name;
    worst = std::max(worst, ms);
  }
  CHECK(data_again_ms() < 5.0);
  std::cout << "COST wavetable load: worst " << worst << " ms, " << slowest << "\n";
}

TEST_CASE("T14a pictures of the Wavetable editor") {
  for (const bool dark : {false, true}) {
    WindowRig rig(1280, 800, 1.0f, dark ? ThemeMode::Dark : ThemeMode::Light, dark ? "#3B6EA5" : "#C93B2B");
    FakePanel fake;
    rig.v14().set_file_panel(fake.panel());
    open_editor(rig, kWavetable);
    rig.move(5.0f, 790.0f);
    check_picture(rig, std::string("table") + (dark ? "_dark" : "_light"));
  }
}

TEST_CASE("Audit: only regular files are imported as a Wavetable") {
  const std::string link = std::string(PMO_TEST_TMP_DIR) + "/audit_device.wav";
  std::filesystem::remove(link);
  std::filesystem::create_symlink("/dev/null", link);
  WindowRig rig(1280, 800);
  open_editor(rig, kWavetable);
  const std::string before = rig.saved();
  rig.click("wavetable/import_path");
  rig.type(link);
  rig.click("wavetable/import");
  CHECK(rig.wavetable().message() == "Not a file: " + link);
  CHECK(rig.saved() == before);
}
