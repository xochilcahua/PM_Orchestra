// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/module_box.h>
#include <patchbay/param_controls.h>
#include <patchbay/patchbay.h>
#include <pmo/registry.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::ModuleDensity;
using pmo::ParamInfo;
using pmo::PatchModule;
using pmo::Unit;
using t4btest::Rig;
using t4btest::check_px;
using t4btest::count_near;
using t4btest::find_param;
using t4btest::has_prefix;
using t4btest::inside;
using t4btest::rgba_eq;
using t4btest::rgba_near;

namespace {

std::vector<std::string> param_names(const t4btest::Harness& h, const std::string& prefix) {
  std::vector<std::string> out;
  for (const std::string& n : h.names())
    if (n.rfind(prefix, 0) == 0) out.push_back(n);
  return out;
}

bool box_main_visible_default(std::string_view type, std::string_view param) {
  return !(type == "filter" && param == "gain");
}

}

TEST_CASE("T4b every Module renders EXP, CMP and MIN with real ports, header marks and main controls") {
  pmo::ensure_builtin_modules();
  t4btest::Rig rig(1200, 900);
  const Rect viewport{0.0f, 0.0f, 1200.0f, 900.0f};
  const std::vector<std::string> types = {"note_in",   "voice_mix", "audio_in",    "audio_out", "envelope",
                                          "lfo",       "analog_osc", "wavetable",  "operator",  "additive",
                                          "noise",     "strike",    "string",      "particles",   "modal",     "blown",
                                          "filter",    "analog_filter", "eq",     "drive",     "chorus",
                                          "phaser",    "freq_shifter", "delay",   "reverb",    "compressor",
                                          "vca",       "mixer",     "math",       "range",     "compare",
                                          "hold",      "slew",      "comb",       "function",  "convert",
                                          "values",    "accumulate", "statistics", "logic",    "select",
                                          "route",     "edge",      "chance",     "clock",     "transport",
                                          "divider",   "counter",   "timer",      "rhythm",    "gate_length",
                                          "gate_delay", "random",   "quantizer",  "follower",  "table",
                                          "one_pole",  "crossfade", "pan",        "mid_side",
                                          "curve",     "sequencer", "segments",   "expression",
                                          "cc_in",     "scope",     "meter"};
  for (const std::string& type : types) {
    const pmo::ModuleInfo& info = *pmo::Registry::global().find(type)->info;
    for (ModuleDensity density : {ModuleDensity::Expanded, ModuleDensity::Compact, ModuleDensity::Minimal}) {
      INFO(type << " density " << int(density));
      rig.show_module(type, density);
      rig.fit();
      const std::string box_name = "patchbay/box/1";
      REQUIRE(rig.h().has(box_name));
      const Rect box = rig.h().rect(box_name);
      CHECK(inside(box, viewport));
      CHECK(inside(rig.h().rect(box_name + "/header"), box));
      CHECK(inside(rig.h().rect(box_name + "/header/icon"), rig.h().rect(box_name + "/header")));
      CHECK(inside(rig.h().rect(box_name + "/header/title"), rig.h().rect(box_name + "/header")));
      CHECK(inside(rig.h().rect(box_name + "/body"), box));
      CHECK(rig.h().has(box_name + "/header/density"));
      const bool has_editor = module_has_editor(type);
      CHECK(rig.h().has(box_name + "/header/editor") == has_editor);
      CHECK(rig.h().has(box_name + "/header/voice_tag") == (type == "voice_mix"));
      CHECK_FALSE(rig.h().has(box_name + "/header/error"));
      CHECK_FALSE(rig.h().has(box_name + "/header/bypass_tag"));
      CHECK_FALSE(rig.h().has(box_name + "/header/selected_dot"));

      size_t non_choice = 0;
      for (const ParamInfo& p : info.params)
        if (p.unit != Unit::Choice) ++non_choice;
      for (const pmo::PortInfo& port : info.inlets) {
        const std::string pin = box_name + "/port/inlet/" + port.id;
        REQUIRE(rig.h().has(pin));
        const Rect r = rig.h().rect(pin);
        CHECK(r.cx() >= box.x0 - 0.01f);
        CHECK(r.cx() <= box.x1 + 0.01f);
        CHECK(rig.h().has(box_name + "/port_row/inlet/" + port.id));
      }
      for (const pmo::PortInfo& port : info.outlets) {
        const std::string pin = box_name + "/port/outlet/" + port.id;
        REQUIRE(rig.h().has(pin));
        const Rect r = rig.h().rect(pin);
        CHECK(r.cx() >= box.x0 - 0.01f);
        CHECK(r.cx() <= box.x1 + 0.01f);
        CHECK(rig.h().has(box_name + "/port_row/outlet/" + port.id));
      }
      for (const ParamInfo& p : info.params) {
        const std::string pin = box_name + "/port/param/" + p.id;
        if (p.unit == Unit::Choice) {
          CHECK_FALSE(rig.h().has(pin));
        } else {
          REQUIRE(rig.h().has(pin));
          const Rect r = rig.h().rect(pin);
          CHECK(r.cx() >= box.x0 - 0.01f);
          CHECK(r.cx() <= box.x1 + 0.01f);
          CHECK(rig.h().has(box_name + "/port_row/param/" + p.id));
        }
      }
      CHECK(non_choice <= info.params.size());

      if (type == "note_in") {
        CHECK(info.outlets.size() == 9);
        CHECK(rig.h().has(box_name + "/port/outlet/pitch_bend"));
        CHECK(rig.h().has(box_name + "/port/outlet/mod_wheel"));
        CHECK(rig.h().has(box_name + "/port/outlet/expression"));
      }

      const std::string param_prefix = box_name + "/param/";
      if (density == ModuleDensity::Minimal) {
        CHECK_FALSE(has_prefix(rig.h().names(), param_prefix));
      } else {
        size_t expected_controls = 0;
        size_t table_controls = 0;
        for (const MainParamSpec& spec : main_param_specs()) {
          if (std::string_view(spec.type) != type) continue;
          ++table_controls;
          if (!box_main_visible_default(type, spec.param)) continue;
          ++expected_controls;
          const std::string base = param_prefix + spec.param;
          INFO(base);
          REQUIRE(rig.h().has(base));
          CHECK(inside(rig.h().rect(base), box));
          CHECK(rig.h().has(base + "/label"));
          if (density == ModuleDensity::Compact) CHECK(rig.h().has(base + "/row"));
        }
        CHECK(static_cast<bool>(expected_controls > 0 || table_controls == 0));
      }
    }
  }
}

