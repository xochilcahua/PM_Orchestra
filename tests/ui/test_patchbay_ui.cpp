// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <patchbay/patchbay.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/patchbay_canvas.h>
#include <pmo/gui/ui.h>
#include <pmo/param_map.h>

#include <algorithm>
#include <set>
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
  std::string saved;
  Rig() : ui(cfg()), ed(Registry::global()), pb(ed) {
    std::filesystem::create_directories(PMO_EVIDENCE_DIR);
    pb.set_on_save([this](const std::string& s) { saved = s; });
    ui.set_scene([this] { pb.draw("patchbay"); });
    ui.settle();
  }
  Rect r(const std::string& n) { return ui.widgets().rect(n); }
  bool has(const std::string& n) { return ui.widgets().has(n); }
  void add(const char* type) {
    ui.click("palette/item/" + std::string(type));
  }
  void drag_ports(const std::string& from, const std::string& to) {
    const Rect a = r(from), b = r(to);
    ui.drag(a.cx(), a.cy(), b.cx(), b.cy());
  }
};
const char* kOsc = "Test Osc#1";
const char* kFilter = "Test Filter#2";
const char* kAmp = "Test Amp#3";
std::string out(const std::string& t, const std::string& p) { return PC::outlet_name(t, p); }
std::string in(const std::string& t, const std::string& p) { return PC::inlet_name(t, p); }
}

TEST_CASE("palette lists every registered type by name, grouped") {
  Rig g;
  CHECK_FALSE(g.has("palette/item/t_osc"));
  g.ui.click("toolbar/palette");
  std::set<std::string> shown, expected;
  for (const auto& n : g.ui.widgets().names())
    if (n.rfind("palette/item/", 0) == 0) shown.insert(n.substr(13));
  for (const auto& e : Registry::global().entries()) expected.insert(e.info->type);
  CHECK(shown == expected);
  CHECK(shown == std::set<std::string>{"t_amp", "t_filter", "t_osc"});
  CHECK(g.has("palette/group/Other"));
  CHECK(g.r("palette/group/Other").y1 <= g.r("palette/item/t_amp").y0);
  CHECK(std::string(ui::palette_group_of("t_osc")) == "Other");
  CHECK(std::string(ui::palette_group_of("note_in")) == "Voices and I/O");
  CHECK(std::string(ui::palette_group_of("modal")) == "Physical modeling");
}

TEST_CASE("Parameter values are shown with units") {
  const ParamInfo* hz = &uitest::TestOsc::params[0];
  const ParamInfo* db = &uitest::TestFilter::params[2];
  const ParamInfo* choice = &uitest::TestFilter::params[3];
  const ParamInfo* sec = &uitest::TestAmp::params[1];
  const ParamInfo rate_hz{"rate", "Rate", 0.01f, 100.0f, 1.0f, Unit::Hertz, {}, Taper::Fine};
  CHECK(ui::format_param(*hz, 69.0) == "440.0 Hz");
  CHECK(ui::format_param(*hz, 57.0) == "220.0 Hz");
  CHECK(ui::format_param(*db, -6.0) == "-6.0 dB");
  CHECK(ui::format_param(*sec, 0.5) == "0.500 s");
  CHECK(ui::format_param(rate_hz, 1.0) == "1.000 Hz");
  CHECK(ui::format_param(rate_hz, 0.01) == "0.010 Hz");
  CHECK(ui::format_param(*choice, 1.0) == "Diode");
}

TEST_CASE("a box shows the Inlets, Outlets and Parameters of its ModuleInfo") {
  Rig g;
  g.ui.click("toolbar/palette");
  g.add("t_filter");
  const std::string t = "Test Filter#1";
  CHECK(g.has(PC::box_name(t)));
  CHECK(g.has(in(t, "In")));
  CHECK(g.has(out(t, "Out")));
  for (const char* p : {"cutoff", "res", "drive", "model"}) CHECK(g.has("param/" + t + "/" + p));
  for (const char* p : {"cutoff", "res", "drive"}) CHECK(g.has(in(t, std::string("param:") + p)));
  CHECK_FALSE(g.has(in(t, "param:model")));
  const Rect box = g.r(PC::box_name(t));
  CHECK(box.contains(g.r("param/" + t + "/cutoff").cx(), g.r("param/" + t + "/cutoff").cy()));
}

TEST_CASE("a box shows port labels, not port ids") {
  Rig g;
  g.ui.click("toolbar/palette");
  g.add("t_filter");
  const std::string t = "Test Filter#1";
  CHECK(g.has(in(t, "In")));
  CHECK(g.has(out(t, "Out")));
  CHECK_FALSE(g.has(in(t, "in")));
  CHECK_FALSE(g.has(out(t, "out")));
}

