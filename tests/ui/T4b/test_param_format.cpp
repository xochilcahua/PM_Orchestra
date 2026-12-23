// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <inspector/expose.h>
#include <patchbay/param_controls.h>
#include <patchbay/patchbay.h>
#include <pmo/registry.h>
#include <tad/format.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::ModuleDensity;
using pmo::ModuleInfo;
using pmo::ParamInfo;
using pmo::Unit;
using t4btest::Rig;

namespace {

double engine_tolerance(const ParamFormat& format, double engine) {
  const ValueSpec& spec = format.spec;
  if (spec.type == "choice" || spec.type == "int") return 0.5 * format.to_engine;
  const double display = engine * format.to_display;
  const std::string& du = spec.display_unit;
  if (du == "Hz" || du == "semitones" || du == "cents") {
    if (du == "Hz" || (spec.unit == "Semitones" && du == "Hz")) {
      const double hz = spec.unit == "Semitones" ? semitones_to_hz(display) : display;
      const double step = std::fabs(hz) >= 1000.0 ? 10.0 : std::fabs(hz) >= 100.0 ? 0.1 : 0.01;
      if (spec.unit == "Semitones") {
        const double lo = hz_to_semitones(std::max(0.5, hz - 0.5 * step));
        const double hi = hz_to_semitones(std::max(0.5, hz + 0.5 * step));
        return std::max(std::fabs(hi - lo), 0.01);
      }
      return 0.5 * step * format.to_engine;
    }
    if (du == "semitones" || du == "cents") return 0.5 * format.to_engine;
  }
  if (du == "s / ms" || spec.unit == "Seconds") {
    const double sec = display;
    const double step = std::fabs(sec) < 1.0
                            ? (std::fabs(sec) * 1000.0 < 10.0 ? 0.1 : 1.0) / 1000.0
                            : (std::fabs(sec) >= 10.0 ? 0.1 : 0.01);
    return 0.5 * step * format.to_engine + 1e-7;
  }
  if (du == "dB") return 0.05 * format.to_engine + 1e-9;
  if (du == "x" || du == "bits or factor" || du == "octaves" || du == "-" || du.empty())
    return 0.005 * format.to_engine + 1e-9;
  if (du == ": 1") return 0.05 * format.to_engine + 1e-9;
  if (du == "per second") {
    const double step = display >= 1000.0 ? 100.0 : 1.0;
    return 0.5 * step * format.to_engine + 1e-9;
  }
  if (du == "%" || du == "cycle") return 0.5 * format.to_engine + 1e-9;
  return 0.005 * format.to_engine + 1e-9;
}

double sample_value(const ParamInfo& p, int i) {
  const double lo = double(p.min);
  const double hi = double(p.max);
  if (i == 0) return lo;
  if (i == 49) return hi;
  if (i == 25) return std::clamp(double(p.def), lo, hi);
  const double t = double(i) / 49.0;
  return lo + (hi - lo) * t;
}

void type_box_value(Rig& rig, const std::string& base, const std::string& text, bool enter = true) {
  REQUIRE(rig.h().has(base + "/value"));
  const pmo::gui::Rect value = rig.h().rect(base + "/value");
  rig.h().click(value.cx(), value.cy());
  rig.h().settle();
  REQUIRE(rig.h().has(base + "/edit"));
  rig.h().ui().type_text(text);
  rig.h().settle();
  if (enter) {
    rig.h().ui().key(ImGuiKey_Enter, true);
    rig.h().ui().step();
    rig.h().ui().key(ImGuiKey_Enter, false);
  }
  rig.h().settle();
}

}