TEST_CASE("T4b box tokens, pins, selection, voice tag, label and region geometry") {
  t4btest::Rig rig(800, 500);
  rig.show_module("vca", ModuleDensity::Expanded);
  const ColorTokens& col = rig.h().theme().colors().color;
  const Rect box = rig.h().rect("patchbay/box/1");
  const Rect header = rig.h().rect("patchbay/box/1/header");
  const Rect body = rig.h().rect("patchbay/box/1/body");
  CHECK(box.x0 == doctest::Approx(60.0f));
  CHECK(box.y0 == doctest::Approx(80.0f));
  CHECK(box.w() == doctest::Approx(176.0f));
  CHECK(header.x0 == doctest::Approx(box.x0 + 1.0f));
  CHECK(header.y0 == doctest::Approx(box.y0 + 1.0f));
  CHECK(header.h() == doctest::Approx(26.0f));
  CHECK(header.x1 == doctest::Approx(box.x1 - 1.0f));
  CHECK(body.y0 == doctest::Approx(header.y1));
  CHECK(body.y1 == doctest::Approx(box.y1 - 1.0f));
  CHECK(inside(header, box));
  CHECK(inside(body, box));
  check_px(rig.h(), int(box.x0), int(box.y0 + box.h() * 0.5f), col.border);
  check_px(rig.h(), int(header.x0 + header.w() * 0.5f), int(header.y0 + 3.0f), col.module_header_bg);
  check_px(rig.h(), int(body.x1 - 4.0f), int(body.y1 - 4.0f), col.panel);

  const Rect in_pin = rig.h().rect("patchbay/box/1/port/inlet/in");
  const Rect gain_pin = rig.h().rect("patchbay/box/1/port/param/gain");
  check_px(rig.h(), int(in_pin.cx()), int(in_pin.cy()), col.panel);
  check_px(rig.h(), int(gain_pin.cx()), int(gain_pin.cy()), col.panel);
  CHECK(count_near(rig.h(), in_pin, col.border, 20) > 0);
  CHECK(count_near(rig.h(), gain_pin, col.border, 20) > 0);

  rig.bay().set_selected_modules({1});
  rig.h().settle();
  REQUIRE(rig.h().has("patchbay/box/1/header/selected_dot"));
  const Rect dot = rig.h().rect("patchbay/box/1/header/selected_dot");
  CHECK(inside(dot, header));
  check_px(rig.h(), int(dot.cx()), int(dot.cy()), col.accent);
  CHECK(count_near(rig.h(), {box.x0 - 6.0f, box.y0 - 6.0f, box.x0 + 3.0f, box.y0 + 3.0f}, col.accent, 0) > 0);
  rig.bay().clear_selection();
  rig.h().settle();
  CHECK_FALSE(rig.h().has("patchbay/box/1/header/selected_dot"));

  rig.show_module("voice_mix", ModuleDensity::Expanded);
  REQUIRE(rig.h().has("patchbay/box/1/header/voice_tag"));
  const Rect vh = rig.h().rect("patchbay/box/1/header");
  CHECK(inside(rig.h().rect("patchbay/box/1/header/voice_tag"), vh));
  check_px(rig.h(), int(vh.x0 + 20.0f), int(vh.y1 - 1.0f), col.accent);

  rig.load_fixture("label.json");
  REQUIRE(rig.bay().find_box(1) != nullptr);
  CHECK(rig.bay().find_box(1)->title == "MY VCA");

  rig.load_fixture("small.json");
  REQUIRE(rig.ed().add_cable(1, "out", 2, "", "drive"));
  rig.h().settle();
  const Rect circle = rig.h().rect("patchbay/box/2/port/inlet/in");
  const Rect diamond = rig.h().rect("patchbay/box/2/port/param/drive");
  check_px(rig.h(), int(circle.cx()), int(circle.cy()), col.ink);
  check_px(rig.h(), int(diamond.cx()), int(diamond.cy()), col.ink);
  check_px(rig.h(), int(circle.cx() + 2.0f), int(circle.cy() + 2.0f), col.ink);
  check_px(rig.h(), int(diamond.cx() + 3.0f), int(diamond.cy() + 3.0f), col.panel);
}

