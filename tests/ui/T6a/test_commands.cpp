// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <patchbay/commands.h>
#include <patchbay/module_box.h>
#include <patchbay/patchbay.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using pmo::ui::CanvasSize;
using pmo::ModuleDensity;
using pmo::ModuleInfo;
using pmo::Patch;
using pmo::PatchCable;
using pmo::PatchModule;
using pmo::ParamInfo;
using t6atest::CommandRig;
using t6atest::inside;
using t6atest::overlaps;

namespace {

struct Pos {
  double x = 0.0;
  double y = 0.0;
};

using Positions = std::map<uint32_t, Pos>;

double js_round(double v) { return std::floor(v + 0.5); }

std::vector<bool> feedback_flags(const Patch& patch) {
  std::map<uint32_t, std::vector<uint32_t>> adj;
  for (const PatchModule& m : patch.modules) adj[m.id];
  auto has_path = [&](uint32_t start, uint32_t target) {
    std::set<uint32_t> visited;
    std::vector<uint32_t> stack{start};
    while (!stack.empty()) {
      const uint32_t cur = stack.back();
      stack.pop_back();
      if (cur == target) return true;
      if (!visited.insert(cur).second) continue;
      const auto it = adj.find(cur);
      if (it == adj.end()) continue;
      for (uint32_t next : it->second) stack.push_back(next);
    }
    return false;
  };
  std::vector<bool> flags(patch.cables.size(), false);
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    const PatchCable& c = patch.cables[i];
    if (has_path(c.to.module, c.from.module)) {
      flags[i] = true;
    } else {
      adj[c.from.module].push_back(c.to.module);
    }
  }
  return flags;
}

CanvasSize real_size(const PatchModule& m, const ModuleInfo& info) {
  CanvasSize size{};
  for (const ModuleDensity density : {ModuleDensity::Expanded, ModuleDensity::Compact, ModuleDensity::Minimal}) {
    const CanvasSize at = module_box_size(m, info, density);
    size.width = std::max(size.width, at.width);
    size.height = std::max(size.height, at.height);
  }
  return size;
}

double layout_tier(const Patch& patch, const std::vector<uint32_t>& tier, const std::vector<bool>& feedback,
                   double spacing, double start_x, double start_y, Positions& positions) {
  if (tier.empty()) return start_y;
  std::map<uint32_t, size_t> index_of;
  for (size_t i = 0; i < tier.size(); ++i) index_of[tier[i]] = i;
  std::vector<int> layer(tier.size(), 0);
  const double col_gap = js_round((28.0 + spacing / 100.0 * 168.0) / 4.0) * 4.0;
  const double row_gap = js_round((16.0 + spacing / 100.0 * 72.0) / 4.0) * 4.0;
  for (size_t iter = 0; iter < tier.size(); ++iter) {
    bool changed = false;
    for (size_t i = 0; i < patch.cables.size(); ++i) {
      if (feedback[i]) continue;
      const PatchCable& c = patch.cables[i];
      const auto from = index_of.find(c.from.module);
      const auto to = index_of.find(c.to.module);
      if (from == index_of.end() || to == index_of.end()) continue;
      if (layer[to->second] < layer[from->second] + 1) {
        layer[to->second] = layer[from->second] + 1;
        changed = true;
      }
    }
    if (!changed) break;
  }
  int max_layer = 0;
  for (int l : layer) max_layer = std::max(max_layer, l);
  std::vector<std::vector<size_t>> cols(size_t(max_layer + 1));
  for (size_t i = 0; i < tier.size(); ++i) cols[size_t(layer[i])].push_back(i);
  auto module_of = [&](uint32_t id) -> const PatchModule* {
    for (const PatchModule& m : patch.modules)
      if (m.id == id) return &m;
    return nullptr;
  };
  double cur_x = start_x;
  double max_bottom = start_y;
  for (const auto& col : cols) {
    double cur_y = start_y;
    double col_w = 160.0;
    for (size_t idx : col) {
      const PatchModule* m = module_of(tier[idx]);
      REQUIRE(m != nullptr);
      const pmo::RegistryEntry* entry = pmo::Registry::global().find(m->type);
      REQUIRE(entry != nullptr);
      const CanvasSize sz = real_size(*m, *entry->info);
      col_w = std::max(col_w, double(sz.width));
      const double px = js_round(cur_x);
      const double py = js_round(cur_y);
      positions[m->id] = {px, py};
      cur_y += std::ceil((double(sz.height) + row_gap) / 4.0) * 4.0;
      max_bottom = std::max(max_bottom, py + double(sz.height));
    }
    cur_x += std::ceil((col_w + col_gap) / 4.0) * 4.0;
  }
  return max_bottom;
}

