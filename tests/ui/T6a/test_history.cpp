// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/rng.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::ModuleDensity;
using pmo::NotePriority;
using pmo::Patch;
using pmo::PatchCable;
using pmo::PatchModule;
using pmo::RateClass;
using pmo::Unit;
using pmo::Json;
using pmo::ExposedControl;
using t6atest::slurp;
using t6atest::fixture_path;
using t6atest::upper;

namespace {

PatchEditor make_editor(const char* fixture) {
  pmo::ensure_builtin_modules();
  PatchEditor editor(pmo::Registry::global());
  const std::string text = slurp(fixture_path(fixture));
  REQUIRE_FALSE(text.empty());
  const pmo::LoadResult result = editor.load(text);
  REQUIRE_MESSAGE(result.ok, result.error);
  return editor;
}

Json table_data(bool with_b) {
  Json a = {{"format", 1}, {"name", "A"}, {"shape", "sin"},
            {"modes", Json::array({{{"ratio", 1}, {"gain", 1}, {"t60", 4}, {"k", 1}}})}};
  Json doc = {{"table_a", a}};
  if (with_b) {
    Json b = {{"format", 1}, {"name", "B"}, {"shape", "sin"},
              {"modes", Json::array({{{"ratio", 2}, {"gain", 0.5}, {"t60", 2}, {"k", 2}}})}};
    doc["table_b"] = b;
  }
  return doc;
}

int free_slot(const Patch& patch) {
  std::set<int> used;
  for (const auto& e : patch.exposed) used.insert(e.slot);
  for (int slot = 0; slot < pmo::kControlSlots; ++slot)
    if (!used.contains(slot)) return slot;
  return -1;
}

}

TEST_CASE("T6a history: 60-step boundary drops the oldest step and redo follows") {
  PatchEditor ed = make_editor("commands.json");
  PatchHistory history(ed, 60);
  std::vector<std::string> states;
  states.push_back(ed.save());
  for (int i = 0; i < 61; ++i) {
    const double value = -0.9 + 0.03 * double(i);
    const bool changed = history.group("EDIT GAIN", [&] { ed.set_param(3, "gain", value); });
    REQUIRE(changed);
    states.push_back(ed.save());
  }
  CHECK(history.undo_depth() == 60);
  CHECK(history.can_undo());
  CHECK_FALSE(history.can_redo());
  int undone = 0;
  while (history.undo()) {
    ++undone;
    CHECK(ed.save() == states[61 - undone]);
    CHECK(history.last_label() == "EDIT GAIN");
    if (undone == 60) break;
  }
  CHECK(undone == 60);
  CHECK_FALSE(history.can_undo());
  CHECK_FALSE(history.undo());
  CHECK(ed.save() == states[1]);
  int redone = 0;
  while (history.redo()) {
    ++redone;
    CHECK(ed.save() == states[1 + redone]);
    if (redone == 60) break;
  }
  CHECK(redone == 60);
  CHECK_FALSE(history.can_redo());
  CHECK(ed.save() == states[61]);
  CHECK(history.undo_depth() == 60);
}

TEST_CASE("T6a history: record, group, nesting, no-op skipping and redo clearing") {
  PatchEditor ed = make_editor("commands.json");
  PatchHistory history(ed, 60);
  const std::string start = ed.save();
  history.record("NO EDIT");
  CHECK_FALSE(history.undo());
  CHECK(ed.save() == start);
  CHECK(history.undo_depth() == 0);

  history.record("DRAG GAIN");
  for (int i = 0; i < 20; ++i) ed.set_param(3, "gain", 0.01 * double(i + 1));
  CHECK(ed.save() != start);
  const std::string dragged = ed.save();
  REQUIRE(history.undo());
  CHECK(ed.save() == start);
  CHECK(history.last_label() == "DRAG GAIN");
  REQUIRE(history.redo());
  CHECK(ed.save() == dragged);

  const bool nested = history.group("OUTER", [&] {
    history.group("INNER", [&] {
      history.record("IGNORED");
      ed.set_param(1, "shape", 0.75);
      ed.move_module(2, 222.0, 333.0);
    });
    ed.set_param(3, "gain", -0.25);
  });
  CHECK(nested);
  CHECK(history.undo_depth() == 2);
  const std::string outer = ed.save();
  REQUIRE(history.undo());
  CHECK(ed.save() == dragged);
  CHECK(history.last_label() == "OUTER");
  REQUIRE(history.redo());
  CHECK(ed.save() == outer);

  REQUIRE(history.undo());
  CHECK(ed.save() == dragged);
  CHECK(history.can_redo());
  const bool noop = history.group("NO CHANGE", [&] {});
  CHECK_FALSE(noop);
  CHECK(history.can_redo());
  REQUIRE(history.undo());
  CHECK(ed.save() == start);
  CHECK_FALSE(history.undo());
  REQUIRE(history.redo());
  CHECK(ed.save() == dragged);
  history.record("NEW EDIT");
  ed.set_param(4, "cutoff", 60.0);
  CHECK_FALSE(history.can_redo());
  CHECK(history.undo_depth() == 2);
}