TEST_CASE("T4b editor marks, bypass appearance and error appearance come from real state") {
  t4btest::Rig rig(800, 500);
  for (const char* type : {"wavetable", "modal", "eq", "compressor"}) {
    rig.show_module(type, ModuleDensity::Expanded);
    REQUIRE(rig.h().has("patchbay/box/1/header/editor"));
    CHECK_FALSE(rig.h().has("patchbay/box/1/header/error"));
  }
  uint32_t opened = 0;
  rig.bay().set_on_open_editor([&](uint32_t id) { opened = id; });
  rig.show_module("wavetable", ModuleDensity::Expanded);
  rig.h().click("patchbay/box/1/header/editor");
  rig.h().settle();
  CHECK(opened == 1);
  int opened_calls = 0;
  rig.bay().set_on_open_editor([&](uint32_t id) {
    REQUIRE(id == 1);
    ++opened_calls;
  });
  rig.show_module("wavetable", ModuleDensity::Expanded);
  const Rect wh = rig.h().rect("patchbay/box/1/header");
  rig.h().double_click(wh.x0 + wh.w() * 0.5f, wh.cy());
  rig.h().settle();
  CHECK(opened_calls == 1);
  opened_calls = 0;
  rig.show_module("wavetable", ModuleDensity::Expanded);
  const Rect wb = rig.h().rect("patchbay/box/1");
  rig.h().double_click(wb.x1 - 8.0f, wb.y1 - 6.0f);
  rig.h().settle();
  CHECK(opened_calls == 1);
  opened_calls = 0;
  rig.show_module("eq", ModuleDensity::Expanded);
  rig.ed().set_param(1, "low_gain", 4.0);
  rig.h().settle();
  const Rect ksvg = rig.h().rect("patchbay/box/1/param/low_gain/svg");
  rig.h().double_click(ksvg.cx(), ksvg.cy());
  rig.h().settle();
  CHECK(opened_calls == 0);
  CHECK(rig.ed().find_module(1)->params.at("low_gain") == doctest::Approx(0.0));
  rig.show_module("vca", ModuleDensity::Expanded);
  CHECK_FALSE(rig.h().has("patchbay/box/1/header/editor"));

  rig.load_fixture("bypass.json");
  const ColorTokens& col = rig.h().theme().colors().color;
  REQUIRE(rig.h().has("patchbay/box/1/header/bypass_tag"));
  const Rect bb = rig.h().rect("patchbay/box/1");
  const Rect bh = rig.h().rect("patchbay/box/1/header");
  check_px(rig.h(), int(bb.x0), int(bb.y0 + bb.h() * 0.5f), col.border_disabled);
  check_px(rig.h(), int(bh.x0 + bh.w() * 0.5f), int(bh.y0 + 3.0f), col.border_subtle);
  rig.bay().set_selected_modules({1});
  rig.h().settle();
  CHECK_FALSE(rig.h().has("patchbay/box/1/header/selected_dot"));
  CHECK_FALSE(rig.h().has("patchbay/box/2/header/bypass_tag"));

  rig.show_module("vca", ModuleDensity::Expanded);
  const float normal_h = rig.h().rect("patchbay/box/1").h();
  rig.bay().set_module_error(1, "DSP GUARD: INVALID AUDIO OUTPUT");
  rig.h().settle();
  REQUIRE(rig.h().has("patchbay/box/1/error_bar"));
  REQUIRE(rig.h().has("patchbay/box/1/header/error"));
  const Rect eb = rig.h().rect("patchbay/box/1");
  const Rect eh = rig.h().rect("patchbay/box/1/header");
  const Rect ebar = rig.h().rect("patchbay/box/1/error_bar");
  CHECK(eb.h() > normal_h);
  check_px(rig.h(), int(eb.x0), int(eb.y0 + eb.h() * 0.5f), col.status_error);
  check_px(rig.h(), int(eh.x0 + eh.w() * 0.5f), int(eh.y0 + 3.0f), col.status_error);
  CHECK(count_near(rig.h(), ebar, col.status_error, 10) > 0);
  CHECK(rig.h().rect("patchbay/box/1/body").y1 == doctest::Approx(eb.y1 - 1.0f));
  rig.bay().clear_module_error(1);
  rig.h().settle();
  CHECK_FALSE(rig.h().has("patchbay/box/1/error_bar"));
  CHECK(rig.h().rect("patchbay/box/1").h() == doctest::Approx(normal_h));

  rig.show_module("wavetable", ModuleDensity::Expanded);
  rig.bay().set_module_error(1, "DSP GUARD: INVALID AUDIO OUTPUT");
  rig.h().settle();
  CHECK_FALSE(rig.h().has("patchbay/box/1/header/editor"));
  CHECK(rig.h().has("patchbay/box/1/header/error"));

  rig.load_fixture("bypass.json");
  rig.bay().set_module_error(1, "DSP GUARD: INVALID AUDIO OUTPUT");
  rig.h().settle();
  REQUIRE(rig.h().has("patchbay/box/1/header/bypass_tag"));
  REQUIRE(rig.h().has("patchbay/box/1/header/error"));
  const Rect be = rig.h().rect("patchbay/box/1/header");
  check_px(rig.h(), int(be.x0 + be.w() * 0.5f), int(be.y0 + 3.0f), col.border_subtle);
  check_px(rig.h(), int(rig.h().rect("patchbay/box/1").x0), int(rig.h().rect("patchbay/box/1").cy()),
           col.border_disabled);
}