TEST_CASE("T4b shared format and parse table roundtrips every real Parameter at 50 values") {
  pmo::ensure_builtin_modules();
  size_t checked_params = 0;
  size_t checked_values = 0;
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries()) {
    const ModuleInfo& info = *entry.info;
    for (const ParamInfo& p : info.params) {
      INFO(info.type << "." << p.id);
      ++checked_params;
      if (std::string_view(info.type) == "additive" || std::string_view(info.type) == "analog_osc" ||
          std::string_view(info.type) == "wavetable") {
        if (std::string_view(p.id) == "coarse") {
          CHECK(format_param_value(p, 0.0) == "0 ST");
          CHECK(format_param_value(p, 12.0) == "12 ST");
        }
      }
      if (std::string_view(info.type) == "phaser" && std::string_view(p.id) == "sweep") {
        CHECK(format_param_value(p, 12.0) == "12 ST");
      }
      if (std::string_view(info.type) == "delay" && (std::string_view(p.id) == "low_cut" ||
                                                     std::string_view(p.id) == "high_cut")) {
        double edge = 0.0;
        const std::string shown = format_param_value(p, double(p.id[0] == 'l' ? p.min : p.max));
        CHECK(parse_param_value(p, shown, edge));
        const double want = double(p.id[0] == 'l' ? p.min : p.max);
        CHECK(edge == doctest::Approx(want).epsilon(0.01));
      }
      const ParamFormat format = make_param_format(p);
      for (int i = 0; i < 50; ++i) {
        const double v = sample_value(p, i);
        const std::string inspector_text = format_param_value(p, v);
        const std::string box_text = format_module_value(info, info.type, p, v);
        CHECK(inspector_text == box_text);
        const ValueSpec spec = param_value_spec(info, info.type, p);
        const double display = param_engine_to_display(info.type, p.id, v);
        CHECK(format_spec_value(display, spec) == box_text);
        double parsed = std::numeric_limits<double>::quiet_NaN();
        REQUIRE(parse_param_value(p, inspector_text, parsed));
        CHECK(std::isfinite(parsed));
        CHECK(parsed >= double(p.min) - 1e-4);
        CHECK(parsed <= double(p.max) + 1e-4);
        const double tol = engine_tolerance(format, v);
        CHECK(std::fabs(parsed - v) <= tol + 1e-5);
        const double box_parsed_display = parse_user_typed_value(box_text, spec);
        REQUIRE_FALSE(std::isnan(box_parsed_display));
        const double box_parsed = param_display_to_engine(info.type, p.id, box_parsed_display);
        CHECK(std::fabs(box_parsed - v) <= tol + 1e-5);
        ++checked_values;
      }
    }
  }
  CHECK(checked_params >= 120);
  CHECK(checked_values >= 6000);
}

TEST_CASE("T4b shared parser accepts k K kHz ms s percent dB st ct and other shown units") {
  pmo::ensure_builtin_modules();
  const auto info = [](const char* type) -> const ModuleInfo& {
    return *pmo::Registry::global().find(type)->info;
  };
  const auto param = [&](const char* type, const char* id) -> const ParamInfo& {
    for (const ParamInfo& p : info(type).params)
      if (std::string_view(p.id) == id) return p;
    FAIL("missing parameter");
    return info(type).params[0];
  };
  const ParamInfo& density = param("particles", "density");
  const ParamInfo& shift = param("freq_shifter", "shift");
  const ParamInfo& time = param("delay", "time");
  const ParamInfo& drive = param("drive", "drive");
  const ParamInfo& coarse = param("analog_osc", "coarse");
  const ParamInfo& fine = param("wavetable", "fine");
  const ParamInfo& phase = param("lfo", "phase_offset");
  const ParamInfo& ratio = param("compressor", "low_upper_ratio");
  const ParamInfo& oct = param("strike", "velocity_to_hardness");
  const ParamInfo& crush = param("drive", "crush");
  const ParamInfo& color = param("noise", "color");
  double v = 0.0;
  REQUIRE(parse_param_value(density, "1.5K /S", v));
  CHECK(v == doctest::Approx(1500.0));
  REQUIRE(parse_param_value(density, "2k /s", v));
  CHECK(v == doctest::Approx(2000.0));
  REQUIRE(parse_param_value(density, "750 /S", v));
  CHECK(v == doctest::Approx(750.0));
  REQUIRE(parse_param_value(shift, "1.50 KHZ", v));
  CHECK(v == doctest::Approx(1500.0));
  REQUIRE(parse_param_value(shift, "2.5k", v));
  CHECK(v == doctest::Approx(2500.0));
  REQUIRE(parse_param_value(time, "250 ms", v));
  CHECK(v == doctest::Approx(0.25));
  REQUIRE(parse_param_value(time, "2 s", v));
  CHECK(v == doctest::Approx(2.0));
  REQUIRE(parse_param_value(drive, "-6 dB", v));
  CHECK(v == doctest::Approx(-6.0));
  REQUIRE(parse_param_value(coarse, "12 st", v));
  CHECK(v == doctest::Approx(12.0));
  REQUIRE(parse_param_value(fine, "25 ct", v));
  CHECK(v == doctest::Approx(0.25));
  REQUIRE(parse_param_value(phase, "50 %", v));
  CHECK(v == doctest::Approx(0.5));
  REQUIRE(parse_param_value(ratio, "4.0:1", v));
  CHECK(v == doctest::Approx(4.0));
  REQUIRE(parse_param_value(oct, "2.00 OCT", v));
  CHECK(v == doctest::Approx(2.0));
  REQUIRE(parse_param_value(crush, "8.00 BITS OR FACTOR", v));
  CHECK(v == doctest::Approx(8.0));
  REQUIRE(parse_param_value(color, "2.00 (PINK)", v));
  CHECK(v == doctest::Approx(2.0));
  CHECK(format_param_value(density, 1000.0) == "1.0K /S");
  CHECK(format_param_value(shift, 1500.0) == "1.50 KHZ");
  CHECK(format_param_value(phase, 0.5) == "50 %");
}