Positions expected_arrange_all(const Patch& patch, double spacing = 50.0) {
  Positions positions;
  for (const PatchModule& m : patch.modules) positions[m.id] = {m.pos[0], m.pos[1]};
  const std::vector<bool> feedback = feedback_flags(patch);
  std::set<uint32_t> tier2;
  uint32_t vmix = 0;
  for (const PatchModule& m : patch.modules)
    if (m.type == "voice_mix") {
      vmix = m.id;
      break;
    }
  if (vmix != 0) {
    std::vector<uint32_t> queue{vmix};
    tier2.insert(vmix);
    while (!queue.empty()) {
      const uint32_t cur = queue.front();
      queue.erase(queue.begin());
      for (size_t i = 0; i < patch.cables.size(); ++i) {
        if (feedback[i]) continue;
        const PatchCable& c = patch.cables[i];
        if (c.from.module == cur && !tier2.contains(c.to.module)) {
          tier2.insert(c.to.module);
          queue.push_back(c.to.module);
        }
      }
    }
    for (const PatchModule& m : patch.modules)
      if (m.type == "audio_out") tier2.insert(m.id);
  }
  std::vector<uint32_t> tier1;
  std::vector<uint32_t> second;
  for (const PatchModule& m : patch.modules) {
    if (tier2.contains(m.id)) second.push_back(m.id);
    else tier1.push_back(m.id);
  }
  const double bottom1 = layout_tier(patch, tier1, feedback, spacing, 56.0, 56.0, positions);
  if (!second.empty()) {
    const double tier_gap = js_round((28.0 + spacing / 100.0 * 124.0) / 4.0) * 4.0;
    const double y = std::ceil((bottom1 + tier_gap) / 4.0) * 4.0;
    layout_tier(patch, second, feedback, spacing, 56.0, y, positions);
  }
  return positions;
}

Positions expected_arrange_subset(const Patch& patch, const std::set<uint32_t>& selected, double spacing = 50.0) {
  Positions positions;
  for (const PatchModule& m : patch.modules) positions[m.id] = {m.pos[0], m.pos[1]};
  std::vector<uint32_t> subset;
  double ox = 1e30;
  double oy = 1e30;
  for (const PatchModule& m : patch.modules)
    if (selected.contains(m.id)) {
      subset.push_back(m.id);
      ox = std::min(ox, m.pos[0]);
      oy = std::min(oy, m.pos[1]);
    }
  if (subset.size() < 2) return positions;
  const std::vector<bool> feedback = feedback_flags(patch);
  layout_tier(patch, subset, feedback, spacing, js_round(ox), js_round(oy), positions);
  return positions;
}

const PatchModule* module_by_id(const Patch& patch, uint32_t id) {
  for (const PatchModule& m : patch.modules)
    if (m.id == id) return &m;
  return nullptr;
}

size_t cable_count_between(const Patch& patch, uint32_t from, uint32_t to) {
  size_t n = 0;
  for (const PatchCable& c : patch.cables)
    if (c.from.module == from && c.to.module == to) ++n;
  return n;
}

}

TEST_CASE("T6a add: real Registry defaults, placement, selection, history and status") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  const std::string start = rig.saved();
  const uint32_t before_max = rig.ed().patch().modules.back().id;
  const uint32_t id = rig.commands().add_module("vca", 120.4, 76.2);
  REQUIRE(id == before_max + 1);
  const PatchModule* added = rig.ed().find_module(id);
  REQUIRE(added != nullptr);
  CHECK(added->type == "vca");
  CHECK(added->label.has_value());
  CHECK(*added->label == "VCA 2");
  CHECK(added->pos[0] == doctest::Approx(120.0));
  CHECK(added->pos[1] == doctest::Approx(76.0));
  const ModuleInfo* vca = rig.ed().info_of(id);
  REQUIRE(vca != nullptr);
  for (const ParamInfo& p : vca->params) {
    const double expected = std::round(double(p.def) * 1e6) / 1e6;
    CHECK(added->params.at(p.id) == doctest::Approx(expected));
  }
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{id});
  CHECK(rig.commands().message() == "ADDED VCA 2");
  REQUIRE_FALSE(rig.sent_toasts().empty());
  CHECK(rig.sent_toasts().back() == "ADDED VCA 2");
  CHECK(rig.history().undo_depth() == 1);
  const std::string added_state = rig.saved();
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == start);
  CHECK(rig.sent_toasts().back() == "UNDO: ADD VCA");
  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == added_state);
  CHECK(rig.sent_toasts().back() == "REDO: ADD VCA");

  const size_t toast_count = rig.sent_toasts().size();
  const size_t undo_depth = rig.history().undo_depth();
  CHECK(rig.commands().add_module("not_a_module", 10.0, 10.0) == 0);
  CHECK(rig.commands().add_module("no_such_module", 10.0, 10.0) == 0);
  CHECK(rig.commands().add_module("midi_out", 10.0, 10.0) == 0);
  CHECK(rig.saved() == added_state);
  CHECK(rig.history().undo_depth() == undo_depth);
  CHECK(rig.sent_toasts().size() == toast_count);

  const uint32_t negative = rig.commands().add_module("noise", -20.0, -5.0);
  REQUIRE(negative != 0);
  const PatchModule* noise = rig.ed().find_module(negative);
  REQUIRE(noise != nullptr);
  CHECK(noise->pos[0] == doctest::Approx(-20.0));
  CHECK(noise->pos[1] == doctest::Approx(-5.0));
  CHECK_FALSE(noise->label.has_value());
  CHECK(rig.commands().message() == "ADDED NOISE");
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{negative});

  const uint32_t string_id = rig.commands().add_module("string", 40.0, 20.0);
  REQUIRE(string_id != 0);
  const PatchModule* string_mod = rig.ed().find_module(string_id);
  REQUIRE(string_mod != nullptr);
  CHECK(string_mod->type == "string");
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{string_id});
}

