// SPDX-License-Identifier: GPL-3.0-or-later
#include "bypass.h"
#include "schedule.h"

#include <pmo/param_map.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace pmo {

namespace {

constexpr double kRampSeconds = 0.005;
constexpr PortInfo kStereoOutlets[] = {{"left", "Left"}, {"right", "Right"}};
constexpr PortInfo kStereoInlets[] = {{"left", "Left"}, {"right", "Right", 0}};

struct AudioIn {
  static constexpr ModuleInfo info = {"audio_in", "Audio In", {}, kStereoOutlets, {}, "Voices and I/O",
                                      "Host audio in (stereo)."};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo& io) {
    for (int side = 0; side < 2; ++side) std::fill_n(io.out(side), io.frames, 0.0f);
  }
};
PMO_MODULE(AudioIn);

struct AudioOut {
  static constexpr ParamInfo params[] = {
      {"gain", "Master", -60.0f, 6.0f, 0.0f, Unit::Decibels, {}, Curve::middle(-12.0f)}};
  static constexpr ModuleInfo info = {"audio_out", "Audio Out", kStereoInlets, {}, params, "Voices and I/O",
                                      "Host audio out (stereo); holds the Safety Limiter."};
  void prepare(const Setup&) {}
  void reset() {}
  void process(const LaneIo&) {}
};
PMO_MODULE(AudioOut);

bool is_audio_in(const Node& node) { return std::string_view(node.info->type) == AudioIn::info.type; }
bool is_audio_out(const Node& node) { return std::string_view(node.info->type) == AudioOut::info.type; }

int octaves_for(RateClass rate_class, double host_rate) {
  const double wanted = rate_class == RateClass::Eco ? 24000.0 : rate_class == RateClass::Normal ? 48000.0 : 96000.0;
  return int(std::lround(std::log2(wanted / host_rate)));
}

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

std::string name_of(const PatchModule& module) {
  return "Module " + std::to_string(module.id) + " (" + module.type + ")";
}

struct Wire {
  size_t from = 0, to = 0;
  int outlet = 0;
  int inlet = -1, param = -1;
  float amount = 1.0f;
  bool feedback = false;
};

class Compiler {
 public:
  Compiler(const Patch& patch, const Registry& registry, double host_rate, NodeCache* cache)
      : patch_(patch), registry_(registry), cache_(cache), out_(std::make_unique<CompiledSchedule::Impl>()) {
    const int block = patch.settings.block_size;
    if (block < 1 || block > kMaxFrames || (block & (block - 1)) != 0)
      fail("the block size must be 1, 2, 4, 8, 16, 32 or 64, not " + std::to_string(block));
    if (!std::isfinite(host_rate) || host_rate < 1000.0 || host_rate > 4e6)
      fail("the sample rate " + std::to_string(host_rate) + " Hz is not supported");
    if (patch.settings.polyphony < 1 || patch.settings.polyphony > kMaxPolyphony)
      fail("Polyphony must be 1 to 128, not " + std::to_string(patch.settings.polyphony));
    out_->block = block;
    out_->host_rate = host_rate;
    out_->octaves = octaves_for(patch.settings.rate_class, host_rate);
    out_->internal_rate = std::ldexp(host_rate, out_->octaves);
    out_->safety_limiter = patch.settings.safety_limiter;
    out_->mono = patch.settings.mono;
    out_->legato = patch.settings.legato;
    out_->glide_time = patch.settings.glide_time;
    out_->note_priority = patch.settings.note_priority;
    out_->polyphony = patch.settings.polyphony;
    out_->groups = groups_for(out_->polyphony);
    out_->seed = patch.settings.seed;
    out_->note_out.assign(size_t(out_->polyphony) * 6 * size_t(block), 0.0f);
    out_->note_out_extra.assign(size_t(out_->polyphony) * 3 * size_t(block), 0.0f);
    out_->note_out_bend.assign(size_t(out_->polyphony) * size_t(block), 0.0f);
    for (Signal& side : out_->audio_in) side = silence_groups(1);
    for (Signal& side : out_->audio_out) side = silence_groups(1);
    zeros_ = new_signal(1);
  }

  std::unique_ptr<CompiledSchedule::Impl> run() {
    make_nodes();
    make_wires();
    mark_feedback();
    for (const Wire& w : wires_)
      if (node(w.from).is_note_in && w.outlet >= 6 && w.outlet <= 8)
        out_->note_out_extra_used = uint8_t(out_->note_out_extra_used | (1u << (w.outlet - 6)));
    infer_roles();
    out_->output_signature[0] = output_signature(0);
    out_->output_signature[1] = output_signature(1);
    finalize_nodes();
    out_->structural_count = 0;
    for (const auto& node : out_->nodes)
      for (const ParamSource& param : node->params)
        if (param.info().structural) ++out_->structural_count;
    make_ios();
    emit_feedback();
    for (size_t node : order()) emit_node(node);
    emit_audio_outs();
    bind_slots();
    prepare_boundaries();
    append_sets();
    out_->vm = std::make_unique<VoiceManager>(out_->responder, out_->mono_responder);
    out_->vm->setPolyphonyGroupVoiceLimit(0, out_->polyphony);
    out_->vm->setPlaymode(0, VoiceManager::PlayMode::POLY_VOICES, 0);
    const bool mono = patch_.settings.mono || patch_.settings.polyphony == 1;
    out_->notes.configure(
        mono ? (patch_.settings.legato ? Notes::Mode::Legato : Notes::Mode::Mono) : Notes::Mode::Poly,
        patch_.settings.note_priority == NotePriority::Low
            ? Notes::Priority::Low
            : patch_.settings.note_priority == NotePriority::High ? Notes::Priority::High
                                                                  : Notes::Priority::Last);
    if (cache_) *cache_ = std::move(new_cache_);
    return std::move(out_);
  }