TEST_CASE("T6a history: every editable Patch field round trips through undo and redo") {
  PatchEditor ed = make_editor("commands.json");
  PatchHistory history(ed, 60);
  const std::string initial = ed.save();
  std::vector<std::string> states{initial};
  auto step = [&](const char* label, const std::function<void()>& body) {
    const bool changed = history.group(label, body);
    INFO(label);
    REQUIRE(changed);
    states.push_back(ed.save());
  };

  step("EDIT PARAM", [&] { ed.set_param(1, "shape", 0.6); });
  step("EDIT CHOICE", [&] { ed.set_param(4, "response", 8.0); });
  step("MOVE MODULE", [&] { ed.move_module(2, 222.0, 333.0); });
  step("EDIT DENSITY", [&] { ed.set_density(2, ModuleDensity::Expanded); });
  step("EDIT BYPASS", [&] {
    Patch p = ed.patch();
    for (PatchModule& m : p.modules)
      if (m.id == 8) m.bypass = false;
    ed.replace_patch(p);
  });
  step("EDIT MODULE LABEL", [&] {
    Patch p = ed.patch();
    for (PatchModule& m : p.modules)
      if (m.id == 1) m.label = "Renamed Osc";
    ed.replace_patch(p);
  });
  uint32_t added = 0;
  step("ADD MODULE", [&] { added = ed.add_module("noise", 301.0, 407.0); });
  REQUIRE(added != 0);
  step("DELETE MODULE", [&] { ed.delete_module(added); });
  step("ADD CABLE", [&] { REQUIRE(ed.add_cable(4, "out", 7, "", "gain")); });
  step("REMOVE CABLE", [&] { REQUIRE(ed.remove_cable(ed.patch().cables.size() - 1)); });
  step("EDIT PARAM CABLE AMOUNT", [&] { REQUIRE(ed.set_cable_amount(1, -0.75)); });
  step("EDIT INLET CABLE AMOUNT", [&] {
    Patch p = ed.patch();
    p.cables[0].amount = 0.25;
    ed.replace_patch(p);
  });
  step("ADD EXPOSED", [&] { REQUIRE(ed.expose(4, "resonance") >= 0); });
  step("EDIT EXPOSED SLOT", [&] { REQUIRE(ed.set_slot(0, 12)); });
  step("EDIT EXPOSED LABEL", [&] { REQUIRE(ed.set_label(12, "BRIGHT")); });
  step("REMOVE EXPOSED", [&] { REQUIRE(ed.unexpose(4, "resonance")); });
  step("EDIT EXPOSED FIELDS", [&] {
    Patch p = ed.patch();
    for (auto& e : p.exposed)
      if (e.slot == 12) {
        e.group = "TIMBRE";
        e.widget = pmo::ControlWidget::TickSlider;
        e.widget_raw.reset();
        e.curve = pmo::ControlCurve::Exp;
        e.curve_raw.reset();
        e.visible = false;
      }
    ed.replace_patch(p);
  });
  step("EDIT NAMES", [&] {
    Patch p = ed.patch();
    p.name = "RENAMED PATCH";
    p.author = "PM Orchestra User";
    p.tags = std::vector<std::string>{"t6a", "edited"};
    p.notes = "Updated notes.";
    ed.replace_patch(p);
  });
  step("EDIT SETTINGS", [&] {
    Patch p = ed.patch();
    p.settings.polyphony = 24;
    p.settings.mono = false;
    p.settings.legato = false;
    p.settings.glide_time = 0.25;
    p.settings.note_priority = NotePriority::High;
    p.settings.rate_class = RateClass::Eco;
    p.settings.block_size = 64;
    p.settings.seed = 42;
    p.settings.safety_limiter = true;
    ed.replace_patch(p);
  });
  step("EDIT MODE TABLE", [&] { ed.set_data(8, table_data(false)); });

  const std::string final_state = ed.save();
  CHECK(final_state != initial);
  int undone = 0;
  for (int i = int(states.size()) - 2; i >= 0; --i) {
    REQUIRE(history.undo());
    ++undone;
    CHECK(ed.save() == states[size_t(i)]);
  }
  CHECK(undone == int(states.size()) - 1);
  CHECK(ed.save() == initial);
  CHECK_FALSE(history.undo());
  for (size_t i = 1; i < states.size(); ++i) {
    REQUIRE(history.redo());
    CHECK(ed.save() == states[i]);
  }
  CHECK(ed.save() == final_state);
  CHECK_FALSE(history.redo());
}

