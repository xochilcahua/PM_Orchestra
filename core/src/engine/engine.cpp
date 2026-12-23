// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/denormals.h>
#include <pmo/dsp/safety_limiter.h>
#include <pmo/engine.h>
#include <pmo/math.h>
#include <pmo/param_map.h>

#include "rate_converter.h"
#include "schedule.h"

#include <readerwriterqueue.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>

namespace pmo {

int output_converter_delay(int octaves) {
  double delay = 0.0;
  for (int stage = 1; stage <= octaves; ++stage) delay += std::ldexp(2.0, 1 - stage);
  for (int stage = 1; stage <= -octaves; ++stage) delay += std::ldexp(2.0, stage);
  return int(std::lround(delay));
}

namespace {

struct Quantum {
  int host_frames;
  int blocks;
};

Quantum quantum_of(const CompiledSchedule::Impl& schedule) {
  const int ratio = 1 << std::abs(schedule.octaves);
  if (schedule.octaves <= 0) return {schedule.block * ratio, 1};
  return {std::max(schedule.block / ratio, 1), std::max(ratio / schedule.block, 1)};
}

struct QueuedEdit {
  enum class Kind : uint8_t { Swap, Param, Slot };
  Kind kind = Kind::Swap;
  CompiledSchedule* schedule = nullptr;
  uint32_t module = 0;
  int index = 0;
  float value = 0.0f;
  uint64_t slot_state = 0;
  bool reset_values = false;
};

constexpr int kMaxQueuedSwaps = 64;

using Stereo = std::array<std::vector<float>, 2>;

Stereo silence(int frames) { return {std::vector<float>(size_t(frames)), std::vector<float>(size_t(frames))}; }

float finite_or_zero(float x) { return std::isfinite(x) ? x : 0.0f; }

void scrub(Stereo& signal) {
  for (auto& side : signal)
    for (float& x : side) x = finite_or_zero(x);
}

void clamp_to_ceiling(Stereo& signal) {
  for (auto& side : signal)
    for (float& x : side) x = std::clamp(x, -1.0f, 1.0f);
}

}

struct Engine::Impl {
  std::unique_ptr<CompiledSchedule> owner;
  CompiledSchedule::Impl* schedule;
  Quantum quantum;
  int collected = 0;
  Transport transport;
  Stereo host_in, host_out, inner_in, inner_out;
  StereoRateConverter convert_in, convert_out;
  dsp::SafetyLimiter limiter;
  moodycamel::ReaderWriterQueue<QueuedEdit> edit_queue;
  moodycamel::ReaderWriterQueue<CompiledSchedule*> return_queue;
  std::atomic<int> queued_swaps{0};
  std::array<uint64_t, kControlSlots> held_until{};
  uint64_t held_mask = 0;
  uint64_t edits_taken = 0;
  std::array<std::atomic<uint64_t>, kControlSlots> own_slots{};
  const std::atomic<uint64_t>* host_slots = own_slots.data();
  std::atomic<bool> structural_notify{false};
  std::shared_ptr<MailboxStats> mailbox_stats = std::make_shared<MailboxStats>();
  std::vector<std::weak_ptr<StructuralMailbox>> mailbox_refs;
  std::vector<StructuralRequest> carried_requests;
  struct Deferred {
    CompiledSchedule* schedule = nullptr;
    int frames = 0;
  };
  static constexpr int kMaxDeferred = 128;
  std::array<Deferred, kMaxDeferred> deferred{};
  int deferred_count = 0;
  struct SwapCorr {
    float p = 0.0f, r = 0.0f, q = 0.0f, decay = 0.0f;
    bool active = false;
    bool pending = false;
  };
  std::array<SwapCorr, 2> swap_corr;
  std::array<float, 2> swap_old_last{};
  std::array<float, 2> swap_old_prev{};
  int shape_block = 0;
  int shape_octaves = 0;
  double shape_host_rate = 0.0;
  double shape_internal_rate = 0.0;
  void* note_end_ctx = nullptr;
  NoteEndFn note_end_fn = nullptr;
  uint64_t guard_total = 0;
  uint64_t guard_seen = 0;

  void sync_guard() {
    const uint64_t current = schedule->guard_events;
    const uint64_t delta = current >= guard_seen ? current - guard_seen : current;
    guard_seen = current;
    guard_total += delta;
  }