 private:
  Signal silence_groups(int groups) const {
    return Signal(size_t(groups) * size_t(out_->block), f4(0.0f));
  }
  f4* new_signal(int groups) {
    out_->signals.emplace_back(silence_groups(groups));
    return out_->signals.back().data();
  }
  size_t count() const { return out_->nodes.size(); }
  Node& node(size_t n) const { return *out_->nodes[n]; }

  void make_nodes() {
    std::set<uint32_t> cabled;
    for (const PatchCable& cable : patch_.cables) {
      cabled.insert(cable.from.module);
      cabled.insert(cable.to.module);
    }
    std::map<uint32_t, const PatchModule*> by_id;
    for (const PatchModule& module : patch_.modules) {
      if (registry_.find(module.type) == nullptr) fail("there is no Module type \"" + module.type + "\"");
      if (!by_id.emplace(module.id, &module).second)
        fail("two Modules have the id " + std::to_string(module.id));
      if (module.bypass.value_or(false)) {
        const BypassRule rule = bypass_rule_for(module.type);
        if (rule.kind == BypassKind::Forbidden) fail(name_of(module) + " cannot be bypassed");
        if (rule.kind == BypassKind::Unset) fail(name_of(module) + " has no bypass rule");
      }
    }
    for (const auto& [id, module] : by_id) {
      if (!cabled.contains(id)) continue;
      const RegistryEntry& entry = *registry_.find(module->type);
      const Setup setup{float(out_->internal_rate), out_->block};
      auto made = std::make_shared<Node>();
      made->id = module->id;
      made->info = entry.info;
      made->is_note_in = std::string_view(entry.info->type) == "note_in";
      made->is_voice_mix = std::string_view(entry.info->type) == "voice_mix";
      made->is_cc_in = std::string_view(entry.info->type) == "cc_in";
      if (module->data && entry.load != nullptr) {
        if (cache_ != nullptr) {
          const auto at = cache_->find(module->id);
          if (at != cache_->end()) {
            const NodeCacheEntry& e = at->second;
            if (e.type == module->type && e.block == out_->block &&
                e.internal_rate == out_->internal_rate && e.data != nullptr &&
                e.data_json != nullptr && *e.data_json == *module->data) {
              made->data = e.data;
              made->data_json = e.data_json;
            }
          }
        }
        if (!made->data) {
          std::string error;
          made->data = load_data(entry, *module->data, setup, error);
          if (!made->data) fail(name_of(*module) + ": " + error);
          made->data_json = std::make_shared<const Json>(*module->data);
        }
      }
      const int ramp_frames = std::max(1, int(std::lround(kRampSeconds * out_->internal_rate)));
      for (const ParamInfo& info : entry.info->params) {
        const auto stored = module->params.find(info.id);
        const bool usable = stored != module->params.end() && std::isfinite(stored->second);
        made->params.emplace_back(info, usable ? float(stored->second) : info.def, out_->block, ramp_frames);
      }
      for (size_t p = 0; p < made->params.size(); ++p) made->params[p].identify(id, int(p));
      if (made->is_note_in) {
        for (size_t p = 0; p < entry.info->params.size(); ++p)
          if (std::string_view(entry.info->params[p].id) == "bend_to_pitch") {
            made->note_bend_to_pitch = int(p);
            made->note_bend_choice = made->params[p].initial_value();
          }
      }
      modules_by_id_[id] = module;
      index_[id] = count();
      out_->nodes.push_back(std::move(made));
    }
  }

  size_t cabled_node(uint32_t id) const {
    const auto at = index_.find(id);
    if (at == index_.end()) fail("a Cable leads to Module " + std::to_string(id) + ", which is not in the Patch");
    return at->second;
  }

  void make_wires() {
    for (const PatchCable& cable : patch_.cables) {
      Wire w;
      w.from = cabled_node(cable.from.module);
      w.to = cabled_node(cable.to.module);
      const ModuleInfo& from = *node(w.from).info;
      const ModuleInfo& to = *node(w.to).info;
      w.outlet = index_of(from.outlets, cable.from.outlet);
      if (w.outlet < 0) fail(std::string(from.label) + " has no Outlet \"" + cable.from.outlet + "\"");
      if (!cable.to.inlet.empty()) {
        w.inlet = index_of(to.inlets, cable.to.inlet);
        if (w.inlet < 0) fail(std::string(to.label) + " has no Inlet \"" + cable.to.inlet + "\"");
      } else {
        w.param = index_of(to.params, cable.to.param);
        if (w.param < 0) fail(std::string(to.label) + " has no Parameter \"" + cable.to.param + "\"");
        if (to.params[size_t(w.param)].unit == Unit::Choice)
          fail(std::string(to.label) + ": the Choice \"" + cable.to.param + "\" takes no Cables");
      }
      w.amount = float(cable.amount);
      wires_.push_back(w);
    }
  }

  void mark_feedback() {
    std::vector<std::vector<size_t>> next(count());
    for (Wire& w : wires_) {
      w.feedback = reaches(next, w.to, w.from);
      if (!w.feedback) next[w.from].push_back(w.to);
    }
  }

  static bool reaches(const std::vector<std::vector<size_t>>& next, size_t from, size_t to) {
    std::vector<bool> seen(next.size());
    std::vector<size_t> open{from};
    seen[from] = true;
    while (!open.empty()) {
      const size_t at = open.back();
      open.pop_back();
      if (at == to) return true;
      for (size_t n : next[at])
        if (!seen[n]) {
          seen[n] = true;
          open.push_back(n);
        }
    }
    return false;
  }