TEST_CASE("T4b density control cycles EXP CMP MIN, saves the real density and keeps Parameters") {
  t4btest::Rig rig(800, 500);
  rig.show_module("vca", ModuleDensity::Expanded);
  rig.ed().set_param(1, "gain", 0.5);
  rig.h().settle();
  const float exp_h = rig.h().rect("patchbay/box/1").h();
  REQUIRE(rig.h().has("patchbay/box/1/param/gain"));
  rig.h().click("patchbay/box/1/header/density");
  rig.h().settle();
  REQUIRE(rig.ed().find_module(1)->density.has_value());
  CHECK(*rig.ed().find_module(1)->density == ModuleDensity::Compact);
  CHECK(rig.ed().save().find("\"density\": \"cmp\"") != std::string::npos);
  CHECK(rig.h().has("patchbay/box/1/param/gain"));
  CHECK(rig.h().has("patchbay/box/1/param/gain/row"));
  CHECK(rig.h().rect("patchbay/box/1").h() < exp_h);
  rig.h().click("patchbay/box/1/header/density");
  rig.h().settle();
  CHECK(*rig.ed().find_module(1)->density == ModuleDensity::Minimal);
  CHECK_FALSE(has_prefix(rig.h().names(), "patchbay/box/1/param/"));
  CHECK(rig.h().rect("patchbay/box/1").h() < exp_h);
  rig.h().click("patchbay/box/1/header/density");
  rig.h().settle();
  CHECK(*rig.ed().find_module(1)->density == ModuleDensity::Expanded);
  CHECK(rig.ed().find_module(1)->params.at("gain") == doctest::Approx(0.5));
  CHECK(rig.h().has("patchbay/box/1/param/gain"));
  CHECK(rig.h().rect("patchbay/box/1").h() == doctest::Approx(exp_h));
}