  explicit Impl(std::unique_ptr<CompiledSchedule> s, std::size_t capacity)
      : owner(std::move(s)),
        schedule(&owner->impl()),
        quantum(quantum_of(*schedule)),
        host_in(silence(quantum.host_frames)),
        host_out(host_in),
        inner_in(silence(inner_frames())),
        inner_out(inner_in),
        convert_in(schedule->octaves, quantum.host_frames),
        convert_out(-schedule->octaves, inner_frames()),
        edit_queue(std::max<std::size_t>(1, capacity)),
        return_queue(64) {
    auto mailbox = std::make_shared<StructuralMailbox>(
        size_t(std::max(1, schedule->structural_count)) + 1, &structural_notify, mailbox_stats);
    schedule->mailbox_holder = mailbox;
    schedule->mailbox = mailbox.get();
    mailbox_refs.push_back(mailbox);
    limiter.prepare(float(schedule->internal_rate));
    shape_block = schedule->block;
    shape_octaves = schedule->octaves;
    shape_host_rate = schedule->host_rate;
    shape_internal_rate = schedule->internal_rate;
  }

  void prune_mailboxes() {
    size_t keep = 0;
    for (std::weak_ptr<StructuralMailbox>& ref : mailbox_refs)
      if (!ref.expired()) mailbox_refs[keep++] = std::move(ref);
    mailbox_refs.resize(keep);
  }

  static void merge_request(std::vector<StructuralRequest>& requests, const StructuralRequest& request) {
    for (StructuralRequest& existing : requests) {
      if (existing.module != request.module || existing.param != request.param) continue;
      existing.value = request.value;
      return;
    }
    requests.push_back(request);
  }

  int inner_frames() const { return quantum.blocks * schedule->block; }

  int inner_frame(int host_frame) const {
    return schedule->octaves > 0 ? host_frame << schedule->octaves : host_frame >> -schedule->octaves;
  }

  void push_return(CompiledSchedule* schedule_ptr, int frames) {
    if (frames <= 0 && return_queue.try_enqueue(schedule_ptr)) return;
    if (deferred_count < kMaxDeferred) deferred[deferred_count++] = {schedule_ptr, frames};
  }

  void drain_edits(int frame) {
    schedule->note_end_frame = frame;
    while (deferred_count < kMaxDeferred) {
      QueuedEdit edit;
      if (!edit_queue.try_dequeue(edit)) break;
      apply_edit(edit, frame);
      ++edits_taken;
      release_held_slots();
    }
  }

  uint64_t slot_state(int slot) const {
    return host_slots[slot].load(std::memory_order_acquire);
  }

  void apply_present_slot(int slot, int frame, bool at_block_start) {
    schedule->set_slot_value(slot, SlotState::value(slot_state(slot)), frame, at_block_start);
  }

  void apply_newer_slots(const SlotCounts& snapshot) {
    for (int slot = 0; slot < kControlSlots; ++slot)
      if (SlotState::count(slot_state(slot)) != snapshot[size_t(slot)]) apply_present_slot(slot, 0, true);
  }

  void restore_unbound_params(const std::vector<ParamSource*>& before, int slot) {
    const std::vector<ParamSource*>& bound = schedule->slots[size_t(slot)];
    for (const ParamSource* old : before) {
      ParamSource* param = schedule->find_param(old->module(), old->index());
      if (param == nullptr || param->info().structural ||
          std::find(bound.begin(), bound.end(), param) != bound.end())
        continue;
      param->set_all(param->initial_value(), 0, true);
    }
  }

  void hold_slot(int slot) {
    const size_t pending = edit_queue.size_approx();
    if (pending == 0) return;
    held_until[size_t(slot)] = edits_taken + uint64_t(pending);
    held_mask |= uint64_t(1) << slot;
  }

  void release_held_slots() {
    if (held_mask == 0) return;
    for (int slot = 0; slot < kControlSlots; ++slot) {
      const uint64_t bit = uint64_t(1) << slot;
      if ((held_mask & bit) == 0 || held_until[size_t(slot)] > edits_taken) continue;
      held_mask &= ~bit;
      apply_present_slot(slot, 0, true);
    }
  }

  void set_param(uint32_t module, int index, float value, int frame, bool at_block_start) {
    ParamSource* param = schedule->find_param(module, index);
    if (param == nullptr) return;
    if (param->info().structural)
      schedule->post_structural(module, index, param->info(), value);
    else
      param->set_all(value, frame, at_block_start);
  }