namespace {

void check_copy_beside(const Patch& before, const std::vector<uint32_t>& originals, const Patch& after,
                       const std::vector<uint32_t>& clones) {
  REQUIRE(originals.size() == clones.size());
  const PatchModule* first = module_by_id(before, originals[0]);
  const PatchModule* first_clone = module_by_id(after, clones[0]);
  for (size_t i = 1; i < originals.size(); ++i) {
    const PatchModule* orig = module_by_id(before, originals[i]);
    const PatchModule* clone = module_by_id(after, clones[i]);
    CHECK(clone->pos[0] - first_clone->pos[0] == doctest::Approx(orig->pos[0] - first->pos[0]));
    CHECK(clone->pos[1] - first_clone->pos[1] == doctest::Approx(orig->pos[1] - first->pos[1]));
  }
  const std::set<uint32_t> copies(clones.begin(), clones.end());
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(after, pmo::Registry::global());
  for (const CanvasBox& copy : boxes)
    for (const CanvasBox& other : boxes)
      if (copies.contains(copy.module) && !copies.contains(other.module)) CHECK_FALSE(overlaps(copy.world, other.world));
}

}

TEST_CASE("T6a duplicate: selected group keeps real Parameters, data, density, bypass and internal Cables") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.bay().set_selected_modules({1, 2, 3});
  rig.h().settle();
  const Patch before = rig.ed().patch();
  const std::string start = rig.saved();
  const CloneResult result = rig.commands().duplicate_selected();
  REQUIRE(result.originals == std::vector<uint32_t>{1, 2, 3});
  REQUIRE(result.clones.size() == 3);
  const Patch& after = rig.ed().patch();
  REQUIRE(after.modules.size() == before.modules.size() + 3);
  CHECK(after.cables.size() == before.cables.size() + 2);
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{result.clones.begin(), result.clones.end()});
  CHECK(rig.commands().message() == "DUPLICATED 3 MODULES");
  CHECK(rig.sent_toasts().back() == "DUPLICATED 3 MODULES");
  CHECK(rig.history().undo_depth() == 1);
  for (size_t i = 0; i < 3; ++i) {
    const PatchModule* orig = module_by_id(before, result.originals[i]);
    const PatchModule* clone = module_by_id(after, result.clones[i]);
    REQUIRE(orig != nullptr);
    REQUIRE(clone != nullptr);
    CHECK(clone->id != orig->id);
    CHECK(clone->type == orig->type);
    CHECK(clone->params == orig->params);
    CHECK(clone->data == orig->data);
    CHECK(clone->density == orig->density);
    CHECK(clone->bypass == orig->bypass);
    CHECK(clone->unknown == orig->unknown);
    CHECK(clone->unknown_params == orig->unknown_params);
    const ModuleInfo* info = rig.ed().info_of(orig->id);
    REQUIRE(info != nullptr);
    CHECK(clone->label.has_value());
    CHECK(*clone->label == std::string(info->label != nullptr ? info->label : info->type) + " 2");
  }
  const PatchCable& c1 = after.cables[before.cables.size()];
  const PatchCable& c2 = after.cables[before.cables.size() + 1];
  CHECK(c1.from.module == result.clones[0]);
  CHECK(c1.from.outlet == "out");
  CHECK(c1.to.module == result.clones[2]);
  CHECK(c1.to.inlet == "in");
  CHECK(c1.amount == doctest::Approx(1.0));
  CHECK(c2.from.module == result.clones[1]);
  CHECK(c2.to.module == result.clones[2]);
  CHECK(c2.to.param == "gain");
  CHECK(c2.amount == doctest::Approx(0.5));
  CHECK(cable_count_between(after, 3, 5) == 1);
  check_copy_beside(before, result.originals, after, result.clones);
  const std::string duplicated = rig.saved();
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == start);
  CHECK(rig.sent_toasts().back() == "UNDO: DUPLICATE");
  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == duplicated);
  CHECK(rig.sent_toasts().back() == "REDO: DUPLICATE");

  rig.bay().set_selected_modules({8});
  rig.h().settle();
  const CloneResult modal = rig.commands().duplicate_selected();
  REQUIRE(modal.clones.size() == 1);
  const PatchModule* modal_clone = rig.ed().find_module(modal.clones[0]);
  REQUIRE(modal_clone != nullptr);
  CHECK(modal_clone->type == "modal");
  CHECK(modal_clone->bypass.has_value());
  CHECK(*modal_clone->bypass);
  CHECK(modal_clone->data.has_value());
  CHECK(modal_clone->density == std::optional<ModuleDensity>{ModuleDensity::Compact});
  CHECK(modal_clone->label.has_value());
  CHECK(*modal_clone->label == "Modal 2");
  CHECK(rig.commands().message() == "DUPLICATED MODAL 2");
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == duplicated);
}

