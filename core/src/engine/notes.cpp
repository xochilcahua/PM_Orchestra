// SPDX-License-Identifier: GPL-3.0-or-later
#include "notes.h"

#include <algorithm>
#include <cmath>

namespace pmo {

Notes::Notes(Mode mode, Priority priority) : mode_(mode), priority_(priority) {}

bool Notes::matches(const Note& note, int port, int channel, int key, int id) const {
  if (port != -1 && note.port != port) return false;
  if (channel != -1 && note.channel != channel) return false;
  if (key != -1 && note.key != key) return false;
  if (id != -1 && note.id != id) return false;
  return true;
}

void Notes::emit(ActionKind kind, const Note& note, uint8_t which) {
  if (action_count_ >= kMaxActions) return;
  Action& action = actions_[action_count_++];
  action.token = note.token;
  action.id = note.id;
  action.port = note.port;
  action.channel = note.channel;
  action.key = note.key;
  action.kind = kind;
  action.which = which;
}

uint32_t Notes::next_token() {
  for (;;) {
    const uint32_t token = next_token_++;
    if (next_token_ == 0) next_token_ = 1;
    if (token != 0 && token != 0xFFFFFFFFu && token != kTombToken) return token;
  }
}

void Notes::table_insert(uint32_t token, size_t index) {
  size_t slot = (token * 2654435761u) & (kTableSize - 1);
  size_t first_tomb = kTableSize;
  for (;;) {
    TableEntry& entry = table_[slot];
    if (entry.token == 0) {
      if (first_tomb < kTableSize) {
        table_[first_tomb].token = token;
        table_[first_tomb].index = uint16_t(index);
        --tombstones_;
      } else {
        entry.token = token;
        entry.index = uint16_t(index);
      }
      return;
    }
    if (entry.token == token) {
      entry.index = uint16_t(index);
      return;
    }
    if (entry.token == kTombToken && first_tomb == kTableSize) first_tomb = slot;
    slot = (slot + 1) & (kTableSize - 1);
  }
}

void Notes::table_erase(uint32_t token) {
  size_t slot = (token * 2654435761u) & (kTableSize - 1);
  for (;;) {
    TableEntry& entry = table_[slot];
    if (entry.token == 0) return;
    if (entry.token == token) {
      entry.token = kTombToken;
      entry.index = 0;
      ++tombstones_;
      return;
    }
    slot = (slot + 1) & (kTableSize - 1);
  }
}

void Notes::table_rebuild() {
  table_.fill(TableEntry{});
  tombstones_ = 0;
  for (size_t i = 0; i < count_; ++i) table_insert(notes_[i].token, i);
  table_stale_ = false;
}

void Notes::table_maintain_add(uint32_t token, size_t index) {
  if (count_ <= kLinearScan) {
    table_stale_ = true;
    return;
  }
  if (table_stale_)
    table_rebuild();
  else
    table_insert(token, index);
}

void Notes::table_maintain_remove(uint32_t token, size_t index, uint32_t moved, bool has_moved) {
  (void)index;
  if (table_stale_) return;
  table_erase(token);
  if (count_ <= kLinearScan) {
    table_stale_ = true;
    return;
  }
  if (has_moved) table_insert(moved, index);
  if (tombstones_ > kTableSize / 4) table_rebuild();
}

size_t Notes::find_index(uint32_t token) const {
  if (table_stale_ || count_ <= kLinearScan) {
    for (size_t i = 0; i < count_; ++i)
      if (notes_[i].token == token) return i;
    return count_;
  }
  size_t slot = (token * 2654435761u) & (kTableSize - 1);
  for (;;) {
    const TableEntry& entry = table_[slot];
    if (entry.token == 0) return count_;
    if (entry.token == token)
      return entry.index < count_ && notes_[entry.index].token == token ? entry.index : count_;
    slot = (slot + 1) & (kTableSize - 1);
  }
}

const Notes::Note* Notes::find(uint32_t token) const {
  const size_t index = find_index(token);
  return index < count_ ? &notes_[index] : nullptr;
}

void Notes::remove_at(size_t index) {
  if (index >= count_) return;
  const uint32_t removed = notes_[index].token;
  const bool has_moved = index + 1 < count_;
  const uint32_t moved = has_moved ? notes_[count_ - 1].token : 0;
  --count_;
  if (has_moved) notes_[index] = notes_[count_];
  if (!table_stale_) table_maintain_remove(removed, index, moved, has_moved);
  else if (count_ > kLinearScan) table_stale_ = true;
}

void Notes::finish_note(size_t index, bool end_voice) {
  if (index >= count_) return;
  const Note note = notes_[index];
  if (end_voice && note.voice != kVoiceNone) emit(ActionKind::EndVoice, note);
  emit(ActionKind::NoteEnd, note);
  if (sounding_token_ == note.token) sounding_token_ = 0;
  remove_at(index);
}

void Notes::release_if_sounding(Note& note) {
  if (note.voice != kVoiceSounding) return;
  emit(ActionKind::ReleaseVoice, note);
  note.voice = kVoiceReleasing;
}

size_t Notes::best_candidate() const {
  size_t best = count_;
  bool have_down = false;
  for (size_t i = 0; i < count_; ++i)
    if (!notes_[i].ending && notes_[i].key_down) {
      have_down = true;
      break;
    }
  for (size_t i = 0; i < count_; ++i) {
    const Note& n = notes_[i];
    if (n.ending) continue;
    if (have_down ? !n.key_down : !n.pedal_held) continue;
    if (best == count_) {
      best = i;
      continue;
    }
    const Note& b = notes_[best];
    bool better = false;
    if (priority_ == Priority::Last)
      better = n.order > b.order;
    else if (priority_ == Priority::High)
      better = n.key > b.key || (n.key == b.key && n.order > b.order);
    else
      better = n.key < b.key || (n.key == b.key && n.order > b.order);
    if (better) best = i;
  }
  return best;
}

void Notes::reconcile_mono(uint32_t old_sounding, bool old_had_voice) {
  const size_t wanted_index = best_candidate();
  const uint32_t wanted = wanted_index < count_ ? notes_[wanted_index].token : 0;
  if (wanted == sounding_token_) {
    if (wanted != 0) {
      Note& target = notes_[find_index(wanted)];
      if (target.voice == kVoiceNone) {
        emit(ActionKind::StartVoice, target);
        target.voice = kVoiceSounding;
      }
    }
    return;
  }
  if (sounding_token_ != 0) {
    const size_t old_index = find_index(sounding_token_);
    if (old_index < count_ && notes_[old_index].voice == kVoiceSounding) {
      if (wanted != 0) {
        notes_[old_index].voice = kVoiceNone;
        if (notes_[old_index].ending) orphans_ = true;
      } else {
        emit(ActionKind::ReleaseVoice, notes_[old_index]);
        notes_[old_index].voice = kVoiceReleasing;
      }
    }
  }
  if (wanted == 0) {
    sounding_token_ = 0;
    return;
  }
  const size_t target_index = find_index(wanted);
  if (target_index >= count_) {
    sounding_token_ = 0;
    return;
  }
  Note& target = notes_[target_index];
  if (target.voice == kVoiceNone) {
    if (old_had_voice && old_sounding != 0)
      emit(mode_ == Mode::Legato ? ActionKind::MoveVoice : ActionKind::RetriggerVoice, target);
    else
      emit(ActionKind::StartVoice, target);
    target.voice = kVoiceSounding;
  }
  sounding_token_ = wanted;
}

void Notes::evict_oldest() {
  if (count_ == 0) return;
  size_t victim = count_;
  bool have_released = false;
  for (size_t i = 0; i < count_; ++i)
    if (!notes_[i].key_down) {
      have_released = true;
      break;
    }
  for (size_t i = 0; i < count_; ++i) {
    const Note& n = notes_[i];
    if (have_released ? n.key_down : false) continue;
    if (victim == count_ || n.order < notes_[victim].order) victim = i;
  }
  if (victim < count_) finish_note(victim, true);
}

void Notes::note_on(int port, int channel, int key, int id, float velocity, float retune,
                    float tuning, float pressure, float slide) {
  if (count_ >= kMaxNotes) evict_oldest();
  if (count_ >= kMaxNotes) return;
  const bool mono = mode_ != Mode::Poly;
  const uint32_t old_sounding = sounding_token_;
  bool old_had_voice = false;
  if (mono && old_sounding != 0) {
    const size_t old_index = find_index(old_sounding);
    old_had_voice = old_index < count_ && notes_[old_index].voice == kVoiceSounding;
  }
  Note& note = notes_[count_++];
  note = Note{};
  note.order = next_order_++;
  note.token = next_token();
  note.port = int8_t(port);
  note.channel = int8_t(channel);
  note.key = int16_t(key);
  note.id = id;
  note.velocity = velocity;
  note.retune = retune;
  note.tuning = tuning;
  note.pressure = std::clamp(pressure, 0.0f, 1.0f);
  note.slide = std::clamp(slide, 0.0f, 1.0f);
  if (port >= 0 && port < 16 && channel >= 0 && channel < 16) {
    const ChannelController& cc = controllers_[size_t(port)][size_t(channel)];
    note.pitch_bend = cc.pitch_bend;
    note.bend_semitones = cc.bend_semitones;
    note.mod_wheel = cc.mod_wheel;
    note.expression = cc.expression;
  }
  note.key_down = 1;
  table_maintain_add(note.token, count_ - 1);
  if (!mono) {
    note.voice = kVoiceSounding;
    emit(ActionKind::StartVoice, note);
    return;
  }
  note.voice = kVoiceNone;
  reconcile_mono(old_sounding, old_had_voice);
}

void Notes::note_off(int port, int channel, int key, int id, float release_velocity) {
  const bool mono = mode_ != Mode::Poly;
  const uint32_t old_sounding = sounding_token_;
  bool old_had_voice = false;
  if (mono && old_sounding != 0) {
    const size_t old_index = find_index(old_sounding);
    old_had_voice = old_index < count_ && notes_[old_index].voice == kVoiceSounding;
  }
  bool matched = false;
  for (size_t i = 0; i < count_; ++i) {
    Note& n = notes_[i];
    if (!n.key_down || !matches(n, port, channel, key, id)) continue;
    matched = true;
    n.key_down = 0;
    n.release_velocity = release_velocity;
    if (pedal_down(n.port, n.channel)) {
      n.pedal_held = 1;
      n.ending = 0;
      if (!mono && n.voice != kVoiceNone) emit(ActionKind::HoldVoice, n);
    } else {
      n.pedal_held = 0;
      n.ending = 1;
      if (!mono) release_if_sounding(n);
      if (n.voice == kVoiceNone) orphans_ = true;
    }
  }
  if (mono && matched) reconcile_mono(old_sounding, old_had_voice);
}

void Notes::choke(int port, int channel, int key, int id) {
  if (mode_ == Mode::Poly) {
    for (size_t i = 0; i < count_; ++i)
      if (matches(notes_[i], port, channel, key, id) && notes_[i].voice != kVoiceNone)
        emit(ActionKind::EndVoice, notes_[i]);
    size_t i = 0;
    while (i < count_) {
      if (!matches(notes_[i], port, channel, key, id)) {
        ++i;
        continue;
      }
      finish_note(i, false);
    }
    return;
  }
  const uint32_t old_sounding = sounding_token_;
  const size_t old_index = find_index(old_sounding);
  const bool old_had_voice = old_index < count_ && notes_[old_index].voice == kVoiceSounding;
  Note old_note{};
  if (old_index < count_) old_note = notes_[old_index];
  const bool old_matched = old_index < count_ && matches(old_note, port, channel, key, id);
  size_t i = 0;
  while (i < count_) {
    if (!matches(notes_[i], port, channel, key, id)) {
      ++i;
      continue;
    }
    const Note n = notes_[i];
    if (n.token == old_sounding && old_matched) {
      remove_at(i);
      continue;
    }
    if (n.voice != kVoiceNone) emit(ActionKind::EndVoice, n);
    emit(ActionKind::NoteEnd, n);
    remove_at(i);
  }
  if (!old_matched) return;
  sounding_token_ = 0;
  const size_t wanted_index = best_candidate();
  const uint32_t wanted = wanted_index < count_ ? notes_[wanted_index].token : 0;
  if (old_had_voice) {
    if (wanted != 0) {
      Note& target = notes_[wanted_index];
      target.voice = kVoiceSounding;
      emit(mode_ == Mode::Legato ? ActionKind::MoveVoice : ActionKind::RetriggerVoice, target);
      sounding_token_ = wanted;
      emit(ActionKind::NoteEnd, old_note);
    } else {
      emit(ActionKind::EndVoice, old_note);
      emit(ActionKind::NoteEnd, old_note);
    }
    return;
  }
  emit(ActionKind::NoteEnd, old_note);
  if (wanted != 0) {
    Note& target = notes_[wanted_index];
    if (target.voice == kVoiceNone) {
      emit(ActionKind::StartVoice, target);
      target.voice = kVoiceSounding;
    }
    sounding_token_ = wanted;
  }
}

void Notes::expression(int port, int channel, int key, int id, int which, float value) {
  for (size_t i = 0; i < count_; ++i) {
    Note& n = notes_[i];
    if (!matches(n, port, channel, key, id)) continue;
    if (which == 1) n.tuning = value;
    else if (which == 2) n.pressure = std::clamp(value, 0.0f, 1.0f);
    else if (which == 3) n.slide = std::clamp(value, 0.0f, 1.0f);
    if (n.voice != kVoiceNone) emit(ActionKind::Expression, n, uint8_t(which));
  }
}

void Notes::controller(int port, int channel, int key, int id, int which, float value,
                       float semitones) {
  if (!std::isfinite(value)) return;
  if (which == 0) {
    value = std::clamp(value, -1.0f, 1.0f);
    if (!std::isfinite(semitones)) semitones = 0.0f;
  } else {
    value = std::clamp(value, 0.0f, 1.0f);
    semitones = 0.0f;
  }
  if (key == -1 && id == -1 && port >= 0 && port < 16 && channel >= 0 && channel < 16 &&
      which >= 0 && which <= 2) {
    ChannelController& cc = controllers_[size_t(port)][size_t(channel)];
    if (which == 0) {
      cc.pitch_bend = value;
      cc.bend_semitones = semitones;
    } else if (which == 1) {
      cc.mod_wheel = value;
    } else {
      cc.expression = value;
    }
  }
  for (size_t i = 0; i < count_; ++i) {
    Note& n = notes_[i];
    if (!matches(n, port, channel, key, id)) continue;
    if (which == 0) {
      n.pitch_bend = value;
      n.bend_semitones = semitones;
    } else if (which == 1) {
      n.mod_wheel = value;
    } else if (which == 2) {
      n.expression = value;
    }
    if (n.voice != kVoiceNone) emit(ActionKind::Controller, n, uint8_t(which));
  }
}

void Notes::pitch_bend(int port, int channel, int key, int id, float normalized, float semitones) {
  controller(port, channel, key, id, 0, normalized, semitones);
}

void Notes::mod_wheel(int port, int channel, int key, int id, float value) {
  controller(port, channel, key, id, 1, value, 0.0f);
}

void Notes::expression_pedal(int port, int channel, int key, int id, float value) {
  controller(port, channel, key, id, 2, value, 0.0f);
}

void Notes::reset_controllers(int port, int channel, int key, int id) {
  pitch_bend(port, channel, key, id, 0.0f, 0.0f);
  mod_wheel(port, channel, key, id, 0.0f);
  expression_pedal(port, channel, key, id, 1.0f);
}

void Notes::reset_channel_controllers() {
  for (auto& row : controllers_)
    for (ChannelController& cc : row) cc = ChannelController{};
}

bool Notes::pedal_down(int port, int channel) const {
  if (port < 0 || port >= 16 || channel < 0 || channel >= 16) return false;
  return sustain_[size_t(port)][size_t(channel)];
}

void Notes::sustain(int port, int channel, bool on) {
  if (port < 0 || port >= 16 || channel < 0 || channel >= 16) return;
  bool& state = sustain_[size_t(port)][size_t(channel)];
  if (state == on) return;
  state = on;
  if (on) return;
  const bool mono = mode_ != Mode::Poly;
  const uint32_t old_sounding = sounding_token_;
  bool old_had_voice = false;
  if (mono && old_sounding != 0) {
    const size_t old_index = find_index(old_sounding);
    old_had_voice = old_index < count_ && notes_[old_index].voice == kVoiceSounding;
  }
  for (size_t i = 0; i < count_; ++i) {
    Note& n = notes_[i];
    if (n.port != port || n.channel != channel || !n.pedal_held) continue;
    if (n.key_down) {
      n.pedal_held = 0;
    } else {
      n.pedal_held = 0;
      n.ending = 1;
      n.release_velocity = 0.0f;
      if (!mono) release_if_sounding(n);
      if (n.voice == kVoiceNone) orphans_ = true;
    }
  }
  if (mono) reconcile_mono(old_sounding, old_had_voice);
}

void Notes::configure(Mode mode, Priority priority, int max_polyphony) {
  if (mode_ == mode && priority_ == priority) return;
  const Mode old_mode = mode_;
  mode_ = mode;
  priority_ = priority;
  if (mode == Mode::Poly) {
    if (old_mode == Mode::Poly) return;
    size_t candidates = 0;
    for (size_t i = 0; i < count_; ++i) {
      const Note& n = notes_[i];
      if (n.ending || (!n.key_down && !n.pedal_held)) continue;
      scratch_[candidates++] = uint16_t(i);
    }
    std::sort(scratch_.begin(), scratch_.begin() + std::ptrdiff_t(candidates),
              [&](uint16_t a, uint16_t b) { return notes_[a].order < notes_[b].order; });
    size_t kept = 0;
    if (max_polyphony > 0) {
      victims_.fill(0);
      for (size_t k = 0; k < candidates; ++k) {
        const uint16_t idx = scratch_[k];
        if (kept >= size_t(max_polyphony)) {
          size_t victim_pos = 0;
          for (size_t p = 0; p < kept; ++p)
            if (!notes_[scratch2_[p]].key_down) {
              victim_pos = p;
              break;
            }
          victims_[scratch2_[victim_pos]] = 1;
          for (size_t p = victim_pos; p + 1 < kept; ++p) scratch2_[p] = scratch2_[p + 1];
          --kept;
        }
        scratch2_[kept++] = idx;
      }
      for (size_t p = 0; p < kept; ++p) kept_tokens_[p] = notes_[scratch2_[p]].token;
      for (size_t i = 0; i < count_; ++i)
        if (victims_[i]) emit(ActionKind::NoteEnd, notes_[i]);
      size_t out = 0;
      for (size_t i = 0; i < count_; ++i)
        if (!victims_[i]) notes_[out++] = notes_[i];
      count_ = out;
      if (count_ > kLinearScan)
        table_rebuild();
      else
        table_stale_ = true;
      for (size_t p = 0; p < kept; ++p) {
        const size_t idx = find_index(kept_tokens_[p]);
        if (idx >= count_) continue;
        Note& n = notes_[idx];
        n.voice = kVoiceNone;
        emit(ActionKind::StartVoice, n);
        n.voice = kVoiceSounding;
        if (!n.key_down) emit(ActionKind::HoldVoice, n);
      }
    } else {
      for (size_t k = 0; k < candidates; ++k) {
        Note& n = notes_[scratch_[k]];
        n.voice = kVoiceNone;
        emit(ActionKind::StartVoice, n);
        n.voice = kVoiceSounding;
        if (!n.key_down) emit(ActionKind::HoldVoice, n);
      }
    }
    sounding_token_ = 0;
    return;
  }
  if (old_mode == Mode::Poly) {
    const size_t wanted_index = best_candidate();
    const uint32_t wanted = wanted_index < count_ ? notes_[wanted_index].token : 0;
    for (size_t i = 0; i < count_; ++i) {
      Note& n = notes_[i];
      if (n.ending || n.voice != kVoiceSounding) continue;
      if (wanted != 0 && n.token == wanted) continue;
      emit(ActionKind::EndVoice, n);
      n.voice = kVoiceNone;
    }
    if (wanted_index < count_) {
      Note& target = notes_[wanted_index];
      if (target.voice == kVoiceNone) {
        emit(ActionKind::StartVoice, target);
        target.voice = kVoiceSounding;
      }
      sounding_token_ = wanted;
    } else {
      sounding_token_ = 0;
    }
    return;
  }
  const uint32_t old_sounding = sounding_token_;
  bool old_had_voice = false;
  if (old_sounding != 0) {
    const size_t old_index = find_index(old_sounding);
    old_had_voice = old_index < count_ && notes_[old_index].voice == kVoiceSounding;
  }
  const size_t wanted_index = best_candidate();
  const uint32_t wanted = wanted_index < count_ ? notes_[wanted_index].token : 0;
  if (wanted == sounding_token_) return;
  if (sounding_token_ != 0) {
    const size_t old_index = find_index(sounding_token_);
    if (old_index < count_ && notes_[old_index].voice == kVoiceSounding)
      notes_[old_index].voice = kVoiceNone;
  }
  if (wanted_index < count_) {
    Note& target = notes_[wanted_index];
    if (target.voice == kVoiceNone) {
      if (old_had_voice)
        emit(mode == Mode::Legato ? ActionKind::MoveVoice : ActionKind::RetriggerVoice, target);
      else
        emit(ActionKind::StartVoice, target);
      target.voice = kVoiceSounding;
    }
    sounding_token_ = wanted;
  } else {
    sounding_token_ = 0;
  }
}

void Notes::reset() {
  count_ = 0;
  tombstones_ = 0;
  table_stale_ = true;
  next_token_ = 1;
  next_order_ = 1;
  sounding_token_ = 0;
  for (auto& row : sustain_) row.fill(false);
  reset_channel_controllers();
  action_count_ = 0;
  action_read_ = 0;
  orphans_ = false;
}

void Notes::end_all() {
  for (size_t i = 0; i < count_; ++i) emit(ActionKind::NoteEnd, notes_[i]);
  count_ = 0;
  tombstones_ = 0;
  table_stale_ = true;
  sounding_token_ = 0;
  orphans_ = false;
}

size_t Notes::flush_orphans() {
  orphans_ = false;
  size_t ended = 0;
  size_t i = 0;
  while (i < count_) {
    const Note& note = notes_[i];
    if (!note.ending || note.voice != kVoiceNone) {
      ++i;
      continue;
    }
    const Note copy = note;
    emit(ActionKind::NoteEnd, copy);
    if (sounding_token_ == copy.token) sounding_token_ = 0;
    remove_at(i);
    ++ended;
  }
  return ended;
}

void Notes::set_mode(Mode mode) { configure(mode, priority_); }

void Notes::set_priority(Priority priority) { configure(mode_, priority); }

bool Notes::voice_ended(uint32_t token) {
  const size_t index = find_index(token);
  if (index >= count_) return false;
  if (sounding_token_ == token) {
    finish_note(index, false);
    if (mode_ != Mode::Poly) {
      const uint32_t old = sounding_token_;
      (void)old;
      reconcile_mono(0, false);
    }
    return true;
  }
  finish_note(index, false);
  return true;
}

bool Notes::voice_stolen(uint32_t token) {
  const size_t index = find_index(token);
  if (index >= count_) return false;
  finish_note(index, false);
  return true;
}

bool Notes::next_action(Action& out) {
  if (action_read_ >= action_count_) {
    action_read_ = 0;
    action_count_ = 0;
    return false;
  }
  out = actions_[action_read_++];
  if (action_read_ == action_count_) {
    action_read_ = 0;
    action_count_ = 0;
  }
  return true;
}

size_t Notes::sounding(Sound* out, size_t capacity) const {
  if (out == nullptr || capacity == 0) return 0;
  size_t n = 0;
  if (mode_ == Mode::Poly) {
    for (size_t i = 0; i < count_ && n < capacity; ++i) {
      const Note& note = notes_[i];
      if (note.ending || (!note.key_down && !note.pedal_held)) continue;
      out[n++] = {float(note.key) + note.retune + note.tuning + note.bend_semitones, note.velocity};
    }
  } else if (sounding_token_ != 0) {
    const Note* note = find(sounding_token_);
    if (note != nullptr && !note->ending && (note->key_down || note->pedal_held))
      out[n++] = {float(note->key) + note->retune + note->tuning + note->bend_semitones,
                  note->velocity};
  }
  std::sort(out, out + n, [](const Sound& a, const Sound& b) {
    if (a.pitch != b.pitch) return a.pitch < b.pitch;
    return a.velocity < b.velocity;
  });
  return n;
}

}