  std::vector<size_t> order() const {
    std::vector<int> waiting(count());
    for (const Wire& w : wires_)
      if (!w.feedback) ++waiting[w.to];
    std::set<size_t> ready;
    for (size_t n = 0; n < count(); ++n)
      if (waiting[n] == 0) ready.insert(n);
    std::vector<size_t> sorted;
    while (!ready.empty()) {
      const size_t n = *ready.begin();
      ready.erase(ready.begin());
      sorted.push_back(n);
      for (const Wire& w : wires_)
        if (!w.feedback && w.from == n && --waiting[w.to] == 0) ready.insert(w.to);
    }
    return sorted;
  }

  std::vector<bool> driven_without_notes() const {
    std::vector<bool> driven(count());
    std::vector<size_t> queue;
    for (size_t n = 0; n < count(); ++n)
      if (node(n).info->runs_by_itself) {
        driven[n] = true;
        queue.push_back(n);
      }
    for (size_t at = 0; at < queue.size(); ++at)
      for (const Wire& w : wires_)
        if (w.from == queue[at] && w.inlet >= 0 && !driven[w.to] &&
            !node(w.to).info->inlets[size_t(w.inlet)].only_scales) {
          driven[w.to] = true;
          queue.push_back(w.to);
        }
    return driven;
  }

  void mark_nodes_that_follow_notes(const std::vector<std::vector<size_t>>& outgoing) {
    const std::vector<bool> driven = driven_without_notes();
    std::vector<size_t> queue;
    for (size_t n = 0; n < count(); ++n)
      if (node(n).is_note_in) queue.push_back(n);
    for (size_t at = 0; at < queue.size(); ++at)
      for (size_t dest : outgoing[queue[at]]) {
        Node& d = node(dest);
        if (d.follows_notes || driven[dest] || !d.runs_per_voice || d.is_note_in || d.is_voice_mix) continue;
        d.follows_notes = true;
        queue.push_back(dest);
      }
  }

  void infer_roles() {
    bool has_note_in = false;
    for (size_t n = 0; n < count(); ++n)
      if (node(n).is_note_in) has_note_in = true;
    if (!has_note_in) return;
    std::vector<std::vector<size_t>> outgoing(count()), incoming(count());
    for (const Wire& w : wires_) {
      outgoing[w.from].push_back(w.to);
      incoming[w.to].push_back(w.from);
    }
    for (size_t n = 0; n < count(); ++n) {
      Node& m = node(n);
      if (m.is_note_in) m.runs_per_voice = true;
      if (m.is_voice_mix) m.runs_per_voice = true;
    }
    std::vector<uint8_t> seen(count(), 0);
    std::vector<size_t> queue;
    for (size_t n = 0; n < count(); ++n)
      if (node(n).is_note_in) {
        seen[n] = 1;
        queue.push_back(n);
      }
    for (size_t qi = 0; qi < queue.size(); ++qi) {
      const size_t at = queue[qi];
      for (size_t dest : outgoing[at]) {
        Node& d = node(dest);
        if (is_audio_in(d) || is_audio_out(d)) continue;
        if (d.is_voice_mix) continue;
        if (!seen[dest]) {
          seen[dest] = 1;
          d.runs_per_voice = true;
          queue.push_back(dest);
        }
      }
    }
    mark_nodes_that_follow_notes(outgoing);
    bool changed = true;
    while (changed) {
      changed = false;
      for (size_t n = 0; n < count(); ++n) {
        Node& m = node(n);
        if (m.runs_per_voice || m.is_note_in || m.is_voice_mix || is_audio_in(m) || is_audio_out(m)) continue;
        bool fed_excluded = false;
        for (size_t src : incoming[n]) {
          const Node& s = node(src);
          if (s.is_voice_mix || is_audio_in(s)) fed_excluded = true;
        }
        if (fed_excluded || outgoing[n].empty()) continue;
        bool all = true;
        for (size_t dest : outgoing[n]) {
          const Node& d = node(dest);
          if (d.is_voice_mix) continue;
          if (!d.runs_per_voice || d.is_note_in || d.is_voice_mix || is_audio_in(d) || is_audio_out(d)) {
            all = false;
            break;
          }
        }
        if (all) {
          m.runs_per_voice = true;
          changed = true;
        }
      }
    }
    for (size_t n = 0; n < count(); ++n) {
      Node& m = node(n);
      m.signal_per_voice = m.runs_per_voice && !m.is_voice_mix;
    }
  }

  static uint64_t mix_value(uint64_t h, uint64_t value) {
    h ^= value;
    return h * 1099511628211ull;
  }

  static uint64_t hash_text(uint64_t h, std::string_view text) {
    for (unsigned char c : text) h = mix_value(h, c);
    return mix_value(h, 0x100u);
  }

