// SPDX-License-Identifier: GPL-3.0-or-later
#include "runner.h"

#include "audio_runner.h"
#include "patch_compare.h"
#include "../support/plugin_host.h"

#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace pmo::random_changes {

namespace {

constexpr int kMaxModules = 24;

double pick_sample_rate(Random& rng) {
  constexpr double kRates[] = {44100.0, 48000.0, 96000.0};
  return kRates[rng.index(3)];
}

uint32_t pick_max_frames(Random& rng) {
  constexpr uint32_t kSizes[] = {1, 7, 16, 32, 64, 128, 256, 512};
  return kSizes[rng.index(8)];
}

int quantum_host_frames(const pmo::PatchSettings& settings, double host_rate) {
  const double wanted = settings.rate_class == pmo::RateClass::Eco      ? 24000.0
                        : settings.rate_class == pmo::RateClass::Normal ? 48000.0
                                                                        : 96000.0;
  const int octaves = int(std::lround(std::log2(wanted / host_rate)));
  const int ratio = 1 << std::abs(octaves);
  return octaves <= 0 ? settings.block_size * ratio : std::max(settings.block_size / ratio, 1);
}

std::string fmt_double(double v) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.4f", v);
  return buf;
}

std::string safe_save_state(pmo::test_support::PluginHost& plug, pmo::ui::PatchEditor* editor) {
  std::string out;
  if (plug.save_state(out)) return out;
  if (editor != nullptr) return editor->save();
  return {};
}

Failure make_failure(uint64_t seed, int step, const std::string& reason,
                     const std::vector<std::string>& log, pmo::test_support::PluginHost& plug,
                     pmo::ui::PatchEditor* editor) {
  return Failure{seed, step, reason, log, safe_save_state(plug, editor)};
}

bool check_patch_valid_and_compilable(const std::string& text, double sample_rate, std::string& error) {
  pmo::Patch parsed;
  const pmo::LoadResult lr = pmo::load_patch(text, pmo::Registry::global(), parsed, float(sample_rate));
  if (!lr.ok) {
    error = "load_patch failed: " + lr.error;
    return false;
  }
  const pmo::CompileResult cr = pmo::compile(parsed, pmo::Registry::global(), sample_rate);
  if (!cr.schedule) {
    error = "compile failed: " + cr.error;
    return false;
  }
  return true;
}

struct SeedSession {
  uint64_t seed;
  Random rng;
  bool threaded;
  double sample_rate;
  uint32_t max_frames;
  pmo::test_support::PluginHost plug;
  pmo::ui::PatchEditor* editor = nullptr;
  std::unique_ptr<pmo::ui::PatchHistory> history;
  std::unique_ptr<AudioRunner> audio;
  std::vector<std::string> log;
  int seen_restarts = 0;
  int seen_callbacks = 0;
  pmo::PatchSettings active_settings;

  SeedSession(uint64_t s, bool is_threaded)
      : seed(s),
        rng(s),
        threaded(is_threaded),
        sample_rate(pick_sample_rate(rng)),
        max_frames(pick_max_frames(rng)) {}

  bool active_matches_patch() const {
    const pmo::PatchSettings& s = editor->patch().settings;
    return s.block_size == active_settings.block_size &&
           s.rate_class == active_settings.rate_class &&
           s.polyphony == active_settings.polyphony;
  }

  bool pump_callbacks() {
    const int before = plug.host.callbacks.load(std::memory_order_acquire);
    const bool needed = before != seen_callbacks || (audio && audio->is_waiting_for_limiter_swap());
    if (!needed) return true;
    plug.main_thread();
    const int after = plug.host.callbacks.load(std::memory_order_acquire);
    const bool settled = (before == seen_callbacks) && (after == before);
    seen_callbacks = after;
    return settled;
  }

  void set_limiter_from_fresh_activation() {
    if (!audio) return;
    if (active_settings.safety_limiter)
      audio->set_limiter_active();
    else
      audio->set_limiter_off();
  }

  int limiter_drain_frames() const {
    const int quantum = quantum_host_frames(active_settings, sample_rate);
    const auto* latency = plug.ext<clap_plugin_latency_t>(CLAP_EXT_LATENCY);
    const int engine_latency = int(latency->get(plug.p));
    return quantum + engine_latency;
  }

