// SPDX-License-Identifier: GPL-3.0-or-later
#include "schedule_lanes.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace pmo {

namespace {

using detail::clamp_slot;

std::atomic<std::size_t> g_live_schedules{0};

void remember_values(const NodeIo& old, NodeIo& next, int frames) {
  for (size_t i = 0; i < next.before_swap.size(); ++i)
    next.before_swap[i] = old.swapped ? old.before_swap[i] : old.param_ptrs[i][frames - 1];
}

}

StructuralMailbox::StructuralMailbox(size_t capacity, std::atomic<bool>* notify,
                                     std::shared_ptr<MailboxStats> stats)
    : slots_(std::make_unique<Slot[]>(capacity)),
      capacity_(capacity),
      notify_(notify),
      stats_owner_(std::move(stats)),
      stats_(stats_owner_.get()) {
  stats_->live.fetch_add(1, std::memory_order_relaxed);
}

StructuralMailbox::~StructuralMailbox() { stats_->live.fetch_sub(1, std::memory_order_relaxed); }

void StructuralMailbox::post(uint32_t module, int param, int value) {
  const uint64_t key = (uint64_t(module) << 32) | uint32_t(param);
  const uint64_t seq = seq_.fetch_add(1, std::memory_order_relaxed) + 1;
  for (size_t i = 0; i < capacity_; ++i) {
    Slot& s = slots_[i];
    const uint8_t state = s.state.load(std::memory_order_acquire);
    if (state == 1 && s.key.load(std::memory_order_relaxed) == key) {
      s.value.store(value, std::memory_order_seq_cst);
      s.seq.store(seq, std::memory_order_seq_cst);
      if (s.state.load(std::memory_order_seq_cst) == 1) {
        notify_->store(true, std::memory_order_release);
        return;
      }
    } else if (state == 0) {
      uint8_t expected = 0;
      if (s.state.compare_exchange_strong(expected, 3, std::memory_order_acq_rel,
                                          std::memory_order_acquire)) {
        s.key.store(key, std::memory_order_relaxed);
        s.param.store(param, std::memory_order_relaxed);
        s.value.store(value, std::memory_order_relaxed);
        s.seq.store(seq, std::memory_order_relaxed);
        s.state.store(1, std::memory_order_release);
        notify_->store(true, std::memory_order_release);
        return;
      }
    }
  }
  stats_->full.fetch_add(1, std::memory_order_relaxed);
}

std::vector<StructuralRequest> StructuralMailbox::take() {
  struct Found {
    uint64_t seq = 0;
    StructuralRequest request;
  };
  std::vector<Found> found;
  for (size_t i = 0; i < capacity_; ++i) {
    Slot& s = slots_[i];
    uint8_t expected = 1;
    if (!s.state.compare_exchange_strong(expected, 2, std::memory_order_seq_cst,
                                         std::memory_order_acquire))
      continue;
    const uint64_t key = s.key.load(std::memory_order_seq_cst);
    const int param = s.param.load(std::memory_order_seq_cst);
    const int value = s.value.load(std::memory_order_seq_cst);
    const uint64_t seq = s.seq.load(std::memory_order_seq_cst);
    s.state.store(0, std::memory_order_release);
    found.push_back({seq, {uint32_t(key >> 32), param, value}});
  }
  std::vector<StructuralRequest> out;
  std::vector<uint64_t> seqs;
  for (const Found& f : found) {
    bool merged = false;
    for (size_t i = 0; i < out.size(); ++i) {
      if (out[i].module != f.request.module || out[i].param != f.request.param) continue;
      if (f.seq >= seqs[i]) {
        out[i].value = f.request.value;
        seqs[i] = f.seq;
      }
      merged = true;
      break;
    }
    if (!merged) {
      out.push_back(f.request);
      seqs.push_back(f.seq);
    }
  }
  return out;
}

CompiledSchedule::Impl::Impl() { lane_owner.fill(-1); }

CompiledSchedule::Impl::~Impl() = default;

