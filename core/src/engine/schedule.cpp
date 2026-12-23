// SPDX-License-Identifier: GPL-3.0-or-later
#include "schedule.h"

#include <pmo/dsp/pan.h>
#include <pmo/math.h>
#include <pmo/param_map.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace pmo {

namespace {

std::atomic<std::size_t> g_live_schedules{0};

LaneBits active_bits_of(const CompiledSchedule::Impl& impl, int group) {
  LaneBits bits = 0;
  for (int l = 0; l < kLanes; ++l) {
    const int lane = group * kLanes + l;
    if (lane < impl.polyphony && impl.lane_owner[size_t(lane)] >= 0) bits = LaneBits(bits | (1u << l));
  }
  return bits;
}

int note_ramp_frames(double internal_rate) {
  return std::max(1, int(std::llround(0.005 * internal_rate)));
}

constexpr int kExtraPitchBend = 0;
constexpr int kExtraModWheel = 1;
constexpr int kExtraExpression = 2;
constexpr uint8_t kExtraPitchBendBit = 1;
constexpr uint8_t kExtraModWheelBit = 2;
constexpr uint8_t kExtraExpressionBit = 4;

size_t extra_index(int lane, int slot, int block) {
  return (size_t(lane) * 3 + size_t(slot)) * size_t(block);
}

bool extra_used(const CompiledSchedule::Impl& impl, int slot) {
  return (impl.note_out_extra_used & uint8_t(1u << slot)) != 0;
}

bool expression_matches(const PendingExpression& p, int port, int channel, int key, int note_id) {
  if (p.port != -1 && p.port != port) return false;
  if (p.channel != -1 && p.channel != channel) return false;
  if (p.key != -1 && p.key != key) return false;
  if (p.note_id != -1 && p.note_id != note_id) return false;
  return true;
}

int scrub_feedback(const Op& op) {
  const f4 largest(std::numeric_limits<float>::max());
  int replaced = 0;
  for (int i = 0; i < op.feedback_frames; ++i) {
    const m4 finite = abs(op.from[i]) <= largest;
    op.to[i] = select(finite, op.from[i], f4(0.0f));
    if (simde_mm_movemask_ps(finite.v) != 0xF) ++replaced;
  }
  return replaced;
}

bool finish_params(const Op& op) {
  Node& node = *op.node;
  const int nparams = int(node.params.size());
  NodeIo& io = *op.io;
  bool changed_choice = false;
  for (int p = 0; p < nparams; ++p)
    for (int g = 0; g < node.groups; ++g) {
      const LaneBits steady = node.params[size_t(p)].finish_block(g);
      io.steady[size_t(g) * size_t(nparams) + size_t(p)] = steady;
      if (node.is_note_in && steady != kAllLanes) changed_choice = true;
    }
  return changed_choice;
}

void sum_cables(const Op& op, const CompiledSchedule::Impl& impl) {
  const int frames = impl.block;
  const int groups = op.per_voice ? op.node->groups : 1;
  for (int g = 0; g < groups; ++g) {
    if (op.per_voice && active_bits_of(impl, g) == 0) continue;
    f4* dst = op.to + size_t(g) * size_t(frames);
    for (size_t c = 0; c < op.cables.size(); ++c) {
      const f4* src = op.cables[c].per_voice ? op.cables[c].from + size_t(g) * size_t(frames)
                                             : op.cables[c].from;
      const float amount = op.cables[c].amount;
      if (c == 0) {
        if (amount == 1.0f)
          for (int i = 0; i < frames; ++i) dst[i] = src[i];
        else {
          const f4 gain(amount);
          for (int i = 0; i < frames; ++i) dst[i] = gain * src[i];
        }
      } else if (amount == 1.0f) {
        for (int i = 0; i < frames; ++i) dst[i] += src[i];
      } else {
        const f4 gain(amount);
        for (int i = 0; i < frames; ++i) dst[i] += gain * src[i];
      }
    }
  }
}

void modulate(const Op& op, const CompiledSchedule::Impl& impl) {
  const Node& node = *op.node;
  const int frames = impl.block;
  const int nparams = int(node.params.size());
  const ParamInfo& info = node.params[size_t(op.param)].info();
  const f4 lowest(info.min), highest(info.max);
  NodeIo& io = *op.io;
  const int groups = op.per_voice ? node.groups : 1;
  for (int g = 0; g < groups; ++g) {
    if (op.per_voice && active_bits_of(impl, g) == 0) continue;
    f4* dst = op.to + size_t(g) * size_t(frames);
    const f4 last = dst[frames - 1];
    m4 same = m4::all();
    const f4* const base = node.params[size_t(op.param)].frames(g);
    for (int i = 0; i < frames; ++i) {
      f4 value = base[i];
      for (const CableSignal& cable : op.cables) {
        const f4* src = (cable.per_voice && op.per_voice) ? cable.from + size_t(g) * size_t(frames)
                                                          : cable.from;
        value += f4(cable.amount) * src[i];
      }
      value = max(min(value, highest), lowest);
      same = m4(simde_mm_and_ps(same.v, (value == last).v));
      dst[i] = value;
    }
    io.steady[size_t(g) * size_t(nparams) + size_t(op.param)] =
        LaneBits(simde_mm_movemask_ps(same.v));
  }
}

void remember_values(const NodeIo& old, NodeIo& next, int frames) {
  for (size_t i = 0; i < next.before_swap.size(); ++i)
    next.before_swap[i] = old.swapped ? old.before_swap[i] : old.param_ptrs[i][frames - 1];
}

void compare_with_values_before_swap(NodeIo& io, int frames) {
  for (size_t i = 0; i < io.before_swap.size(); ++i) {
    m4 same = m4::all();
    for (int f = 0; f < frames; ++f)
      same = m4(simde_mm_and_ps(same.v, (io.param_ptrs[i][f] == io.before_swap[i]).v));
    io.steady[i] = LaneBits(simde_mm_movemask_ps(same.v));
  }
  io.swapped = false;
}

void add_audio_out(const Op& op, std::array<Signal, 2>& mix, bool first, int frames) {
  const f4* master = op.io->param_ptrs[0];
  const f4* left = op.io->inlet_ptrs[0];
  const f4* right = op.io->inlet_ptrs[1];
  f4* out_left = mix[0].data();
  f4* out_right = mix[1].data();
  for (int i = 0; i < frames; ++i) {
    const f4 db = master[i];
    const f4 gain = math::select(db <= f4(-60.0f), f4(0.0f), math::db_to_gain(db));
    if (first) {
      out_left[i] = left[i] * gain;
      out_right[i] = right[i] * gain;
    } else {
      out_left[i] += left[i] * gain;
      out_right[i] += right[i] * gain;
    }
  }
}

void render_note_in(CompiledSchedule::Impl& impl, int node_index, bool dirty) {
  if (!dirty) return;
  Node& node = *impl.nodes[size_t(node_index)];
  const int block = impl.block;
  bool bend_on = node.note_bend_choice >= 0.5f;
  const bool add_bend = impl.note_out_has_bend && bend_on;
  for (size_t o = 0; o < node.outlets.size() && o < 9; ++o) {
    const bool extra = o >= 6;
    if (extra && !extra_used(impl, int(o - 6))) continue;
    if (o == 0 && add_bend) {
      for (int g = 0; g < node.groups; ++g) {
        f4* dst = node.outlets[o].data() + size_t(g) * size_t(block);
        for (int i = 0; i < block; ++i) {
          float v[kLanes] = {0.0f, 0.0f, 0.0f, 0.0f};
          for (int l = 0; l < kLanes; ++l) {
            const int lane = g * kLanes + l;
            if (lane < impl.polyphony && impl.lane_owner[size_t(lane)] >= 0)
              v[l] = impl.note_out[(size_t(lane) * 6) * size_t(block) + size_t(i)] +
                     impl.note_out_bend[size_t(lane) * size_t(block) + size_t(i)];
          }
          dst[i] = f4(v[0], v[1], v[2], v[3]);
        }
      }
      continue;
    }
    if (extra) {
      const int slot = int(o - 6);
      for (int g = 0; g < node.groups; ++g) {
        f4* dst = node.outlets[o].data() + size_t(g) * size_t(block);
        for (int i = 0; i < block; ++i) {
          float v[kLanes] = {0.0f, 0.0f, 0.0f, 0.0f};
          for (int l = 0; l < kLanes; ++l) {
            const int lane = g * kLanes + l;
            if (lane < impl.polyphony && impl.lane_owner[size_t(lane)] >= 0)
              v[l] = impl.note_out_extra[extra_index(lane, slot, block) + size_t(i)];
          }
          dst[i] = f4(v[0], v[1], v[2], v[3]);
        }
      }
      continue;
    }
    for (int g = 0; g < node.groups; ++g) {
      f4* dst = node.outlets[o].data() + size_t(g) * size_t(block);
      for (int i = 0; i < block; ++i) {
        float v[kLanes] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int l = 0; l < kLanes; ++l) {
          const int lane = g * kLanes + l;
          if (lane < impl.polyphony && impl.lane_owner[size_t(lane)] >= 0)
            v[l] = impl.note_out[(size_t(lane) * 6 + o) * size_t(block) + size_t(i)];
        }
        dst[i] = f4(v[0], v[1], v[2], v[3]);
      }
    }
  }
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

void BoundaryState::prepare(int p, int block_frames, int blocks_in_window, float sample_rate) {
  polyphony = p;
  block = block_frames;
  window_blocks = blocks_in_window;
  window = uint32_t(blocks_in_window);
  decay = math::exp2(-1.0f / (sample_rate * 0.002f) * 1.4426950408889634f);
  minq.assign(size_t(p), MonoQueue{});
  maxq.assign(size_t(p), MonoQueue{});
  for (int l = 0; l < p; ++l) {
    minq[size_t(l)].init(uint32_t(blocks_in_window));
    maxq[size_t(l)].init(uint32_t(blocks_in_window));
  }
  seen.assign(size_t(p), 0);
  quiet_run.assign(size_t(p), 0);
  bad.assign(size_t(p), 0);
  block_min.assign(size_t(p), 0.0f);
  block_max.assign(size_t(p), 0.0f);
  last1.assign(size_t(p), {0.0f, 0.0f});
  last2.assign(size_t(p), {0.0f, 0.0f});
  corr = {};
}

void BoundaryState::reset_lane(int lane) {
  minq[size_t(lane)].clear();
  maxq[size_t(lane)].clear();
  seen[size_t(lane)] = 0;
  quiet_run[size_t(lane)] = 0;
  bad[size_t(lane)] = 0;
  block_min[size_t(lane)] = 0.0f;
  block_max[size_t(lane)] = 0.0f;
  last1[size_t(lane)] = {0.0f, 0.0f};
  last2[size_t(lane)] = {0.0f, 0.0f};
}

void BoundaryState::add_correction(int, int side, float d, float slope, float inv_sample_rate,
                                   float tau) {
  const float b = slope + d * inv_sample_rate / tau;
  Corr& c = corr[size_t(side)];
  c.p += d * decay;
  c.r += b * decay;
  c.q += b * decay;
}

CompiledSchedule::Impl::Impl() { lane_owner.fill(-1); }

CompiledSchedule::Impl::~Impl() = default;

namespace {

bool address_matches(const Voice& v, int port, int channel, int key, int note_id) {
  if (port != -1 && port != v.port) return false;
  if (channel != -1 && channel != v.channel) return false;
  if (key != -1 && key != v.key) return false;
  if (note_id != -1 && note_id != v.note_id) return false;
  return true;
}

float clamp_slot(float value) {
  if (!(value > 0.0f)) return 0.0f;
  if (value > 1.0f) return 1.0f;
  return value;
}

int choice_of(const ParamInfo& info, float value) {
  value = std::clamp(value, info.min, info.max);
  return int(std::floor(value + 0.5f));
}

float choice_parameter(const ParamInfo& info, float slot) {
  return std::floor(param_from_slot(info, slot) + 0.5f);
}

}

void CompiledSchedule::Impl::notify_note_end(const Notes::Action& note) {
  if (note_end_fn != nullptr)
    note_end_fn(note_end_ctx, NoteEnd{note.port, note.channel, note.key, note.id, note_end_frame});
}

void CompiledSchedule::Impl::update_slot(int slot, int frame, bool at_block_start) {
  if (slot < 0 || slot >= kControlSlots) return;
  for (ParamSource* p : slots[size_t(slot)]) {
    if (p->info().structural) {
      const float slot_now = clamp_slot(slot_value[size_t(slot)] + slot_global_mod[size_t(slot)]);
      if (mailbox != nullptr)
        mailbox->post(p->module(), p->index(),
                      int(choice_parameter(p->info(), slot_now)));
      continue;
    }
    if (!p->per_voice()) {
      const float slot_now = clamp_slot(slot_value[size_t(slot)] + slot_global_mod[size_t(slot)]);
      p->set_all(param_from_slot(p->info(), slot_now), frame, at_block_start);
      continue;
    }
    for (int lane = 0; lane < polyphony; ++lane) {
      const int owner = lane_owner[size_t(lane)];
      if (owner < 0) continue;
      const Voice& v = voices[size_t(owner)];
      const float amount = v.mod_set[size_t(slot)] ? v.mod[size_t(slot)]
                                                   : slot_global_mod[size_t(slot)];
      const float slot_now = clamp_slot(slot_value[size_t(slot)] + amount);
      p->set_lane(lane, param_from_slot(p->info(), slot_now), frame, at_block_start);
    }
  }
}

void CompiledSchedule::Impl::set_slot_value(int slot, float value, int frame, bool at_block_start) {
  if (slot < 0 || slot >= kControlSlots || !std::isfinite(value)) return;
  slot_value[size_t(slot)] = clamp_slot(value);
  update_slot(slot, frame, at_block_start);
}

void CompiledSchedule::Impl::set_param_mod(int slot, float amount, int port, int channel, int key,
                                           int noteid, int frame, bool at_block_start) {
  if (slot < 0 || slot >= kControlSlots || !std::isfinite(amount)) return;
  const bool global = port == -1 && channel == -1 && key == -1 && noteid == -1;
  if (global) {
    slot_global_mod[size_t(slot)] = amount;
    update_slot(slot, frame, at_block_start);
    return;
  }
  for (int lane = 0; lane < polyphony; ++lane) {
    const int owner = lane_owner[size_t(lane)];
    if (owner < 0) continue;
    Voice& v = voices[size_t(owner)];
    if (!address_matches(v, port, channel, key, noteid)) continue;
    v.mod_set[size_t(slot)] = 1;
    v.mod[size_t(slot)] = amount;
    const float slot_now = clamp_slot(slot_value[size_t(slot)] + amount);
    for (ParamSource* p : slots[size_t(slot)]) {
      if (!p->per_voice() || p->info().structural) continue;
      p->set_lane(lane, param_from_slot(p->info(), slot_now), frame, at_block_start);
    }
  }
}

void CompiledSchedule::Impl::init_lane_slot_values(int lane) {
  if (lane < 0 || lane >= polyphony) return;
  for (int slot = 0; slot < kControlSlots; ++slot) {
    if (slots[size_t(slot)].empty()) continue;
    const float slot_now = clamp_slot(slot_value[size_t(slot)] + slot_global_mod[size_t(slot)]);
    for (ParamSource* p : slots[size_t(slot)])
      if (p->per_voice() && !p->info().structural) p->jump_lane(lane, param_from_slot(p->info(), slot_now));
  }
}

void CompiledSchedule::Impl::post_structural(uint32_t module, int param, const ParamInfo& info, float value) {
  if (std::isnan(value) || mailbox == nullptr) return;
  mailbox->post(module, param, choice_of(info, value));
}

void CompiledSchedule::Impl::apply_event(const Event& event) {
  if (event.kind == Event::Param) {
    if (ParamSource* param = find_param(event.module, event.index)) {
      if (param->info().structural)
        post_structural(event.module, event.index, param->info(), event.value);
      else
        param->set_all(event.value, event.frame, event.frame == 0);
    }
  } else if (event.kind == Event::Slot) {
    set_slot_value(event.index, event.value, event.frame, event.frame == 0);
  } else if (event.kind == Event::ParamMod) {
    set_param_mod(event.index, event.value, event.port, event.channel, event.key, event.note_id,
                  event.frame, event.frame == 0);
  }
}

ParamSource* CompiledSchedule::Impl::find_param(uint32_t module, int index) {
  const auto at = std::lower_bound(nodes.begin(), nodes.end(), module,
                                   [](const std::shared_ptr<Node>& node, uint32_t id) { return node->id < id; });
  if (at == nodes.end() || (*at)->id != module || index < 0 || size_t(index) >= (*at)->params.size())
    return nullptr;
  return &(*at)->params[size_t(index)];
}

uint64_t CompiledSchedule::Impl::glide_end(const Voice& v) const {
  if (!v.gliding || v.glide_len == 0) return v.glide_start;
  const uint64_t maximum = std::numeric_limits<uint64_t>::max();
  return v.glide_start > maximum - v.glide_len ? maximum : v.glide_start + v.glide_len;
}

float CompiledSchedule::Impl::key_pitch_at(const Voice& v, uint64_t sample) const {
  const float target = float(v.key) + v.retune;
  if (!v.gliding || v.glide_len == 0) return target;
  if (sample <= v.glide_start) return v.glide_from;
  const uint64_t position = sample - v.glide_start;
  if (position >= v.glide_len) return target;
  const double t = double(position) / double(v.glide_len);
  return float(double(v.glide_from) + (double(target) - double(v.glide_from)) * t);
}

float CompiledSchedule::Impl::pitch_at(const Voice& v, uint64_t sample) const {
  return key_pitch_at(v, sample) + v.tuning;
}

void CompiledSchedule::Impl::set_glide(Voice& v, float from, uint64_t sample) {
  v.gliding = false;
  v.glide_len = 0;
  const double frames =
      std::isfinite(glide_time) && glide_time > 0.0 ? std::llround(glide_time * internal_rate) : 0.0;
  if (!(frames > 0.0)) return;
  const float target = float(v.key) + v.retune;
  if (from == target) return;
  const double limit = double(std::numeric_limits<uint64_t>::max() / 4);
  const uint64_t length = frames >= limit ? uint64_t(limit) : uint64_t(frames);
  v.gliding = true;
  v.glide_from = from;
  v.glide_start = sample;
  v.glide_len = length;
}

void CompiledSchedule::Impl::write_pitch(const Voice& v, int lane, int from, uint64_t block_start) {
  const size_t base = (size_t(lane) * 6) * size_t(block);
  if (!v.gliding || v.glide_len == 0) {
    const float pitch = float(v.key) + v.retune + v.tuning;
    for (int i = from; i < block; ++i) note_out[base + size_t(i)] = pitch;
    return;
  }
  for (int i = from; i < block; ++i)
    note_out[base + size_t(i)] = pitch_at(v, block_start + uint64_t(i));
}

void CompiledSchedule::Impl::apply_note_to_voice(Voice* v, const Notes::Note& note) {
  if (v == nullptr) return;
  const int f = std::clamp(current_event_frame, 0, block - 1);
  const uint64_t event_sample = sample_time + uint64_t(f);
  const float from = key_pitch_at(*v, event_sample);
  v->port = note.port;
  v->channel = note.channel;
  v->key = note.key;
  v->note_id = note.id;
  v->note_token = note.token;
  v->velocity = note.velocity;
  v->retune = note.retune;
  v->tuning = note.tuning;
  v->pressure = note.pressure;
  v->slide = note.slide;
  v->pitch_bend = note.pitch_bend;
  v->bend_semitones = note.bend_semitones;
  v->mod_wheel = note.mod_wheel;
  v->expression = note.expression;
  v->pressure_ramp.jump(note.pressure);
  v->slide_ramp.jump(note.slide);
  v->pitch_bend_ramp.jump(note.pitch_bend);
  v->mod_wheel_ramp.jump(note.mod_wheel);
  v->expression_ramp.jump(note.expression);
  v->note_start_block = block_index;
  v->note_start_frame = f;
  v->gated = true;
  set_glide(*v, from, event_sample);
  note_out_dirty = true;
  note_block_dirty = true;
  const int lane = v->lane;
  write_pitch(*v, lane, f, sample_time);
  const float pressure = v->pressure;
  const float slide = v->slide;
  for (int i = f; i < block; ++i) {
    note_out[(size_t(lane) * 6 + 2) * size_t(block) + size_t(i)] = v->velocity;
    note_out[(size_t(lane) * 6 + 3) * size_t(block) + size_t(i)] = pressure;
    note_out[(size_t(lane) * 6 + 4) * size_t(block) + size_t(i)] = slide;
  }
  if (v->bend_semitones != 0.0f) note_out_has_bend = true;
  if (note_out_has_bend)
    for (int i = f; i < block; ++i)
      note_out_bend[size_t(lane) * size_t(block) + size_t(i)] = v->bend_semitones;
  if (extra_used(*this, kExtraPitchBend))
    for (int i = f; i < block; ++i)
      note_out_extra[extra_index(lane, kExtraPitchBend, block) + size_t(i)] = v->pitch_bend;
  if (extra_used(*this, kExtraModWheel))
    for (int i = f; i < block; ++i)
      note_out_extra[extra_index(lane, kExtraModWheel, block) + size_t(i)] = v->mod_wheel;
  if (extra_used(*this, kExtraExpression))
    for (int i = f; i < block; ++i)
      note_out_extra[extra_index(lane, kExtraExpression, block) + size_t(i)] = v->expression;
}

Voice* CompiledSchedule::Impl::allocate_voice(const Notes::Note& note) {
  int lane = -1;
  for (int l = 0; l < polyphony; ++l)
    if (lane_owner[size_t(l)] < 0) {
      lane = l;
      break;
    }
  if (lane < 0) return nullptr;
  int slot = -1;
  for (int i = 0; i < int(voices.size()); ++i)
    if (!voices[size_t(i)].in_use) {
      slot = i;
      break;
    }
  if (slot < 0) return nullptr;
  Voice& v = voices[size_t(slot)];
  v = Voice{};
  v.in_use = true;
  v.lane = lane;
  v.port = note.port;
  v.channel = note.channel;
  v.key = note.key;
  v.note_id = note.id;
  v.note_token = note.token;
  v.velocity = note.velocity;
  v.retune = note.retune;
  v.serial = next_voice_serial++;
  v.gated = true;
  v.tuning = note.tuning;
  v.pressure = note.pressure;
  v.slide = note.slide;
  v.pitch_bend = note.pitch_bend;
  v.bend_semitones = note.bend_semitones;
  v.mod_wheel = note.mod_wheel;
  v.expression = note.expression;
  v.pressure_ramp.jump(note.pressure);
  v.slide_ramp.jump(note.slide);
  v.pitch_bend_ramp.jump(note.pitch_bend);
  v.mod_wheel_ramp.jump(note.mod_wheel);
  v.expression_ramp.jump(note.expression);
  v.note_start_block = block_index;
  v.note_start_frame = std::clamp(current_event_frame, 0, block - 1);
  lane_owner[size_t(lane)] = slot;
  reset_lane_state(lane);
  init_lane_slot_values(lane);
  fill_note_lane_new_voice(v);
  return &v;
}

void CompiledSchedule::Impl::fill_note_lane_new_voice(const Voice& v) {
  const int lane = v.lane;
  const int f = std::clamp(current_event_frame, 0, block - 1);
  note_out_dirty = true;
  if (f > 0) note_block_dirty = true;
  const float pitch = float(v.key) + v.retune + v.tuning;
  for (int o = 0; o < 6; ++o) {
    float val = 0.0f;
    if (o == 0)
      val = pitch;
    else if (o == 2)
      val = v.velocity;
    else if (o == 3)
      val = v.pressure;
    else if (o == 4)
      val = v.slide;
    for (int i = 0; i < block; ++i)
      note_out[(size_t(lane) * 6 + size_t(o)) * size_t(block) + size_t(i)] = val;
  }
  for (int i = f; i < block; ++i)
    note_out[(size_t(lane) * 6 + 1) * size_t(block) + size_t(i)] = 1.0f;
  if (v.bend_semitones != 0.0f) note_out_has_bend = true;
  if (note_out_has_bend)
    for (int i = 0; i < block; ++i)
      note_out_bend[size_t(lane) * size_t(block) + size_t(i)] = v.bend_semitones;
  if (extra_used(*this, kExtraPitchBend))
    for (int i = 0; i < block; ++i)
      note_out_extra[extra_index(lane, kExtraPitchBend, block) + size_t(i)] = v.pitch_bend;
  if (extra_used(*this, kExtraModWheel))
    for (int i = 0; i < block; ++i)
      note_out_extra[extra_index(lane, kExtraModWheel, block) + size_t(i)] = v.mod_wheel;
  if (extra_used(*this, kExtraExpression))
    for (int i = 0; i < block; ++i)
      note_out_extra[extra_index(lane, kExtraExpression, block) + size_t(i)] = v.expression;
}

void CompiledSchedule::Impl::voice_release(Voice* v, float velocity) {
  if (v == nullptr || !v->in_use) return;
  v->gated = false;
  v->release_velocity = velocity;
  v->gate_off_frame = sample_time + uint64_t(std::max(current_event_frame, 0));
  const int f = std::clamp(current_event_frame, 0, block - 1);
  note_out_dirty = true;
  if (f > 0) note_block_dirty = true;
  const int lane = v->lane;
  for (int i = f; i < block; ++i) {
    note_out[(size_t(lane) * 6 + 1) * size_t(block) + size_t(i)] = 0.0f;
    note_out[(size_t(lane) * 6 + 5) * size_t(block) + size_t(i)] = velocity;
  }
}

void CompiledSchedule::Impl::voice_expression(Voice* v, int expression, float value) {
  if (v == nullptr || !v->in_use) return;
  const int f = std::clamp(current_event_frame, 0, block - 1);
  const uint64_t event_sample = sample_time + uint64_t(f);
  note_out_dirty = true;
  note_block_dirty = true;
  const int lane = v->lane;
  const bool first = block_index == v->note_start_block && f <= v->note_start_frame;
  if (expression == 1) {
    v->tuning = value;
    if (v->gliding) {
      write_pitch(*v, lane, f, sample_time);
    } else {
      const float pitch = float(v->key) + v->retune + v->tuning;
      for (int i = f; i < block; ++i)
        note_out[(size_t(lane) * 6 + 0) * size_t(block) + size_t(i)] = pitch;
    }
  } else if (expression == 2) {
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    v->pressure = clamped;
    if (first)
      v->pressure_ramp.jump(clamped);
    else
      v->pressure_ramp.set(clamped, event_sample, note_ramp_frames(internal_rate));
    for (int i = f; i < block; ++i)
      note_out[(size_t(lane) * 6 + 3) * size_t(block) + size_t(i)] =
          v->pressure_ramp.at(sample_time + uint64_t(i));
  } else if (expression == 3) {
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    v->slide = clamped;
    if (first)
      v->slide_ramp.jump(clamped);
    else
      v->slide_ramp.set(clamped, event_sample, note_ramp_frames(internal_rate));
    for (int i = f; i < block; ++i)
      note_out[(size_t(lane) * 6 + 4) * size_t(block) + size_t(i)] =
          v->slide_ramp.at(sample_time + uint64_t(i));
  }
}

void CompiledSchedule::Impl::voice_controller(Voice* v, int which, const Notes::Note& note) {
  if (v == nullptr || !v->in_use) return;
  const int f = std::clamp(current_event_frame, 0, block - 1);
  const uint64_t event_sample = sample_time + uint64_t(f);
  const int lane = v->lane;
  const bool first = block_index == v->note_start_block && f <= v->note_start_frame;
  const int ramp_frames = note_ramp_frames(internal_rate);
  if (which == 0) {
    v->pitch_bend = std::clamp(note.pitch_bend, -1.0f, 1.0f);
    v->bend_semitones = note.bend_semitones;
    if (first)
      v->pitch_bend_ramp.jump(v->pitch_bend);
    else
      v->pitch_bend_ramp.set(v->pitch_bend, event_sample, ramp_frames);
    const bool extra = extra_used(*this, kExtraPitchBend);
    if (extra)
      for (int i = f; i < block; ++i)
        note_out_extra[extra_index(lane, kExtraPitchBend, block) + size_t(i)] =
            v->pitch_bend_ramp.at(sample_time + uint64_t(i));
    if (v->bend_semitones != 0.0f) note_out_has_bend = true;
    const bool bend_changed = note_out_has_bend;
    if (bend_changed)
      for (int i = f; i < block; ++i)
        note_out_bend[size_t(lane) * size_t(block) + size_t(i)] = v->bend_semitones;
    if (extra || bend_changed) {
      note_out_dirty = true;
      note_block_dirty = true;
    }
  } else if (which == 1) {
    v->mod_wheel = std::clamp(note.mod_wheel, 0.0f, 1.0f);
    if (first)
      v->mod_wheel_ramp.jump(v->mod_wheel);
    else
      v->mod_wheel_ramp.set(v->mod_wheel, event_sample, ramp_frames);
    if (extra_used(*this, kExtraModWheel)) {
      for (int i = f; i < block; ++i)
        note_out_extra[extra_index(lane, kExtraModWheel, block) + size_t(i)] =
            v->mod_wheel_ramp.at(sample_time + uint64_t(i));
      note_out_dirty = true;
      note_block_dirty = true;
    }
  } else if (which == 2) {
    v->expression = std::clamp(note.expression, 0.0f, 1.0f);
    if (first)
      v->expression_ramp.jump(v->expression);
    else
      v->expression_ramp.set(v->expression, event_sample, ramp_frames);
    if (extra_used(*this, kExtraExpression)) {
      for (int i = f; i < block; ++i)
        note_out_extra[extra_index(lane, kExtraExpression, block) + size_t(i)] =
            v->expression_ramp.at(sample_time + uint64_t(i));
      note_out_dirty = true;
      note_block_dirty = true;
    }
  }
}

void CompiledSchedule::Impl::refresh_note_out_extras() {
  for (int lane = 0; lane < polyphony; ++lane) {
    const int owner = lane_owner[size_t(lane)];
    if (owner < 0) continue;
    const Voice& v = voices[size_t(owner)];
    for (int i = 0; i < block; ++i) {
      const uint64_t at = sample_time + uint64_t(i);
      if (extra_used(*this, kExtraPitchBend))
        note_out_extra[extra_index(lane, kExtraPitchBend, block) + size_t(i)] =
            v.pitch_bend_ramp.at(at);
      if (extra_used(*this, kExtraModWheel))
        note_out_extra[extra_index(lane, kExtraModWheel, block) + size_t(i)] =
            v.mod_wheel_ramp.at(at);
      if (extra_used(*this, kExtraExpression))
        note_out_extra[extra_index(lane, kExtraExpression, block) + size_t(i)] =
            v.expression_ramp.at(at);
    }
  }
  note_out_dirty = true;
}

void CompiledSchedule::Impl::add_correction_for_lane(int lane) {
  const float inv_sr = float(1.0 / internal_rate);
  for (BoundaryState& st : boundaries) {
    if (lane >= st.polyphony) continue;
    for (int side = 0; side < 2; ++side) {
      const float d = st.last1[size_t(lane)][size_t(side)];
      const float slope = d - st.last2[size_t(lane)][size_t(side)];
      st.add_correction(lane, side, d, slope, inv_sr, 0.002f);
    }
  }
}

void CompiledSchedule::Impl::clear_node_outputs_lane(int lane) {
  const int group = lane / kLanes;
  const int local = lane % kLanes;
  const m4 keep(local != 0, local != 1, local != 2, local != 3);
  for (size_t n = 0; n < nodes.size(); ++n) {
    Node& node = *nodes[n];
    if (!node.signal_per_voice || node.is_note_in || group >= node.groups) continue;
    for (Signal& outlet : node.outlets) {
      f4* dst = outlet.data() + size_t(group) * size_t(block);
      for (int i = 0; i < block; ++i) dst[i] = select(keep, dst[i], f4(0.0f));
    }
  }
}

void CompiledSchedule::Impl::clear_feedback_lane(int lane) {
  const int group = lane / kLanes;
  const int local = lane % kLanes;
  const m4 keep(local != 0, local != 1, local != 2, local != 3);
  for (const Op& op : ops) {
    if (op.kind != Op::Kind::Feedback || !op.feedback_per_voice) continue;
    const int groups = op.feedback_frames / block;
    if (group >= groups) continue;
    f4* dst = op.to + size_t(group) * size_t(block);
    for (int i = 0; i < block; ++i) dst[i] = select(keep, dst[i], f4(0.0f));
  }
}

void CompiledSchedule::Impl::reset_modules_lane(int lane) {
  const int group = lane / kLanes;
  const int local = lane % kLanes;
  const LaneBits bit = LaneBits(1u << local);
  for (size_t n = 0; n < nodes.size(); ++n) {
    Node& node = *nodes[n];
    if (!node.signal_per_voice || node.is_note_in || node.is_voice_mix) continue;
    if (node.instance) node.instance->reset(group, bit);
    if (node.shadow) node.shadow->reset(group, bit);
    node.rngs[size_t(group)][size_t(local)].seed(seed, node.id, uint32_t(lane));
    if (node.shadow_rngs.size() > size_t(group))
      node.shadow_rngs[size_t(group)][size_t(local)].seed(seed, node.id, uint32_t(lane));
  }
}

void CompiledSchedule::Impl::reset_boundaries_lane(int lane) {
  for (BoundaryState& st : boundaries)
    if (lane < st.polyphony) st.reset_lane(lane);
}

void CompiledSchedule::Impl::reset_lane_state(int lane) {
  note_out_dirty = true;
  for (int o = 0; o < 6; ++o)
    for (int i = 0; i < block; ++i)
      note_out[(size_t(lane) * 6 + size_t(o)) * size_t(block) + size_t(i)] = 0.0f;
  if (note_out_has_bend)
    for (int i = 0; i < block; ++i)
      note_out_bend[size_t(lane) * size_t(block) + size_t(i)] = 0.0f;
  for (int slot = 0; slot < 3; ++slot)
    if (extra_used(*this, slot))
      for (int i = 0; i < block; ++i)
        note_out_extra[extra_index(lane, slot, block) + size_t(i)] = 0.0f;
  clear_node_outputs_lane(lane);
  clear_feedback_lane(lane);
  reset_modules_lane(lane);
  reset_boundaries_lane(lane);
}

void CompiledSchedule::Impl::guard_lane(int lane) {
  if (lane < 0 || lane >= polyphony) return;
  const int owner = lane_owner[size_t(lane)];
  if (owner < 0) return;
  Voice* v = &voices[size_t(owner)];
  ++guard_events;
  end_voice_natural(v, false);
}

void CompiledSchedule::Impl::drain_notes() {
  Notes::Action action;
  bool pending = false;
  Notes::Action pending_action{};
  while (pending || notes.next_action(action)) {
    if (pending) {
      action = pending_action;
      pending = false;
    }
    if (action.kind == Notes::ActionKind::EndVoice) {
      std::array<std::pair<int, uint32_t>, 128> batch{};
      size_t count = 0;
      auto add = [&](const Notes::Action& item) {
        if (item.kind == Notes::ActionKind::EndVoice) {
          Voice* v = voice_for_token(item.token);
          if (v != nullptr && count < batch.size()) batch[count++] = {v->lane, item.token};
          return true;
        }
        pending = true;
        pending_action = item;
        return false;
      };
      add(action);
      Notes::Action next{};
      while (!pending && notes.next_action(next))
        if (!add(next)) break;
      std::sort(batch.begin(), batch.begin() + std::ptrdiff_t(count),
                [](const auto& a, const auto& b) { return a.first < b.first; });
      for (size_t i = 0; i < count; ++i)
        if (Voice* v = voice_for_token(batch[i].second)) end_voice_physical(v, true);
      continue;
    }
    execute_action(action);
  }
}

void CompiledSchedule::Impl::start_poly_voice(Notes::Note note) {
  vm->processNoteOnEvent(0, int16_t(note.channel), int16_t(note.key), int32_t(note.token),
                         note.velocity, note.retune);
}

void CompiledSchedule::Impl::start_mono_voice(Notes::Note note) {
  if (allocate_voice(note) != nullptr) return;
  Voice* victim = nullptr;
  for (Voice& v : voices) {
    if (!v.in_use) continue;
    if (v.gated) continue;
    if (victim == nullptr || v.serial < victim->serial) victim = &v;
  }
  if (victim == nullptr) {
    for (Voice& v : voices) {
      if (!v.in_use) continue;
      if (victim == nullptr || v.serial < victim->serial) victim = &v;
    }
  }
  if (victim == nullptr) return;
  const uint32_t old_token = victim->note_token;
  end_voice_physical(victim, true);
  if (old_token != 0) notes.voice_stolen(old_token);
  allocate_voice(note);
}

Voice* CompiledSchedule::Impl::voice_for_token(uint32_t token) {
  for (Voice& v : voices)
    if (v.in_use && v.note_token == token) return &v;
  return nullptr;
}

Voice* CompiledSchedule::Impl::gated_voice() {
  for (Voice& v : voices)
    if (v.in_use && v.gated) return &v;
  return nullptr;
}

void CompiledSchedule::Impl::start_voice_action(uint32_t token) {
  const Notes::Note* found = notes.find(token);
  if (found == nullptr) return;
  const Notes::Note note = *found;
  if (in_poly())
    start_poly_voice(note);
  else
    start_mono_voice(note);
  if (voice_for_token(note.token) == nullptr) notes.voice_stolen(note.token);
}

void CompiledSchedule::Impl::execute_action(const Notes::Action& action) {
  switch (action.kind) {
    case Notes::ActionKind::StartVoice:
      start_voice_action(action.token);
      break;
    case Notes::ActionKind::ReleaseVoice: {
      const Notes::Note* note = notes.find(action.token);
      if (note == nullptr) break;
      if (Voice* v = voice_for_token(action.token)) voice_release(v, note->release_velocity);
      if (in_poly() && vm != nullptr) {
        suppress_release = true;
        vm->processNoteOffEvent(0, int16_t(action.channel), int16_t(action.key),
                                int32_t(action.token), note->release_velocity);
        suppress_release = false;
      }
      break;
    }
    case Notes::ActionKind::EndVoice: {
      if (Voice* v = voice_for_token(action.token)) end_voice_physical(v, true);
      break;
    }
    case Notes::ActionKind::MoveVoice: {
      const Notes::Note* note = notes.find(action.token);
      if (note == nullptr) break;
      Voice* v = gated_voice();
      if (v != nullptr) apply_note_to_voice(v, *note);
      break;
    }
    case Notes::ActionKind::RetriggerVoice: {
      const Notes::Note* note = notes.find(action.token);
      if (note == nullptr) break;
      const int f = std::clamp(current_event_frame, 0, block - 1);
      const uint64_t block_start = sample_time;
      const uint64_t event_sample = block_start + uint64_t(f);
      Voice* old = gated_voice();
      bool had_old = old != nullptr;
      float from = 0.0f;
      int old_lane = -1;
      std::array<float, kMaxFrames> saved_pitch{};
      std::array<float, kMaxFrames> saved_bend{};
      if (had_old) {
        old_lane = old->lane;
        from = key_pitch_at(*old, event_sample);
        for (int i = 0; i < f; ++i) {
          saved_pitch[size_t(i)] = note_out[(size_t(old_lane) * 6) * size_t(block) + size_t(i)];
          saved_bend[size_t(i)] = note_out_bend[size_t(old_lane) * size_t(block) + size_t(i)];
        }
        end_voice_physical(old, true);
      }
      Voice* next = allocate_voice(*note);
      if (next != nullptr && had_old) {
        set_glide(*next, from, event_sample);
        if (next->gliding) {
          if (next->lane == old_lane)
            for (int i = 0; i < f; ++i) {
              note_out[(size_t(next->lane) * 6) * size_t(block) + size_t(i)] = saved_pitch[size_t(i)];
              note_out_bend[size_t(next->lane) * size_t(block) + size_t(i)] = saved_bend[size_t(i)];
            }
          write_pitch(*next, next->lane, f, block_start);
          note_block_dirty = true;
        }
      }
      break;
    }
    case Notes::ActionKind::NoteEnd:
      notify_note_end(action);
      break;
    case Notes::ActionKind::Expression: {
      const Notes::Note* note = notes.find(action.token);
      if (note == nullptr) break;
      Voice* v = voice_for_token(action.token);
      if (v == nullptr) break;
      if (action.which == 1) voice_expression(v, 1, note->tuning);
      else if (action.which == 2) voice_expression(v, 2, note->pressure);
      else if (action.which == 3) voice_expression(v, 3, note->slide);
      break;
    }
    case Notes::ActionKind::Controller: {
      const Notes::Note* note = notes.find(action.token);
      if (note == nullptr) break;
      Voice* v = voice_for_token(action.token);
      if (v == nullptr) break;
      voice_controller(v, int(action.which), *note);
      break;
    }
    case Notes::ActionKind::HoldVoice:
      if (in_poly() && vm != nullptr) {
        suppress_release = true;
        vm->processNoteOffEvent(0, int16_t(action.channel), int16_t(action.key),
                                int32_t(action.token), 0.0f);
        suppress_release = false;
      }
      break;
  }
}

void CompiledSchedule::Impl::note_on(int port, int channel, int key, int noteid, float velocity,
                                     float retune, int frame) {
  const int f = std::clamp(frame, 0, block - 1);
  current_event_frame = f;
  float tuning = 0.0f;
  float pressure = 0.0f;
  float slide = 0.0f;
  for (size_t i = 0; i < pending_expression_count; ++i) {
    const PendingExpression& p = pending_expressions[i];
    if (p.frame > f || !expression_matches(p, port, channel, key, noteid)) continue;
    if (p.index == 1) tuning = p.value;
    else if (p.index == 2) pressure = std::clamp(p.value, 0.0f, 1.0f);
    else if (p.index == 3) slide = std::clamp(p.value, 0.0f, 1.0f);
  }
  notes.note_on(port, channel, key, noteid, velocity, retune, tuning, pressure, slide);
  drain_notes();
}

void CompiledSchedule::Impl::note_off(int port, int channel, int key, int noteid,
                                      float release_velocity, int frame) {
  current_event_frame = std::clamp(frame, 0, block - 1);
  notes.note_off(port, channel, key, noteid, release_velocity);
  drain_notes();
}

void CompiledSchedule::Impl::note_expression(int port, int channel, int key, int noteid,
                                             int expression, float value, int frame) {
  const int f = std::clamp(frame, 0, block - 1);
  if (pending_expression_count < pending_expressions.size()) {
    PendingExpression& p = pending_expressions[pending_expression_count++];
    p.port = port;
    p.channel = channel;
    p.key = key;
    p.note_id = noteid;
    p.frame = f;
    p.index = expression;
    p.value = value;
  }
  current_event_frame = f;
  notes.expression(port, channel, key, noteid, expression, value);
  drain_notes();
}

void CompiledSchedule::Impl::controller(int port, int channel, int key, int noteid, int which,
                                        float value, float semitones, int frame) {
  current_event_frame = std::clamp(frame, 0, block - 1);
  if (which == 0)
    notes.pitch_bend(port, channel, key, noteid, value, semitones);
  else if (which == 1)
    notes.mod_wheel(port, channel, key, noteid, value);
  else if (which == 2)
    notes.expression_pedal(port, channel, key, noteid, value);
  drain_notes();
}

void CompiledSchedule::Impl::note_choke(int port, int channel, int key, int noteid, int frame) {
  current_event_frame = std::clamp(frame, 0, block - 1);
  notes.choke(port, channel, key, noteid);
  drain_notes();
}

void CompiledSchedule::Impl::sustain(int port, int channel, bool on, int frame) {
  current_event_frame = std::clamp(frame, 0, block - 1);
  notes.sustain(port, channel, on);
  drain_notes();
}

void CompiledSchedule::Impl::prepare_next_note_block() {
  note_block_dirty = false;
  note_out_dirty = true;
  const uint64_t next_start = sample_time;
  bool more_glide = false;
  bool more_ramp = false;
  for (int lane = 0; lane < polyphony; ++lane) {
    const int owner = lane_owner[size_t(lane)];
    if (owner < 0) continue;
    Voice& v = voices[size_t(owner)];
    if (v.gliding && (v.glide_len == 0 || glide_end(v) <= next_start)) {
      v.gliding = false;
      v.glide_len = 0;
    }
    const bool gliding = v.gliding && v.glide_len > 0;
    if (gliding) more_glide = true;
    const bool moving_pressure = v.pressure_ramp.moving(next_start);
    const bool moving_slide = v.slide_ramp.moving(next_start);
    const bool moving_pitch_bend =
        extra_used(*this, kExtraPitchBend) && v.pitch_bend_ramp.moving(next_start);
    const bool moving_mod_wheel =
        extra_used(*this, kExtraModWheel) && v.mod_wheel_ramp.moving(next_start);
    const bool moving_expression =
        extra_used(*this, kExtraExpression) && v.expression_ramp.moving(next_start);
    if (moving_pressure || moving_slide || moving_pitch_bend || moving_mod_wheel ||
        moving_expression)
      more_ramp = true;
    const size_t lane_base = size_t(lane) * 6 * size_t(block);
    if (gliding) {
      for (int i = 0; i < block; ++i)
        note_out[lane_base + size_t(i)] = pitch_at(v, next_start + uint64_t(i));
    } else {
      const float pitch = float(v.key) + v.retune + v.tuning;
      for (int i = 0; i < block; ++i) note_out[lane_base + size_t(i)] = pitch;
    }
    const float gate = v.gated ? 1.0f : 0.0f;
    const float velocity = v.velocity;
    const float pressure = v.pressure_ramp.target;
    const float slide = v.slide_ramp.target;
    const float pressure_at = moving_pressure ? 0.0f : pressure;
    const float slide_at = moving_slide ? 0.0f : slide;
    const float release_velocity = v.release_velocity;
    for (int i = 0; i < block; ++i) {
      note_out[lane_base + size_t(block) + size_t(i)] = gate;
      note_out[lane_base + size_t(2) * size_t(block) + size_t(i)] = velocity;
      note_out[lane_base + size_t(3) * size_t(block) + size_t(i)] =
          moving_pressure ? v.pressure_ramp.at(next_start + uint64_t(i)) : pressure_at;
      note_out[lane_base + size_t(4) * size_t(block) + size_t(i)] =
          moving_slide ? v.slide_ramp.at(next_start + uint64_t(i)) : slide_at;
      note_out[lane_base + size_t(5) * size_t(block) + size_t(i)] = release_velocity;
    }
    if (note_out_has_bend)
      for (int i = 0; i < block; ++i)
        note_out_bend[size_t(lane) * size_t(block) + size_t(i)] = v.bend_semitones;
    if (extra_used(*this, kExtraPitchBend)) {
      const size_t base = extra_index(lane, kExtraPitchBend, block);
      for (int i = 0; i < block; ++i)
        note_out_extra[base + size_t(i)] =
            moving_pitch_bend ? v.pitch_bend_ramp.at(next_start + uint64_t(i))
                              : v.pitch_bend_ramp.target;
    }
    if (extra_used(*this, kExtraModWheel)) {
      const size_t base = extra_index(lane, kExtraModWheel, block);
      for (int i = 0; i < block; ++i)
        note_out_extra[base + size_t(i)] =
            moving_mod_wheel ? v.mod_wheel_ramp.at(next_start + uint64_t(i))
                             : v.mod_wheel_ramp.target;
    }
    if (extra_used(*this, kExtraExpression)) {
      const size_t base = extra_index(lane, kExtraExpression, block);
      for (int i = 0; i < block; ++i)
        note_out_extra[base + size_t(i)] =
            moving_expression ? v.expression_ramp.at(next_start + uint64_t(i))
                              : v.expression_ramp.target;
    }
  }
  note_block_dirty = more_glide || more_ramp;
}

namespace {

template <bool PerVoice>
inline float boundary_read(const f4* base, int i, int lane) {
  if constexpr (PerVoice) {
    alignas(16) float lanes[4];
    simde_mm_store_ps(lanes, base[i].v);
    return lanes[lane];
  } else {
    return simde_mm_cvtss_f32(base[i].v);
  }
}

inline float lane0_of(const f4* base, int i) { return simde_mm_cvtss_f32(base[i].v); }

}

void CompiledSchedule::Impl::render_boundary(int bi) {
  BoundaryPlan& plan = boundary_plans[size_t(bi)];
  BoundaryState& st = boundaries[size_t(bi)];
  const int frames = block;
  const f4* in_from[3] = {plan.in[0].from ? plan.in[0].from : zeros.data(),
                          plan.in[1].from ? plan.in[1].from : zeros.data(),
                          plan.in[2].from ? plan.in[2].from : zeros.data()};
  const bool pv[3] = {plan.in[0].per_voice, plan.in[1].per_voice, plan.in[2].per_voice};
  const float amt[3] = {plan.in[0].amount, plan.in[1].amount, plan.in[2].amount};
  for (int lane = 0; lane < st.polyphony; ++lane) {
    st.bad[size_t(lane)] = 0;
    st.block_min[size_t(lane)] = std::numeric_limits<float>::infinity();
    st.block_max[size_t(lane)] = -std::numeric_limits<float>::infinity();
  }
  float shared_gl[kMaxFrames] = {};
  float shared_gr[kMaxFrames] = {};
  float shared_const_gl = 0.0f;
  float shared_const_gr = 0.0f;
  bool shared_pan_constant = false;
  bool shared_pan_nonfinite = false;
  if (plan.voice_mix && !pv[2]) {
    const float p0 = lane0_of(in_from[2], 0) * amt[2];
    bool constant = true;
    for (int i = 0; i < frames; ++i) {
      const float value = lane0_of(in_from[2], i) * amt[2];
      if (!std::isfinite(value)) shared_pan_nonfinite = true;
      if (value != p0) constant = false;
    }
    shared_pan_constant = constant;
    if (constant) {
      dsp::equal_power_pan(p0, shared_const_gl, shared_const_gr);
    } else {
      for (int i = 0; i < frames; ++i)
        dsp::equal_power_pan(lane0_of(in_from[2], i) * amt[2], shared_gl[i], shared_gr[i]);
    }
  }
  if (plan.voice_mix) {
    auto scan = [&]<bool LV, bool RV, bool PV>() {
      for (int g = 0; g < groups; ++g) {
        const f4* lvbase = LV ? in_from[0] + size_t(g) * size_t(frames) : in_from[0];
        const f4* rvbase = RV ? in_from[1] + size_t(g) * size_t(frames) : in_from[1];
        const f4* pvbase = PV ? in_from[2] + size_t(g) * size_t(frames) : in_from[2];
        for (int l = 0; l < kLanes; ++l) {
          const int lane = g * kLanes + l;
          if (lane >= polyphony || lane_owner[size_t(lane)] < 0) continue;
          float mn = std::numeric_limits<float>::infinity();
          float mx = -std::numeric_limits<float>::infinity();
          bool bad = false;
          for (int i = 0; i < frames; ++i) {
            const float lv = boundary_read<LV>(lvbase, i, l);
            const float rv = boundary_read<RV>(rvbase, i, l);
            if constexpr (PV) {
              if (!std::isfinite(boundary_read<true>(pvbase, i, l))) bad = true;
            } else {
              if (shared_pan_nonfinite) bad = true;
            }
            if (!std::isfinite(lv)) {
              bad = true;
            } else {
              mn = std::min(mn, lv);
              mx = std::max(mx, lv);
            }
            if (!std::isfinite(rv)) {
              bad = true;
            } else {
              mn = std::min(mn, rv);
              mx = std::max(mx, rv);
            }
          }
          if (bad) {
            st.bad[size_t(lane)] = 1;
          } else if (std::isfinite(mn) && std::isfinite(mx)) {
            st.block_min[size_t(lane)] = mn;
            st.block_max[size_t(lane)] = mx;
          }
        }
      }
    };
    const int mask = (pv[0] ? 4 : 0) | (pv[1] ? 2 : 0) | (pv[2] ? 1 : 0);
    if (mask == 0) scan.template operator()<false, false, false>();
    else if (mask == 1) scan.template operator()<false, false, true>();
    else if (mask == 2) scan.template operator()<false, true, false>();
    else if (mask == 3) scan.template operator()<false, true, true>();
    else if (mask == 4) scan.template operator()<true, false, false>();
    else if (mask == 5) scan.template operator()<true, false, true>();
    else if (mask == 6) scan.template operator()<true, true, false>();
    else scan.template operator()<true, true, true>();
  } else {
    for (int g = 0; g < groups; ++g) {
      for (int l = 0; l < kLanes; ++l) {
        const int lane = g * kLanes + l;
        if (lane >= polyphony || lane_owner[size_t(lane)] < 0) continue;
        float mn = std::numeric_limits<float>::infinity();
        float mx = -std::numeric_limits<float>::infinity();
        bool bad = false;
        for (int i = 0; i < frames; ++i) {
          for (int k = 0; k < plan.n_in; ++k) {
            const f4* base = pv[k] ? in_from[k] + size_t(g) * size_t(frames) : in_from[k];
            const float v = pv[k] ? boundary_read<true>(base, i, l) : boundary_read<false>(base, i, 0);
            if (!std::isfinite(v)) {
              bad = true;
            } else {
              mn = std::min(mn, v);
              mx = std::max(mx, v);
            }
          }
        }
        if (bad) {
          st.bad[size_t(lane)] = 1;
        } else if (std::isfinite(mn) && std::isfinite(mx)) {
          st.block_min[size_t(lane)] = mn;
          st.block_max[size_t(lane)] = mx;
        }
      }
    }
  }
  for (int lane = 0; lane < st.polyphony; ++lane)
    if (st.bad[size_t(lane)] && lane_owner[size_t(lane)] >= 0) guard_lane(lane);
  for (int g = 0; g < groups; ++g) {
    for (int l = 0; l < kLanes; ++l) {
      const int lane = g * kLanes + l;
      if (lane >= polyphony || lane_owner[size_t(lane)] < 0) continue;
      if (st.bad[size_t(lane)]) continue;
      const float mn = st.block_min[size_t(lane)];
      const float mx = st.block_max[size_t(lane)];
      if (!std::isfinite(mn) || !std::isfinite(mx)) continue;
      st.seen[size_t(lane)] += 1;
      st.minq[size_t(lane)].push_min(mn, block_index);
      st.maxq[size_t(lane)].push_max(mx, block_index);
      st.minq[size_t(lane)].expire(block_index, st.window);
      st.maxq[size_t(lane)].expire(block_index, st.window);
      bool quiet = false;
      if (st.seen[size_t(lane)] >= st.window && !st.minq[size_t(lane)].empty() &&
          !st.maxq[size_t(lane)].empty())
        quiet = st.maxq[size_t(lane)].front() - st.minq[size_t(lane)].front() <= st.threshold;
      if (quiet)
        st.quiet_run[size_t(lane)] += uint64_t(frames);
      else
        st.quiet_run[size_t(lane)] = 0;
    }
  }
  const int sides = plan.voice_mix ? 2 : 1;
  float sums[2][kMaxFrames];
  for (int side = 0; side < sides; ++side)
    for (int i = 0; i < frames; ++i) sums[side][i] = 0.0f;
  if (plan.voice_mix) {
    auto accumulate = [&]<bool LV, bool RV, bool PV>() {
      for (int g = 0; g < groups; ++g) {
        const f4* lvbase = LV ? in_from[0] + size_t(g) * size_t(frames) : in_from[0];
        const f4* rvbase = RV ? in_from[1] + size_t(g) * size_t(frames) : in_from[1];
        const f4* pvbase = PV ? in_from[2] + size_t(g) * size_t(frames) : in_from[2];
        for (int l = 0; l < kLanes; ++l) {
          const int lane = g * kLanes + l;
          if (lane >= polyphony || lane_owner[size_t(lane)] < 0 || st.bad[size_t(lane)]) continue;
          float gl = shared_const_gl;
          float gr = shared_const_gr;
          bool pan_constant = false;
          if constexpr (PV) {
            const float p0 = boundary_read<true>(pvbase, 0, l) * amt[2];
            pan_constant = true;
            for (int i = 1; i < frames; ++i)
              if (boundary_read<true>(pvbase, i, l) * amt[2] != p0) {
                pan_constant = false;
                break;
              }
            if (pan_constant) dsp::equal_power_pan(p0, gl, gr);
          } else {
            pan_constant = shared_pan_constant;
          }
          float last1_0 = st.last1[size_t(lane)][0];
          float last1_1 = st.last1[size_t(lane)][1];
          float last2_0 = st.last2[size_t(lane)][0];
          float last2_1 = st.last2[size_t(lane)][1];
          for (int i = 0; i < frames; ++i) {
            const float lv = boundary_read<LV>(lvbase, i, l) * amt[0];
            const float rv = boundary_read<RV>(rvbase, i, l) * amt[1];
            if (!pan_constant) {
              if constexpr (PV) {
                dsp::equal_power_pan(boundary_read<true>(pvbase, i, l) * amt[2], gl, gr);
              } else {
                gl = shared_gl[i];
                gr = shared_gr[i];
              }
            }
            const float c0 = lv * gl;
            const float c1 = rv * gr;
            sums[0][i] += c0;
            sums[1][i] += c1;
            last2_0 = last1_0;
            last1_0 = c0;
            last2_1 = last1_1;
            last1_1 = c1;
          }
          st.last1[size_t(lane)][0] = last1_0;
          st.last1[size_t(lane)][1] = last1_1;
          st.last2[size_t(lane)][0] = last2_0;
          st.last2[size_t(lane)][1] = last2_1;
        }
      }
    };
    const int mask = (pv[0] ? 4 : 0) | (pv[1] ? 2 : 0) | (pv[2] ? 1 : 0);
    if (mask == 0) accumulate.template operator()<false, false, false>();
    else if (mask == 1) accumulate.template operator()<false, false, true>();
    else if (mask == 2) accumulate.template operator()<false, true, false>();
    else if (mask == 3) accumulate.template operator()<false, true, true>();
    else if (mask == 4) accumulate.template operator()<true, false, false>();
    else if (mask == 5) accumulate.template operator()<true, false, true>();
    else if (mask == 6) accumulate.template operator()<true, true, false>();
    else accumulate.template operator()<true, true, true>();
  } else {
    for (int g = 0; g < groups; ++g) {
      for (int l = 0; l < kLanes; ++l) {
        const int lane = g * kLanes + l;
        if (lane >= polyphony || lane_owner[size_t(lane)] < 0 || st.bad[size_t(lane)]) continue;
        const f4* bases[3] = {in_from[0], in_from[1], in_from[2]};
        for (int k = 0; k < 3; ++k)
          if (pv[k] && k < plan.n_in) bases[k] = in_from[k] + size_t(g) * size_t(frames);
        float last1_0 = st.last1[size_t(lane)][0];
        float last2_0 = st.last2[size_t(lane)][0];
        for (int i = 0; i < frames; ++i) {
          float v = 0.0f;
          for (int k = 0; k < plan.n_in; ++k)
            v += (pv[k] ? boundary_read<true>(bases[k], i, l)
                        : boundary_read<false>(bases[k], i, 0)) *
                 amt[k];
          sums[0][i] += v;
          last2_0 = last1_0;
          last1_0 = v;
        }
        st.last1[size_t(lane)][0] = last1_0;
        st.last2[size_t(lane)][0] = last2_0;
      }
    }
  }
  for (int i = 0; i < frames; ++i) {
    for (int side = 0; side < sides; ++side) {
      BoundaryState::Corr& c = st.corr[size_t(side)];
      const float outv = sums[side][i] + c.p + c.q;
      plan.out[side][i] = f4(outv);
      const float old_r = c.r;
      c.p *= st.decay;
      c.r *= st.decay;
      c.q = st.decay * (c.q + old_r);
    }
  }
}

void CompiledSchedule::Impl::end_of_block() {
  double max_tail = -1.0;
  for (const BoundaryPlan& plan : boundary_plans) {
    if (!plan.voice_mix || plan.node_index < 0 || plan.max_tail_param < 0) continue;
    const NodeIo& io = ios[size_t(plan.node_index)];
    const f4* pframes = io.param_ptrs[size_t(plan.max_tail_param)];
    const float seconds = pframes ? pframes[block - 1][0] : 20.0f;
    if (std::isfinite(seconds)) max_tail = std::max(max_tail, double(std::max(seconds, 0.0f)));
  }
  if (max_tail < 0.0) max_tail = 20.0;
  const uint64_t tail_frames = uint64_t(std::llround(max_tail * internal_rate));
  const uint64_t block_end = sample_time + uint64_t(block);
  for (int lane = 0; lane < polyphony; ++lane) {
    const int owner = lane_owner[size_t(lane)];
    if (owner < 0) continue;
    Voice* v = &voices[size_t(owner)];
    if (!v->in_use || v->gated) continue;
    uint64_t max_silent = 0;
    for (const auto& np : nodes) {
      const Node& node = *np;
      if (node.is_note_in || node.instance == nullptr) continue;
      const int ms = node.instance->max_silent_frames(node.signal_per_voice ? lane : 0);
      if (ms > 0) max_silent = std::max(max_silent, uint64_t(ms));
    }
    bool any_boundary = !boundaries.empty();
    bool quiet_all = any_boundary;
    for (const BoundaryState& st : boundaries) {
      if (size_t(lane) >= st.seen.size()) continue;
      if (st.seen[size_t(lane)] < st.window || st.quiet_run[size_t(lane)] <= max_silent) {
        quiet_all = false;
        break;
      }
    }
    if (any_boundary && quiet_all) {
      end_voice_natural(v, false);
      continue;
    }
    if (block_end >= v->gate_off_frame + tail_frames) end_voice_natural(v, true);
  }
  if (notes.has_orphans()) {
    notes.flush_orphans();
    drain_notes();
  }
}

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
              const ParamInfo& info = nn.params[p].info();
              for (int lane = 0; lane < polyphony; ++lane) {
                const int owner = lane_owner[size_t(lane)];
                if (owner < 0) continue;
                const Voice& v = voices[size_t(owner)];
                const float modulation = v.mod_set[size_t(slot)] ? v.mod[size_t(slot)]
                                                                 : slot_global_mod[size_t(slot)];
                if (modulation == 0.0f) continue;
                nn.params[p].set_lane(lane, param_from_slot(info, clamp_slot(next.slot_value[size_t(slot)] + modulation)),
                                      0, true);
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

void CompiledSchedule::Impl::end_voice_physical(Voice* v, bool correction) {
  if (v == nullptr || !v->in_use) return;
  const int lane = v->lane;
  if (correction) add_correction_for_lane(lane);
  lane_owner[size_t(lane)] = -1;
  v->in_use = false;
  v->lane = -1;
  v->gated = false;
  v->note_token = 0;
  v->gliding = false;
  v->glide_len = 0;
  reset_lane_state(lane);
  if (responder.end_callback) responder.end_callback(v);
}

void CompiledSchedule::Impl::end_voice_natural(Voice* v, bool correction) {
  if (v == nullptr || !v->in_use) return;
  const uint32_t token = v->note_token;
  end_voice_physical(v, correction);
  if (token != 0) {
    notes.voice_ended(token);
    drain_notes();
  }
}

void CompiledSchedule::Impl::detach_vm() {
  if (vm == nullptr) return;
  detaching = true;
  vm->allSoundsOff();
  detaching = false;
}

void CompiledSchedule::Impl::apply_voice_settings(bool next_mono, bool next_legato,
                                                  NotePriority next_priority,
                                                  double next_glide_time) {
  current_event_frame = 0;
  const Notes::Mode old_mode = in_poly()
                                   ? Notes::Mode::Poly
                                   : (legato ? Notes::Mode::Legato : Notes::Mode::Mono);
  mono = next_mono;
  legato = next_legato;
  note_priority = next_priority;
  glide_time = next_glide_time;
  const Notes::Mode new_mode = in_poly()
                                   ? Notes::Mode::Poly
                                   : (legato ? Notes::Mode::Legato : Notes::Mode::Mono);
  const Notes::Priority priority = note_priority == NotePriority::Low
                                       ? Notes::Priority::Low
                                       : note_priority == NotePriority::High ? Notes::Priority::High
                                                                             : Notes::Priority::Last;
  if (old_mode == Notes::Mode::Poly && new_mode != Notes::Mode::Poly) detach_vm();
  if (old_mode != Notes::Mode::Poly && new_mode == Notes::Mode::Poly) {
    detach_vm();
    for (Voice& v : voices) {
      if (!v.in_use) continue;
      const uint32_t token = v.note_token;
      const Notes::Note* note = token != 0 ? notes.find(token) : nullptr;
      const bool ending = note != nullptr && note->ending;
      end_voice_physical(&v, true);
      if (ending) notes.voice_ended(token);
    }
  }
  notes.configure(new_mode, priority, polyphony);
  drain_notes();
}

void CompiledSchedule::Impl::end_all_voices() {
  for (Voice& v : voices)
    if (v.in_use) end_voice_physical(&v, true);
  notes.end_all();
  drain_notes();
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
    node.fade_old = nullptr;
    node.fade_pos = 0;
    node.input_fade = false;
  }
  for (Signal& signal : signals) std::fill(signal.begin(), signal.end(), f4(0.0f));
  for (BoundaryState& st : boundaries) {
    for (int lane = 0; lane < st.polyphony; ++lane) st.reset_lane(lane);
    st.corr = {};
  }
  for (Signal& side : audio_in) std::fill(side.begin(), side.end(), f4(0.0f));
  for (Signal& side : audio_out) std::fill(side.begin(), side.end(), f4(0.0f));
  std::fill(note_out.begin(), note_out.end(), 0.0f);
  std::fill(note_out_extra.begin(), note_out_extra.end(), 0.0f);
  std::fill(note_out_bend.begin(), note_out_bend.end(), 0.0f);
  note_out_has_bend = false;
  pending_expression_count = 0;
  note_out_dirty = true;
  note_block_dirty = false;
  current_event_frame = 0;
  note_end_frame = 0;
  sample_time = 0;
  block_index = 0;
  scrub_events = 0;
  guard_events = 0;
}

namespace {

void write_bypass_group(const Node& source, const f4* const* inlets, int group, LaneBits bits,
                        int block, std::vector<Signal>& outlets) {
  if (source.signal_per_voice && bits == 0) return;
  const m4 keep((bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 8) != 0);
  const int nout = int(source.bypass_src.size());
  for (int o = 0; o < nout; ++o) {
    f4* dst = outlets[size_t(o)].data() + size_t(group) * size_t(block);
    const int src = source.bypass_src[size_t(o)];
    if (src < 0) {
      for (int i = 0; i < block; ++i) dst[i] = f4(0.0f);
      continue;
    }
    const f4* in = inlets[src];
    if (source.signal_per_voice) {
      for (int i = 0; i < block; ++i) dst[i] = select(keep, in[i], f4(0.0f));
    } else {
      for (int i = 0; i < block; ++i) dst[i] = in[i];
    }
  }
}

void scale_inputs(Node& scratch, const f4* const* inlets, int group, int progress, int total,
                  int block) {
  const int nin = int(scratch.info->inlets.size());
  if (nin <= 0 || scratch.fade_in.size() < size_t(nin) || scratch.fade_in_ptrs.empty()) return;
  float gain[kMaxFrames] = {};
  for (int i = 0; i < block; ++i) {
    const int k = std::min(progress + i, total - 1);
    const float t = total > 1 ? float(k) / float(total - 1) : 1.0f;
    gain[i] = math::sin(t * 1.5707963267948966f);
  }
  for (int j = 0; j < nin; ++j) {
    const f4* src = inlets[j];
    f4* dst = scratch.fade_in[size_t(j)].data() + size_t(group) * size_t(block);
    for (int i = 0; i < block; ++i) dst[i] = src[i] * f4(gain[i]);
  }
}

bool has_shadow(const Node& node) {
  return node.shadow != nullptr && !node.shadow_out.empty() && !node.shadow_ptrs.empty();
}

void run_shadow(Node& target, const GroupSignals& base, int group, bool per_voice, LaneBits bits,
                int block) {
  if (!has_shadow(target)) return;
  const size_t nin = target.info->inlets.size();
  const size_t nout = target.info->outlets.size();
  GroupSignals signals = base;
  signals.frames = block;
  signals.inlets = nin ? target.shadow_in_ptrs.data() + size_t(group) * nin : target.shadow_in_ptrs.data();
  signals.outlets = nout ? target.shadow_ptrs.data() + size_t(group) * nout : target.shadow_ptrs.data();
  if (target.shadow_rngs.size() > size_t(group))
    signals.rngs = target.shadow_rngs[size_t(group)].data();
  if (per_voice)
    target.shadow->process(group, bits, signals);
  else
    target.shadow->process(0, kOneLane, signals);
}

void render_fading_chain(Node& old, Node& active, Node& destination, int group, LaneBits bits,
                         int block) {
  const int nout = int(old.outlets.size());
  GroupSignals signals = active.fade_signals[size_t(group)];
  signals.frames = block;
  signals.outlets =
      nout ? destination.fade_ptrs.data() + size_t(group) * size_t(nout) : destination.fade_ptrs.data();
  signals.rngs = old.rngs[size_t(group)].data();
  const bool old_input_fade_active =
      old.input_fade && old.fade_old != nullptr && old.fade_pos < old.fade_frames;
  if (old_input_fade_active) {
    scale_inputs(active, signals.inlets, group, old.fade_pos, old.fade_frames, block);
    const size_t nin = active.info->inlets.size();
    signals.inlets = active.fade_in_ptrs.data() + size_t(group) * nin;
  }
  if (old.bypass) {
    write_bypass_group(old, signals.inlets, group, bits, block, destination.fade_out);
  } else if (active.signal_per_voice) {
    old.instance->process(group, bits, signals);
  } else {
    old.instance->process(0, kOneLane, signals);
  }
  if (old_input_fade_active && old.fade_pass && has_shadow(old)) {
    run_shadow(old, active.fade_signals[size_t(group)], group, active.signal_per_voice, bits, block);
    const int total = old.fade_frames;
    for (int i = 0; i < block; ++i) {
      const int k = std::min(old.fade_pos + i, total - 1);
      const float t = total > 1 ? float(k) / float(total - 1) : 1.0f;
      const f4 sin_gain(math::sin(t * 1.5707963267948966f));
      const f4 correction = f4(1.0f) - sin_gain;
      for (int o = 0; o < nout; ++o) {
        f4* dst = destination.fade_out[size_t(o)].data() + size_t(group) * size_t(block);
        const f4* zero =
            old.shadow_out[size_t(o)].data() + size_t(group) * size_t(block);
        dst[i] -= zero[i] * correction;
      }
    }
  }
  if (old.fade_old == nullptr || old.fade_pos >= old.fade_frames) return;
  render_fading_chain(*old.fade_old, active, old, group, bits, block);
  const int total = old.fade_frames;
  const int frames = std::min(block, total - old.fade_pos);
  for (int i = 0; i < frames; ++i) {
    const int k = old.fade_pos + i;
    const float t = total > 1 ? float(k) / float(total - 1) : 1.0f;
    const float angle = t * 1.5707963267948966f;
    const f4 new_gain = (old.input_fade && old.fade_pass) ? f4(1.0f) : f4(math::sin(angle));
    const f4 old_gain(math::cos(angle));
    for (int o = 0; o < nout; ++o) {
      f4* dst = destination.fade_out[size_t(o)].data() + size_t(group) * size_t(block);
      const f4* prev = old.fade_out[size_t(o)].data() + size_t(group) * size_t(block);
      dst[i] = dst[i] * new_gain + prev[i] * old_gain;
    }
  }
}

void advance_fading_chain(Node& old, int block) {
  if (old.fade_old == nullptr || old.fade_pos >= old.fade_frames) return;
  advance_fading_chain(*old.fade_old, block);
  old.fade_pos += block;
  if (old.fade_pos >= old.fade_frames) old.fade_old = nullptr;
}

bool crossfade_active(const Node& node) {
  return node.fade_old != nullptr && node.fade_pos < node.fade_frames;
}

void finish_crossfade(CompiledSchedule::Impl& impl, Node& node) {
  if (node.fade_old == nullptr || node.fade_pos >= node.fade_frames) return;
  Node& old = *node.fade_old;
  if (node.signal_per_voice) {
    for (int g = 0; g < node.groups; ++g) {
      const LaneBits bits = active_bits_of(impl, g);
      if (bits == 0) continue;
      render_fading_chain(old, node, node, g, bits, impl.block);
    }
  } else {
    render_fading_chain(old, node, node, 0, kOneLane, impl.block);
  }
  advance_fading_chain(old, impl.block);
  const int total = node.fade_frames;
  const int frames = std::min(impl.block, total - node.fade_pos);
  const bool pass_fade = node.input_fade && node.fade_pass;
  const bool use_shadow = pass_fade && has_shadow(node);
  for (int i = 0; i < frames; ++i) {
    const int k = node.fade_pos + i;
    const float t = total > 1 ? float(k) / float(total - 1) : 1.0f;
    const float angle = t * 1.5707963267948966f;
    const f4 sin_gain(math::sin(angle));
    const f4 new_gain = pass_fade ? f4(1.0f) : sin_gain;
    const f4 old_gain(math::cos(angle));
    const f4 correction = f4(1.0f) - sin_gain;
    for (size_t o = 0; o < node.outlets.size(); ++o)
      for (int g = 0; g < node.groups; ++g) {
        f4* dst = node.outlets[o].data() + size_t(g) * size_t(impl.block);
        const f4* old_out = node.fade_out[o].data() + size_t(g) * size_t(impl.block);
        f4 value = dst[i];
        if (use_shadow) {
          const f4* zero = node.shadow_out[o].data() + size_t(g) * size_t(impl.block);
          value -= zero[i] * correction;
        }
        dst[i] = value * new_gain + old_out[i] * old_gain;
      }
  }
  node.fade_pos += impl.block;
  if (node.fade_pos >= total) node.fade_old = nullptr;
}

}

bool CompiledSchedule::Impl::has_active_fades() const {
  for (const auto& node : nodes)
    if (node->fade_old != nullptr && node->fade_pos < node->fade_frames) return true;
  return false;
}

void CompiledSchedule::Impl::render_block() {
  bool render_notes = note_out_dirty;
  note_out_dirty = false;
  bool first_out = true;
  for (const Op& op : ops) {
    switch (op.kind) {
      case Op::Kind::Feedback:
        scrub_events += uint64_t(scrub_feedback(op));
        break;
      case Op::Kind::Broadcast:
        for (int g = 0; g < groups; ++g) {
          if (active_bits_of(*this, g) == 0) continue;
          f4* dst = op.to + size_t(g) * size_t(block);
          for (int i = 0; i < block; ++i) dst[i] = f4(op.from[i][0]);
        }
        break;
      case Op::Kind::Params:
        if (op.node->bypass && !crossfade_active(*op.node)) break;
        if (finish_params(op)) render_notes = true;
        break;
      case Op::Kind::Sum:
        sum_cables(op, *this);
        break;
      case Op::Kind::Modulate:
        if (op.node->bypass && !crossfade_active(*op.node)) break;
        modulate(op, *this);
        break;
      case Op::Kind::Boundary:
        render_boundary(op.boundary);
        break;
      case Op::Kind::NoteIn: {
        Node& node = *op.node;
        bool changed = false;
        if (node.note_bend_to_pitch >= 0 &&
            size_t(node.note_bend_to_pitch) < node.params.size()) {
          ParamSource& param = node.params[size_t(node.note_bend_to_pitch)];
          const float choice =
              param.has_pending_choice() ? param.finish_choice() : param.current_choice();
          if (choice != node.note_bend_choice) {
            node.note_bend_choice = choice;
            changed = true;
          }
        }
        render_note_in(*this, op.node_index, render_notes || changed);
        break;
      }
      case Op::Kind::Bypass: {
        Node& node = *op.node;
        NodeIo& io = *op.io;
        const bool params_live = node.crossfade && crossfade_active(node);
        for (int g = 0; g < node.groups; ++g) {
          if (!params_live)
            for (ParamSource& param : node.params) param.finish_block_hidden(g);
          const LaneBits bits = node.signal_per_voice ? active_bits_of(*this, g) : kOneLane;
          if (node.signal_per_voice && bits == 0) continue;
          write_bypass_group(node, io.signals[size_t(g)].inlets, g, bits, block, node.outlets);
        }
        finish_crossfade(*this, node);
        break;
      }
      case Op::Kind::Run: {
        Node& node = *op.node;
        NodeIo& io = *op.io;
        if (io.swapped) compare_with_values_before_swap(io, block);
        if (!node.input_fade) {
          if (node.signal_per_voice) {
            for (int g = 0; g < node.groups; ++g) {
              const LaneBits bits = active_bits_of(*this, g);
              if (bits == 0) continue;
              node.instance->process(g, bits, io.signals[size_t(g)]);
            }
          } else {
            node.instance->process(0, kOneLane, io.signals[0]);
          }
        } else {
          const bool input_fade_active = crossfade_active(node);
          const size_t nin = node.info->inlets.size();
          if (node.signal_per_voice) {
            for (int g = 0; g < node.groups; ++g) {
              const LaneBits bits = active_bits_of(*this, g);
              if (bits == 0) continue;
              if (input_fade_active) {
                GroupSignals signals = io.signals[size_t(g)];
                scale_inputs(node, signals.inlets, g, node.fade_pos, node.fade_frames, block);
                signals.inlets = node.fade_in_ptrs.data() + size_t(g) * nin;
                node.instance->process(g, bits, signals);
                if (node.fade_pass) run_shadow(node, io.signals[size_t(g)], g, true, bits, block);
              } else {
                node.instance->process(g, bits, io.signals[size_t(g)]);
              }
            }
          } else if (input_fade_active) {
            GroupSignals signals = io.signals[0];
            scale_inputs(node, signals.inlets, 0, node.fade_pos, node.fade_frames, block);
            signals.inlets = node.fade_in_ptrs.data();
            node.instance->process(0, kOneLane, signals);
            if (node.fade_pass) run_shadow(node, io.signals[0], 0, false, kOneLane, block);
          } else {
            node.instance->process(0, kOneLane, io.signals[0]);
          }
        }
        finish_crossfade(*this, node);
        break;
      }
      case Op::Kind::Out:
        add_audio_out(op, audio_out, first_out, block);
        first_out = false;
        break;
    }
  }
  end_of_block();
  sample_time += uint64_t(block);
  ++block_index;
  if (note_block_dirty) prepare_next_note_block();
  pending_expression_count = 0;
}

void Responder::retriggerVoiceWithNewNoteID(Voice* v, int32_t noteid, float velocity) {
  if (v == nullptr) return;
  v->note_id = noteid;
  v->velocity = velocity;
  v->gated = true;
  v->mod.fill(0.0f);
  v->mod_set.fill(0);
  impl->init_lane_slot_values(v->lane);
  impl->note_block_dirty = true;
}

void Responder::moveVoice(Voice* v, uint16_t port, uint16_t channel, uint16_t key,
                          float velocity) {
  if (v == nullptr) return;
  v->port = port;
  v->channel = channel;
  v->key = key;
  v->velocity = velocity;
  impl->note_block_dirty = true;
}

void Responder::moveAndRetriggerVoice(Voice* v, uint16_t port, uint16_t channel, uint16_t key,
                                       float velocity) {
  moveVoice(v, port, channel, key, velocity);
  if (v) v->gated = true;
}

void Responder::discardHostVoice(int32_t) {}

int32_t Responder::beginVoiceCreationTransaction(BeginEntry::buffer_t& buf, uint16_t, uint16_t,
                                                  uint16_t, int32_t, float) {
  buf[0].polyphonyGroup = 0;
  return 1;
}

void Responder::endVoiceCreationTransaction(uint16_t, uint16_t, uint16_t, int32_t, float) {}

void Responder::terminateVoice(Voice* v) {
  if (impl == nullptr || v == nullptr) return;
  if (impl->detaching) {
    if (impl->responder.end_callback) impl->responder.end_callback(v);
    return;
  }
  const uint32_t token = v->note_token;
  impl->end_voice_physical(v, true);
  if (token != 0) impl->notes.voice_stolen(token);
}

int32_t Responder::initializeMultipleVoices(int32_t voices, const InitEntry::buffer_t& instructions,
                                            WorkingEntry::buffer_t& working, uint16_t port,
                                            uint16_t channel, uint16_t key, int32_t noteid,
                                            float velocity, float retune) {
  int32_t launched = 0;
  const int32_t limit = std::min(voices, int32_t(instructions.size()));
  for (int32_t i = 0; i < limit; ++i) {
    if (instructions[size_t(i)].instruction == InitEntry::Instruction::SKIP) {
      working[size_t(i)].voice = nullptr;
      continue;
    }
    const Notes::Note* note = impl->notes.find(uint32_t(noteid));
    Voice* v = nullptr;
    if (note != nullptr) {
      v = impl->allocate_voice(*note);
    } else {
      Notes::Note fallback{};
      fallback.port = 0;
      fallback.channel = int16_t(channel);
      fallback.key = int16_t(key);
      fallback.id = noteid;
      fallback.token = uint32_t(noteid);
      fallback.velocity = velocity;
      fallback.retune = retune;
      v = impl->allocate_voice(fallback);
    }
    working[size_t(i)].voice = v;
    if (v != nullptr) ++launched;
  }
  return launched;
}

void Responder::releaseVoice(Voice* v, float velocity) {
  if (impl != nullptr && !impl->suppress_release) impl->voice_release(v, velocity);
}

void Responder::setNoteExpression(Voice* v, int32_t expression, double value) {
  if (impl != nullptr) impl->voice_expression(v, expression, float(value));
}

void Responder::setVoicePolyphonicParameterModulation(Voice*, uint32_t, double) {}
void Responder::setVoiceMonophonicParameterModulation(Voice*, uint32_t, double) {}
void Responder::setPolyphonicAftertouch(Voice*, int8_t) {}
void Responder::setVoiceMIDIMPEChannelPitchBend(Voice*, uint16_t) {}
void Responder::setVoiceMIDIMPEChannelPressure(Voice*, int8_t) {}
void Responder::setVoiceMIDIMPETimbre(Voice*, int8_t) {}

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