  void apply_edit(const QueuedEdit& edit, int frame) {
    if (edit.kind == QueuedEdit::Kind::Param) {
      set_param(edit.module, edit.index, edit.value, 0, true);
      return;
    }
    if (edit.kind == QueuedEdit::Kind::Slot) {
      const uint64_t present = slot_state(edit.index);
      const bool newer = SlotState::count(present) != SlotState::count(edit.slot_state);
      schedule->set_slot_value(edit.index, SlotState::value(newer ? present : edit.slot_state), 0, true);
      return;
    }
    queued_swaps.fetch_sub(1, std::memory_order_acq_rel);
    std::unique_ptr<CompiledSchedule> next(edit.schedule);
    if (!next) return;
    sync_guard();
    CompiledSchedule::Impl& ni = next->impl();
    if (ni.block != schedule->block || ni.octaves != schedule->octaves ||
        ni.host_rate != schedule->host_rate || ni.internal_rate != schedule->internal_rate) {
      push_return(next.release(), 0);
      return;
    }
    for (size_t side = 0; side < 2; ++side) {
      swap_old_last[side] = host_out[side].empty() ? 0.0f : host_out[side].back();
      swap_old_prev[side] = host_out[side].size() >= 2
                                ? host_out[side][host_out[side].size() - 2]
                                : swap_old_last[side];
      if (ni.output_signature[side] != schedule->output_signature[side]) {
        swap_corr[side].pending = true;
        swap_corr[side].active = false;
      }
    }
    const bool replace_all = ni.polyphony != schedule->polyphony || ni.groups != schedule->groups;
    const bool voice_settings_changed =
        ni.mono != schedule->mono || ni.legato != schedule->legato ||
        ni.glide_time != schedule->glide_time || ni.note_priority != schedule->note_priority;
    if (replace_all) {
      ni.notes.copy_sustain_from(schedule->notes);
      ni.notes.copy_controllers_from(schedule->notes);
      schedule->end_all_voices();
      CompiledSchedule* old = owner.release();
      owner = std::move(next);
      schedule = &owner->impl();
      schedule->note_end_ctx = note_end_ctx;
      schedule->note_end_fn = note_end_fn;
      schedule->note_end_frame = frame;
      apply_newer_slots(schedule->snapshot_counts);
      guard_seen = schedule->guard_events;
      push_return(old, 0);
    } else {
      const bool keep_old = schedule->take_graph_from(ni, edit.reset_values);
      for (int slot = 0; slot < kControlSlots; ++slot)
        restore_unbound_params(ni.slots[size_t(slot)], slot);
      apply_newer_slots(ni.snapshot_counts);
      guard_seen = schedule->guard_events;
      if (voice_settings_changed)
        schedule->apply_voice_settings(ni.mono, ni.legato, ni.note_priority, ni.glide_time);
      push_return(next.release(), keep_old ? schedule->fade_frames : 0);
    }
  }

  void advance_deferred(int frames) {
    int i = 0;
    while (i < deferred_count) {
      Deferred& d = deferred[i];
      if (d.frames > 0) d.frames -= frames;
      if (d.frames <= 0 && return_queue.try_enqueue(d.schedule)) {
        deferred[i] = deferred[--deferred_count];
      } else {
        ++i;
      }
    }
  }

  void reset() {
    schedule->reset_state();
    for (auto& side : host_in) std::fill(side.begin(), side.end(), 0.0f);
    for (auto& side : host_out) std::fill(side.begin(), side.end(), 0.0f);
    for (auto& side : inner_in) std::fill(side.begin(), side.end(), 0.0f);
    for (auto& side : inner_out) std::fill(side.begin(), side.end(), 0.0f);
    convert_in.reset();
    convert_out.reset();
    limiter.reset();
    swap_corr = {};
    swap_old_last.fill(0.0f);
    swap_old_prev.fill(0.0f);
    collected = 0;
    transport = {};
    schedule->note_end_ctx = note_end_ctx;
    schedule->note_end_fn = note_end_fn;
  }