  uint64_t output_signature(int side) const {
    uint64_t h = mix_value(1469598103934665603ull, uint64_t(out_->seed));
    h = mix_value(h, uint64_t(out_->safety_limiter));
    h = mix_value(h, uint64_t(out_->polyphony));
    std::set<size_t> ancestors;
    std::vector<size_t> stack;
    for (size_t n = 0; n < count(); ++n) {
      if (!is_audio_out(node(n))) continue;
      for (const Wire& w : wires_)
        if (w.to == n && w.inlet == side && ancestors.insert(w.from).second) stack.push_back(w.from);
    }
    while (!stack.empty()) {
      const size_t at = stack.back();
      stack.pop_back();
      for (const Wire& w : wires_)
        if (w.to == at && ancestors.insert(w.from).second) stack.push_back(w.from);
    }
    for (size_t n : ancestors) {
      const Node& m = node(n);
      h = mix_value(h, m.id);
      h = hash_text(h, m.info->type);
      h = mix_value(h, uint64_t(m.runs_per_voice));
      for (const ParamSource& p : m.params) {
        uint32_t bits = 0;
        const float value = p.initial_value();
        std::memcpy(&bits, &value, sizeof(bits));
        h = mix_value(h, bits);
      }
    }
    for (const Wire& w : wires_) {
      const bool to_out_side = is_audio_out(node(w.to)) && w.inlet == side;
      if (!to_out_side && !(ancestors.contains(w.from) && ancestors.contains(w.to))) continue;
      h = mix_value(h, node(w.from).id);
      h = mix_value(h, uint64_t(w.outlet));
      h = mix_value(h, node(w.to).id);
      h = mix_value(h, uint64_t(w.inlet + 1));
      h = mix_value(h, uint64_t(w.param + 1));
      uint64_t amount = 0;
      std::memcpy(&amount, &w.amount, sizeof(w.amount));
      h = mix_value(h, amount);
      h = mix_value(h, uint64_t(w.feedback));
    }
    return h;
  }

  void finalize_nodes() {
    new_cache_.clear();
    for (size_t n = 0; n < count(); ++n) {
      Node& m = node(n);
      const PatchModule& pm = *modules_by_id_.at(m.id);
      const RegistryEntry& entry = *registry_.find(pm.type);
      const int lanes = (m.signal_per_voice && !m.is_note_in) ? out_->polyphony : 1;
      m.groups = m.signal_per_voice ? out_->groups : 1;
      if (m.is_cc_in) {
        m.cc_lanes.assign(size_t(lanes), CcInLane{});
        out_->cc_in_nodes.push_back(&m);
      }
      const std::string_view type_name(pm.type);
      const bool is_tap = type_name == "scope" || type_name == "meter";
      if (is_tap) {
        const TapKind kind = type_name == "scope" ? TapKind::Scope : TapKind::Meter;
        if (cache_ != nullptr) {
          const auto at = cache_->find(m.id);
          if (at != cache_->end() && at->second.type == pm.type &&
              at->second.internal_rate == out_->internal_rate && at->second.tap != nullptr) {
            m.tap = at->second.tap;
          }
        }
        if (!m.tap && out_->taps.size() < TapHub::kMaxSlots)
          m.tap = TapHub::make_slot(m.id, kind, out_->internal_rate);
        if (m.tap) out_->taps.push_back(m.tap);
      }
      const bool bypassed = pm.bypass.value_or(false);
      const BypassRule rule = bypass_rule_for(pm.type);
      m.bypass = bypassed;
      m.fade_pass = rule.kind == BypassKind::Pass;
      m.bypass_src.assign(entry.info->outlets.size(), -1);
      if (bypassed && rule.kind == BypassKind::Pass) {
        for (size_t r = 0; r < rule.route_count; ++r) {
          const int inlet = index_of(entry.info->inlets, rule.routes[r].inlet);
          const int outlet = index_of(entry.info->outlets, rule.routes[r].outlet);
          if (inlet < 0 || outlet < 0) fail(name_of(pm) + " has a broken bypass route");
          m.bypass_src[size_t(outlet)] = inlet;
        }
      }
      std::vector<int> structural(entry.info->params.size(), 0);
      for (size_t p = 0; p < entry.info->params.size(); ++p)
        if (entry.info->params[p].structural) structural[p] = int(m.params[p].initial_value());
      const Setup setup{float(out_->internal_rate), out_->block, std::span<const int>(structural)};
      bool reused = false;
      bool structural_changed = false;
      bool bypass_changed = false;
      bool prior_fade_capable = false;
      if (cache_ != nullptr) {
        const auto at = cache_->find(m.id);
        if (at != cache_->end()) {
          const NodeCacheEntry& e = at->second;
          const bool same_shape = e.type == pm.type && e.runs_per_voice == m.runs_per_voice &&
                                  e.signal_per_voice == m.signal_per_voice &&
                                  e.is_note_in == m.is_note_in && e.is_voice_mix == m.is_voice_mix &&
                                  e.groups == m.groups && e.block == out_->block &&
                                  e.polyphony == out_->polyphony &&
                                  e.internal_rate == out_->internal_rate &&
                                  e.host_rate == out_->host_rate;
          if (same_shape) {
            prior_fade_capable = e.fade_capable;
            const bool was_bypassed = e.instance == nullptr;
            if (was_bypassed != bypassed) {
              bypass_changed = true;
            } else if (!bypassed) {
              if (e.structural == structural) {
                reused = true;
                m.instance = e.instance;
              } else {
                structural_changed = true;
              }
            } else {
              reused = true;
            }
          }
        }
      }
      if (!bypassed && !reused) {
        std::unique_ptr<ModuleInstance> made = entry.make(lanes);
        made->prepare(setup);
        m.instance = std::shared_ptr<ModuleInstance>(std::move(made));
      }
      if (bypassed) m.instance.reset();
      m.crossfade = structural_changed || bypass_changed;
      m.fade_capable = cache_ == nullptr || m.crossfade || prior_fade_capable;
      if (m.crossfade && !bypassed && m.fade_pass) {
        std::unique_ptr<ModuleInstance> made = entry.make(lanes);
        made->prepare(setup);
        m.shadow = std::shared_ptr<ModuleInstance>(std::move(made));
      }
      m.outlets.assign(entry.info->outlets.size(), silence_groups(m.groups));
      if (m.fade_capable) {
        m.fade_out.resize(entry.info->outlets.size());
        for (Signal& outlet : m.fade_out) outlet.assign(size_t(m.groups) * size_t(out_->block), f4(0.0f));
      }
      m.rngs.assign(size_t(m.groups), std::array<Rng, kLanes>{});
      for (int g = 0; g < m.groups; ++g)
        for (int l = 0; l < kLanes; ++l) {
          const uint32_t lane = m.signal_per_voice ? uint32_t(g * kLanes + l) : uint32_t(l);
          m.rngs[size_t(g)][size_t(l)].seed(out_->seed, m.id, lane);
        }
      if (m.fade_capable && m.fade_pass) {
        m.shadow_rngs.assign(size_t(m.groups), std::array<Rng, kLanes>{});
        for (int g = 0; g < m.groups; ++g)
          for (int l = 0; l < kLanes; ++l) {
            const uint32_t lane = m.signal_per_voice ? uint32_t(g * kLanes + l) : uint32_t(l);
            m.shadow_rngs[size_t(g)][size_t(l)].seed(out_->seed, m.id, lane);
          }
      }
      for (ParamSource& param : m.params) param.configure(m.groups, out_->block, m.signal_per_voice);
      new_cache_[m.id] = NodeCacheEntry{pm.type,
                                        m.runs_per_voice,
                                        m.signal_per_voice,
                                        m.is_note_in,
                                        m.is_voice_mix,
                                        m.groups,
                                        out_->block,
                                        out_->polyphony,
                                        out_->internal_rate,
                                        out_->host_rate,
                                        m.instance,
                                        std::move(structural),
                                        m.fade_capable,
                                        m.tap,
                                        m.data_json,
                                        m.data};
    }
  }

