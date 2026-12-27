// SPDX-License-Identifier: GPL-3.0-or-later
#include "schedule_lanes.h"

#include <pmo/param_map.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace pmo {

namespace {

using detail::clamp_slot;
using detail::extra_index;
using detail::extra_used;

bool address_matches(const Voice& v, int port, int channel, int key, int note_id) {
  if (port != -1 && port != v.port) return false;
  if (channel != -1 && channel != v.channel) return false;
  if (key != -1 && key != v.key) return false;
  if (note_id != -1 && note_id != v.note_id) return false;
  return true;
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
      p->set_all(p->value_at_slot(slot_now), frame, at_block_start);
      continue;
    }
    for (int lane = 0; lane < polyphony; ++lane) {
      const int owner = lane_owner[size_t(lane)];
      if (owner < 0) continue;
      const Voice& v = voices[size_t(owner)];
      const float amount = v.mod_set[size_t(slot)] ? v.mod[size_t(slot)]
                                                   : slot_global_mod[size_t(slot)];
      const float slot_now = clamp_slot(slot_value[size_t(slot)] + amount);
      p->set_lane(lane, p->value_at_slot(slot_now), frame, at_block_start);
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
      p->set_lane(lane, p->value_at_slot(slot_now), frame, at_block_start);
    }
  }
}

void CompiledSchedule::Impl::init_lane_slot_values(int lane) {
  if (lane < 0 || lane >= polyphony) return;
  for (int slot = 0; slot < kControlSlots; ++slot) {
    if (slots[size_t(slot)].empty()) continue;
    const float slot_now = clamp_slot(slot_value[size_t(slot)] + slot_global_mod[size_t(slot)]);
    for (ParamSource* p : slots[size_t(slot)])
      if (p->per_voice() && !p->info().structural) p->jump_lane(lane, p->value_at_slot(slot_now));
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
  } else if (event.kind == Event::ControlChange) {
    control_change(event.channel, event.index, event.value, event.frame);
  }
}

ParamSource* CompiledSchedule::Impl::find_param(uint32_t module, int index) {
  const auto at = std::lower_bound(nodes.begin(), nodes.end(), module,
                                   [](const std::shared_ptr<Node>& node, uint32_t id) { return node->id < id; });
  if (at == nodes.end() || (*at)->id != module || index < 0 || size_t(index) >= (*at)->params.size())
    return nullptr;
  return &(*at)->params[size_t(index)];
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
    if (node.is_cc_in && size_t(lane) < node.cc_lanes.size()) {
      node.cc_lanes[size_t(lane)] = CcInLane{};
      continue;
    }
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

void CompiledSchedule::Impl::end_voice_natural(Voice* v, bool correction, bool restart_mono) {
  if (v == nullptr || !v->in_use) return;
  const uint32_t token = v->note_token;
  end_voice_physical(v, correction);
  if (token != 0) {
    notes.voice_ended(token, restart_mono);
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

}