TEST_CASE("T6a history: parameter-only undo and redo send Parameter edits without structural changes") {
  PatchEditor ed = make_editor("commands.json");
  PatchHistory history(ed, 60);
  const std::string start = ed.save();
  const uint64_t start_structure = ed.structure_revision();
  std::vector<Edit> events;
  ed.on_edit = [&](const Edit& event) { events.push_back(event); };
  REQUIRE(history.group("EDIT PARAM", [&] { ed.set_param(3, "gain", 0.6); }));
  const std::string after_param = ed.save();
  REQUIRE(history.group("EDIT MULTI PARAM", [&] {
    ed.set_param(1, "shape", 0.4);
    ed.set_param(4, "response", 7.0);
    ed.set_param(6, "mix", 0.9);
  }));
  const std::string final_state = ed.save();
  CHECK(ed.structure_revision() == start_structure);

  events.clear();
  REQUIRE(history.undo());
  CHECK(ed.save() == after_param);
  REQUIRE_FALSE(events.empty());
  for (const Edit& event : events) CHECK(event.kind == Edit::Parameter);
  CHECK(ed.structure_revision() == start_structure);
  events.clear();
  REQUIRE(history.undo());
  CHECK(ed.save() == start);
  REQUIRE_FALSE(events.empty());
  for (const Edit& event : events) CHECK(event.kind == Edit::Parameter);
  CHECK(ed.structure_revision() == start_structure);
  events.clear();
  REQUIRE(history.redo());
  CHECK(ed.save() == after_param);
  for (const Edit& event : events) CHECK(event.kind == Edit::Parameter);
  CHECK(ed.structure_revision() == start_structure);
  events.clear();
  REQUIRE(history.redo());
  CHECK(ed.save() == final_state);
  for (const Edit& event : events) CHECK(event.kind == Edit::Parameter);
  CHECK(ed.structure_revision() == start_structure);

  events.clear();
  REQUIRE(history.group("MOVE", [&] { ed.move_module(2, 250.0, 410.0); }));
  events.clear();
  const std::string moved = ed.save();
  REQUIRE(history.undo());
  CHECK(ed.save() == final_state);
  REQUIRE_FALSE(events.empty());
  for (const Edit& event : events) CHECK(event.kind == Edit::PatchOnly);
  CHECK(ed.structure_revision() == start_structure);
  events.clear();
  REQUIRE(history.redo());
  CHECK(ed.save() == moved);
  for (const Edit& event : events) CHECK(event.kind == Edit::PatchOnly);
  CHECK(ed.structure_revision() == start_structure);
}

