// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <patchbay/param_controls.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/format.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::ModuleDensity;
using pmo::ModuleInfo;
using pmo::ParamInfo;
using pmo::PatchModule;
using pmo::Unit;
using t4btest::find_param;
using t4btest::slurp;
using t4btest::fixture_path;

namespace {

std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

const std::map<std::string, std::vector<std::string>>& expected_main() {
  static const std::map<std::string, std::vector<std::string>> m = {
      {"note_in", {}},
      {"voice_mix", {"max_tail"}},
      {"audio_in", {}},
      {"audio_out", {"gain"}},
      {"envelope", {"delay", "attack", "decay", "sustain", "release"}},
      {"lfo", {"shape", "rate", "sync", "division"}},
      {"analog_osc", {"coarse", "shape", "pulse_width", "unison"}},
      {"wavetable", {"frame", "warp_model", "warp_amount", "coarse", "fine"}},
      {"operator", {"ratio", "level", "feedback", "warp_model"}},
      {"additive", {"model", "centroid", "slope", "bumps"}},
      {"noise", {"color", "density", "rate"}},
      {"strike", {"model", "hardness", "length", "level"}},
      {"string", {"pitch", "decay", "brightness", "position", "buzz", "bow_speed", "bow_force"}},
      {"particles", {"density", "decay", "grain", "level"}},
      {"modal", {"pitch", "decay", "damping", "position"}},
      {"blown", {"model", "pitch", "breath", "tension"}},
      {"filter", {"response", "slope", "cutoff", "resonance", "gain"}},
      {"analog_filter", {"model", "cutoff", "resonance", "drive"}},
      {"eq", {"low_gain", "bell1_gain", "bell2_gain", "high_gain"}},
      {"drive", {"model", "drive", "bias", "level"}},
      {"chorus", {"model", "rate", "amount", "mix"}},
      {"phaser", {"center", "feedback", "rate", "mix"}},
      {"freq_shifter", {"shift", "feedback", "mix"}},
      {"delay", {"time", "division", "feedback", "mix"}},
      {"reverb", {"model", "size", "decay", "mix"}},
      {"compressor", {"bands", "attack", "release", "output_gain", "mix"}},
      {"vca", {"gain"}},
      {"mixer", {"level1", "level2", "level3", "level4"}},
      {"math", {"model", "value"}},
      {"range", {"model", "in_low", "in_high", "out_low", "out_high"}},
      {"compare", {"model", "value", "width"}},
      {"hold", {"model"}},
      {"slew", {"model", "rise", "fall"}},
      {"comb", {"model", "pitch", "feedback"}},
      {"function", {"model"}},
      {"convert", {"model"}},
      {"values", {"value1", "value2", "value3", "value4"}},
      {"accumulate", {"model", "limit", "low", "high"}},
      {"statistics", {"model", "window"}},
      {"logic", {"model"}},
      {"select", {"select", "model"}},
      {"route", {"select", "model"}},
      {"edge", {"threshold", "amount"}},
      {"chance", {"chance"}},
      {"clock", {"sync", "rate", "division", "swing"}},
      {"transport", {}},
      {"divider", {"model", "amount", "offset"}},
      {"counter", {"length", "step", "limit"}},
      {"timer", {}},
      {"rhythm", {"steps", "hits", "rotate"}},
      {"gate_length", {"model", "length"}},
      {"gate_delay", {"time"}},
      {"random", {"model", "rate", "amount", "length", "change"}},
      {"quantizer", {"scale", "root", "transpose"}},
      {"follower", {"model", "attack", "release", "gain"}},
      {"table", {"model", "length", "position_offset", "read"}},
      {"one_pole", {"model", "cutoff"}},
      {"crossfade", {"mix", "model"}},
      {"pan", {"pan", "model"}},
      {"mid_side", {"model", "width"}},
      {"curve", {"model", "outside"}},
      {"sequencer", {"model", "steps", "gate_length", "offset"}},
      {"segments", {"model", "rate", "velocity_amount"}},
      {"expression", {"x", "y"}},
      {"cc_in", {"cc", "channel", "resolution", "smooth"}},
      {"scope", {"voice", "time", "trigger", "level", "scale", "hold"}},
      {"meter", {"voice", "scale", "hold"}},
  };
  return m;
}

PatchModule module_with(const ModuleInfo& info, std::initializer_list<std::pair<const char*, double>> values = {}) {
  PatchModule m;
  m.id = 1;
  m.type = info.type;
  for (const ParamInfo& p : info.params) m.params[p.id] = double(p.def);
  for (const auto& kv : values) m.params[kv.first] = kv.second;
  return m;
}

}