TEST_CASE("T6a Alt-drag clone: clones start at the same position and the whole drag is one undo step") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.bay().set_selected_modules({1, 3});
  rig.h().settle();
  const Patch start_patch = rig.ed().patch();
  const std::string start = rig.saved();
  const CloneResult result = rig.commands().alt_clone_selected();
  REQUIRE(result.originals == std::vector<uint32_t>{1, 3});
  REQUIRE(result.clones.size() == 2);
  const Patch cloned_patch = rig.ed().patch();
  CHECK(cloned_patch.cables.size() == start_patch.cables.size() + 1);
  for (size_t i = 0; i < 2; ++i) {
    const PatchModule* orig = module_by_id(start_patch, result.originals[i]);
    const PatchModule* clone = module_by_id(cloned_patch, result.clones[i]);
    REQUIRE(orig != nullptr);
    REQUIRE(clone != nullptr);
    CHECK(clone->pos[0] == doctest::Approx(orig->pos[0]));
    CHECK(clone->pos[1] == doctest::Approx(orig->pos[1]));
    CHECK(clone->params == orig->params);
    const ModuleInfo* info = rig.ed().info_of(orig->id);
    CHECK(*clone->label == std::string(info->label) + " 2");
  }
  const PatchCable& copied = cloned_patch.cables.back();
  CHECK(copied.from.module == result.clones[0]);
  CHECK(copied.to.module == result.clones[1]);
  CHECK(copied.to.inlet == "in");
  CHECK(copied.to.param.empty());
  CHECK(copied.amount == doctest::Approx(1.0));
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{result.clones.begin(), result.clones.end()});
  CHECK(rig.history().undo_depth() == 1);

  const PatchModule* first_orig = module_by_id(start_patch, 1);
  const PatchModule* second_orig = module_by_id(start_patch, 3);
  const double dx = 40.0;
  const double dy = 20.0;
  rig.ed().move_module(result.clones[0], first_orig->pos[0] + dx, first_orig->pos[1] + dy);
  rig.ed().move_module(result.clones[1], second_orig->pos[0] + dx, second_orig->pos[1] + dy);
  rig.h().settle();
  const std::string dragged = rig.saved();
  CHECK(dragged != start);
  CHECK(rig.history().undo_depth() == 1);

  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == start);
  CHECK(rig.history().last_label() == "ALT-DRAG CLONE");
  CHECK(rig.sent_toasts().back() == "UNDO: ALT-DRAG CLONE");
  CHECK(rig.ed().find_module(result.clones[0]) == nullptr);
  CHECK(rig.ed().find_module(result.clones[1]) == nullptr);
  CHECK(rig.ed().find_module(1)->pos[0] == doctest::Approx(first_orig->pos[0]));
  CHECK(rig.ed().find_module(3)->pos[0] == doctest::Approx(second_orig->pos[0]));

  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == dragged);
  CHECK(rig.sent_toasts().back() == "REDO: ALT-DRAG CLONE");
  const PatchModule* moved_clone = rig.ed().find_module(result.clones[0]);
  REQUIRE(moved_clone != nullptr);
  CHECK(moved_clone->pos[0] == doctest::Approx(first_orig->pos[0] + dx));
  CHECK(moved_clone->pos[1] == doctest::Approx(first_orig->pos[1] + dy));
}