TEST_CASE("T6a history: non-Parameter restores notify the matching edit kind") {
  PatchEditor ed = make_editor("commands.json");
  PatchHistory history(ed, 60);
  std::vector<Edit> events;
  ed.on_edit = [&](const Edit& event) { events.push_back(event); };

  REQUIRE(history.group("EDIT NAMES", [&] {
    Patch p = ed.patch();
    p.name = "OTHER NAME";
    ed.replace_patch(p);
  }));
  events.clear();
  REQUIRE(history.undo());
  REQUIRE(events.size() == 1);
  CHECK(events.back().kind == Edit::PatchOnly);
  CHECK(ed.patch().name == "T6A COMMANDS");
  events.clear();
  REQUIRE(history.redo());
  REQUIRE(events.size() == 1);
  CHECK(events.back().kind == Edit::PatchOnly);
  CHECK(ed.patch().name == "OTHER NAME");

  REQUIRE(history.group("EDIT SETTINGS", [&] {
    Patch p = ed.patch();
    p.settings.polyphony = 12;
    ed.replace_patch(p);
  }));
  events.clear();
  REQUIRE(history.undo());
  REQUIRE(events.size() == 1);
  CHECK(events.back().kind == Edit::Structure);
  CHECK(ed.patch().settings.polyphony == 16);
  events.clear();
  REQUIRE(history.redo());
  REQUIRE(events.size() == 1);
  CHECK(events.back().kind == Edit::Structure);
  CHECK(ed.patch().settings.polyphony == 12);

  REQUIRE(history.group("EDIT BYPASS", [&] {
    Patch p = ed.patch();
    for (PatchModule& m : p.modules)
      if (m.id == 8) m.bypass = false;
    ed.replace_patch(p);
  }));
  events.clear();
  REQUIRE(history.undo());
  REQUIRE(events.size() == 1);
  CHECK(events.back().kind == Edit::Structure);
  CHECK(ed.find_module(8)->bypass.value_or(false));
  events.clear();
  REQUIRE(history.redo());
  REQUIRE(events.size() == 1);
  CHECK(events.back().kind == Edit::Structure);
  CHECK_FALSE(ed.find_module(8)->bypass.value_or(true));

  REQUIRE(history.group("EDIT EXPOSED", [&] {
    Patch p = ed.patch();
    for (auto& e : p.exposed)
      if (e.slot == 0) e.group = "OTHER";
    ed.replace_patch(p);
  }));
  events.clear();
  REQUIRE(history.undo());
  REQUIRE(events.size() == 1);
  CHECK(events.back().kind == Edit::Exposed);
  events.clear();
  REQUIRE(history.redo());
  REQUIRE(events.size() == 1);
  CHECK(events.back().kind == Edit::Exposed);

  REQUIRE(history.group("EDIT MODE TABLE", [&] { ed.set_data(8, table_data(false)); }));
  events.clear();
  REQUIRE(history.undo());
  REQUIRE_FALSE(events.empty());
  CHECK(events.back().kind == Edit::Data);
  REQUIRE(history.redo());
  events.clear();
  REQUIRE(history.undo());
  REQUIRE(events.back().kind == Edit::Data);
}

TEST_CASE("T6a history: legacy snapshot round trip is byte-identical with unknown fields kept") {
  PatchEditor ed = make_editor("legacy.json");
  const std::string initial = ed.save();
  CHECK(initial.find("future_patch") != std::string::npos);
  CHECK(initial.find("future-mode") != std::string::npos);
  CHECK(initial.find("future_param") != std::string::npos);
  CHECK(initial.find("future_setting") != std::string::npos);
  CHECK(initial.find("future_cable") != std::string::npos);
  CHECK(initial.find("future_exposed") != std::string::npos);
  PatchHistory history(ed, 60);
  REQUIRE(history.group("EDIT PARAM", [&] { ed.set_param(1, "gain", -0.5); }));
  REQUIRE(history.group("MOVE", [&] { ed.move_module(2, 333.0, 222.0); }));
  REQUIRE(history.group("EXPOSE", [&] { REQUIRE(ed.expose(1, "gain") >= 0); }));
  const std::string edited = ed.save();
  CHECK(edited != initial);
  while (history.undo()) {
  }
  CHECK(ed.save() == initial);
  while (history.redo()) {
  }
  CHECK(ed.save() == edited);
  Patch parsed;
  const pmo::LoadResult result = pmo::load_patch(ed.save(), pmo::Registry::global(), parsed);
  REQUIRE_MESSAGE(result.ok, result.error);
  CHECK(pmo::save_patch(parsed) == edited);
  Patch initial_parsed;
  REQUIRE(pmo::load_patch(initial, pmo::Registry::global(), initial_parsed).ok);
  CHECK(pmo::save_patch(initial_parsed) == initial);
}