TEST_CASE("T4b registry: exactly the 67 built Modules appear and hidden Modules are absent") {
  pmo::ensure_builtin_modules();
  std::set<std::string> types;
  for (const pmo::RegistryEntry& e : pmo::Registry::global().entries()) types.insert(e.info->type);
  CHECK(types.size() == 67);
  CHECK(types == std::set<std::string>({"note_in", "voice_mix", "audio_in", "audio_out", "envelope", "lfo",
                                        "analog_osc", "wavetable", "operator", "additive", "noise", "strike",
                                        "string", "particles", "modal", "blown", "filter", "analog_filter", "eq", "drive",
                                        "chorus", "phaser", "freq_shifter", "delay", "reverb", "compressor", "vca",
                                        "mixer", "math", "range", "compare", "hold", "slew", "comb", "function",
                                        "convert", "values", "accumulate", "statistics", "logic", "select",
                                        "route", "edge", "chance", "clock", "transport", "divider", "counter",
                                        "timer", "rhythm", "gate_length", "gate_delay", "random", "quantizer",
                                        "follower", "table", "one_pole", "crossfade", "pan", "mid_side",
                                        "curve", "sequencer", "segments", "expression", "cc_in", "scope", "meter"}));
  CHECK(pmo::Registry::global().find("midi_out") == nullptr);
  const std::string hidden = R"({"format":1,"modules":[{"id":1,"type":"midi_out","pos":[0,0]}]})";
  pmo::Patch p;
  CHECK_FALSE(pmo::load_patch(hidden, pmo::Registry::global(), p).ok);
  pmo::Patch empty;
  empty.modules.push_back(module_with(*pmo::Registry::global().find("vca")->info));
  empty.modules[0].type = "midi_out";
  const std::vector<pmo::ui::CanvasBox> boxes = pmo::ui::layout_canvas_boxes(empty, pmo::Registry::global());
  CHECK(boxes.empty());
}

TEST_CASE("T4b main control table: one reviewed table covers the 67 Modules and real Parameters") {
  pmo::ensure_builtin_modules();
  std::map<std::string, std::vector<std::string>> actual;
  for (const MainParamSpec& spec : main_param_specs()) {
    actual[spec.type].push_back(spec.param);
    CHECK(spec.display_unit != nullptr);
    CHECK(spec.param != nullptr);
  }
  const auto& expected = expected_main();
  REQUIRE(actual.size() == 63);
  for (const auto& kv : expected) CHECK(actual[kv.first] == kv.second);
  for (const auto& kv : expected) {
    const pmo::RegistryEntry* entry = pmo::Registry::global().find(kv.first);
    REQUIRE(entry != nullptr);
    for (const std::string& param : kv.second) {
      const ParamInfo* p = find_param(*entry->info, param);
      REQUIRE_MESSAGE(p != nullptr, kv.first << "." << param);
      const MainParamSpec* spec = find_main_param(kv.first, param);
      REQUIRE(spec != nullptr);
      if (p->unit == Unit::Choice) {
        CHECK(spec->widget != ParamWidgetKind::Knob);
        CHECK(spec->widget != ParamWidgetKind::VerticalSlider);
        CHECK(spec->widget != ParamWidgetKind::TickSlider);
      } else {
        CHECK(spec->widget != ParamWidgetKind::Dropdown);
        CHECK(spec->widget != ParamWidgetKind::Switcher);
        CHECK(spec->widget != ParamWidgetKind::Stepper);
      }
    }
    CHECK(find_main_param(kv.first, "no_such_param") == nullptr);
  }
  CHECK(find_main_param("analog_osc", "unison")->widget == ParamWidgetKind::Stepper);
  CHECK(find_main_param("analog_filter", "model")->widget == ParamWidgetKind::Switcher);
  CHECK(find_main_param("filter", "response")->widget == ParamWidgetKind::Dropdown);
  CHECK(find_main_param("drive", "model")->widget == ParamWidgetKind::Dropdown);
  CHECK(find_main_param("compressor", "bands")->widget == ParamWidgetKind::Switcher);
  CHECK(find_main_param("mixer", "level1")->widget == ParamWidgetKind::VerticalSlider);
  CHECK(find_main_param("wavetable", "fine")->widget == ParamWidgetKind::TickSlider);
  CHECK(find_main_param("filter", "gain")->widget == ParamWidgetKind::TickSlider);
  CHECK(std::string(find_main_param("wavetable", "fine")->display_unit) == "cents");
  CHECK(module_has_editor("wavetable"));
  CHECK(module_has_editor("modal"));
  CHECK(module_has_editor("eq"));
  CHECK(module_has_editor("compressor"));
  CHECK_FALSE(module_has_editor("vca"));
  CHECK_FALSE(module_has_editor("filter"));
  CHECK(std::string(module_editor_title("wavetable")) == "TABLE");
  CHECK(std::string(module_editor_title("modal")) == "MODES");
  CHECK(std::string(module_editor_title("eq")) == "CURVE");
  CHECK(std::string(module_editor_title("compressor")) == "BANDS");
  CHECK(module_is_voice_boundary("voice_mix"));
  CHECK_FALSE(module_is_voice_boundary("note_in"));
}