TEST_CASE("T6a copy and paste: internal Cables get remapped ids, external Cables stay out, repeated paste cascades") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  const Patch original = rig.ed().patch();
  const std::string start = rig.saved();
  rig.bay().set_selected_modules({1, 2, 3});
  rig.h().settle();
  REQUIRE(rig.commands().copy_selected());
  CHECK(rig.commands().message() == "COPIED 3 MODULE(S)");
  CHECK(rig.sent_toasts().back() == "COPIED 3 MODULE(S)");
  CHECK(rig.history().undo_depth() == 0);
  CHECK_FALSE(rig.history().can_undo());

  const CloneResult first = rig.commands().paste();
  REQUIRE(first.clones.size() == 3);
  CHECK(rig.commands().message() == "PASTED 3 MODULE(S)");
  CHECK(rig.sent_toasts().back() == "PASTED 3 MODULE(S)");
  CHECK(rig.history().undo_depth() == 1);
  CHECK(rig.bay().selected_modules() == std::set<uint32_t>{first.clones.begin(), first.clones.end()});
  const Patch after_first = rig.ed().patch();
  CHECK(after_first.modules.size() == original.modules.size() + 3);
  CHECK(after_first.cables.size() == original.cables.size() + 2);
  for (size_t i = 0; i < 3; ++i) {
    const PatchModule* orig = module_by_id(original, uint32_t(i + 1));
    const PatchModule* clone = module_by_id(after_first, first.clones[i]);
    REQUIRE(orig != nullptr);
    REQUIRE(clone != nullptr);
    CHECK(clone->params == orig->params);
    const std::string info_label = rig.ed().info_of(orig->id)->label;
    CHECK(*clone->label == info_label + " 2");
  }
  const PatchCable& pc1 = after_first.cables[original.cables.size()];
  const PatchCable& pc2 = after_first.cables[original.cables.size() + 1];
  CHECK(pc1.from.module == first.clones[0]);
  CHECK(pc1.to.module == first.clones[2]);
  CHECK(pc1.to.inlet == "in");
  CHECK(pc2.from.module == first.clones[1]);
  CHECK(pc2.to.module == first.clones[2]);
  CHECK(pc2.to.param == "gain");
  CHECK(pc2.amount == doctest::Approx(0.5));
  CHECK(cable_count_between(after_first, 3, 5) == 1);
  check_copy_beside(original, {1, 2, 3}, after_first, first.clones);
  const std::string pasted_once = rig.saved();

  const CloneResult second = rig.commands().paste();
  REQUIRE(second.clones.size() == 3);
  CHECK(rig.history().undo_depth() == 2);
  CHECK(rig.commands().message() == "PASTED 3 MODULE(S)");
  const Patch after_second = rig.ed().patch();
  CHECK(after_second.modules.size() == original.modules.size() + 6);
  CHECK(after_second.cables.size() == original.cables.size() + 4);
  for (size_t i = 0; i < 3; ++i) {
    const PatchModule* orig = module_by_id(original, uint32_t(i + 1));
    const PatchModule* clone = module_by_id(after_second, second.clones[i]);
    REQUIRE(clone != nullptr);
    CHECK(*clone->label == std::string(rig.ed().info_of(orig->id)->label) + " 3");
  }
  const PatchCable& sc1 = after_second.cables[original.cables.size() + 2];
  const PatchCable& sc2 = after_second.cables[original.cables.size() + 3];
  CHECK(sc1.from.module == second.clones[0]);
  CHECK(sc1.to.module == second.clones[2]);
  CHECK(sc2.from.module == second.clones[1]);
  CHECK(sc2.to.module == second.clones[2]);
  check_copy_beside(original, {1, 2, 3}, after_second, second.clones);
  const std::string pasted_twice = rig.saved();

  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == pasted_once);
  CHECK(rig.sent_toasts().back() == "UNDO: PASTE");
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == start);
  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == pasted_once);
  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == pasted_twice);
  CHECK(rig.sent_toasts().back() == "REDO: PASTE");

  CommandRig empty(800, 500);
  REQUIRE(empty.load_fixture("commands.json"));
  const std::string empty_start = empty.saved();
  empty.bay().clear_selection();
  CHECK_FALSE(empty.commands().copy_selected());
  CHECK(empty.sent_toasts().empty());
  CHECK(empty.commands().paste().clones.empty());
  CHECK(empty.saved() == empty_start);
  CHECK(empty.history().undo_depth() == 0);
}