  void sync_limiter_state(bool callbacks_settled) {
    if (!audio || editor == nullptr) return;
    if (!editor->patch().settings.safety_limiter) {
      audio->set_limiter_off();
      return;
    }
    if (!active_matches_patch()) {
      audio->begin_limiter_wait();
      return;
    }
    if (audio->is_waiting_for_limiter_swap() && callbacks_settled &&
        pmo::CompiledSchedule::live_count() == 1) {
      audio->try_start_limiter_drain(limiter_drain_frames());
    }
  }

  void begin_limiter_change() {
    if (audio) audio->begin_limiter_wait();
  }

  bool restart_if_needed(int step, std::optional<Failure>& failure) {
    const int current = plug.host.restarts.load(std::memory_order_acquire);
    if (current == seen_restarts) return true;
    seen_restarts = current;
    if (audio) audio->pause_thread();
    plug.deactivate();
    if (!plug.activate(sample_rate, max_frames)) {
      failure = make_failure(seed, step, "activate() failed after restart request", log, plug, editor);
      return false;
    }
    active_settings = editor->patch().settings;
    set_limiter_from_fresh_activation();
    if (audio) audio->resume_thread();
    return true;
  }

  bool process_between_steps(int step, std::optional<Failure>& failure) {
    bool settled = pump_callbacks();
    if (!restart_if_needed(step, failure)) return false;
    sync_limiter_state(settled);
    const int blocks = rng.range(1, 8);
    std::string error;
    if (!audio->run_blocks(blocks, error)) {
      failure = make_failure(seed, step, error, log, plug, editor);
      return false;
    }
    settled = pump_callbacks();
    if (!restart_if_needed(step, failure)) return false;
    sync_limiter_state(settled);
    if (audio->has_failure()) {
      failure = make_failure(seed, step, audio->take_failure(), log, plug, editor);
      return false;
    }
    return true;
  }

  bool verify_saved_patch_matches_editor(int step, const std::string& where,
                                         std::optional<Failure>& failure) {
    const std::string saved = plug.save_state();
    const std::string editor_saved = editor->save();
    CompareOptions opts;
    if (threaded) {
      opts.ignore_clap_slots = true;
      opts.ignore_all_exposed_params = true;
    }
    std::string diff;
    if (!patch_texts_equal(editor_saved, saved, opts, diff)) {
      failure = make_failure(seed, step, where + ": saved state differs from editor: " + diff,
                             log, plug, editor);
      return false;
    }
    return true;
  }
};

enum StepKind {
  AddModule = 0,
  DeleteModule,
  AddCable,
  ReplaceCable,
  DeleteCable,
  CableAmount,
  WindowParam,
  HostAutomation,
  Bypass,
  Rename,
  ExposeOrHide,
  Undo,
  Redo,
  LoadRandomPatch,
  LoadFactoryPreset,
  SaveReloadSame,
  SaveReloadSecond,
  ReactivateNewRate,
  ResetPlugin,
  DamagedState,
  kStepCount
};