bool CompiledSchedule::Impl::take_graph_from(Impl& next, bool reset_values) {
  const int fade_len = std::max(2, int(std::llround(kStructuralFadeSeconds * internal_rate)));
  fade_frames = fade_len;
  if (next.mailbox_holder != nullptr) {
    std::swap(mailbox_holder, next.mailbox_holder);
    mailbox = mailbox_holder.get();
    next.mailbox = next.mailbox_holder.get();
  }
  const uint64_t old_seed = seed;
  bool keep_old_schedule = false;
  for (const auto& np : next.nodes) {
    Node& nn = *np;
    nn.fade_old = nullptr;
    nn.fade_pos = 0;
    nn.fade_frames = 0;
    nn.input_fade = false;
    Node* old = nullptr;
    for (const auto& candidate : nodes)
      if (candidate->id == nn.id && candidate->info == nn.info && candidate->groups == nn.groups &&
          candidate->signal_per_voice == nn.signal_per_voice) {
        old = candidate.get();
        break;
      }
    if (old == nullptr) continue;
    if (nn.crossfade) {
      nn.fade_old = old;
      nn.fade_pos = 0;
      nn.fade_frames = fade_len;
      nn.input_fade = !nn.bypass && nn.fade_pass;
      keep_old_schedule = true;
      for (int g = 0; g < nn.groups; ++g)
        if (size_t(g) < nn.fade_signals.size() && size_t(g) < old->rngs.size())
          nn.fade_signals[size_t(g)].rngs = old->rngs[size_t(g)].data();
    } else if (old->fade_old != nullptr && old->fade_pos < old->fade_frames && nn.fade_capable) {
      nn.fade_old = old->fade_old;
      nn.fade_pos = old->fade_pos;
      nn.fade_frames = old->fade_frames;
      nn.input_fade = old->input_fade;
      if (old->shadow) nn.shadow = old->shadow;
      if (old->shadow_rngs.size() == nn.shadow_rngs.size())
        for (size_t g = 0; g < nn.shadow_rngs.size(); ++g)
          nn.shadow_rngs[g] = old->shadow_rngs[g];
    }
  }
  for (size_t n = 0; n < next.nodes.size(); ++n) {
    Node& nn = *next.nodes[n];
    const auto at = std::find_if(nodes.begin(), nodes.end(), [&](const auto& node) { return node->id == nn.id; });
    if (at == nodes.end()) continue;
    Node* old = at->get();
    if (old->info != nn.info || old->groups != nn.groups ||
        old->signal_per_voice != nn.signal_per_voice)
      continue;
    remember_values(ios[size_t(at - nodes.begin())], next.ios[n], block);
    if (!nn.is_note_in && old->outlets.size() == nn.outlets.size()) {
      for (size_t o = 0; o < nn.outlets.size(); ++o)
        if (old->outlets[o].size() == nn.outlets[o].size())
          std::copy(old->outlets[o].begin(), old->outlets[o].end(), nn.outlets[o].begin());
    }
    const bool same_bypass = old->bypass == nn.bypass;
    if (same_bypass && old_seed == next.seed && old->rngs.size() == nn.rngs.size()) {
      for (size_t g = 0; g < nn.rngs.size(); ++g)
        for (size_t l = 0; l < kLanes; ++l) nn.rngs[g][l] = old->rngs[g][l];
    }
    if (same_bypass && nn.is_cc_in && old->cc_lanes.size() == nn.cc_lanes.size()) {
      nn.cc_lanes = old->cc_lanes;
    }
    if (old->params.size() == nn.params.size()) {
      for (size_t p = 0; p < nn.params.size(); ++p) {
        if (old->params[p].per_voice() != nn.params[p].per_voice()) continue;
        const bool same_initial = old->params[p].initial_value() == nn.params[p].initial_value();
        if (reset_values) {
          nn.params[p].take_live_state_from(old->params[p]);
          nn.params[p].set_all(nn.params[p].initial_value(), 0, true);
          if (nn.params[p].per_voice()) {
            int slot = -1;
            for (int c = 0; c < kControlSlots && slot < 0; ++c)
              for (const ParamSource* bound : next.slots[size_t(c)])
                if (bound == &nn.params[p]) {
                  slot = c;
                  break;
                }
            if (slot >= 0) {
              for (int lane = 0; lane < polyphony; ++lane) {
                const int owner = lane_owner[size_t(lane)];
                if (owner < 0) continue;
                const Voice& v = voices[size_t(owner)];
                const float modulation = v.mod_set[size_t(slot)] ? v.mod[size_t(slot)]
                                                                 : slot_global_mod[size_t(slot)];
                if (modulation == 0.0f) continue;
                const float slot_now = clamp_slot(next.slot_value[size_t(slot)] + modulation);
                nn.params[p].set_lane(lane, nn.params[p].value_at_slot(slot_now), 0, true);
              }
            }
          }
        } else if (same_initial) {
          nn.params[p].take_live_state_from(old->params[p]);
        }
      }
    }
  }
  nodes.swap(next.nodes);
  ios.swap(next.ios);
  signals.swap(next.signals);
  cc_in_nodes.swap(next.cc_in_nodes);
  taps.swap(next.taps);
  for (size_t side = 0; side < 2; ++side) {
    audio_in[side].swap(next.audio_in[side]);
    audio_out[side].swap(next.audio_out[side]);
  }
  reads_audio_in = next.reads_audio_in;
  ops.swap(next.ops);
  boundary_plans.swap(next.boundary_plans);
  const bool keep_boundaries =
      next.output_signature == output_signature && boundaries.size() == next.boundaries.size();
  if (!keep_boundaries) boundaries.swap(next.boundaries);
  std::array<bool, kControlSlots> had_slot{};
  for (size_t i = 0; i < slots.size(); ++i) had_slot[i] = !slots[i].empty();
  for (size_t i = 0; i < slots.size(); ++i) slots[i].swap(next.slots[i]);
  for (size_t i = 0; i < slots.size(); ++i) {
    if (!had_slot[i]) {
      slot_value[i] = next.slot_value[i];
      slot_global_mod[i] = next.slot_global_mod[i];
    } else if (reset_values) {
      slot_value[i] = next.slot_value[i];
    }
  }
  seed = next.seed;
  output_signature = next.output_signature;
  text.swap(next.text);
  safety_limiter = next.safety_limiter;
  for (NodeIo& io : ios)
    for (GroupSignals& sig : io.signals) sig.transport = &transport;
  for (const auto& node : nodes)
    for (GroupSignals& sig : node->fade_signals) sig.transport = &transport;
  const uint8_t previous_extra = note_out_extra_used;
  note_out_extra_used = next.note_out_extra_used;
  if ((note_out_extra_used & ~previous_extra) != 0) refresh_note_out_extras();
  note_out_dirty = true;
  return keep_old_schedule;
}