TEST_CASE("T4b choices: every real Choice keeps its real range, default and index-to-label mapping") {
  pmo::ensure_builtin_modules();
  for (const pmo::RegistryEntry& entry : pmo::Registry::global().entries()) {
    const ModuleInfo& info = *entry.info;
    for (const ParamInfo& p : info.params) {
      if (p.unit != Unit::Choice) continue;
      INFO(info.type << "." << p.id);
      const ValueSpec spec = param_value_spec(info, info.type, p);
      CHECK(spec.type == "choice");
      REQUIRE(spec.choices.size() == p.options.size());
      CHECK(spec.min == doctest::Approx(double(p.min)));
      CHECK(spec.max == doctest::Approx(double(p.max)));
      CHECK(spec.default_value == doctest::Approx(double(p.def)));
      for (size_t i = 0; i < p.options.size(); ++i) {
        CHECK(spec.choices[i] == p.options[i]);
        CHECK(format_spec_value(double(i), spec) == upper(p.options[i]));
        CHECK(format_module_value(info, info.type, p, double(i)) == upper(p.options[i]));
      }
    }
  }
  const ModuleInfo& modal = *pmo::Registry::global().find("modal")->info;
  const ParamInfo& modes = *find_param(modal, "modes");
  CHECK(format_module_value(modal, modal.type, modes, double(modes.def)) == "32");
  const ModuleInfo& osc = *pmo::Registry::global().find("analog_osc")->info;
  const ParamInfo& unison = *find_param(osc, "unison");
  CHECK(unison.def == doctest::Approx(0.0f));
  CHECK(format_module_value(osc, osc.type, unison, double(unison.def)) == "1");
  CHECK(format_module_value(osc, osc.type, unison, 6.0) == "7");
  const ModuleInfo& wt = *pmo::Registry::global().find("wavetable")->info;
  CHECK(format_module_value(wt, wt.type, *find_param(wt, "warp_model"), 0.0) == "NONE");
  CHECK(format_module_value(wt, wt.type, *find_param(wt, "warp_model"), 5.0) == "PULSE WIDTH");
  CHECK(format_module_value(wt, wt.type, *find_param(wt, "quality"), 1.0) == "RAW");
  const ModuleInfo& note = *pmo::Registry::global().find("note_in")->info;
  CHECK(format_module_value(note, note.type, *find_param(note, "bend_to_pitch"), 1.0) == "ON");
  const ModuleInfo& flt = *pmo::Registry::global().find("filter")->info;
  CHECK(format_module_value(flt, flt.type, *find_param(flt, "response"), 6.0) == "BELL");
  const ModuleInfo& lfo = *pmo::Registry::global().find("lfo")->info;
  CHECK(format_module_value(lfo, lfo.type, *find_param(lfo, "shape"), 0.0) == "SINE");
  CHECK(format_module_value(lfo, lfo.type, *find_param(lfo, "division"), 10.0) == "1/4");
  const ModuleInfo& delay = *pmo::Registry::global().find("delay")->info;
  CHECK(format_module_value(delay, delay.type, *find_param(delay, "division"), 7.0) == "1/8");
}