  void make_ios() {
    for (size_t n = 0; n < count(); ++n) {
      Node& module = node(n);
      const ModuleInfo& info = *module.info;
      const int groups = module.groups;
      const int nin = int(info.inlets.size());
      const int nparams = int(info.params.size());
      const int nout = int(info.outlets.size());
      NodeIo& io = out_->ios.emplace_back();
      io.inlet_ptrs.assign(size_t(groups) * size_t(nin), zeros_);
      io.param_ptrs.assign(size_t(groups) * size_t(nparams), nullptr);
      io.outlet_ptrs.assign(size_t(groups) * size_t(nout), nullptr);
      io.connected = std::make_unique<bool[]>(size_t(nin));
      for (int i = 0; i < nin; ++i) io.connected[size_t(i)] = false;
      io.steady.assign(size_t(groups) * size_t(nparams), LaneBits(0));
      io.before_swap.assign(size_t(groups) * size_t(nparams), f4(std::numeric_limits<float>::quiet_NaN()));
      for (int g = 0; g < groups; ++g) {
        for (int o = 0; o < nout; ++o)
          io.outlet_ptrs[size_t(g) * size_t(nout) + size_t(o)] =
              module.outlets[size_t(o)].data() + size_t(g) * size_t(out_->block);
        for (int p = 0; p < nparams; ++p)
          io.param_ptrs[size_t(g) * size_t(nparams) + size_t(p)] =
              module.params[size_t(p)].frames(module.signal_per_voice ? g : 0);
      }
      io.signals.resize(size_t(groups));
      for (int g = 0; g < groups; ++g) {
        io.signals[size_t(g)] = {
            .frames = out_->block,
            .inlets = nin ? io.inlet_ptrs.data() + size_t(g) * size_t(nin) : io.inlet_ptrs.data(),
            .connected = io.connected.get(),
            .params = nparams ? io.param_ptrs.data() + size_t(g) * size_t(nparams) : io.param_ptrs.data(),
            .steady = nparams ? io.steady.data() + size_t(g) * size_t(nparams) : io.steady.data(),
            .outlets = nout ? io.outlet_ptrs.data() + size_t(g) * size_t(nout) : io.outlet_ptrs.data(),
            .rngs = module.rngs[size_t(g)].data(),
            .transport = &out_->transport,
            .data = module.data.get()};
      }
    }
    for (size_t n = 0; n < count(); ++n) {
      Node& module = node(n);
      if (!module.fade_capable) continue;
      const int nin = int(module.info->inlets.size());
      const int nout = int(module.info->outlets.size());
      NodeIo& io = out_->ios[n];
      module.fade_ptrs.assign(size_t(module.groups) * size_t(nout), nullptr);
      for (int g = 0; g < module.groups; ++g)
        for (int o = 0; o < nout; ++o)
          module.fade_ptrs[size_t(g) * size_t(nout) + size_t(o)] =
              module.fade_out[size_t(o)].data() + size_t(g) * size_t(out_->block);
      module.fade_signals.resize(size_t(module.groups));
      for (int g = 0; g < module.groups; ++g) {
        module.fade_signals[size_t(g)] = io.signals[size_t(g)];
        module.fade_signals[size_t(g)].outlets =
            nout ? module.fade_ptrs.data() + size_t(g) * size_t(nout) : module.fade_ptrs.data();
        module.fade_signals[size_t(g)].rngs = nullptr;
      }
      module.fade_in.assign(size_t(nin), silence_groups(module.groups));
      module.fade_in_ptrs.assign(size_t(module.groups) * size_t(nin), nullptr);
      for (int g = 0; g < module.groups; ++g)
        for (int i = 0; i < nin; ++i)
          module.fade_in_ptrs[size_t(g) * size_t(nin) + size_t(i)] =
              module.fade_in[size_t(i)].data() + size_t(g) * size_t(out_->block);
      if (module.fade_pass) {
        module.shadow_out.resize(size_t(nout));
        for (Signal& outlet : module.shadow_out)
          outlet.assign(size_t(module.groups) * size_t(out_->block), f4(0.0f));
        module.shadow_ptrs.assign(size_t(module.groups) * size_t(nout), nullptr);
        for (int g = 0; g < module.groups; ++g)
          for (int o = 0; o < nout; ++o)
            module.shadow_ptrs[size_t(g) * size_t(nout) + size_t(o)] =
                module.shadow_out[size_t(o)].data() + size_t(g) * size_t(out_->block);
        module.shadow_zero = silence_groups(module.groups);
        module.shadow_in_ptrs.assign(size_t(module.groups) * size_t(nin), nullptr);
        for (int g = 0; g < module.groups; ++g)
          for (int i = 0; i < nin; ++i)
            module.shadow_in_ptrs[size_t(g) * size_t(nin) + size_t(i)] =
                module.shadow_zero.data() + size_t(g) * size_t(out_->block);
      }
    }
  }