void CompiledSchedule::Impl::reset_state() {
  detach_vm();
  for (Voice& v : voices)
    if (v.in_use) end_voice_physical(&v, false);
  notes.reset();
  lane_owner.fill(-1);
  for (Voice& v : voices) v = Voice{};
  for (const auto& np : nodes) {
    Node& node = *np;
    if (node.instance) {
      const int count = node.is_note_in ? 1 : std::max(1, node.groups);
      for (int g = 0; g < count; ++g) node.instance->reset(g, kAllLanes);
    }
    if (node.shadow) {
      const int count = std::max(1, node.groups);
      for (int g = 0; g < count; ++g) node.shadow->reset(g, kAllLanes);
    }
    for (Signal& outlet : node.outlets) std::fill(outlet.begin(), outlet.end(), f4(0.0f));
    for (Signal& outlet : node.fade_out) std::fill(outlet.begin(), outlet.end(), f4(0.0f));
    for (Signal& inlet : node.fade_in) std::fill(inlet.begin(), inlet.end(), f4(0.0f));
    for (Signal& outlet : node.shadow_out) std::fill(outlet.begin(), outlet.end(), f4(0.0f));
    std::fill(node.shadow_zero.begin(), node.shadow_zero.end(), f4(0.0f));
    for (CcInLane& lane : node.cc_lanes) lane = CcInLane{};
    node.fade_old = nullptr;
    node.fade_pos = 0;
    node.input_fade = false;
  }
  for (Signal& signal : signals) std::fill(signal.begin(), signal.end(), f4(0.0f));
  for (BoundaryState& st : boundaries) {
    for (int lane = 0; lane < st.polyphony; ++lane) st.reset_lane(lane);
    for (ClickFade& fade : st.fades) fade.clear();
  }
  for (Signal& side : audio_in) std::fill(side.begin(), side.end(), f4(0.0f));
  for (Signal& side : audio_out) std::fill(side.begin(), side.end(), f4(0.0f));
  std::fill(note_out.begin(), note_out.end(), 0.0f);
  std::fill(note_out_extra.begin(), note_out_extra.end(), 0.0f);
  std::fill(note_out_bend.begin(), note_out_bend.end(), 0.0f);
  note_out_has_bend = false;
  pending_expression_count = 0;
  pending_cc_count = 0;
  pending_cc_overflow = false;
  cc_snapshot_valid = false;
  note_out_dirty = true;
  note_block_dirty = false;
  current_event_frame = 0;
  note_end_frame = 0;
  guard_reconcile = false;
  sample_time = 0;
  block_index = 0;
  scrub_events = 0;
  guard_events = 0;
}

CompiledSchedule::CompiledSchedule(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {
  g_live_schedules.fetch_add(1, std::memory_order_relaxed);
}
CompiledSchedule::~CompiledSchedule() {
  g_live_schedules.fetch_sub(1, std::memory_order_relaxed);
}
std::size_t CompiledSchedule::live_count() {
  return g_live_schedules.load(std::memory_order_relaxed);
}

std::string dump(const CompiledSchedule& schedule) { return schedule.impl().text; }

}