TEST_CASE("T4b Wavetable Fine displays cents over the real -1..1 Semitones value") {
  pmo::ensure_builtin_modules();
  const ModuleInfo& info = *pmo::Registry::global().find("wavetable")->info;
  const ParamInfo& fine = *find_param(info, "fine");
  CHECK(fine.unit == Unit::Semitones);
  CHECK(fine.min == doctest::Approx(-1.0f));
  CHECK(fine.max == doctest::Approx(1.0f));
  CHECK(fine.def == doctest::Approx(0.0f));
  const ValueSpec spec = param_value_spec(info, "wavetable", fine);
  CHECK(spec.min == doctest::Approx(-100.0));
  CHECK(spec.max == doctest::Approx(100.0));
  CHECK(spec.default_value == doctest::Approx(0.0));
  CHECK(spec.display_unit == "cents");
  CHECK(format_module_value(info, "wavetable", fine, 0.0) == "0 CT");
  CHECK(format_module_value(info, "wavetable", fine, 0.5) == "50 CT");
  CHECK(format_module_value(info, "wavetable", fine, -1.0) == "-100 CT");
  CHECK(param_engine_to_display("wavetable", "fine", 0.37) == doctest::Approx(37.0));
  CHECK(param_display_to_engine("wavetable", "fine", 37.0) == doctest::Approx(0.37));
  const double parsed = parse_user_typed_value("50 ct", spec);
  CHECK(parsed == doctest::Approx(50.0));
  CHECK(param_display_to_engine("wavetable", "fine", parsed) == doctest::Approx(0.5));
  CHECK(format_spec_value(param_engine_to_display("wavetable", "fine",
                                                  param_display_to_engine("wavetable", "fine", parsed)),
                          spec) == "50 CT");
  CHECK(param_engine_to_display("vca", "gain", 0.25) == doctest::Approx(0.25));
  CHECK(param_display_to_engine("vca", "gain", 0.25) == doctest::Approx(0.25));
}

TEST_CASE("T4b display units match real units and prototype labels") {
  pmo::ensure_builtin_modules();
  const auto display = [](const char* type, const char* param, double value) {
    const ModuleInfo& info = *pmo::Registry::global().find(type)->info;
    return format_module_value(info, type, *find_param(info, param), value);
  };
  CHECK(display("audio_out", "gain", 0.0) == "0.0 DB");
  CHECK(display("envelope", "attack", 0.01) == "10 MS");
  CHECK(display("lfo", "rate", 2.0) == "2.00 HZ");
  CHECK(display("analog_osc", "coarse", 12.0) == "12 ST");
  CHECK(display("filter", "cutoff", 69.0) == "440.0 HZ");
  CHECK(display("operator", "ratio", 1.5) == "1.50 X");
  CHECK(display("noise", "color", 1.0) == "1.00 (WHITE)");
  CHECK(display("noise", "density", 1000.0) == "1.0K /S");
  CHECK(display("particles", "density", 500.0) == "500 /S");
  CHECK(display("eq", "low_gain", -3.0) == "-3.0 DB");
  CHECK(display("vca", "gain", 0.25) == "0.25");
}