TEST_CASE("Cable rules: no Cable into a Choice, a second Cable on an Inlet adds, order is kept") {
  Rig g;
  g.ui.click("toolbar/palette");
  g.add("t_osc");
  g.add("t_filter");
  g.add("t_amp");
  const Rect m = g.r(std::string("param/") + kFilter + "/model");
  const Rect o = g.r(out(kOsc, "Out"));
  g.ui.drag(o.cx(), o.cy(), m.cx(), m.cy());
  CHECK(g.ed.patch().cables.empty());
  CHECK(g.ed.patch().modules[1].params.at("model") == 0.0);

  g.drag_ports(out(kOsc, "Out"), in(kFilter, "In"));
  g.drag_ports(out(kAmp, "Out"), in(kFilter, "In"));
  g.drag_ports(out(kFilter, "Out"), in(kAmp, "In"));
  const auto& c = g.ed.patch().cables;
  REQUIRE(c.size() == 3);
  CHECK(c[0].from.module == 1);
  CHECK(c[1].from.module == 3);
  CHECK(c[2].from.module == 2);
  CHECK(c[0].to.module == 2);
  CHECK(c[1].to.module == 2);
  CHECK(c[0].to.inlet == "in");
  CHECK(c[1].to.inlet == "in");
  g.ui.click("cable/0");
  g.ui.key(ImGuiKey_Delete, true);
  g.ui.step();
  g.ui.key(ImGuiKey_Delete, false);
  g.ui.settle();
  REQUIRE(g.ed.patch().cables.size() == 2);
  CHECK(g.ed.patch().cables[0].from.module == 3);
  CHECK(g.ed.patch().cables[1].from.module == 2);
}

TEST_CASE("Cable Amount: a menu on a Cable into a Parameter, none for a Cable into an Inlet") {
  Rig g;
  g.ui.click("toolbar/palette");
  g.add("t_osc");
  g.add("t_filter");
  g.drag_ports(out(kOsc, "Out"), in(kFilter, "In"));
  g.drag_ports(out(kOsc, "Out"), in(kFilter, "param:res"));
  REQUIRE(g.ed.patch().cables.size() == 2);
  g.ui.right_click("cable/0");
  CHECK_FALSE(g.has("menu/amount"));
  CHECK(g.has("menu/delete"));
  g.ui.click(600.0f, 500.0f);
  CHECK_FALSE(g.has("menu/delete"));
  g.ui.right_click("cable/1");
  REQUIRE(g.has("menu/amount"));
  g.ui.click("menu/amount");
  uitest::enter_text(g.ui, "-0.5");
  CHECK(g.ed.patch().cables[1].amount == -0.5);
  CHECK(g.ed.patch().cables[0].amount == 1.0);
}

TEST_CASE("scripted session: palette, Cables, Parameters, Cable Amount, Choice, move, delete, save") {
  Rig g;
  g.ui.click("toolbar/palette");
  g.add("t_osc");
  g.add("t_filter");
  g.add("t_amp");
  REQUIRE(g.ed.patch().modules.size() == 3);
  g.drag_ports(out(kOsc, "Out"), in(kFilter, "In"));
  g.drag_ports(out(kFilter, "Out"), in(kAmp, "In"));
  g.drag_ports(out(kOsc, "Out"), in(kFilter, "param:cutoff"));
  REQUIRE(g.ed.patch().cables.size() == 3);
  CHECK(g.ed.patch().cables[2].to.param == "cutoff");
  CHECK(g.ui.write_png(std::string(PMO_EVIDENCE_DIR) + "/after-cables.png"));
  {
    const Rect s = g.r(std::string("param/") + kOsc + "/detune");
    g.ui.drag(s.cx(), s.cy(), s.cx() + 20.0f, s.cy());
    CHECK(g.ed.patch().modules[0].params.at("detune") > 0.0);
    uitest::ctrl_click(g.ui, std::string("param/") + kFilter + "/cutoff");
    uitest::enter_text(g.ui, "440");
    CHECK(g.ed.patch().modules[1].params.at("cutoff") == doctest::Approx(69.0).epsilon(1e-6));
  }
  g.ui.right_click("cable/2");
  REQUIRE(g.has("menu/amount"));
  g.ui.click("menu/amount");
  uitest::enter_text(g.ui, "-0.5");
  CHECK(g.ed.patch().cables[2].amount == -0.5);
  CHECK(g.ui.write_png(std::string(PMO_EVIDENCE_DIR) + "/after-amount.png"));
  g.ui.click(std::string("param/") + kFilter + "/model");
  REQUIRE(g.has(std::string("choice/") + kFilter + "/model/2"));
  g.ui.click(std::string("choice/") + kFilter + "/model/2");
  CHECK(g.ed.patch().modules[1].params.at("model") == 2.0);
  {
    const Rect b = g.r(PC::box_name(kOsc));
    g.ui.drag(b.x0 + 60.0f, b.y0 + 8.0f, b.x0 + 60.0f, b.y0 + 248.0f);
    CHECK(g.ed.patch().modules[0].pos[1] > 40.0 + 200.0);
    CHECK(g.ed.patch().modules[0].pos[1] <= 40.0 + 240.0);
    CHECK(g.ed.patch().modules[0].pos[0] == 190.0);
  }
  g.ui.click(std::string("delete/") + kAmp);
  CHECK(g.ed.patch().modules.size() == 2);
  CHECK(g.ed.patch().cables.size() == 2);
  CHECK_FALSE(g.has(PC::box_name(kAmp)));
  g.ui.click("toolbar/save");
  REQUIRE_FALSE(g.saved.empty());
  CHECK(g.saved == g.ed.save());
  CHECK(g.ui.write_png(std::string(PMO_EVIDENCE_DIR) + "/after-save.png"));
  CHECK(uitest::matches_file(g.saved, std::string(PMO_FIXTURES_DIR) + "/../expected/patchbay_session.json"));
}

