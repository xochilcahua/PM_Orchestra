// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <controlbay/controlbay.h>
#include <patchbay/patchbay.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/patchbay_canvas.h>
#include <pmo/gui/ui.h>
#include <pmo/param_map.h>

#include <filesystem>
#include <string>

#include "ui_test_modules.h"
#include "ui_test_util.h"

using namespace pmo;
using namespace pmo::gui;
using PC = PatchbayCanvas;

namespace {
UiConfig cfg() {
  UiConfig c;
  c.width = 1100;
  c.height = 640;
  return c;
}

struct Rig {
  Ui ui;
  ui::PatchEditor ed;
  ui::Patchbay pb;
  ui::ControlBay cb;
  std::string saved;
  Rig() : ui(cfg()), ed(Registry::global()), pb(ed), cb(ed) {
    std::filesystem::create_directories(PMO_EVIDENCE_DIR);
    pb.set_on_save([this](const std::string& s) { saved = s; });
    ui.set_scene([this] {
      pb.draw("patchbay");
      cb.draw(870, 30, 225, 560);
    });
    ui.settle();
  }
  void load_fixture() {
    const auto r = ed.load(uitest::slurp(std::string(PMO_FIXTURES_DIR) + "/controlbay.json"));
    REQUIRE_MESSAGE(r.ok, r.error);
    ui.settle();
  }
  Rect r(const std::string& n) { return ui.widgets().rect(n); }
  bool has(const std::string& n) { return ui.widgets().has(n); }
  void expose(const std::string& title, const std::string& param) {
    ui.right_click("param/" + title + "/" + param);
    REQUIRE(has("menu/expose"));
    ui.click("menu/expose");
  }
};
const char* kFilter = "Test Filter#2";
const char* kAmp = "Test Amp#3";
}

TEST_CASE("scripted expose: three Parameters (one a Choice), rename, move to Slot 10, slider 0.75, unexpose") {
  Rig g;
  g.load_fixture();
  g.expose(kFilter, "cutoff");
  g.expose(kFilter, "model");
  g.expose(kAmp, "level");
  REQUIRE(g.ed.patch().exposed.size() == 3);
  CHECK(g.ed.patch().exposed[0].slot == 0);
  CHECK(g.ed.patch().exposed[1].slot == 1);
  CHECK(g.ed.patch().exposed[2].slot == 2);
  CHECK(g.ed.patch().exposed[1].param == "model");
  CHECK(g.has("controlbay/slider/0"));
  g.ui.right_click(std::string("param/") + kAmp + "/release");
  REQUIRE(g.has("menu/expose"));
  CHECK(g.ui.write_png(std::string(PMO_EVIDENCE_DIR) + "/patchbay-menu.png"));
  {
    const auto gold = check_golden(g.ui.image(), std::string(PMO_GOLDEN_DIR) + "/patchbay-menu.png",
                                   std::string(PMO_TEST_TMP_DIR) + "/patchbay-menu-diff.png", 2);
    CHECK_MESSAGE(gold.ok, gold.message);
  }
  g.ui.click(600.0f, 500.0f);
  CHECK_FALSE(g.has("menu/expose"));
  g.ui.click("controlbay/label/0");
  uitest::enter_text(g.ui, "Brightness");
  CHECK(g.ed.patch().exposed[0].label == "Brightness");
  g.ui.click("controlbay/slot/2");
  uitest::enter_text(g.ui, "10");
  CHECK(g.ed.patch().exposed[2].slot == 10);
  uitest::ctrl_click(g.ui, "controlbay/slider/10");
  uitest::enter_text(g.ui, "0.75");
  CHECK(g.ed.patch().modules[2].params.at("level") == doctest::Approx(1.5));
  CHECK(g.ui.write_png(std::string(PMO_EVIDENCE_DIR) + "/controlbay.png"));
  {
    const auto gold = check_golden(g.ui.image(), std::string(PMO_GOLDEN_DIR) + "/controlbay.png",
                                   std::string(PMO_TEST_TMP_DIR) + "/controlbay-diff.png", 2);
    CHECK_MESSAGE(gold.ok, gold.message);
  }
  g.ui.right_click(std::string("param/") + kFilter + "/model");
  REQUIRE(g.has("menu/unexpose"));
  CHECK_FALSE(g.has("menu/expose"));
  g.ui.click("menu/unexpose");
  REQUIRE(g.ed.patch().exposed.size() == 2);
  CHECK_FALSE(g.has("controlbay/slider/1"));
  g.ui.click("toolbar/save");
  CHECK(uitest::matches_file(g.saved, std::string(PMO_FIXTURES_DIR) + "/../expected/controlbay_session.json"));
  const auto doc = Json::parse(g.saved);
  for (const auto& e : doc["exposed"]) {
    CHECK(e.contains("module"));
    CHECK(e.contains("param"));
    CHECK(e.contains("label"));
    CHECK(e["slot"].get<int>() >= 0);
    CHECK(e["slot"].get<int>() <= 63);
  }
}