TEST_CASE("T4b disabled rules: keyed by real ids and Choice indices") {
  pmo::ensure_builtin_modules();
  const auto info = [](const char* type) -> const ModuleInfo& {
    return *pmo::Registry::global().find(type)->info;
  };

  const ModuleInfo& strike = info("strike");
  {
    PatchModule m = module_with(strike);
    CHECK(param_disabled(m, strike, "length"));
    m.params["model"] = 1.0;
    CHECK_FALSE(param_disabled(m, strike, "length"));
    m.params["model"] = 2.0;
    CHECK_FALSE(param_disabled(m, strike, "length"));
    CHECK_FALSE(param_disabled(m, strike, "level"));
  }

  const ModuleInfo& flt = info("filter");
  {
    PatchModule m = module_with(flt);
    for (int r : {0, 1, 2, 3, 4, 5}) {
      m.params["response"] = double(r);
      CHECK(param_disabled(m, flt, "gain"));
    }
    for (int r : {6, 7, 8}) {
      m.params["response"] = double(r);
      CHECK_FALSE(param_disabled(m, flt, "gain"));
    }
    CHECK_FALSE(param_disabled(m, flt, "cutoff"));
  }

  const ModuleInfo& drive = info("drive");
  {
    PatchModule m = module_with(drive);
    for (int r : {0, 1, 2, 3, 4, 5}) {
      m.params["model"] = double(r);
      CHECK(param_disabled(m, drive, "crush"));
    }
    for (int r : {6, 7}) {
      m.params["model"] = double(r);
      CHECK_FALSE(param_disabled(m, drive, "crush"));
    }
    CHECK_FALSE(param_disabled(m, drive, "drive"));
  }

  const ModuleInfo& lfo = info("lfo");
  {
    PatchModule m = module_with(lfo);
    CHECK_FALSE(param_disabled(m, lfo, "rate"));
    CHECK(param_disabled(m, lfo, "division"));
    m.params["sync"] = 1.0;
    CHECK(param_disabled(m, lfo, "rate"));
    CHECK_FALSE(param_disabled(m, lfo, "division"));
    CHECK_FALSE(param_disabled(m, lfo, "shape"));
  }

  const ModuleInfo& delay = info("delay");
  {
    PatchModule m = module_with(delay);
    CHECK_FALSE(param_disabled(m, delay, "time"));
    CHECK(param_disabled(m, delay, "division"));
    m.params["sync"] = 1.0;
    CHECK(param_disabled(m, delay, "time"));
    CHECK_FALSE(param_disabled(m, delay, "division"));
    CHECK_FALSE(param_disabled(m, delay, "feedback"));
  }

  const ModuleInfo& modal = info("modal");
  {
    PatchModule m = module_with(modal);
    CHECK(param_disabled(m, modal, "b_ratio"));
    CHECK(param_disabled(m, modal, "coupling"));
    CHECK_FALSE(param_disabled(m, modal, "pitch"));
    pmo::Patch with_b;
    REQUIRE(pmo::load_patch(slurp(fixture_path("modal_b.json")), pmo::Registry::global(), with_b).ok);
    REQUIRE(with_b.modules.size() == 1);
    CHECK(modal_table_b_present(with_b.modules[0]));
    CHECK_FALSE(param_disabled(with_b.modules[0], modal, "b_ratio"));
    CHECK_FALSE(param_disabled(with_b.modules[0], modal, "coupling"));
    pmo::Patch without_b;
    REQUIRE(pmo::load_patch(slurp(fixture_path("modal_no_b.json")), pmo::Registry::global(), without_b).ok);
    CHECK_FALSE(modal_table_b_present(without_b.modules[0]));
    CHECK(param_disabled(without_b.modules[0], modal, "b_ratio"));

    pmo::Patch empty_modes;
    m.data = nlohmann::json::parse(R"({"table_a":{"format":1,"name":"A","shape":"sin","modes":[{"ratio":1,"gain":1,"t60":1,"k":1}]},"table_b":{"format":1,"name":"B","shape":"sin","modes":[]}})");
    CHECK_FALSE(modal_table_b_present(m));
    m.data = nlohmann::json::parse(R"({"table_a":{"format":1,"name":"A","shape":"sin","modes":[{"ratio":1,"gain":1,"t60":1,"k":1}]},"table_b":{}})");
    CHECK_FALSE(modal_table_b_present(m));
    m.data = nlohmann::json::parse(R"({"table_a":{"format":1,"name":"A","shape":"sin","modes":[{"ratio":1,"gain":1,"t60":1,"k":1}]},"table_b":null})");
    CHECK_FALSE(modal_table_b_present(m));
    m.data = nlohmann::json::parse(R"({"table_a":{"format":1,"name":"A","shape":"sin","modes":[{"ratio":1,"gain":1,"t60":1,"k":1}]},"table_b":[]})");
    CHECK_FALSE(modal_table_b_present(m));
    m.data = nlohmann::json::parse(R"({"format":1,"name":"A","shape":"sin","modes":[{"ratio":1,"gain":1,"t60":1,"k":1}],"table_b":{"format":1,"name":"B","shape":"sin","modes":[{"ratio":2,"gain":0.5,"t60":2,"k":2}]}})");
    CHECK(modal_table_b_present(m));
    CHECK_FALSE(param_disabled(m, modal, "coupling"));
  }
}