  SourceSignal source(const Wire& w) {
    if (w.feedback) {
      const auto it = previous_.find({w.from, w.outlet});
      return {it->second.from, it->second.per_voice, w.amount};
    }
    Node& from = node(w.from);
    if (is_audio_in(from)) {
      out_->reads_audio_in = true;
      return {out_->audio_in[size_t(w.outlet)].data(), false, w.amount};
    }
    return {from.outlets[size_t(w.outlet)].data(), from.signal_per_voice, w.amount};
  }

  void emit_feedback() {
    for (const Wire& w : wires_)
      if (w.feedback) previous_.try_emplace(std::pair<size_t, int>{w.from, w.outlet});
    for (auto& [key, entry] : previous_) {
      Node& from = node(key.first);
      const size_t outlet = size_t(key.second);
      const int groups = from.signal_per_voice ? out_->groups : 1;
      f4* buffer = new_signal(groups);
      entry = {buffer, from.signal_per_voice};
      out_->ops.push_back({.kind = Op::Kind::Feedback,
                           .node = &from,
                           .from = from.outlets[outlet].data(),
                           .to = buffer,
                           .feedback_per_voice = from.signal_per_voice,
                           .feedback_frames = groups * out_->block});
      out_->text += "feedback " + std::to_string(from.id) + "." + from.info->outlets[outlet].id + "\n";
    }
  }

  int add_auto_boundary(const SourceSignal& src) {
    f4* target = new_signal(1);
    const int bi = int(out_->boundary_plans.size());
    BoundaryPlan plan;
    plan.voice_mix = false;
    plan.in[0] = {src.from, src.per_voice, src.amount};
    plan.n_in = 1;
    plan.out[0] = target;
    out_->boundary_plans.push_back(plan);
    out_->ops.push_back({.kind = Op::Kind::Boundary, .boundary = bi});
    return bi;
  }

  SourceSignal broadcast_source(const SourceSignal& s) {
    if (s.per_voice || s.from == zeros_) return s;
    f4* target = new_signal(out_->groups);
    out_->ops.push_back({.kind = Op::Kind::Broadcast, .from = s.from, .to = target});
    return {target, true, s.amount};
  }

  std::vector<SourceSignal> resolve_sources(size_t n, int inlet, bool param) {
    std::vector<SourceSignal> result;
    for (const Wire& w : wires_) {
      const bool matches = param ? (w.to == n && w.param == inlet) : (w.to == n && w.inlet == inlet);
      if (matches) result.push_back(source(w));
    }
    return result;
  }

  void emit_inlets(size_t n) {
    Node& module = node(n);
    NodeIo& io = out_->ios[n];
    const int nin = int(module.info->inlets.size());
    const bool consumer_pv = module.signal_per_voice;
    for (int i = 0; i < nin; ++i) {
      std::vector<SourceSignal> sources = resolve_sources(n, i, false);
      io.connected[size_t(i)] = !sources.empty();
      if (sources.empty()) {
        for (int g = 0; g < module.groups; ++g)
          io.inlet_ptrs[size_t(g) * size_t(nin) + size_t(i)] = zeros_;
        continue;
      }
      if (consumer_pv) {
        if (sources.size() == 1) {
          const SourceSignal s = broadcast_source(sources[0]);
          if (s.amount == 1.0f) {
            for (int g = 0; g < module.groups; ++g)
              io.inlet_ptrs[size_t(g) * size_t(nin) + size_t(i)] =
                  s.per_voice ? s.from + size_t(g) * size_t(out_->block) : s.from;
          } else {
            f4* target = new_signal(out_->groups);
            for (int g = 0; g < module.groups; ++g)
              io.inlet_ptrs[size_t(g) * size_t(nin) + size_t(i)] =
                  target + size_t(g) * size_t(out_->block);
            std::vector<CableSignal> cables{{s.from, s.amount, s.per_voice}};
            out_->ops.push_back({.kind = Op::Kind::Sum,
                                 .node = &module,
                                 .io = &io,
                                 .node_index = int(n),
                                 .to = target,
                                 .per_voice = true,
                                 .cables = std::move(cables)});
          }
        } else {
          f4* target = new_signal(out_->groups);
          std::vector<CableSignal> cables;
          for (const SourceSignal& raw : sources) {
            const SourceSignal s = broadcast_source(raw);
            cables.push_back({s.from, s.amount, s.per_voice});
          }
          for (int g = 0; g < module.groups; ++g)
            io.inlet_ptrs[size_t(g) * size_t(nin) + size_t(i)] =
                target + size_t(g) * size_t(out_->block);
          out_->ops.push_back({.kind = Op::Kind::Sum,
                               .node = &module,
                               .io = &io,
                               .node_index = int(n),
                               .to = target,
                               .per_voice = true,
                               .cables = std::move(cables)});
        }
      } else {
        std::vector<SourceSignal> once;
        for (const SourceSignal& s : sources) {
          if (s.per_voice) {
            const int bi = add_auto_boundary(s);
            once.push_back({out_->boundary_plans[size_t(bi)].out[0], false, 1.0f});
          } else {
            once.push_back(s);
          }
        }
        if (once.size() == 1 && once[0].amount == 1.0f) {
          io.inlet_ptrs[size_t(i)] = once[0].from;
        } else {
          f4* target = new_signal(1);
          std::vector<CableSignal> cables;
          for (const SourceSignal& s : once) cables.push_back({s.from, s.amount, false});
          io.inlet_ptrs[size_t(i)] = target;
          out_->ops.push_back({.kind = Op::Kind::Sum,
                               .node = &module,
                               .io = &io,
                               .node_index = int(n),
                               .to = target,
                               .per_voice = false,
                               .cables = std::move(cables)});
        }
      }
      out_->text += "  " + std::string(module.info->inlets[size_t(i)].id) + "\n";
    }
    for (int i = 0; i < nin; ++i) {
      const int copied = module.info->inlets[size_t(i)].copies;
      if (!io.connected[size_t(i)] && copied >= 0 && copied < nin) {
        for (int g = 0; g < module.groups; ++g)
          io.inlet_ptrs[size_t(g) * size_t(nin) + size_t(i)] =
              io.inlet_ptrs[size_t(g) * size_t(nin) + size_t(copied)];
      }
    }
  }