TEST_CASE("T4b box value entry commits on change and leaves unchanged text unchanged") {
  t4btest::Rig rig(800, 500);
  rig.show_module("particles", ModuleDensity::Compact);
  const ParamInfo& density = *rig.ed().param_info(1, "density");
  const std::string density_base = "patchbay/box/1/param/density";
  CHECK(format_module_value(*rig.ed().info_of(1), "particles", density, 1000.0) == "1.0K /S");
  CHECK(rig.ed().find_module(1)->params.at("density") == doctest::Approx(1000.0));
  uint64_t rev = rig.ed().edit_revision();
  type_box_value(rig, density_base, "1.0K /S");
  CHECK(rig.ed().find_module(1)->params.at("density") == doctest::Approx(1000.0));
  CHECK(rig.ed().edit_revision() == rev);
  REQUIRE(rig.h().has(density_base + "/value"));
  const pmo::gui::Rect val = rig.h().rect(density_base + "/value");
  rig.h().click(val.cx(), val.cy());
  rig.h().settle();
  REQUIRE(rig.h().has(density_base + "/edit"));
  rig.h().click(760.0f, 460.0f);
  rig.h().settle();
  CHECK_FALSE(rig.h().has(density_base + "/edit"));
  CHECK(rig.ed().find_module(1)->params.at("density") == doctest::Approx(1000.0));
  CHECK(rig.ed().edit_revision() == rev);
  type_box_value(rig, density_base, "1.5K /S");
  CHECK(rig.ed().find_module(1)->params.at("density") == doctest::Approx(1500.0));
  CHECK(rig.ed().edit_revision() > rev);
  rev = rig.ed().edit_revision();
  type_box_value(rig, density_base, "2k /S");
  CHECK(rig.ed().find_module(1)->params.at("density") == doctest::Approx(2000.0));
  CHECK(rig.ed().edit_revision() > rev);

  rig.show_module("freq_shifter", ModuleDensity::Compact);
  rig.ed().set_param(1, "shift", 1500.0);
  rig.h().settle();
  const std::string shift_base = "patchbay/box/1/param/shift";
  CHECK(format_module_value(*rig.ed().info_of(1), "freq_shifter", *rig.ed().param_info(1, "shift"), 1500.0) ==
        "1.50 KHZ");
  rev = rig.ed().edit_revision();
  type_box_value(rig, shift_base, "1.50 KHZ");
  CHECK(rig.ed().find_module(1)->params.at("shift") == doctest::Approx(1500.0));
  CHECK(rig.ed().edit_revision() == rev);
  type_box_value(rig, shift_base, "2.5 KHZ");
  CHECK(rig.ed().find_module(1)->params.at("shift") == doctest::Approx(2500.0));

  rig.show_module("envelope", ModuleDensity::Compact);
  type_box_value(rig, "patchbay/box/1/param/attack", "250 ms");
  CHECK(rig.ed().find_module(1)->params.at("attack") == doctest::Approx(0.25));

  rig.show_module("drive", ModuleDensity::Compact);
  type_box_value(rig, "patchbay/box/1/param/drive", "-6 dB");
  CHECK(rig.ed().find_module(1)->params.at("drive") == doctest::Approx(-6.0));

  rig.show_module("analog_osc", ModuleDensity::Compact);
  type_box_value(rig, "patchbay/box/1/param/coarse", "12 st");
  CHECK(rig.ed().find_module(1)->params.at("coarse") == doctest::Approx(12.0));

  rig.show_module("wavetable", ModuleDensity::Compact);
  type_box_value(rig, "patchbay/box/1/param/fine", "25 ct");
  CHECK(rig.ed().find_module(1)->params.at("fine") == doctest::Approx(0.25));
}