TEST_CASE("T4b parameter controls edit real values through knob, fader, switcher, dropdown and stepper") {
  t4btest::Rig rig(800, 500);
  rig.show_module("vca", ModuleDensity::Expanded);
  {
    const Rect svg = rig.h().rect("patchbay/box/1/param/gain/svg");
    rig.h().drag(svg.cx(), svg.cy(), svg.cx(), svg.cy() - 40.0f, 0, 10);
    CHECK(rig.ed().find_module(1)->params.at("gain") > doctest::Approx(0.15));
    CHECK(rig.ed().find_module(1)->params.at("gain") <= doctest::Approx(1.0));
  }

  rig.show_module("mixer", ModuleDensity::Expanded);
  {
    const Rect thumb = rig.h().rect("patchbay/box/1/param/level1/thumb");
    rig.h().drag(thumb.cx(), thumb.cy(), thumb.cx(), thumb.cy() + 80.0f, 0, 10);
    CHECK(rig.ed().find_module(1)->params.at("level1") < doctest::Approx(-1.0));
  }

  rig.show_module("analog_filter", ModuleDensity::Expanded);
  {
    rig.h().click("patchbay/box/1/param/model/seg/1");
    CHECK(rig.ed().find_module(1)->params.at("model") == doctest::Approx(1.0));
    rig.h().click("patchbay/box/1/param/model/seg/2");
    CHECK(rig.ed().find_module(1)->params.at("model") == doctest::Approx(2.0));
  }

  rig.show_module("filter", ModuleDensity::Expanded);
  {
    CHECK_FALSE(rig.h().has("patchbay/box/1/param/gain"));
    rig.h().click("patchbay/box/1/param/response");
    rig.h().settle();
    REQUIRE(rig.h().has("patchbay/box/1/param/response/option/6"));
    rig.h().click("patchbay/box/1/param/response/option/6");
    rig.h().settle();
    CHECK(rig.ed().find_module(1)->params.at("response") == doctest::Approx(6.0));
    REQUIRE(rig.h().has("patchbay/box/1/param/gain"));
    const Rect track = rig.h().rect("patchbay/box/1/param/gain/track");
    rig.h().drag(track.x0 + track.w() * 0.78f, track.cy(), track.x0 + track.w() * 0.85f, track.cy(), 0, 5);
    CHECK(rig.ed().find_module(1)->params.at("gain") > doctest::Approx(0.5));
    rig.h().click("patchbay/box/1/param/response");
    rig.h().settle();
    REQUIRE(rig.h().has("patchbay/box/1/param/response/option/0"));
    rig.h().click("patchbay/box/1/param/response/option/0");
    rig.h().settle();
    CHECK(rig.ed().find_module(1)->params.at("response") == doctest::Approx(0.0));
    CHECK_FALSE(rig.h().has("patchbay/box/1/param/gain"));
  }

  rig.show_module("analog_osc", ModuleDensity::Expanded);
  {
    rig.h().click("patchbay/box/1/param/unison/plus");
    CHECK(rig.ed().find_module(1)->params.at("unison") == doctest::Approx(1.0));
    rig.h().click("patchbay/box/1/param/unison/minus");
    CHECK(rig.ed().find_module(1)->params.at("unison") == doctest::Approx(0.0));
    rig.h().click("patchbay/box/1/param/unison/val");
    REQUIRE(rig.h().has("patchbay/box/1/param/unison/input"));
    rig.h().submit_text("5");
    CHECK(rig.ed().find_module(1)->params.at("unison") == doctest::Approx(4.0));
  }
}

