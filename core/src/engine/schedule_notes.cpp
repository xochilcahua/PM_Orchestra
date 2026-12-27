// SPDX-License-Identifier: GPL-3.0-or-later
#include "schedule_lanes.h"

#include <pmo/math.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace pmo {

namespace {

using detail::extra_index;
using detail::extra_used;
using detail::kExtraExpression;
using detail::kExtraModWheel;
using detail::kExtraPitchBend;

int note_ramp_frames(double internal_rate) {
  return std::max(1, int(std::llround(0.005 * internal_rate)));
}

bool expression_matches(const PendingExpression& p, int port, int channel, int key, int note_id) {
  if (p.port != -1 && p.port != port) return false;
  if (p.channel != -1 && p.channel != channel) return false;
  if (p.key != -1 && p.key != key) return false;
  if (p.note_id != -1 && p.note_id != note_id) return false;
  return true;
}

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
                                        float value, float semitones, int frame, bool update_cc) {
  const int f = std::clamp(frame, 0, block - 1);
  current_event_frame = f;
  if (update_cc && !cc_in_nodes.empty() && key == -1 && noteid == -1 && port == 0 &&
      channel >= 0 && channel < 16 && (which == 1 || which == 2) && std::isfinite(value)) {
    const float clamped = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    const float scaled = clamped * 127.0f;
    const float fl = math::floor(scaled);
    const int raw = std::clamp(int((scaled - fl) >= 0.5f ? fl + 1.0f : fl), 0, 127);
    const int cc = which == 1 ? 1 : 11;
    if (!cc_snapshot_valid) {
      cc_playback_state = notes.cc_state();
      cc_snapshot_valid = true;
    }
    if (pending_cc_count < pending_cc.size())
      pending_cc[pending_cc_count++] = {f, uint8_t(channel), uint8_t(cc), uint8_t(raw)};
    else
      pending_cc_overflow = true;
  }
  if (which == 0)
    notes.pitch_bend(port, channel, key, noteid, value, semitones);
  else if (which == 1)
    notes.mod_wheel(port, channel, key, noteid, value, update_cc);
  else if (which == 2)
    notes.expression_pedal(port, channel, key, noteid, value, update_cc);
  drain_notes();
}

void CompiledSchedule::Impl::control_change(int channel, int cc, float value, int frame) {
  if (channel < 0 || channel >= 16 || cc < 0 || cc > 127 || !std::isfinite(value)) return;
  const float clamped = value < 0.0f ? 0.0f : value > 127.0f ? 127.0f : value;
  const float fl = math::floor(clamped);
  const int raw = std::clamp(int((clamped - fl) >= 0.5f ? fl + 1.0f : fl), 0, 127);
  if (!cc_in_nodes.empty()) {
    const int f = std::clamp(frame, 0, block - 1);
    if (!cc_snapshot_valid) {
      cc_playback_state = notes.cc_state();
      cc_snapshot_valid = true;
    }
    if (pending_cc_count < pending_cc.size())
      pending_cc[pending_cc_count++] = {f, uint8_t(channel), uint8_t(cc), uint8_t(raw)};
    else
      pending_cc_overflow = true;
  }
  notes.control_change_raw(channel, cc, raw);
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

}