namespace {

bool random_edit(PatchEditor& ed, PatchHistory& history, pmo::Rng& rng, int& serial, double& mode_table_toggle) {
  auto pick = [&](size_t n) { return n == 0 ? size_t(0) : size_t(std::min<uint32_t>(uint32_t(rng.uniform() * float(n)), uint32_t(n - 1))); };
  auto between = [&](double lo, double hi) { return lo + (hi - lo) * double(rng.uniform()); };
  const int op = int(pick(17));
  const Patch& before = ed.patch();
  if (before.modules.empty() && (op == 1 || op == 2 || op == 3 || op == 4 || op == 5 || op == 7 || op == 8 || op == 9 || op == 10 || op == 11 || op == 15 || op == 16)) return false;
  switch (op) {
    case 0: {
      const auto& entries = pmo::Registry::global().entries();
      if (entries.empty()) return false;
      const auto& entry = entries[pick(entries.size())];
      const std::string label = "ADD " + upper(entry.info->label != nullptr ? entry.info->label : entry.info->type);
      return history.group(label, [&] {
        ed.add_module(entry.info->type, double(int(between(24.0, 900.0))), double(int(between(24.0, 700.0))));
      });
    }
    case 1: {
      const PatchModule m = before.modules[pick(before.modules.size())];
      return history.group("DELETE MODULE", [&] { ed.delete_module(m.id); });
    }
    case 2: {
      const PatchModule& m = before.modules[pick(before.modules.size())];
      const double x = double(int(between(-50.0, 1000.0)));
      const double y = double(int(between(-50.0, 800.0)));
      if (m.pos[0] == x && m.pos[1] == y) return false;
      return history.group("MOVE MODULE", [&] { ed.move_module(m.id, x, y); });
    }
    case 3: {
      std::vector<std::pair<uint32_t, const pmo::ParamInfo*>> choices;
      for (const PatchModule& m : before.modules) {
        const pmo::ModuleInfo* info = ed.info_of(m.id);
        if (info == nullptr) continue;
        for (const pmo::ParamInfo& p : info->params)
          if (p.unit != Unit::Choice) choices.push_back({m.id, &p});
      }
      if (choices.empty()) return false;
      const auto [id, p] = choices[pick(choices.size())];
      const double value = std::round(between(double(p->min), double(p->max)) * 1000.0) / 1000.0;
      return history.group("EDIT PARAM", [&] { ed.set_param(id, p->id, value); });
    }
    case 4: {
      std::vector<std::pair<uint32_t, const pmo::ParamInfo*>> choices;
      for (const PatchModule& m : before.modules) {
        const pmo::ModuleInfo* info = ed.info_of(m.id);
        if (info == nullptr) continue;
        for (const pmo::ParamInfo& p : info->params)
          if (p.unit == Unit::Choice && p.options.size() > 0) choices.push_back({m.id, &p});
      }
      if (choices.empty()) return false;
      const auto [id, p] = choices[pick(choices.size())];
      const double value = double(pick(p->options.size()));
      return history.group("EDIT CHOICE", [&] { ed.set_param(id, p->id, value); });
    }
    case 5: {
      std::vector<uint32_t> ids;
      for (const PatchModule& m : before.modules)
        if (m.type != "note_in" && m.type != "voice_mix" && m.type != "audio_in" && m.type != "audio_out") ids.push_back(m.id);
      if (ids.empty()) return false;
      const uint32_t id = ids[pick(ids.size())];
      return history.group("EDIT BYPASS", [&] {
        Patch p = ed.patch();
        for (PatchModule& m : p.modules)
          if (m.id == id) m.bypass = !m.bypass.value_or(false);
        ed.replace_patch(p);
      });
    }
    case 6: {
      std::vector<uint32_t> sources;
      for (const PatchModule& m : before.modules) {
        const pmo::ModuleInfo* info = ed.info_of(m.id);
        if (info != nullptr && !info->outlets.empty()) sources.push_back(m.id);
      }
      if (sources.empty()) return false;
      const uint32_t from = sources[pick(sources.size())];
      const pmo::ModuleInfo* fi = ed.info_of(from);
      const std::string outlet = fi->outlets[pick(fi->outlets.size())].id;
      std::vector<std::pair<uint32_t, std::pair<bool, const pmo::ParamInfo*>>> targets;
      for (const PatchModule& m : before.modules) {
        const pmo::ModuleInfo* info = ed.info_of(m.id);
        if (info == nullptr) continue;
        for (size_t inlet_index = 0; inlet_index < info->inlets.size(); ++inlet_index) targets.push_back({m.id, {false, nullptr}});
        for (const pmo::ParamInfo& p : info->params)
          if (p.unit != Unit::Choice) targets.push_back({m.id, {true, &p}});
      }
      if (targets.empty()) return false;
      const auto t = targets[pick(targets.size())];
      const bool use_param = t.second.first;
      const std::string inlet_id = use_param ? std::string() : ed.info_of(t.first)->inlets[0].id;
      return history.group("ADD CABLE", [&] {
        if (use_param)
          ed.add_cable(from, outlet, t.first, "", t.second.second->id);
        else
          ed.add_cable(from, outlet, t.first, inlet_id, "");
      });
    }
    case 7: {
      if (before.cables.empty()) return false;
      const size_t index = pick(before.cables.size());
      return history.group("REMOVE CABLE", [&] { ed.remove_cable(index); });
    }
    case 8: {
      std::vector<size_t> indices;
      for (size_t i = 0; i < before.cables.size(); ++i)
        if (!before.cables[i].to.param.empty()) indices.push_back(i);
      if (indices.empty()) return false;
      const size_t index = indices[pick(indices.size())];
      const double amount = std::round(between(-2.0, 2.0) * 20.0) / 20.0;
      if (before.cables[index].amount == amount) return false;
      return history.group("EDIT CABLE AMOUNT", [&] { ed.set_cable_amount(index, amount); });
    }
    case 9: {
      std::vector<size_t> indices;
      for (size_t i = 0; i < before.cables.size(); ++i)
        if (before.cables[i].to.param.empty()) indices.push_back(i);
      if (indices.empty()) return false;
      const size_t index = indices[pick(indices.size())];
      const double amount = std::round(between(-2.0, 2.0) * 20.0) / 20.0;
      if (before.cables[index].amount == amount) return false;
      return history.group("EDIT CABLE AMOUNT", [&] {
        Patch p = ed.patch();
        p.cables[index].amount = amount;
        ed.replace_patch(p);
      });
    }
    case 10: {
      if (!before.exposed.empty()) {
        const ExposedControl removed = before.exposed[pick(before.exposed.size())];
        return history.group("UNEXPOSE", [&] { ed.unexpose(removed.module, removed.param); });
      }
      std::vector<std::pair<uint32_t, const pmo::ParamInfo*>> params;
      for (const PatchModule& m : before.modules) {
        const pmo::ModuleInfo* info = ed.info_of(m.id);
        if (info == nullptr) continue;
        for (const pmo::ParamInfo& p : info->params) params.push_back({m.id, &p});
      }
      if (params.empty() || free_slot(before) < 0) return false;
      const auto [id, p] = params[pick(params.size())];
      return history.group("EXPOSE", [&] { ed.expose(id, p->id); });
    }
    case 11: {
      if (before.exposed.empty()) return false;
      const size_t index = pick(before.exposed.size());
      const int field = int(pick(5));
      return history.group("EDIT EXPOSED", [&] {
        Patch p = ed.patch();
        auto& e = p.exposed[index];
        if (field == 0) e.group = e.group.value_or("") == "G1" ? std::string("G2") : std::string("G1");
        if (field == 1) {
          const int w = (int(e.widget.value_or(pmo::ControlWidget::Knob)) + 1) % 5;
          e.widget = static_cast<pmo::ControlWidget>(w);
          e.widget_raw.reset();
        }
        if (field == 2) {
          const int c = (int(e.curve.value_or(pmo::ControlCurve::Linear)) + 1) % 3;
          e.curve = static_cast<pmo::ControlCurve>(c);
          e.curve_raw.reset();
        }
        if (field == 3) e.visible = !e.visible.value_or(true);
        if (field == 4) e.label = e.label == "L1" ? std::string("L2") : std::string("L1");
        ed.replace_patch(p);
      });
    }
    case 12: {
      uint32_t modal = 0;
      for (const PatchModule& m : before.modules)
        if (m.type == "modal") modal = m.id;
      if (modal == 0) return false;
      const PatchModule* m = ed.find_module(modal);
      const bool has_b = m->data && m->data->is_object() && m->data->contains("table_b");
      mode_table_toggle = has_b ? 0.0 : 1.0;
      return history.group("EDIT MODE TABLE", [&] { ed.set_data(modal, table_data(!has_b)); });
    }
    case 13: {
      return history.group("EDIT NAMES", [&] {
        Patch p = ed.patch();
        ++serial;
        p.name = "RANDOM PATCH " + std::to_string(serial);
        if (serial % 2 == 0) p.author = "Author " + std::to_string(serial);
        else p.author.reset();
        if (serial % 3 == 0) p.tags = std::vector<std::string>{"a", std::to_string(serial)};
        else p.tags.reset();
        p.notes = serial % 4 == 0 ? std::nullopt : std::optional<std::string>("Notes " + std::to_string(serial));
        ed.replace_patch(p);
      });
    }
    case 14: {
      const int field = int(pick(10));
      return history.group("EDIT SETTINGS", [&] {
        Patch p = ed.patch();
        switch (field) {
          case 0: p.settings.polyphony = int(between(1.0, 128.999)); break;
          case 1: p.settings.mono = !p.settings.mono; break;
          case 2: p.settings.legato = !p.settings.legato; break;
          case 3: p.settings.glide_time = std::round(between(0.0, 5.0) * 100.0) / 100.0; break;
          case 4: p.settings.note_priority = static_cast<NotePriority>((int(p.settings.note_priority) + 1) % 3); break;
          case 5: p.settings.rate_class = static_cast<RateClass>((int(p.settings.rate_class) + 1) % 3); break;
          case 6: {
            const int sizes[] = {1, 2, 4, 8, 16, 32, 64};
            p.settings.block_size = sizes[pick(7)];
            break;
          }
          case 7: p.settings.seed = uint64_t(rng.next_u32()) | (uint64_t(rng.next_u32()) << 32); break;
          case 8: p.settings.safety_limiter = !p.settings.safety_limiter; break;
          default: p.settings.polyphony = 8; break;
        }
        ed.replace_patch(p);
      });
    }
    case 15: {
      const PatchModule& m = before.modules[pick(before.modules.size())];
      const ModuleDensity current = m.density.value_or(ModuleDensity::Expanded);
      const ModuleDensity next = static_cast<ModuleDensity>((int(current) + 1) % 3);
      return history.group("EDIT DENSITY", [&] { ed.set_density(m.id, next); });
    }
    default: {
      const PatchModule& m = before.modules[pick(before.modules.size())];
      ++serial;
      return history.group("EDIT MODULE LABEL", [&] {
        Patch p = ed.patch();
        for (PatchModule& module : p.modules)
          if (module.id == m.id) {
            if (serial % 5 == 0) module.label.reset();
            else module.label = "R" + std::to_string(serial);
          }
        ed.replace_patch(p);
      });
    }
  }
}

}