TEST_CASE("T4b disabled controls reject edits and Wavetable Fine maps cents to real Semitones") {
  t4btest::Rig rig(800, 500);
  rig.show_module("strike", ModuleDensity::Expanded);
  {
    const Rect svg = rig.h().rect("patchbay/box/1/param/length/svg");
    rig.h().drag(svg.cx(), svg.cy(), svg.cx(), svg.cy() - 40.0f, 0, 10);
    CHECK(rig.ed().find_module(1)->params.at("length") == doctest::Approx(0.01));
    rig.h().click("patchbay/box/1/param/model/seg/1");
    CHECK(rig.ed().find_module(1)->params.at("model") == doctest::Approx(1.0));
    rig.h().settle();
    const Rect svg2 = rig.h().rect("patchbay/box/1/param/length/svg");
    rig.h().drag(svg2.cx(), svg2.cy(), svg2.cx(), svg2.cy() - 40.0f, 0, 10);
    CHECK(rig.ed().find_module(1)->params.at("length") != doctest::Approx(0.01));
  }

  rig.show_module("lfo", ModuleDensity::Expanded);
  {
    const Rect rate_svg = rig.h().rect("patchbay/box/1/param/rate/svg");
    rig.h().drag(rate_svg.cx(), rate_svg.cy(), rate_svg.cx(), rate_svg.cy() - 30.0f, 0, 8);
    CHECK(rig.ed().find_module(1)->params.at("rate") != doctest::Approx(1.0));
  }
  rig.show_module("lfo", ModuleDensity::Expanded);
  {
    rig.h().click("patchbay/box/1/param/sync/seg/1");
    CHECK(rig.ed().find_module(1)->params.at("sync") == doctest::Approx(1.0));
    rig.h().settle();
    const Rect rate_svg = rig.h().rect("patchbay/box/1/param/rate/svg");
    rig.h().drag(rate_svg.cx(), rate_svg.cy(), rate_svg.cx(), rate_svg.cy() - 30.0f, 0, 8);
    CHECK(rig.ed().find_module(1)->params.at("rate") == doctest::Approx(1.0));
    rig.h().click("patchbay/box/1/param/division");
    rig.h().settle();
    REQUIRE(rig.h().has("patchbay/box/1/param/division/option/4"));
    rig.h().click("patchbay/box/1/param/division/option/4");
    rig.h().settle();
    CHECK(rig.ed().find_module(1)->params.at("division") == doctest::Approx(4.0));
    rig.h().click("patchbay/box/1/param/sync/seg/0");
    rig.h().settle();
    const Rect rate_svg2 = rig.h().rect("patchbay/box/1/param/rate/svg");
    rig.h().drag(rate_svg2.cx(), rate_svg2.cy(), rate_svg2.cx(), rate_svg2.cy() - 30.0f, 0, 8);
    CHECK(rig.ed().find_module(1)->params.at("rate") != doctest::Approx(1.0));
  }

  rig.show_module("wavetable", ModuleDensity::Expanded);
  {
    const pmo::ModuleInfo& info = *pmo::Registry::global().find("wavetable")->info;
    const ParamInfo& fine = *find_param(info, "fine");
    REQUIRE(rig.h().has("patchbay/box/1/param/fine"));
    REQUIRE(rig.h().has("patchbay/box/1/param/fine/value"));
    CHECK(format_module_value(info, "wavetable", fine, 0.0) == "0 CT");
    const Rect val = rig.h().rect("patchbay/box/1/param/fine/value");
    rig.h().click(val.cx(), val.cy());
    REQUIRE(rig.h().has("patchbay/box/1/param/fine/edit"));
    rig.h().submit_text("50");
    CHECK(rig.ed().find_module(1)->params.at("fine") == doctest::Approx(0.5));
    CHECK(format_module_value(info, "wavetable", fine, rig.ed().find_module(1)->params.at("fine")) == "50 CT");
    rig.ed().set_param(1, "fine", 0.25);
    rig.h().settle();
    const Rect val2 = rig.h().rect("patchbay/box/1/param/fine/value");
    rig.h().click(val2.cx(), val2.cy());
    REQUIRE(rig.h().has("patchbay/box/1/param/fine/edit"));
    rig.h().submit_text("200");
    CHECK(rig.ed().find_module(1)->params.at("fine") == doctest::Approx(0.25));
    CHECK(rig.ed().find_module(1)->params.at("fine") >= doctest::Approx(-1.0));
    CHECK(rig.ed().find_module(1)->params.at("fine") <= doctest::Approx(1.0));
    rig.ed().set_param(1, "fine", -1.0);
    rig.h().settle();
    CHECK(format_module_value(info, "wavetable", fine, rig.ed().find_module(1)->params.at("fine")) == "-100 CT");
  }
}