TEST_CASE("T6a delete: selected Modules remove their Cables and Exposed Controls in one step") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  const Patch original = rig.ed().patch();
  const std::string start = rig.saved();
  rig.bay().set_selected_modules({3, 4});
  rig.h().settle();
  REQUIRE(rig.commands().delete_selected());
  const Patch& after = rig.ed().patch();
  CHECK(after.modules.size() == original.modules.size() - 2);
  CHECK(rig.ed().find_module(3) == nullptr);
  CHECK(rig.ed().find_module(4) == nullptr);
  for (const PatchCable& c : after.cables) {
    CHECK(c.from.module != 3);
    CHECK(c.from.module != 4);
    CHECK(c.to.module != 3);
    CHECK(c.to.module != 4);
  }
  CHECK(after.cables.size() == original.cables.size() - 3);
  CHECK(after.exposed.size() == original.exposed.size() - 2);
  for (const pmo::ExposedControl& e : after.exposed) {
    CHECK(e.module != 3);
    CHECK(e.module != 4);
  }
  CHECK(rig.bay().selected_modules().empty());
  CHECK(rig.commands().message() == "DELETED 2 MODULES");
  CHECK(rig.sent_toasts().back() == "DELETED 2 MODULES");
  CHECK(rig.history().undo_depth() == 1);
  const std::string deleted = rig.saved();
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == start);
  CHECK(rig.sent_toasts().back() == "UNDO: DELETE 2 MODULE(S)");
  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == deleted);
  CHECK(rig.sent_toasts().back() == "REDO: DELETE 2 MODULE(S)");

  rig.bay().set_selected_modules({5});
  rig.h().settle();
  REQUIRE(rig.commands().delete_selected());
  CHECK(rig.commands().message() == "DELETED MODULE");
  CHECK(rig.history().undo_depth() == 2);
  REQUIRE(rig.commands().undo());
  CHECK(rig.sent_toasts().back() == "UNDO: DELETE 1 MODULE(S)");
  CHECK(rig.saved() == deleted);
  rig.bay().clear_selection();
  const size_t toasts = rig.sent_toasts().size();
  CHECK_FALSE(rig.commands().delete_selected());
  CHECK(rig.sent_toasts().size() == toasts);
  CHECK(rig.saved() == deleted);
}