TEST_CASE("T6a history: long random edit sequences undo to the byte-identical start and redo to the final Patch") {
  pmo::ensure_builtin_modules();
  for (int sequence = 0; sequence < 3; ++sequence) {
    PatchEditor ed = make_editor("commands.json");
    PatchHistory history(ed, 60);
    pmo::Rng rng(0x544541ULL + uint64_t(sequence) * 977ULL, uint32_t(sequence), 0);
    int serial = sequence * 100;
    double toggle = 0.0;
    std::vector<std::string> states{ed.save()};
    for (int step = 0; step < 60;) {
      bool changed = false;
      for (int attempt = 0; attempt < 80 && !changed; ++attempt)
        changed = random_edit(ed, history, rng, serial, toggle);
      INFO("sequence " << sequence << " step " << step);
      REQUIRE_MESSAGE(changed, "random edit produced no change");
      states.push_back(ed.save());
      ++step;
    }
    REQUIRE(history.undo_depth() == 60);
    const std::string final_state = ed.save();
    for (int i = 59; i >= 0; --i) {
      REQUIRE(history.undo());
      CHECK(ed.save() == states[size_t(i)]);
    }
    CHECK(ed.save() == states.front());
    CHECK_FALSE(history.undo());
    for (int i = 1; i <= 60; ++i) {
      REQUIRE(history.redo());
      CHECK(ed.save() == states[size_t(i)]);
    }
    CHECK(ed.save() == final_state);
    CHECK_FALSE(history.redo());
    Patch loaded;
    const pmo::LoadResult result = pmo::load_patch(ed.save(), pmo::Registry::global(), loaded);
    CHECK_MESSAGE(result.ok, result.error);
    CHECK(pmo::save_patch(loaded) == final_state);
  }
}