TEST_CASE("load: draws the Patch, saves the same bytes, and a broken document changes nothing") {
  Rig g;
  const std::string text = uitest::slurp(std::string(PMO_FIXTURES_DIR) + "/three.json");
  REQUIRE_FALSE(text.empty());
  REQUIRE(g.ed.load(text).ok);
  g.ui.settle();
  for (const char* t : {kOsc, kFilter, kAmp}) CHECK(g.has(PC::box_name(t)));
  CHECK(g.ed.save() == text);
  const auto gold = check_golden(g.ui.image(), std::string(PMO_GOLDEN_DIR) + "/loaded.png",
                                 std::string(PMO_TEST_TMP_DIR) + "/loaded-diff.png", 2);
  CHECK_MESSAGE(gold.ok, gold.message);

  const std::string before = g.ed.save();
  const std::string broken = R"({"format": 1, "modules": [{"id": 1, "type": "no_such_module"}]})";
  Patch scratch;
  const LoadResult expect = load_patch(broken, Registry::global(), scratch);
  REQUIRE_FALSE(expect.ok);
  const LoadResult got = g.ed.load(broken);
  g.ui.settle();
  CHECK_FALSE(got.ok);
  CHECK(g.ed.message() == expect.error);
  CHECK(g.has("message"));
  CHECK(g.ed.save() == before);
  CHECK(g.has(PC::box_name(kOsc)));
}

TEST_CASE("a Fine Parameter: the slider position is the Control Slot value, typed entry takes seconds") {
  Rig g;
  g.ui.click("toolbar/palette");
  g.add("t_osc");
  g.add("t_filter");
  g.add("t_amp");
  const std::string row = std::string("param/") + kAmp + "/release";
  const ParamInfo& p = uitest::TestAmp::params[1];
  const Rect r = g.r(row);
  g.ui.drag(r.cx(), r.cy(), r.x1 + 40.0f, r.cy());
  CHECK(g.ed.patch().modules[2].params.at("release") == 30.0);
  uitest::ctrl_click(g.ui, row);
  uitest::enter_text(g.ui, "2.5");
  CHECK(g.ed.patch().modules[2].params.at("release") == doctest::Approx(2.5));
  const int slot = g.ed.expose(3, "release");
  REQUIRE(slot == 0);
  CHECK(*g.ed.slot_value(slot) == doctest::Approx(slot_from_param(p, 2.5f)));
  CHECK(*g.ed.slot_value(slot) == doctest::Approx(0.5373f).epsilon(1e-3));
  g.ed.set_slot_value(slot, 0.5f);
  CHECK(g.ed.patch().modules[2].params.at("release") == doctest::Approx(1.875));
  g.ui.settle();
  CHECK(g.ui.write_png(std::string(PMO_EVIDENCE_DIR) + "/fine-parameter.png"));
}

TEST_CASE("every Parameter row draws its name on the left and its value on the right, inside the row") {
  Rig g;
  g.ui.click("toolbar/palette");
  g.add("t_osc");
  g.add("t_filter");
  g.add("t_amp");
  const char* titles[] = {kOsc, kFilter, kAmp};
  const ModuleInfo* infos[] = {&uitest::TestOsc::info, &uitest::TestFilter::info, &uitest::TestAmp::info};
  for (int m = 0; m < 3; ++m) {
    const Rect box = g.r(PC::box_name(titles[m]));
    for (const ParamInfo& p : infos[m]->params) {
      const std::string key = std::string(titles[m]) + "/" + p.id;
      INFO(key);
      REQUIRE(g.has("param/" + key));
      REQUIRE(g.has("paramname/" + key));
      REQUIRE(g.has("paramvalue/" + key));
      const Rect row = g.r("param/" + key), name = g.r("paramname/" + key), value = g.r("paramvalue/" + key);
      CHECK(name.x0 >= row.x0);
      CHECK(value.x1 <= row.x1);
      CHECK(name.y0 >= row.y0);
      CHECK(name.y1 <= row.y1);
      CHECK(value.y0 >= row.y0);
      CHECK(value.y1 <= row.y1);
      CHECK(name.x1 < value.x0);
      CHECK(row.x1 <= box.x1);
      CHECK(name.w() >= 6.0f);
      int bright = 0;
      for (int y = int(name.y0); y < int(name.y1); ++y)
        for (int x = int(name.x0); x < int(name.x1); ++x) {
          const Rgba c = g.ui.image().at(x, y);
          if (c.r > 200 && c.g > 200 && c.b > 200) ++bright;
        }
      CHECK(bright >= 8);
    }
  }
  CHECK(g.r("paramname/" + std::string(kAmp) + "/release").w() > 80.0f);
}