TEST_CASE("Slot rules: lowest free Slot, no sharing, the 65th expose is refused") {
  Rig g;
  g.load_fixture();
  CHECK(g.ed.expose(2, "cutoff") == 0);
  CHECK(g.ed.expose(2, "res") == 1);
  CHECK(g.ed.expose(2, "drive") == 2);
  CHECK(g.ed.unexpose(2, "res"));
  CHECK(g.ed.expose(1, "freq") == 1);
  CHECK(g.ed.expose(1, "freq") == -1);
  g.ed.clear_message();
  CHECK_FALSE(g.ed.set_slot(1, 2));
  CHECK_FALSE(g.ed.message().empty());
  CHECK(g.ed.exposed_in_slot(1)->param == "freq");
  CHECK_FALSE(g.ed.set_slot(1, 64));
  CHECK_FALSE(g.ed.set_slot(1, -1));
  CHECK(g.ed.set_slot(1, 40));
  CHECK(g.ed.exposed_in_slot(40) != nullptr);
  CHECK(g.ed.exposed_in_slot(1) == nullptr);
  Rig h;
  std::string doc = R"({"format": 1, "modules": [)";
  for (int i = 1; i <= 17; ++i) doc += std::string(i > 1 ? "," : "") + R"({"id": )" + std::to_string(i) + R"(, "type": "t_filter"})";
  doc += "]}";
  REQUIRE(h.ed.load(doc).ok);
  int n = 0;
  for (uint32_t id = 1; id <= 16; ++id)
    for (const char* p : {"cutoff", "res", "drive", "model"}) {
      CHECK(h.ed.expose(id, p) == n);
      ++n;
    }
  REQUIRE(n == 64);
  const std::string before = h.ed.save();
  h.ed.clear_message();
  CHECK(h.ed.expose(17, "cutoff") == -1);
  CHECK_FALSE(h.ed.message().empty());
  CHECK(h.ed.save() == before);
}

TEST_CASE("values: a slider at s sets the Parameter by the Engine's mapping") {
  Rig g;
  g.load_fixture();
  const int sf = g.ed.expose(1, "freq"), sm = g.ed.expose(2, "model"), sl = g.ed.expose(3, "level");
  REQUIRE(sf >= 0);
  REQUIRE(sm >= 0);
  REQUIRE(sl >= 0);
  for (float s : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
    CHECK(g.ed.set_slot_value(sl, s));
    CHECK(g.ed.patch().modules[2].params.at("level") == doctest::Approx(double(param_from_slot(uitest::TestAmp::params[0], s))));
    CHECK(g.ed.patch().modules[2].params.at("level") == doctest::Approx(2.0 * s));
    CHECK(*g.ed.slot_value(sl) == doctest::Approx(s));
    g.ed.set_slot_value(sf, s);
    CHECK(g.ed.patch().modules[0].params.at("freq") == doctest::Approx(127.0 * s));
    g.ed.set_slot_value(sm, s);
    CHECK(g.ed.patch().modules[1].params.at("model") == double(int(s * 2 + 0.5f)));
  }
  CHECK(g.ed.patch().modules[1].params.at("model") == 2.0);
  g.ed.set_slot_value(sm, 0.5f);
  CHECK(g.ed.patch().modules[1].params.at("model") == 1.0);
  CHECK_FALSE(g.ed.set_slot_value(33, 0.5f));
}

TEST_CASE("round trip, and deleting a Module frees its Exposed Controls and Slots") {
  Rig g;
  g.load_fixture();
  g.ed.expose(2, "cutoff");
  g.ed.expose(3, "level");
  g.ed.expose(2, "res");
  g.ed.set_label(1, "Level");
  g.ed.set_slot(2, 12);
  const std::string saved = g.ed.save();
  Rig h;
  REQUIRE(h.ed.load(saved).ok);
  h.ui.settle();
  CHECK(h.has("controlbay/slider/0"));
  CHECK(h.has("controlbay/slider/1"));
  CHECK(h.has("controlbay/slider/12"));
  CHECK(h.ed.save() == saved);

  REQUIRE(g.ed.delete_module(2));
  CHECK(g.ed.patch().exposed.size() == 1);
  CHECK(g.ed.exposed_in_slot(0) == nullptr);
  CHECK(g.ed.exposed_in_slot(12) == nullptr);
  CHECK(g.ed.expose(3, "release") == 0);
  g.ui.settle();
  CHECK_FALSE(g.has("controlbay/slider/12"));
}