  void emit_params(size_t n) {
    Node& module = node(n);
    NodeIo& io = out_->ios[n];
    if (module.params.empty()) return;
    const int nparams = int(module.params.size());
    out_->ops.push_back({.kind = Op::Kind::Params, .node = &module, .io = &io, .node_index = int(n)});
    for (int p = 0; p < nparams; ++p) {
      std::vector<SourceSignal> sources = resolve_sources(n, p, true);
      if (sources.empty()) continue;
      if (module.signal_per_voice) {
        f4* target = new_signal(out_->groups);
        for (int g = 0; g < module.groups; ++g)
          io.param_ptrs[size_t(g) * size_t(nparams) + size_t(p)] =
              target + size_t(g) * size_t(out_->block);
        std::vector<CableSignal> cables;
        for (const Wire& w : wires_)
          if (w.to == n && w.param == p) {
            const SourceSignal s = broadcast_source(source(w));
            cables.push_back({s.from, w.amount, s.per_voice});
          }
        out_->ops.push_back({.kind = Op::Kind::Modulate,
                             .node = &module,
                             .io = &io,
                             .node_index = int(n),
                             .param = p,
                             .from = module.params[size_t(p)].frames(),
                             .to = target,
                             .per_voice = true,
                             .cables = std::move(cables)});
      } else {
        std::vector<CableSignal> cables;
        for (const Wire& w : wires_)
          if (w.to == n && w.param == p) {
            const SourceSignal s = source(w);
            if (s.per_voice) {
              const int bi = add_auto_boundary(s);
              cables.push_back({out_->boundary_plans[size_t(bi)].out[0], 1.0f, false});
            } else {
              cables.push_back({s.from, w.amount, false});
            }
          }
        f4* target = new_signal(1);
        io.param_ptrs[size_t(p)] = target;
        out_->ops.push_back({.kind = Op::Kind::Modulate,
                             .node = &module,
                             .io = &io,
                             .node_index = int(n),
                             .param = p,
                             .from = module.params[size_t(p)].frames(),
                             .to = target,
                             .per_voice = false,
                             .cables = std::move(cables)});
      }
      out_->text += "  " + std::string(module.info->params[size_t(p)].id) + " = clamp\n";
    }
  }

  SourceSignal resolve_voice_mix_inlet(size_t n, int inlet, NodeIo& io) {
    (void)io;
    std::vector<SourceSignal> sources = resolve_sources(n, inlet, false);
    if (sources.empty()) return {zeros_, false};
    if (sources.size() == 1 && sources[0].amount == 1.0f) return sources[0];
    bool any_per_voice = false;
    for (const SourceSignal& s : sources)
      if (s.per_voice) any_per_voice = true;
    if (any_per_voice) {
      f4* target = new_signal(out_->groups);
      std::vector<CableSignal> cables;
      for (const SourceSignal& raw : sources) {
        const SourceSignal s = broadcast_source(raw);
        cables.push_back({s.from, s.amount, s.per_voice});
      }
      out_->ops.push_back({.kind = Op::Kind::Sum,
                           .node = &node(n),
                           .io = &out_->ios[n],
                           .node_index = int(n),
                           .to = target,
                           .per_voice = true,
                           .cables = std::move(cables)});
      return {target, true};
    }
    f4* target = new_signal(1);
    std::vector<CableSignal> cables;
    for (const SourceSignal& s : sources) cables.push_back({s.from, s.amount, false});
    out_->ops.push_back({.kind = Op::Kind::Sum,
                         .node = &node(n),
                         .io = &out_->ios[n],
                         .node_index = int(n),
                         .to = target,
                         .per_voice = false,
                         .cables = std::move(cables)});
    return {target, false};
  }