  void apply(const Event& event, int host_frame) {
    const int frame = inner_frame(host_frame);
    const bool at_block_start = host_frame == 0;
    if (event.kind == Event::Param) {
      set_param(event.module, event.index, event.value, frame, at_block_start);
    } else if (event.kind == Event::Slot) {
      if (event.index >= 0 && event.index < kControlSlots) {
        if (host_slots == own_slots.data())
          SlotState::write_host(own_slots[size_t(event.index)], event.value);
        apply_present_slot(event.index, frame, at_block_start);
        hold_slot(event.index);
      }
    } else if (event.kind == Event::ParamMod) {
      schedule->set_param_mod(event.index, event.value, event.port, event.channel, event.key,
                              event.note_id, frame, at_block_start);
    } else if (event.kind == Event::NoteOn) {
      schedule->note_on(event.port, event.channel, event.key, event.note_id, event.velocity,
                        event.retune, frame);
    } else if (event.kind == Event::NoteOff) {
      schedule->note_off(event.port, event.channel, event.key, event.note_id, event.release_velocity,
                         frame);
    } else if (event.kind == Event::NoteChoke) {
      schedule->note_choke(event.port, event.channel, event.key, event.note_id, frame);
    } else if (event.kind == Event::NoteExpression) {
      schedule->note_expression(event.port, event.channel, event.key, event.note_id, event.index,
                                event.value, frame);
    } else if (event.kind == Event::Sustain) {
      schedule->sustain(event.port, event.channel, event.value > 0.5f, frame);
    } else if (event.kind == Event::PitchBend) {
      schedule->controller(event.port, event.channel, event.key, event.note_id, 0, event.value,
                           event.bend_semitones, frame);
    } else if (event.kind == Event::ModWheel) {
      schedule->controller(event.port, event.channel, event.key, event.note_id, 1, event.value,
                           0.0f, frame);
    } else if (event.kind == Event::Expression) {
      schedule->controller(event.port, event.channel, event.key, event.note_id, 2, event.value,
                           0.0f, frame);
    }
  }

  void start_quantum(const Transport& at_call, int frame) {
    transport = at_call;
    if (transport.playing) transport.beat += double(frame) * transport.tempo / (60.0 * schedule->host_rate);
  }

  void exchange(const float* const in[2], float* const out[2], int at, int frames) {    for (size_t side = 0; side < 2; ++side)
      std::transform(in[side] + at, in[side] + at + frames, host_in[side].data() + collected, finite_or_zero);
    for (size_t side = 0; side < 2; ++side)
      std::copy_n(host_out[side].data() + collected, frames, out[side] + at);
  }

  void read_audio_in() {
    if (!schedule->reads_audio_in) return;
    if (schedule->octaves == 0)
      inner_in = host_in;
    else
      convert_in.process(host_in[0].data(), host_in[1].data(), inner_in[0].data(), inner_in[1].data());
  }

  void render_one(int block_index) {
    const int block = schedule->block;
    const size_t start = size_t(block_index * block);
    schedule->transport = transport;
    if (transport.playing)
      schedule->transport.beat += double(start) * transport.tempo / (60.0 * schedule->internal_rate);
    if (schedule->reads_audio_in)
      for (size_t side = 0; side < 2; ++side)
        std::copy_n(inner_in[side].data() + start, block, schedule->audio_in[side].data());
    schedule->render_block();
    advance_deferred(block);
    for (size_t side = 0; side < 2; ++side)
      for (int i = 0; i < block; ++i)
        inner_out[side][start + size_t(i)] = simde_mm_cvtss_f32(schedule->audio_out[side][size_t(i)].v);
  }

  void apply_swap_correction() {
    for (size_t side = 0; side < 2; ++side) {
      SwapCorr& c = swap_corr[side];
      if (!c.pending && !c.active) continue;
      if (c.pending) {
        c.pending = false;
        c.active = true;
        const float d = swap_old_last[side] - host_out[side][0];
        const float slope = swap_old_last[side] - swap_old_prev[side];
        const float inv_sr = float(1.0 / schedule->host_rate);
        const float tau = 0.002f;
        const float b = slope + d * inv_sr / tau;
        c.decay = math::exp2(-inv_sr / tau * 1.4426950408889634f);
        c.p = d * c.decay;
        c.r = b * c.decay;
        c.q = b * c.decay;
      }
      for (float& sample : host_out[side]) {
        float x = sample + c.p + c.q;
        if (schedule->safety_limiter) x = std::clamp(x, -1.0f, 1.0f);
        sample = x;
        const float old_r = c.r;
        c.p *= c.decay;
        c.r *= c.decay;
        c.q = c.decay * (c.q + old_r);
      }
      if (std::abs(c.p) + std::abs(c.r) + std::abs(c.q) < 1e-12f) c.active = false;
    }
  }