TEST_CASE("T4b compact rows share label and readout columns with no clipped text") {
  pmo::ensure_builtin_modules();
  t4btest::Rig rig(800, 500);
  const std::vector<std::string> types = {"note_in",   "voice_mix", "audio_in",    "audio_out", "envelope",
                                          "lfo",       "analog_osc", "wavetable",  "operator",  "additive",
                                          "noise",     "strike",    "string",      "particles",   "modal",     "blown",
                                          "filter",    "analog_filter", "eq",     "drive",     "chorus",
                                          "phaser",    "freq_shifter", "delay",   "reverb",    "compressor",
                                          "vca",       "mixer",     "math",       "range",     "compare",
                                          "hold",      "slew",      "comb",       "function",  "convert",
                                          "values",    "accumulate", "statistics", "logic",    "select",
                                          "route",     "edge",      "chance",     "clock",     "transport",
                                          "divider",   "counter",   "timer",      "rhythm",    "gate_length",
                                          "gate_delay", "random",   "quantizer",  "follower",  "table",
                                          "one_pole",  "crossfade", "pan",        "mid_side",
                                          "curve",     "sequencer", "segments",   "expression",
                                          "cc_in",     "scope",     "meter"};
  const auto upper = [](std::string_view text) {
    std::string out(text);
    for (char& c : out)
      if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return out;
  };
  for (const std::string& type : types) {
    INFO(type);
    const pmo::ModuleInfo& info = *pmo::Registry::global().find(type)->info;
    const auto visible = [&](const ParamInfo& p) {
      for (const MainParamSpec& spec : main_param_specs())
        if (std::string_view(spec.type) == type && std::string_view(spec.param) == p.id) {
          if (type == "filter" && std::string_view(p.id) == "gain") {
            const auto it = rig.ed().find_module(1)->params.find("response");
            return it != rig.ed().find_module(1)->params.end() && std::llround(it->second) == 6;
          }
          return true;
        }
      return false;
    };
    const auto check_columns = [&] {
      std::vector<Rect> labels;
      std::vector<Rect> values;
      std::vector<Rect> controls;
      std::vector<Rect> tracks;
      const float label_font = rig.h().theme().font_size(FontSize::Micro);
      for (const ParamInfo& p : info.params) {
        if (!visible(p)) continue;
        const std::string base = "patchbay/box/1/param/" + std::string(p.id);
        REQUIRE(rig.h().has(base + "/label"));
        const Rect label = rig.h().rect(base + "/label");
        labels.push_back(label);
        const std::string label_text = upper(p.label != nullptr ? p.label : p.id);
        const float lw = rig.h().fonts().mono->CalcTextSizeA(label_font, FLT_MAX, 0.0f, label_text.c_str()).x;
        INFO(base << " label " << label_text);
        CHECK(label.w() >= lw - 0.05f);
        if (p.unit == Unit::Choice) continue;
        REQUIRE(rig.h().has(base + "/value"));
        const Rect value = rig.h().rect(base + "/value");
        values.push_back(value);
        const auto it = rig.ed().find_module(1)->params.find(p.id);
        const double engine = it == rig.ed().find_module(1)->params.end() ? double(p.def) : it->second;
        const std::string value_text = format_module_value(info, type, p, engine);
        const float vw = rig.h().fonts().mono_bold->CalcTextSizeA(label_font, FLT_MAX, 0.0f, value_text.c_str()).x;
        INFO(base << " value " << value_text);
        CHECK(value.w() >= vw - 0.05f);
        REQUIRE(rig.h().has(base));
        REQUIRE(rig.h().has(base + "/track"));
        const Rect control = rig.h().rect(base);
        const Rect track = rig.h().rect(base + "/track");
        controls.push_back(control);
        tracks.push_back(track);
      }
      for (const Rect& l : labels) {
        CHECK(l.x0 == doctest::Approx(labels.front().x0));
        CHECK(l.w() == doctest::Approx(labels.front().w()));
      }
      for (const Rect& v : values) {
        CHECK(v.x0 == doctest::Approx(values.front().x0));
        CHECK(v.w() == doctest::Approx(values.front().w()));
      }
      for (const Rect& c : controls) {
        CHECK(c.x0 == doctest::Approx(controls.front().x0));
        CHECK(c.x1 == doctest::Approx(controls.front().x1));
      }
      for (const Rect& t : tracks) {
        CHECK(t.x0 == doctest::Approx(tracks.front().x0));
        CHECK(t.x1 == doctest::Approx(tracks.front().x1));
      }
    };

    rig.show_module(type, ModuleDensity::Compact);
    check_columns();
    if (type == "filter") {
      rig.ed().set_param(1, "response", 6.0);
      rig.h().settle();
      check_columns();
    }
    for (const MainParamSpec& spec : main_param_specs()) {
      if (std::string_view(spec.type) != type) continue;
      if (type == "filter" && std::string_view(spec.param) == "gain") {
        rig.ed().set_param(1, "response", 6.0);
        rig.h().settle();
      }
      const ParamInfo* p = find_param(info, spec.param);
      REQUIRE(p != nullptr);
      if (p->unit == Unit::Choice) continue;
      rig.ed().set_param(1, p->id, double(p->min));
      rig.h().settle();
      check_columns();
      rig.ed().set_param(1, p->id, double(p->max));
      rig.h().settle();
      check_columns();
    }
  }
}

TEST_CASE("T4b idle redraw: module boxes produce no draw-list changes over 30 idle ticks") {
  t4btest::Rig rig(800, 500);
  REQUIRE(rig.load_fixture("multi_density.json"));
  rig.fit();
  const uint64_t last = rig.h().ui().draw_hash();
  int changed = 0;
  for (int i = 0; i < 30; ++i) {
    rig.h().step();
    if (rig.h().ui().draw_hash() != last) ++changed;
  }
  CHECK(changed == 0);
}