TEST_CASE("T6a auto-arrange: follows the prototype tier layout over real Module boxes, subset and undo") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.bay().set_snap_to_grid(false);
  const Patch original = rig.ed().patch();
  const std::string start = rig.saved();
  const Positions expected = expected_arrange_all(original);
  const bool arranged = rig.commands().auto_arrange_all();
  CHECK(arranged);
  const Patch& after = rig.ed().patch();
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(after, pmo::Registry::global());
  REQUIRE(boxes.size() == after.modules.size());
  for (const PatchModule& m : after.modules) {
    INFO("module " << m.id);
    REQUIRE(expected.contains(m.id));
    CHECK(m.pos[0] == doctest::Approx(expected.at(m.id).x));
    CHECK(m.pos[1] == doctest::Approx(expected.at(m.id).y));
    CHECK(std::fmod(std::abs(m.pos[0]), 4.0) == doctest::Approx(0.0));
    CHECK(std::fmod(std::abs(m.pos[1]), 4.0) == doctest::Approx(0.0));
  }
  const PatchModule& vmix = *module_by_id(after, 5);
  const PatchModule& reverb = *module_by_id(after, 6);
  const PatchModule& out = *module_by_id(after, 7);
  CHECK(reverb.pos[0] > vmix.pos[0]);
  CHECK(out.pos[0] > reverb.pos[0]);
  CHECK(reverb.pos[1] > module_by_id(after, 1)->pos[1]);
  for (size_t i = 0; i < boxes.size(); ++i)
    for (size_t j = i + 1; j < boxes.size(); ++j) CHECK_FALSE(overlaps(boxes[i].world, boxes[j].world));
  CHECK(rig.commands().message() == "ARRANGED ALL (SHIFT+A)");
  CHECK(rig.sent_toasts().back() == "ARRANGED ALL (SHIFT+A)");
  CHECK(rig.history().undo_depth() == 1);
  const std::string arranged_state = rig.saved();
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == start);
  CHECK(rig.sent_toasts().back() == "UNDO: AUTO-ARRANGE ALL");
  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == arranged_state);
  CHECK(rig.sent_toasts().back() == "REDO: AUTO-ARRANGE ALL");
  CHECK(rig.commands().auto_arrange_all());
  CHECK(rig.history().undo_depth() == 1);
  CHECK(rig.saved() == arranged_state);

  CommandRig subset_rig(800, 500);
  REQUIRE(subset_rig.load_fixture("commands.json"));
  subset_rig.bay().set_snap_to_grid(false);
  const Patch subset_original = subset_rig.ed().patch();
  const std::string subset_start = subset_rig.saved();
  subset_rig.bay().set_selected_modules({1, 2});
  subset_rig.h().settle();
  const Positions subset_expected = expected_arrange_subset(subset_original, {1, 2});
  CHECK(subset_rig.commands().auto_arrange_selected());
  const double clear_of_others =
      module_by_id(subset_rig.ed().patch(), 1)->pos[1] - subset_expected.at(1).y;
  CHECK(clear_of_others >= 0.0);
  for (const PatchModule& m : subset_rig.ed().patch().modules) {
    INFO("subset module " << m.id);
    const bool chosen = m.id == 1 || m.id == 2;
    CHECK(m.pos[0] == doctest::Approx(subset_expected.at(m.id).x));
    CHECK(m.pos[1] == doctest::Approx(subset_expected.at(m.id).y + (chosen ? clear_of_others : 0.0)));
  }
  const std::vector<CanvasBox> subset_boxes =
      layout_canvas_boxes(subset_rig.ed().patch(), pmo::Registry::global());
  for (size_t i = 0; i < 2; ++i)
    for (size_t j = 2; j < subset_boxes.size(); ++j)
      CHECK_FALSE(overlaps(subset_boxes[i].world, subset_boxes[j].world));
  CHECK(module_by_id(subset_rig.ed().patch(), 2)->pos[1] >
        module_by_id(subset_rig.ed().patch(), 1)->pos[1]);
  CHECK(module_by_id(subset_rig.ed().patch(), 3)->pos[0] ==
        doctest::Approx(module_by_id(subset_original, 3)->pos[0]));
  CHECK(subset_rig.commands().message() == "ARRANGED SELECTED (A)");
  CHECK(subset_rig.sent_toasts().back() == "ARRANGED SELECTED (A)");
  CHECK(subset_rig.history().undo_depth() == 1);
  REQUIRE(subset_rig.commands().undo());
  CHECK(subset_rig.saved() == subset_start);
  CHECK(subset_rig.sent_toasts().back() == "UNDO: ARRANGE SELECTED");
  subset_rig.bay().set_selected_modules({1});
  subset_rig.h().settle();
  const size_t subset_toasts = subset_rig.sent_toasts().size();
  CHECK_FALSE(subset_rig.commands().auto_arrange_selected());
  CHECK(subset_rig.sent_toasts().size() == subset_toasts);
  CHECK(subset_rig.saved() == subset_start);
}

TEST_CASE("T6a grab: G grab moves the selection, Enter commits, Escape cancels, one undo step") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  for (const uint32_t in_the_way : {4u, 6u, 7u})
    rig.ed().move_module(in_the_way, rig.ed().find_module(in_the_way)->pos[0] + 200.0,
                         rig.ed().find_module(in_the_way)->pos[1]);
  const Patch start_patch = rig.ed().patch();
  const std::string start = rig.saved();
  rig.bay().set_selected_modules({1, 3});
  rig.bay().set_snap_to_grid(false);
  rig.h().settle();
  const Rect box1 = rig.box_rect(1);
  const float start_x = box1.x0 + 40.0f;
  const float start_y = box1.y0 + 12.0f;
  rig.h().move(start_x, start_y);
  REQUIRE(rig.commands().grab_selected({start_x, start_y}));
  rig.h().move(start_x + 50.0f, start_y + 30.0f);
  rig.h().press(ImGuiKey_Enter);
  rig.h().release(ImGuiKey_Enter);
  rig.h().settle();
  const PatchModule* moved1 = rig.ed().find_module(1);
  const PatchModule* moved3 = rig.ed().find_module(3);
  const PatchModule* still2 = rig.ed().find_module(2);
  REQUIRE(moved1 != nullptr);
  REQUIRE(moved3 != nullptr);
  CHECK(moved1->pos[0] == doctest::Approx(start_patch.modules[0].pos[0] + 50.0));
  CHECK(moved1->pos[1] == doctest::Approx(start_patch.modules[0].pos[1] + 30.0));
  CHECK(moved3->pos[0] == doctest::Approx(start_patch.modules[2].pos[0] + 50.0));
  CHECK(moved3->pos[1] == doctest::Approx(start_patch.modules[2].pos[1] + 30.0));
  CHECK(still2->pos[0] == doctest::Approx(start_patch.modules[1].pos[0]));
  CHECK(still2->pos[1] == doctest::Approx(start_patch.modules[1].pos[1]));
  CHECK(rig.history().undo_depth() == 1);
  const std::string moved_state = rig.saved();
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == start);
  CHECK(rig.sent_toasts().back() == "UNDO: GRAB MOVE");
  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == moved_state);
  CHECK(rig.sent_toasts().back() == "REDO: GRAB MOVE");

  CommandRig cancel_rig(800, 500);
  REQUIRE(cancel_rig.load_fixture("commands.json"));
  const std::string cancel_start = cancel_rig.saved();
  cancel_rig.bay().set_selected_modules({2});
  cancel_rig.h().settle();
  const Rect box2 = cancel_rig.box_rect(2);
  cancel_rig.h().move(box2.x0 + 30.0f, box2.y0 + 12.0f);
  REQUIRE(cancel_rig.commands().grab_selected({box2.x0 + 30.0f, box2.y0 + 12.0f}));
  cancel_rig.h().move(box2.x0 + 70.0f, box2.y0 + 42.0f);
  cancel_rig.h().press(ImGuiKey_Escape);
  cancel_rig.h().release(ImGuiKey_Escape);
  cancel_rig.h().settle();
  CHECK(cancel_rig.saved() == cancel_start);
  CHECK_FALSE(cancel_rig.commands().undo());
  cancel_rig.bay().clear_selection();
  cancel_rig.h().settle();
  CHECK_FALSE(cancel_rig.commands().grab_selected({100.0f, 100.0f}));
}