  void write_audio_out() {
    if (schedule->safety_limiter)
      limiter.process(inner_out[0].data(), inner_out[1].data(), inner_frames());
    else
      scrub(inner_out);
    if (schedule->octaves == 0)
      host_out = inner_out;
    else
      convert_out.process(inner_out[0].data(), inner_out[1].data(), host_out[0].data(), host_out[1].data());
    if (schedule->safety_limiter && schedule->octaves != 0) clamp_to_ceiling(host_out);
    apply_swap_correction();
  }

  void render_quantum() {
    read_audio_in();
    for (int block = 0; block < quantum.blocks; ++block) render_one(block);
    write_audio_out();
  }
};

Engine::Engine(std::unique_ptr<CompiledSchedule> schedule, std::size_t edit_queue_capacity,
               const std::atomic<uint64_t>* host_slots)
    : impl_(std::make_unique<Impl>(std::move(schedule), edit_queue_capacity)) {
  if (host_slots != nullptr) impl_->host_slots = host_slots;
}
Engine::~Engine() {
  if (!impl_) return;
  QueuedEdit edit;
  while (impl_->edit_queue.try_dequeue(edit))
    if (edit.kind == QueuedEdit::Kind::Swap) delete edit.schedule;
  CompiledSchedule* p = nullptr;
  while (impl_->return_queue.try_dequeue(p)) delete p;
  for (int i = 0; i < impl_->deferred_count; ++i) delete impl_->deferred[i].schedule;
}

void Engine::process(const float* const in[2], float* const out[2], int frames, const Transport& transport,
                     std::span<const Event> events) {
  const DenormalGuard guard;
  Impl& e = *impl_;
  e.schedule->note_end_ctx = e.note_end_ctx;
  e.schedule->note_end_fn = e.note_end_fn;
  size_t next = 0;
  if (frames == 0 && e.collected == 0) e.drain_edits(0);
  for (int at = 0; at < frames;) {
    if (e.collected == 0) e.drain_edits(at);
    if (e.collected == 0) e.start_quantum(transport, at);
    const int n = std::min(frames - at, e.quantum.host_frames - e.collected);
    for (; next < events.size() && events[next].frame < at + n; ++next) {
      const int local = frames > 0 ? std::clamp(events[next].frame, 0, frames - 1)
                                   : std::max(events[next].frame, 0);
      e.schedule->note_end_frame = local;
      e.apply(events[next], e.collected + std::max(events[next].frame - at, 0));
    }
    e.exchange(in, out, at, n);
    at += n;
    e.collected += n;
    if (e.collected == e.quantum.host_frames) {
      e.schedule->note_end_frame = std::max(0, at - 1);
      e.render_quantum();
      e.collected = 0;
    }
  }
  for (; next < events.size(); ++next) {
    const int local = frames > 0 ? std::clamp(events[next].frame, 0, frames - 1)
                                 : std::max(events[next].frame, 0);
    if (e.collected == 0) e.drain_edits(local);
    e.schedule->note_end_frame = local;
    e.apply(events[next], e.collected);
  }
  e.sync_guard();
}

void Engine::reset() { impl_->reset(); }

void Engine::set_note_end_callback(void* context, NoteEndFn callback) {
  impl_->note_end_ctx = context;
  impl_->note_end_fn = callback;
  impl_->schedule->note_end_ctx = context;
  impl_->schedule->note_end_fn = callback;
}

SlotCounts Engine::slot_counts() const {
  SlotCounts counts;
  for (int slot = 0; slot < kControlSlots; ++slot)
    counts[size_t(slot)] = SlotState::count(impl_->slot_state(slot));
  return counts;
}

bool Engine::post_schedule(std::unique_ptr<CompiledSchedule> next, bool reset_values) {
  return post_schedule(std::move(next), reset_values, slot_counts());
}

bool Engine::post_schedule(std::unique_ptr<CompiledSchedule> next, bool reset_values,
                           const SlotCounts& counts) {
  if (!next) return false;
  const CompiledSchedule::Impl& ni = next->impl();
  if (ni.block != impl_->shape_block || ni.octaves != impl_->shape_octaves ||
      ni.host_rate != impl_->shape_host_rate || ni.internal_rate != impl_->shape_internal_rate)
    return false;
  if (impl_->queued_swaps.load(std::memory_order_acquire) >= kMaxQueuedSwaps) return false;
  impl_->prune_mailboxes();
  auto mailbox = std::make_shared<StructuralMailbox>(
      size_t(std::max(1, next->impl().structural_count)) + 1, &impl_->structural_notify,
      impl_->mailbox_stats);
  next->impl().snapshot_counts = counts;
  next->impl().mailbox_holder = mailbox;
  next->impl().mailbox = mailbox.get();
  CompiledSchedule* raw = next.release();
  impl_->mailbox_refs.push_back(mailbox);
  QueuedEdit edit;
  edit.kind = QueuedEdit::Kind::Swap;
  edit.schedule = raw;
  edit.reset_values = reset_values;
  impl_->queued_swaps.fetch_add(1, std::memory_order_acq_rel);
  if (!impl_->edit_queue.try_enqueue(edit)) {
    impl_->queued_swaps.fetch_sub(1, std::memory_order_acq_rel);
    raw->impl().mailbox = nullptr;
    raw->impl().mailbox_holder.reset();
    next.reset(raw);
    impl_->mailbox_refs.pop_back();
    return false;
  }
  return true;
}

bool Engine::post_param(uint32_t module, int index, float value) {
  QueuedEdit edit;
  edit.kind = QueuedEdit::Kind::Param;
  edit.module = module;
  edit.index = index;
  edit.value = value;
  return impl_->edit_queue.try_enqueue(edit);
}

bool Engine::post_slot(int slot, uint64_t state) {
  if (slot < 0 || slot >= kControlSlots) return false;
  QueuedEdit edit;
  edit.kind = QueuedEdit::Kind::Slot;
  edit.index = slot;
  edit.slot_state = state;
  return impl_->edit_queue.try_enqueue(edit);
}

std::size_t Engine::queued_edits() const { return impl_->edit_queue.size_approx(); }

std::unique_ptr<CompiledSchedule> Engine::poll_replaced() {
  CompiledSchedule* raw = nullptr;
  if (!impl_->return_queue.try_dequeue(raw)) return nullptr;
  if (raw->impl().mailbox != nullptr) {
    for (const StructuralRequest& request : raw->impl().mailbox->take())
      impl_->merge_request(impl_->carried_requests, request);
  }
  return std::unique_ptr<CompiledSchedule>(raw);
}

bool Engine::has_structural_request() const {
  return impl_->structural_notify.load(std::memory_order_acquire);
}

std::vector<StructuralRequest> Engine::take_structural_requests() {
  impl_->structural_notify.store(false, std::memory_order_release);
  std::vector<StructuralRequest> out = std::move(impl_->carried_requests);
  impl_->carried_requests.clear();
  impl_->prune_mailboxes();
  for (const std::weak_ptr<StructuralMailbox>& ref : impl_->mailbox_refs) {
    const std::shared_ptr<StructuralMailbox> mailbox = ref.lock();
    if (!mailbox) continue;
    for (const StructuralRequest& request : mailbox->take())
      impl_->merge_request(out, request);
  }
  return out;
}

std::size_t Engine::live_structural_mailboxes() {
  impl_->prune_mailboxes();
  return size_t(impl_->mailbox_stats->live.load(std::memory_order_relaxed));
}

std::uint64_t Engine::full_structural_mailbox_posts() const {
  return uint64_t(impl_->mailbox_stats->full.load(std::memory_order_relaxed));
}

bool Engine::param_value(uint32_t module, int index, float* value) const {
  if (!impl_ || value == nullptr) return false;
  ParamSource* param = impl_->schedule->find_param(module, index);
  if (param == nullptr) return false;
  *value = param->current_choice();
  return true;
}

int Engine::latency() const {
  return impl_->quantum.host_frames + output_converter_delay(impl_->schedule->octaves);
}
double Engine::internal_rate() const { return impl_->schedule->internal_rate; }
uint64_t Engine::scrub_events() const { return impl_->schedule->scrub_events; }
uint64_t Engine::voice_guard_events() const { return impl_->guard_total; }

}