  void emit_voice_mix(size_t n) {
    Node& module = node(n);
    NodeIo& io = out_->ios[n];
    emit_params(n);
    SourceSignal left = resolve_voice_mix_inlet(n, 0, io);
    bool right_connected = false;
    for (const Wire& w : wires_)
      if (w.to == n && w.inlet == 1) right_connected = true;
    SourceSignal right = right_connected ? resolve_voice_mix_inlet(n, 1, io) : left;
    if (module.info->inlets.size() > 1 && module.info->inlets[1].copies >= 0 && !right_connected)
      right = left;
    SourceSignal pan = resolve_voice_mix_inlet(n, 2, io);
    int max_tail = -1;
    for (size_t p = 0; p < module.info->params.size(); ++p)
      if (std::string_view(module.info->params[p].id) == "max_tail") max_tail = int(p);
    BoundaryPlan plan;
    plan.voice_mix = true;
    plan.in[0] = {left.from, left.per_voice, left.amount};
    plan.in[1] = {right.from, right.per_voice, right.amount};
    plan.in[2] = {pan.from, pan.per_voice, pan.amount};
    plan.n_in = 3;
    plan.out[0] = module.outlets[0].data();
    plan.out[1] = module.outlets[1].data();
    plan.node_index = int(n);
    plan.max_tail_param = max_tail;
    const int bi = int(out_->boundary_plans.size());
    out_->boundary_plans.push_back(plan);
    out_->ops.push_back({.kind = Op::Kind::Boundary, .node = &module, .node_index = int(n), .boundary = bi});
  }

  void emit_node(size_t n) {
    Node& module = node(n);
    if (is_audio_out(module)) return;
    out_->text += (module.bypass ? "bypass " : "run ") + std::to_string(module.id) + " " +
                  module.info->type + "\n";
    if (is_audio_in(module)) return;
    if (module.is_note_in) {
      out_->ops.push_back({.kind = Op::Kind::NoteIn, .node = &module, .node_index = int(n)});
      return;
    }
    if (module.is_voice_mix && module.runs_per_voice) {
      emit_voice_mix(n);
      return;
    }
    if (module.bypass) {
      const BypassRule rule = bypass_rule_for(module.info->type);
      if (rule.kind == BypassKind::Pass || module.crossfade) emit_inlets(n);
      if (module.crossfade) emit_params(n);
      out_->ops.push_back({.kind = Op::Kind::Bypass, .node = &module, .io = &out_->ios[n], .node_index = int(n)});
      return;
    }
    if (module.is_cc_in) {
      emit_params(n);
      out_->ops.push_back({.kind = Op::Kind::CcIn, .node = &module, .io = &out_->ios[n], .node_index = int(n)});
      return;
    }
    emit_inlets(n);
    emit_params(n);
    out_->ops.push_back({.kind = Op::Kind::Run, .node = &module, .io = &out_->ios[n], .node_index = int(n)});
    if (module.tap != nullptr)
      out_->ops.push_back({.kind = Op::Kind::Tap, .node = &module, .io = &out_->ios[n], .node_index = int(n)});
  }

  void emit_audio_outs() {
    for (size_t n = 0; n < count(); ++n) {
      if (!is_audio_out(node(n))) continue;
      out_->text += "out " + std::to_string(node(n).id) + " " + node(n).info->type + "\n";
      emit_inlets(n);
      emit_params(n);
      out_->ops.push_back({.kind = Op::Kind::Out, .node = &node(n), .io = &out_->ios[n], .node_index = int(n)});
    }
  }

  void bind_slots() {
    for (const ExposedControl& control : patch_.exposed) {
      const auto at = index_.find(control.module);
      if (at == index_.end() || control.slot < 0 || control.slot >= kControlSlots) continue;
      Node& module = node(at->second);
      const int p = index_of(module.info->params, control.param);
      if (p >= 0) {
        ParamSource& param = module.params[size_t(p)];
        out_->slots[size_t(control.slot)].push_back(&param);
        out_->slot_value[size_t(control.slot)] =
            param.initial_slot();
      }
    }
  }

  void prepare_boundaries() {
    const int quiet_frames = std::max(1, int(std::lround(0.05 * out_->internal_rate)));
    const int window_blocks = std::max(1, (quiet_frames + out_->block - 1) / out_->block);
    out_->boundaries.resize(out_->boundary_plans.size());
    for (BoundaryState& st : out_->boundaries)
      st.prepare(out_->polyphony, out_->block, window_blocks, float(out_->internal_rate));
  }

  void append_sets() {
    out_->text += "per-voice:";
    for (size_t n = 0; n < count(); ++n)
      if (node(n).runs_per_voice) out_->text += " " + std::to_string(node(n).id);
    out_->text += "\nonce-per-patch:";
    for (size_t n = 0; n < count(); ++n)
      if (!node(n).runs_per_voice) out_->text += " " + std::to_string(node(n).id);
    out_->text += "\n";
  }

  struct FeedbackInfo {
    f4* from = nullptr;
    bool per_voice = false;
  };

  const Patch& patch_;
  const Registry& registry_;
  NodeCache* cache_ = nullptr;
  NodeCache new_cache_;
  std::unique_ptr<CompiledSchedule::Impl> out_;
  f4* zeros_ = nullptr;
  std::map<uint32_t, size_t> index_;
  std::map<uint32_t, const PatchModule*> modules_by_id_;
  std::vector<Wire> wires_;
  std::map<std::pair<size_t, int>, FeedbackInfo> previous_;
};

}

CompileResult compile(const Patch& patch, const Registry& registry, double host_rate) {
  return compile(patch, registry, host_rate, nullptr);
}

CompileResult compile(const Patch& patch, const Registry& registry, double host_rate,
                      NodeCache* cache) {
  try {
    return {std::make_unique<CompiledSchedule>(Compiler(patch, registry, host_rate, cache).run()), {}};
  } catch (const std::exception& e) {
    return {nullptr, e.what()};
  } catch (...) {
    return {nullptr, "the Patch could not be compiled"};
  }
}

void ensure_builtin_modules() {}

}