TEST_CASE("T6a starter load: starter buttons load real built Patches with undo and status") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("empty.json"));
  const std::string empty = rig.saved();
  REQUIRE(rig.h().has("patchbay/starter/synth"));
  rig.h().click("patchbay/starter/synth");
  rig.h().settle();
  const Patch& loaded = rig.ed().patch();
  CHECK(loaded.name.has_value());
  CHECK(*loaded.name == "NEW SYNTHESIZER");
  CHECK(loaded.modules.size() == 6);
  for (const PatchModule& m : loaded.modules) {
    CHECK(pmo::Registry::global().find(m.type) != nullptr);
    CHECK(m.type != "midi_out");
  }
  CHECK(rig.commands().message() == "LOADED NEW SYNTHESIZER");
  CHECK(rig.sent_toasts().back() == "LOADED NEW SYNTHESIZER");
  CHECK(rig.history().undo_depth() == 1);
  for (const CanvasBox& b : rig.bay().boxes()) {
    const Rect r = rig.box_rect(b.module);
    CHECK(inside(r, {0.0f, 0.0f, 800.0f, 500.0f}));
  }
  const std::string started = rig.saved();
  REQUIRE(rig.commands().undo());
  CHECK(rig.saved() == empty);
  CHECK(rig.sent_toasts().back() == "UNDO: LOAD STARTER SYNTH");
  REQUIRE(rig.commands().redo());
  CHECK(rig.saved() == started);
  CHECK(rig.sent_toasts().back() == "REDO: LOAD STARTER SYNTH");
  rig.commands().load_starter(StarterPatch::AudioEffect);
  rig.h().settle();
  CHECK(rig.ed().patch().name.has_value());
  CHECK(*rig.ed().patch().name == "NEW AUDIO EFFECT");
  CHECK(rig.commands().message() == "LOADED NEW AUDIO EFFECT");
  CHECK(rig.history().undo_depth() == 2);
}

TEST_CASE("T6a commands: whole-Patch replacements notify once with the right kind") {
  CommandRig rig(800, 500);
  REQUIRE(rig.load_fixture("commands.json"));
  rig.edits().clear();
  rig.bay().set_selected_modules({1, 2, 3});
  rig.h().settle();
  const CloneResult clones = rig.commands().duplicate_selected();
  REQUIRE(clones.clones.size() == 3);
  REQUIRE(rig.edits().size() == 1);
  CHECK(rig.edits().back().kind == Edit::Structure);

  rig.edits().clear();
  const uint32_t added = rig.commands().add_module("vca", 120.0, 80.0);
  REQUIRE(added != 0);
  REQUIRE(rig.edits().size() == 2);
  CHECK(rig.edits()[0].kind == Edit::Structure);
  CHECK(rig.edits()[1].kind == Edit::PatchOnly);

  CommandRig starter(800, 500);
  REQUIRE(starter.load_fixture("empty.json"));
  starter.edits().clear();
  starter.commands().load_starter(StarterPatch::AudioEffect);
  starter.h().settle();
  REQUIRE(starter.edits().size() == 1);
  CHECK(starter.edits().back().kind == Edit::Loaded);
}