bool run_one_step(SeedSession& s, int step, const std::vector<FactoryPresetEntry>& presets,
                  std::optional<Failure>& failure) {
  const pmo::Registry& registry = pmo::Registry::global();
  const auto entries = registry.entries();
  const int kind = s.rng.range(0, kStepCount - 1);
  auto& ed = *s.editor;
  auto& hist = *s.history;

  switch (kind) {
    case AddModule: {
      if (int(ed.patch().modules.size()) >= kMaxModules) {
        s.log.push_back(std::to_string(step) + ": add_module skipped(max)");
        return true;
      }
      const pmo::RegistryEntry& e = entries[s.rng.index(entries.size())];
      const double x = double(s.rng.range(0, 1200));
      const double y = double(s.rng.range(0, 800));
      uint32_t id = 0;
      hist.group("ADD MODULE", [&] { id = ed.add_module(e.info->type, x, y); });
      if (id == 0) {
        failure = make_failure(s.seed, step, std::string("add_module failed for ") + e.info->type,
                               s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": add_module " + e.info->type + " id=" + std::to_string(id));
      return s.verify_saved_patch_matches_editor(step, "add_module", failure);
    }
    case DeleteModule: {
      if (ed.patch().modules.size() <= 1) {
        s.log.push_back(std::to_string(step) + ": delete_module skipped(min)");
        return true;
      }
      const uint32_t id = ed.patch().modules[s.rng.index(ed.patch().modules.size())].id;
      bool ok = false;
      hist.group("DELETE MODULE", [&] { ok = ed.delete_module(id); });
      if (!ok) {
        failure = make_failure(s.seed, step, "delete_module failed for id=" + std::to_string(id),
                               s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": delete_module id=" + std::to_string(id));
      return s.verify_saved_patch_matches_editor(step, "delete_module", failure);
    }
    case AddCable: {
      pmo::PatchCable cable;
      if (!make_random_cable(ed.patch(), registry, s.rng, cable)) {
        s.log.push_back(std::to_string(step) + ": add_cable skipped");
        return true;
      }
      bool ok = false;
      hist.group("ADD CABLE", [&] {
        ok = ed.add_cable(cable.from.module, cable.from.outlet, cable.to.module, cable.to.inlet,
                          cable.to.param);
      });
      if (!ok) {
        failure = make_failure(s.seed, step, "add_cable failed: " + ed.message(),
                               s.log, s.plug, s.editor);
        return false;
      }
      const std::string target = cable.to.param.empty() ? cable.to.inlet : ("param:" + cable.to.param);
      s.log.push_back(std::to_string(step) + ": add_cable " + std::to_string(cable.from.module) + "." +
                      cable.from.outlet + " -> " + std::to_string(cable.to.module) + "." + target);
      return s.verify_saved_patch_matches_editor(step, "add_cable", failure);
    }
    case ReplaceCable: {
      if (ed.patch().cables.empty()) {
        s.log.push_back(std::to_string(step) + ": replace_cable skipped");
        return true;
      }
      const size_t idx = s.rng.index(ed.patch().cables.size());
      pmo::PatchCable cable;
      if (!make_random_cable(ed.patch(), registry, s.rng, cable)) {
        s.log.push_back(std::to_string(step) + ": replace_cable skipped");
        return true;
      }
      bool ok = false;
      hist.group("REPLACE CABLE", [&] { ok = ed.replace_cables({idx}, cable); });
      if (!ok) {
        failure = make_failure(s.seed, step, "replace_cables failed: " + ed.message(),
                               s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": replace_cable idx=" + std::to_string(idx));
      return s.verify_saved_patch_matches_editor(step, "replace_cable", failure);
    }
    case DeleteCable: {
      if (ed.patch().cables.empty()) {
        s.log.push_back(std::to_string(step) + ": delete_cable skipped");
        return true;
      }
      const size_t idx = s.rng.index(ed.patch().cables.size());
      bool ok = false;
      hist.group("DELETE CABLE", [&] { ok = ed.remove_cable(idx); });
      if (!ok) {
        failure = make_failure(s.seed, step, "remove_cable failed", s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": delete_cable idx=" + std::to_string(idx));
      return s.verify_saved_patch_matches_editor(step, "delete_cable", failure);
    }
    case CableAmount: {
      if (ed.patch().cables.empty()) {
        s.log.push_back(std::to_string(step) + ": cable_amount skipped");
        return true;
      }
      const size_t idx = s.rng.index(ed.patch().cables.size());
      const double amount = random_cable_amount(s.rng);
      bool ok = false;
      hist.group("CABLE AMOUNT", [&] { ok = ed.set_cable_amount(idx, amount); });
      if (!ok) {
        failure = make_failure(s.seed, step, "set_cable_amount failed", s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": cable_amount idx=" + std::to_string(idx) +
                      " amount=" + fmt_double(amount));
      return s.verify_saved_patch_matches_editor(step, "cable_amount", failure);
    }
    case WindowParam: {
      std::vector<std::pair<uint32_t, const pmo::ParamInfo*>> params;
      for (const pmo::PatchModule& m : ed.patch().modules) {
        const pmo::ModuleInfo* info = ed.info_of(m.id);
        if (info == nullptr) continue;
        for (const pmo::ParamInfo& p : info->params) params.push_back({m.id, &p});
      }
      if (params.empty()) {
        s.log.push_back(std::to_string(step) + ": window_param skipped");
        return true;
      }
      const auto [id, p] = params[s.rng.index(params.size())];
      const double value = random_param_value(*p, s.rng);
      bool ok = false;
      hist.group("EDIT PARAM", [&] { ok = ed.set_param(id, p->id, value); });
      if (!ok) {
        failure = make_failure(s.seed, step,
                               "set_param failed for " + std::to_string(id) + "." + p->id,
                               s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": window_param " + std::to_string(id) + "." + p->id +
                      "=" + fmt_double(value));
      return s.verify_saved_patch_matches_editor(step, "window_param", failure);
    }
    case HostAutomation: {
      int slot = s.rng.range(0, 63);
      if (!ed.patch().exposed.empty() && s.rng.chance(0.8)) {
        const auto& ex = ed.patch().exposed[s.rng.index(ed.patch().exposed.size())];
        slot = ex.slot;
      }
      const bool mod = s.rng.chance(0.25);
      const double val = s.rng.chance(0.3) ? (s.rng.chance(0.5) ? 0.0 : 1.0) : s.rng.uniform(0.0, 1.0);
      const double amount = s.rng.uniform(-1.0, 1.0);
      s.audio->queue_automation(slot, val, mod, amount);
      if (mod)
        s.log.push_back(std::to_string(step) + ": host_mod slot=" + std::to_string(slot) +
                        " amount=" + fmt_double(amount));
      else
        s.log.push_back(std::to_string(step) + ": host_auto slot=" + std::to_string(slot) +
                        " value=" + fmt_double(val));
      return true;
    }
    case Bypass: {
      std::vector<uint32_t> candidates;
      for (const pmo::PatchModule& m : ed.patch().modules)
        if (pmo::can_bypass(m.type)) candidates.push_back(m.id);
      if (candidates.empty()) {
        s.log.push_back(std::to_string(step) + ": bypass skipped");
        return true;
      }
      const uint32_t id = candidates[s.rng.index(candidates.size())];
      const bool next = !ed.find_module(id)->bypass.value_or(false);
      bool ok = false;
      hist.group("BYPASS", [&] { ok = ed.set_bypass(id, next); });
      if (!ok) {
        failure = make_failure(s.seed, step,
                               "set_bypass failed for id=" + std::to_string(id) + ": " + ed.message(),
                               s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": bypass id=" + std::to_string(id) + "=" +
                      (next ? "true" : "false"));
      return s.verify_saved_patch_matches_editor(step, "bypass", failure);
    }
    case Rename: {
      if (!ed.patch().exposed.empty() && s.rng.chance(0.5)) {
        const auto& ex = ed.patch().exposed[s.rng.index(ed.patch().exposed.size())];
        const int slot = ex.slot;
        const std::string label = random_label(s.rng, "Ctrl");
        bool ok = false;
        hist.group("RENAME CONTROL", [&] { ok = ed.set_label(slot, label); });
        if (!ok) {
          failure = make_failure(s.seed, step, "set_label failed for slot=" + std::to_string(slot),
                                 s.log, s.plug, s.editor);
          return false;
        }
        s.log.push_back(std::to_string(step) + ": rename_control slot=" + std::to_string(slot) +
                        " \"" + label + "\"");
      } else {
        pmo::ui::PatchMetadata meta;
        meta.name = random_label(s.rng, "Patch");
        meta.author = ed.patch().author.value_or("Random Test");
        meta.notes = ed.patch().notes.value_or("");
        meta.tags = ed.patch().tags.value_or(std::vector<std::string>{});
        hist.group("RENAME PATCH", [&] { ed.set_metadata(meta); });
        s.log.push_back(std::to_string(step) + ": rename_patch \"" + meta.name + "\"");
      }
      return s.verify_saved_patch_matches_editor(step, "rename", failure);
    }
    case ExposeOrHide: {
      const int action = s.rng.range(0, 2);
      if (action == 0 && ed.patch().exposed.size() < size_t(pmo::kControlSlots)) {
        std::vector<std::pair<uint32_t, const pmo::ParamInfo*>> available;
        for (const pmo::PatchModule& m : ed.patch().modules) {
          const pmo::ModuleInfo* info = ed.info_of(m.id);
          if (info == nullptr) continue;
          for (const pmo::ParamInfo& p : info->params)
            if (!ed.is_exposed(m.id, p.id)) available.push_back({m.id, &p});
        }
        if (available.empty()) {
          s.log.push_back(std::to_string(step) + ": expose skipped");
          return true;
        }
        const auto [id, p] = available[s.rng.index(available.size())];
        int slot = -1;
        hist.group("EXPOSE", [&] { slot = ed.expose(id, p->id); });
        if (slot < 0) {
          failure = make_failure(s.seed, step,
                                 "expose failed for " + std::to_string(id) + "." + p->id + ": " +
                                     ed.message(),
                                 s.log, s.plug, s.editor);
          return false;
        }
        s.log.push_back(std::to_string(step) + ": expose " + std::to_string(id) + "." + p->id +
                        " slot=" + std::to_string(slot));
      } else if (!ed.patch().exposed.empty() && action == 1) {
        const auto& ex = ed.patch().exposed[s.rng.index(ed.patch().exposed.size())];
        const int slot = ex.slot;
        const bool next_visible = !ex.visible.value_or(true);
        bool ok = false;
        hist.group("VISIBLE", [&] { ok = ed.set_exposed_visible(slot, next_visible); });
        if (!ok) {
          failure = make_failure(s.seed, step,
                                 "set_exposed_visible failed for slot=" + std::to_string(slot),
                                 s.log, s.plug, s.editor);
          return false;
        }
        s.log.push_back(std::to_string(step) + ": visible slot=" + std::to_string(slot) + "=" +
                        (next_visible ? "true" : "false"));
      } else if (!ed.patch().exposed.empty()) {
        const auto& ex = ed.patch().exposed[s.rng.index(ed.patch().exposed.size())];
        const uint32_t module = ex.module;
        const std::string param = ex.param;
        bool ok = false;
        hist.group("UNEXPOSE", [&] { ok = ed.unexpose(module, param); });
        if (!ok) {
          failure = make_failure(s.seed, step,
                                 "unexpose failed for " + std::to_string(module) + "." + param,
                                 s.log, s.plug, s.editor);
          return false;
        }
        s.log.push_back(std::to_string(step) + ": unexpose " + std::to_string(module) + "." + param);
      } else {
        s.log.push_back(std::to_string(step) + ": expose_or_hide skipped");
        return true;
      }
      return s.verify_saved_patch_matches_editor(step, "expose_or_hide", failure);
    }
    case Undo: {
      if (!hist.can_undo()) {
        s.log.push_back(std::to_string(step) + ": undo skipped(empty)");
        return true;
      }
      s.begin_limiter_change();
      const std::string before = s.plug.save_state();
      if (!hist.undo()) {
        s.sync_limiter_state(false);
        s.log.push_back(std::to_string(step) + ": undo returned false");
        return true;
      }
      if (!s.restart_if_needed(step, failure)) return false;
      if (!hist.redo()) {
        if (s.threaded) {
          s.sync_limiter_state(false);
          s.log.push_back(std::to_string(step) + ": undo, then the host moved the same Control");
          return true;
        }
        failure = make_failure(s.seed, step, "redo failed immediately after undo",
                               s.log, s.plug, s.editor);
        return false;
      }
      if (!s.restart_if_needed(step, failure)) return false;
      const std::string after = s.plug.save_state();
      CompareOptions opts;
      if (s.threaded) {
        opts.ignore_clap_slots = true;
        opts.ignore_all_exposed_params = true;
      }
      std::string diff;
      if (!patch_texts_equal(before, after, opts, diff)) {
        failure = make_failure(s.seed, step, "undo followed by redo changed Patch: " + diff,
                               s.log, s.plug, s.editor);
        return false;
      }
      if (s.rng.chance(0.5)) {
        hist.undo();
        if (!s.restart_if_needed(step, failure)) return false;
        s.log.push_back(std::to_string(step) + ": undo(checked)+stay");
      } else {
        s.log.push_back(std::to_string(step) + ": undo+redo(checked)");
      }
      s.sync_limiter_state(false);
      return true;
    }
    case Redo: {
      if (!hist.can_redo()) {
        s.log.push_back(std::to_string(step) + ": redo skipped(empty)");
        return true;
      }
      s.begin_limiter_change();
      const std::string before = s.plug.save_state();
      if (!hist.redo()) {
        s.sync_limiter_state(false);
        s.log.push_back(std::to_string(step) + ": redo returned false");
        return true;
      }
      if (!s.restart_if_needed(step, failure)) return false;
      if (!hist.undo()) {
        if (s.threaded) {
          s.sync_limiter_state(false);
          s.log.push_back(std::to_string(step) + ": redo, then the host moved the same Control");
          return true;
        }
        failure = make_failure(s.seed, step, "undo failed immediately after redo",
                               s.log, s.plug, s.editor);
        return false;
      }
      if (!s.restart_if_needed(step, failure)) return false;
      const std::string after = s.plug.save_state();
      CompareOptions opts;
      if (s.threaded) {
        opts.ignore_clap_slots = true;
        opts.ignore_all_exposed_params = true;
      }
      std::string diff;
      if (!patch_texts_equal(before, after, opts, diff)) {
        failure = make_failure(s.seed, step, "redo followed by undo changed Patch: " + diff,
                               s.log, s.plug, s.editor);
        return false;
      }
      if (s.rng.chance(0.5)) {
        hist.redo();
        if (!s.restart_if_needed(step, failure)) return false;
        s.log.push_back(std::to_string(step) + ": redo(checked)+stay");
      } else {
        s.log.push_back(std::to_string(step) + ": redo+undo(checked)");
      }
      s.sync_limiter_state(false);
      return true;
    }
    case LoadRandomPatch: {
      const bool keep_shape = s.rng.chance(0.5);
      const pmo::Patch next = build_random_patch(registry, s.rng, s.sample_rate, keep_shape,
                                                 &ed.patch().settings);
      const std::string text = pmo::save_patch(next);
      s.begin_limiter_change();
      bool loaded = false;
      hist.load("LOAD RANDOM", [&] { return loaded = ed.load(text).ok; });
      if (!loaded) {
        failure = make_failure(s.seed, step, "editor->load random Patch failed: " + ed.message(),
                               s.log, s.plug, s.editor);
        return false;
      }
      if (!s.restart_if_needed(step, failure)) return false;
      s.sync_limiter_state(false);
      s.log.push_back(std::to_string(step) + ": load_random modules=" +
                      std::to_string(next.modules.size()));
      CompareOptions opts;
      opts.ignore_clap_slots = true;
      opts.ignore_all_exposed_params = s.threaded;
      std::string diff;
      if (!patch_texts_equal(text, s.plug.save_state(), opts, diff)) {
        failure = make_failure(s.seed, step, "loaded random Patch differs: " + diff,
                               s.log, s.plug, s.editor);
        return false;
      }
      return true;
    }
    case LoadFactoryPreset: {
      if (presets.empty()) {
        s.log.push_back(std::to_string(step) + ": load_factory skipped(none)");
        return true;
      }
      const FactoryPresetEntry& preset = presets[s.rng.index(presets.size())];
      s.begin_limiter_change();
      bool loaded = false;
      hist.load("LOAD PRESET", [&] { return loaded = ed.load(preset.json).ok; });
      if (!loaded) {
        failure = make_failure(s.seed, step,
                               "editor->load Factory Preset \"" + preset.name +
                                   "\" failed: " + ed.message(),
                               s.log, s.plug, s.editor);
        return false;
      }
      if (!s.restart_if_needed(step, failure)) return false;
      s.sync_limiter_state(false);
      s.log.push_back(std::to_string(step) + ": load_factory \"" + preset.name + "\"");
      CompareOptions opts;
      opts.ignore_clap_slots = true;
      opts.ignore_all_exposed_params = s.threaded;
      std::string diff;
      if (!patch_texts_equal(preset.json, s.plug.save_state(), opts, diff)) {
        failure = make_failure(s.seed, step,
                               "loaded Factory Preset \"" + preset.name + "\" differs: " + diff,
                               s.log, s.plug, s.editor);
        return false;
      }
      return true;
    }
    case SaveReloadSame: {
      const std::string saved = s.plug.save_state();
      std::string valid_err;
      if (!check_patch_valid_and_compilable(saved, s.sample_rate, valid_err)) {
        failure = make_failure(s.seed, step, "saved state is invalid before reload: " + valid_err,
                               s.log, s.plug, s.editor);
        return false;
      }
      s.begin_limiter_change();
      if (!s.plug.load_state(saved)) {
        failure = make_failure(s.seed, step, "same-plugin load_state refused its own saved state",
                               s.log, s.plug, s.editor);
        return false;
      }
      if (!s.restart_if_needed(step, failure)) return false;
      s.sync_limiter_state(false);
      const std::string reloaded = s.plug.save_state();
      CompareOptions opts;
      if (s.threaded) {
        opts.ignore_clap_slots = true;
        opts.ignore_all_exposed_params = true;
      }
      std::string diff;
      if (!patch_texts_equal(saved, reloaded, opts, diff)) {
        failure = make_failure(s.seed, step, "save/reload same plugin differs: " + diff,
                               s.log, s.plug, s.editor);
        return false;
      }
      if (!s.threaded && saved != reloaded) {
        failure = make_failure(s.seed, step, "save/reload same plugin bytes differ",
                               s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": save_reload_same bytes=" +
                      std::to_string(saved.size()));
      return true;
    }
    case SaveReloadSecond: {
      const std::string saved = s.plug.save_state();
      std::string valid_err;
      if (!check_patch_valid_and_compilable(saved, s.sample_rate, valid_err)) {
        failure = make_failure(s.seed, step, "saved state is invalid for second plugin: " + valid_err,
                               s.log, s.plug, s.editor);
        return false;
      }
      pmo::test_support::PluginHost second;
      if (!second.load_state(saved)) {
        failure = make_failure(s.seed, step, "second plugin refused saved state",
                               s.log, s.plug, s.editor);
        return false;
      }
      const std::string reloaded = second.save_state();
      std::string diff;
      if (!patch_texts_equal(saved, reloaded, CompareOptions{}, diff)) {
        failure = make_failure(s.seed, step, "save/reload second plugin differs: " + diff,
                               s.log, s.plug, s.editor);
        return false;
      }
      if (saved != reloaded) {
        failure = make_failure(s.seed, step, "save/reload second plugin bytes differ",
                               s.log, s.plug, s.editor);
        return false;
      }
      if (!second.activate(s.sample_rate, s.max_frames)) {
        failure = make_failure(s.seed, step, "second plugin activate() failed",
                               s.log, s.plug, s.editor);
        return false;
      }
      pmo::test_support::Buffers b(s.max_frames);
      const float nan = std::numeric_limits<float>::quiet_NaN();
      b.out_l[0] = nan;
      b.out_r[0] = nan;
      pmo::test_support::EventList none;
      clap_event_transport_t tr{};
      tr.header.size = sizeof(tr);
      tr.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      tr.header.type = CLAP_EVENT_TRANSPORT;
      const clap_process_status st = pmo::test_support::process_block(second, 1, none, b, tr, 0);
      if (st == CLAP_PROCESS_ERROR || !std::isfinite(b.out_l[0]) || !std::isfinite(b.out_r[0])) {
        failure = make_failure(s.seed, step, "second plugin produced error or non-finite output",
                               s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": save_reload_second bytes=" +
                      std::to_string(saved.size()));
      return true;
    }
    case ReactivateNewRate: {
      double next_rate = pick_sample_rate(s.rng);
      if (next_rate == s.sample_rate)
        next_rate = s.sample_rate == 48000.0 ? 96000.0 : 48000.0;
      const uint32_t next_max = pick_max_frames(s.rng);
      s.audio->pause_thread();
      s.plug.deactivate();
      s.sample_rate = next_rate;
      s.max_frames = next_max;
      s.audio->reconfigure(s.sample_rate, s.max_frames);
      if (!s.plug.activate(s.sample_rate, s.max_frames)) {
        failure = make_failure(s.seed, step,
                               "reactivate failed at rate=" + std::to_string(int(s.sample_rate)) +
                                   " max=" + std::to_string(s.max_frames),
                               s.log, s.plug, s.editor);
        return false;
      }
      s.seen_restarts = s.plug.host.restarts.load(std::memory_order_acquire);
      s.active_settings = ed.patch().settings;
      s.set_limiter_from_fresh_activation();
      s.audio->resume_thread();
      s.log.push_back(std::to_string(step) + ": reactivate rate=" +
                      std::to_string(int(s.sample_rate)) + " max=" + std::to_string(s.max_frames));
      return true;
    }
    case ResetPlugin: {
      if (!s.audio->request_reset_and_wait()) {
        failure = make_failure(s.seed, step, "reset did not complete within 5 s",
                               s.log, s.plug, s.editor);
        return false;
      }
      s.log.push_back(std::to_string(step) + ": reset");
      return true;
    }
    case DamagedState: {
      const std::string before = s.plug.save_state();
      std::string desc;
      const std::string damaged = make_damaged_state(before, s.rng, desc);
      const bool limiter_was_active = s.audio->is_limiter_active();
      s.begin_limiter_change();
      const bool accepted = s.plug.load_state(damaged);
      const std::string after = s.plug.save_state();
      if (!accepted) {
        CompareOptions opts;
        if (s.threaded) {
          opts.ignore_clap_slots = true;
          opts.ignore_all_exposed_params = true;
        }
        std::string diff;
        if (!patch_texts_equal(before, after, opts, diff)) {
          failure = make_failure(s.seed, step,
                                 "damaged state (" + desc + ") refused but altered old Patch: " + diff,
                                 s.log, s.plug, s.editor);
          return false;
        }
        if (limiter_was_active)
          s.audio->set_limiter_active();
        else
          s.sync_limiter_state(false);
      } else {
        std::string valid_err;
        if (!check_patch_valid_and_compilable(after, s.sample_rate, valid_err)) {
          failure = make_failure(s.seed, step,
                                 "damaged state (" + desc + ") accepted invalid Patch: " + valid_err,
                                 s.log, s.plug, s.editor);
          return false;
        }
        if (!s.restart_if_needed(step, failure)) return false;
        s.sync_limiter_state(false);
      }
      s.log.push_back(std::to_string(step) + ": damaged_state " + desc +
                      (accepted ? " -> accepted(valid)" : " -> refused"));
      return true;
    }
    default:
      return true;
  }
}

}

std::optional<Failure> run_seed(uint64_t seed, const std::vector<FactoryPresetEntry>& presets,
                                const RunOptions& options, bool& threaded_out, int& steps_out) {
  (void)options;
  pmo::ensure_builtin_modules();
  const bool threaded = (seed % 4u) == 0u;
  threaded_out = threaded;
  steps_out = 0;

  SeedSession s(seed, threaded);
  const pmo::Patch initial = build_random_patch(pmo::Registry::global(), s.rng, s.sample_rate);
  const std::string initial_text = pmo::save_patch(initial);
  if (!s.plug.load_state(initial_text)) {
    return make_failure(seed, -1, "initial load_state failed", s.log, s.plug, nullptr);
  }
  if (!s.plug.activate(s.sample_rate, s.max_frames)) {
    return make_failure(seed, -1, "initial activate failed", s.log, s.plug, nullptr);
  }
  s.editor = static_cast<pmo::ui::PatchEditor*>(s.plug.probe()->editor(s.plug.p));
  if (s.editor == nullptr) {
    return make_failure(seed, -1, "probe->editor returned null", s.log, s.plug, nullptr);
  }
  s.history = std::make_unique<pmo::ui::PatchHistory>(*s.editor);
  s.audio = std::make_unique<AudioRunner>(s.plug, s.sample_rate, s.max_frames, seed, threaded);
  s.active_settings = initial.settings;
  s.set_limiter_from_fresh_activation();
  s.seen_restarts = s.plug.host.restarts.load(std::memory_order_acquire);
  s.seen_callbacks = s.plug.host.callbacks.load(std::memory_order_acquire);
  s.log.push_back("init: rate=" + std::to_string(int(s.sample_rate)) +
                  " max=" + std::to_string(s.max_frames) +
                  " modules=" + std::to_string(initial.modules.size()) +
                  " threaded=" + (threaded ? "true" : "false"));
  if (threaded) s.audio->start_thread();

  const int total_steps = s.rng.range(40, 120);
  std::optional<Failure> failure;
  for (int step = 0; step < total_steps; ++step) {
    steps_out = step + 1;
    if (!run_one_step(s, step, presets, failure)) break;
    if (!s.process_between_steps(step, failure)) break;
  }
  s.audio->stop_thread();
  if (!failure && s.audio->has_failure())
    failure = make_failure(seed, steps_out, s.audio->take_failure(), s.log, s.plug, s.editor);
  return failure;
}

std::string dump_failure_patch(const Failure& failure, const std::string& out_dir) {
  std::filesystem::path dir = out_dir.empty() ? std::filesystem::current_path() : std::filesystem::path(out_dir);
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  const std::filesystem::path path =
      dir / ("failure_seed_" + std::to_string(failure.seed) + "_step_" + std::to_string(failure.step) +
             ".json");
  std::ofstream out(path, std::ios::binary);
  if (out) out << failure.patch_text;
  return path.string();
}

void print_failure(const Failure& failure, const std::string& patch_path) {
  std::fprintf(stderr, "FAILURE seed=%llu step=%d\n",
               static_cast<unsigned long long>(failure.seed), failure.step);
  std::fprintf(stderr, "reason: %s\n", failure.reason.c_str());
  std::fprintf(stderr, "steps:\n");
  for (const std::string& line : failure.steps) std::fprintf(stderr, "  %s\n", line.c_str());
  std::fprintf(stderr, "patch: %s\n", patch_path.c_str());
  std::fflush(stderr);
}

}
