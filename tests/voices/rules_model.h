// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace rules_model {

enum class Mode { Poly, Mono, Legato };
enum class Priority { Last, Low, High };

using NoteKey = std::tuple<int, int, int, int>;

struct Ramp {
  float from = 0.0f;
  float target = 0.0f;
  long start = 0;
  int length = 0;
  bool moving(long sample) const { return length > 0 && sample < start + long(length); }
  float at(long sample) const {
    if (length <= 0 || sample >= start + long(length)) return target;
    if (sample < start) return from;
    const double t = double(sample - start + 1) / double(length);
    return float(double(from) + (double(target) - double(from)) * t);
  }
  void jump(float value) {
    from = target = value;
    start = 0;
    length = 0;
  }
  void set(float value, long sample, int ramp_frames) {
    if (!moving(sample) && target == value) return;
    from = sample == 0 ? target : at(sample - 1);
    target = value;
    start = sample;
    length = ramp_frames;
  }
};

struct Note {
  int port = 0;
  int channel = 0;
  int key = 0;
  int id = -1;
  float velocity = 0.0f;
  float retune = 0.0f;
  float tuning = 0.0f;
  float pressure = 0.0f;
  float slide = 0.0f;
  Ramp pressure_ramp;
  Ramp slide_ramp;
  long start_block = 0;
  int start_frame = 0;
  long order = 0;
  bool key_down = true;
  bool pedal_held = false;
  bool ending = false;
  bool ended = false;
  int release_blocks = 0;
  bool holds_voice = false;
  uint64_t voice_serial = 0;
};

struct Sound {
  float pitch = 0.0f;
  float velocity = 0.0f;
  bool operator==(const Sound&) const = default;
  bool operator<(const Sound& o) const {
    if (pitch != o.pitch) return pitch < o.pitch;
    return velocity < o.velocity;
  }
};

struct VoiceState {
  float pitch = 0.0f;
  float gate = 0.0f;
  float velocity = 0.0f;
  float pressure = 0.0f;
  float slide = 0.0f;
  bool operator==(const VoiceState&) const = default;
  bool operator<(const VoiceState& o) const {
    if (pitch != o.pitch) return pitch < o.pitch;
    if (gate != o.gate) return gate < o.gate;
    if (velocity != o.velocity) return velocity < o.velocity;
    if (pressure != o.pressure) return pressure < o.pressure;
    return slide < o.slide;
  }
};

class Model {
 public:
  Model(Mode mode, Priority priority, int polyphony, int ending_blocks = 1)
      : mode_(mode),
        priority_(priority),
        polyphony_(std::max(1, polyphony)),
        ending_blocks_(std::max(1, ending_blocks)) {
    if (polyphony_ == 1 && mode_ == Mode::Poly) mode_ = Mode::Mono;
  }

  void note_on(int port, int channel, int key, int id, float velocity, float retune = 0.0f,
               int frame = 0) {
    retriggered_ = false;
    event_frame_ = frame;
    if (mode_ == Mode::Poly && active_count() >= size_t(polyphony_)) steal_one();
    const int old_sound = sounding_;
    const bool old_gated = old_sound >= 0 && !notes_[size_t(old_sound)].ended &&
                           notes_[size_t(old_sound)].holds_voice;
    const uint64_t old_serial = old_gated ? notes_[size_t(old_sound)].voice_serial : 0;
    Note n;
    n.port = port;
    n.channel = channel;
    n.key = key;
    n.id = id;
    n.velocity = velocity;
    n.retune = retune;
    n.start_block = block_start_;
    n.start_frame = frame;
    for (const PendingExpression& pending : pending_) {
      if (pending.frame > frame) continue;
      if (pending.port != -1 && pending.port != port) continue;
      if (pending.channel != -1 && pending.channel != channel) continue;
      if (pending.key != -1 && pending.key != key) continue;
      if (pending.note_id != -1 && pending.note_id != id) continue;
      if (pending.index == 1) n.tuning = pending.value;
      else if (pending.index == 2) n.pressure = std::clamp(pending.value, 0.0f, 1.0f);
      else if (pending.index == 3) n.slide = std::clamp(pending.value, 0.0f, 1.0f);
    }
    n.pressure_ramp.jump(n.pressure);
    n.slide_ramp.jump(n.slide);
    n.order = next_order_++;
    if (mode_ == Mode::Poly) {
      n.holds_voice = true;
      n.voice_serial = next_voice_serial_++;
    }
    notes_.push_back(n);
    if (mode_ != Mode::Poly) sync_mono(old_sound, old_serial, old_gated);
  }

  void note_off(int port, int channel, int key, int id, int frame = 0) {
    retriggered_ = false;
    event_frame_ = frame;
    const int old_sound = sounding_;
    const bool old_gated = old_sound >= 0 && !notes_[size_t(old_sound)].ended &&
                           notes_[size_t(old_sound)].holds_voice;
    const uint64_t old_serial = old_gated ? notes_[size_t(old_sound)].voice_serial : 0;
    for (size_t i = 0; i < notes_.size(); ++i) {
      Note& n = notes_[i];
      if (n.ended || !matches(n, port, channel, key, id) || !n.key_down) continue;
      n.key_down = false;
      if (pedal_down(n.port, n.channel)) {
        n.pedal_held = true;
        n.ending = false;
      } else {
        begin_ending(n);
      }
    }
    if (mode_ != Mode::Poly) sync_mono(old_sound, old_serial, old_gated);
  }

  void choke(int port, int channel, int key, int id, int frame = 0) {
    retriggered_ = false;
    event_frame_ = frame;
    const int old_sound = sounding_;
    const bool old_gated = old_sound >= 0 && !notes_[size_t(old_sound)].ended &&
                           notes_[size_t(old_sound)].holds_voice;
    const uint64_t old_serial = old_gated ? notes_[size_t(old_sound)].voice_serial : 0;
    for (size_t i = 0; i < notes_.size(); ++i)
      if (!notes_[i].ended && matches(notes_[i], port, channel, key, id)) end_note(i);
    if (mode_ != Mode::Poly) sync_mono(old_sound, old_serial, old_gated);
  }

  void expression(int port, int channel, int key, int id, int which, float value, int frame = 0) {
    retriggered_ = false;
    event_frame_ = frame;
    pending_.push_back({port, channel, key, id, frame, which, value});
    const long sample = block_start_ + long(frame);
    for (Note& n : notes_) {
      if (n.ended || !matches(n, port, channel, key, id)) continue;
      if (which == 1) {
        n.tuning = value;
      } else if (which == 2 || which == 3) {
        const float clamped = std::clamp(value, 0.0f, 1.0f);
        Ramp& ramp = which == 2 ? n.pressure_ramp : n.slide_ramp;
        if (which == 2)
          n.pressure = clamped;
        else
          n.slide = clamped;
        if (block_start_ == n.start_block && frame <= n.start_frame)
          ramp.jump(clamped);
        else
          ramp.set(clamped, sample, kRampFrames);
      }
    }
  }

  void sustain(int port, int channel, bool on, int frame = 0) {
    retriggered_ = false;
    event_frame_ = frame;
    if (port < 0 || port >= 16 || channel < 0 || channel >= 16) return;
    bool& state = sustain_[size_t(port)][size_t(channel)];
    if (state == on) return;
    state = on;
    if (on) return;
    const int old_sound = sounding_;
    const bool old_gated = old_sound >= 0 && !notes_[size_t(old_sound)].ended &&
                           notes_[size_t(old_sound)].holds_voice;
    const uint64_t old_serial = old_gated ? notes_[size_t(old_sound)].voice_serial : 0;
    for (size_t i = 0; i < notes_.size(); ++i) {
      Note& n = notes_[i];
      if (n.ended || n.port != port || n.channel != channel || !n.pedal_held) continue;
      if (n.key_down)
        n.pedal_held = false;
      else
        begin_ending(n);
    }
    if (mode_ != Mode::Poly) sync_mono(old_sound, old_serial, old_gated);
  }

  void sustain(int channel, bool on, int frame = 0) { sustain(0, channel, on, frame); }

  bool pedal_down(int port, int channel) const {
    if (port < 0 || port >= 16 || channel < 0 || channel >= 16) return false;
    return sustain_[size_t(port)][size_t(channel)];
  }

  void block_end() {
    retriggered_ = false;
    last_sample_ = block_start_ + kBlockFrames - 1;
    for (size_t i = 0; i < notes_.size(); ++i) {
      Note& n = notes_[i];
      if (n.ended || !n.ending) continue;
      --n.release_blocks;
      if (n.release_blocks <= 0) end_note(i);
    }
    if (sounding_ >= 0 &&
        (size_t(sounding_) >= notes_.size() || notes_[size_t(sounding_)].ended ||
         notes_[size_t(sounding_)].ending || !notes_[size_t(sounding_)].holds_voice))
      sounding_ = -1;
    block_start_ += kBlockFrames;
    pending_.clear();
  }

  void apply_settings(Mode mode, Priority priority) {
    retriggered_ = false;
    event_frame_ = 0;
    if (polyphony_ == 1 && mode == Mode::Poly) mode = Mode::Mono;
    const Mode old_mode = mode_;
    mode_ = mode;
    priority_ = priority;
    if (mode_ == Mode::Poly) {
      if (old_mode == Mode::Poly) return;
      for (size_t i = 0; i < notes_.size(); ++i)
        if (!notes_[i].ended && notes_[i].ending) end_note(i);
      std::vector<size_t> candidates;
      for (size_t i = 0; i < notes_.size(); ++i) {
        const Note& n = notes_[i];
        if (!n.ended && !n.ending && (n.key_down || n.pedal_held)) candidates.push_back(i);
      }
      std::sort(candidates.begin(), candidates.end(),
                [&](size_t a, size_t b) { return notes_[a].order < notes_[b].order; });
      std::vector<size_t> kept;
      for (size_t idx : candidates) {
        if (int(kept.size()) >= polyphony_) {
          size_t victim_pos = 0;
          for (size_t p = 0; p < kept.size(); ++p)
            if (!notes_[kept[p]].key_down) {
              victim_pos = p;
              break;
            }
          end_note(kept[victim_pos]);
          kept.erase(kept.begin() + std::ptrdiff_t(victim_pos));
        }
        kept.push_back(idx);
      }
      for (size_t i = 0; i < notes_.size(); ++i) {
        Note& n = notes_[i];
        if (n.ended || n.ending) continue;
        const bool is_candidate = n.key_down || n.pedal_held;
        if (!is_candidate) {
          n.holds_voice = false;
          n.voice_serial = 0;
        }
      }
      for (size_t idx : kept) {
        Note& n = notes_[idx];
        if (n.ended) continue;
        n.holds_voice = true;
        n.voice_serial = next_voice_serial_++;
        n.start_block = block_start_;
        n.start_frame = event_frame_;
        n.pressure_ramp.jump(n.pressure);
        n.slide_ramp.jump(n.slide);
      }
      sounding_ = -1;
      return;
    }
    if (old_mode == Mode::Poly) {
      const int wanted = best_candidate();
      for (size_t i = 0; i < notes_.size(); ++i) {
        Note& n = notes_[i];
        if (n.ended || n.ending) continue;
        if (int(i) == wanted) {
          n.holds_voice = true;
        } else {
          n.holds_voice = false;
          n.voice_serial = 0;
        }
      }
      sounding_ = wanted;
      return;
    }
    const int old_sound = sounding_;
    const bool old_gated = old_sound >= 0 && !notes_[size_t(old_sound)].ended &&
                           notes_[size_t(old_sound)].holds_voice;
    const uint64_t old_serial = old_gated ? notes_[size_t(old_sound)].voice_serial : 0;
    sync_mono(old_sound, old_serial, old_gated);
  }

  std::vector<Sound> sounding_view() const {
    std::vector<Sound> out;
    for (size_t i = 0; i < notes_.size(); ++i) {
      const Note& n = notes_[i];
      if (n.ended || n.ending) continue;
      if (mode_ == Mode::Poly) {
        if (!n.key_down && !n.pedal_held) continue;
        out.push_back({float(n.key) + n.retune + n.tuning, n.velocity});
      } else if (int(i) == sounding_) {
        out.push_back({float(n.key) + n.retune + n.tuning, n.velocity});
      }
    }
    std::sort(out.begin(), out.end());
    return out;
  }

  std::vector<VoiceState> voice_view() const {
    std::vector<VoiceState> out;
    for (const Note& n : notes_) {
      if (n.ended || !n.holds_voice) continue;
      out.push_back({float(n.key) + n.retune + n.tuning, n.ending ? 0.0f : 1.0f, n.velocity,
                     n.pressure_ramp.at(last_sample_), n.slide_ramp.at(last_sample_)});
    }
    std::sort(out.begin(), out.end());
    return out;
  }

  std::map<NoteKey, int> ended_counts() const { return ended_; }
  bool retriggered() const { return retriggered_; }

  size_t active_count() const {
    size_t count = 0;
    for (const Note& n : notes_)
      if (!n.ended) ++count;
    return count;
  }

  const std::vector<Note>& notes() const { return notes_; }

 private:
  static constexpr long kBlockFrames = 16;
  static constexpr int kRampFrames = 240;

  struct PendingExpression {
    int port = 0;
    int channel = 0;
    int key = 0;
    int note_id = -1;
    int frame = 0;
    int index = 0;
    float value = 0.0f;
  };

  bool matches(const Note& n, int port, int channel, int key, int id) const {
    if (port != -1 && n.port != port) return false;
    if (channel != -1 && n.channel != channel) return false;
    if (key != -1 && n.key != key) return false;
    if (id != -1 && n.id != id) return false;
    return true;
  }

  size_t voices_held() const {
    size_t count = 0;
    for (const Note& n : notes_)
      if (!n.ended && n.holds_voice) ++count;
    return count;
  }

  void steal_releasing_voice() {
    size_t victim = notes_.size();
    for (size_t i = 0; i < notes_.size(); ++i) {
      const Note& n = notes_[i];
      if (n.ended || !n.holds_voice || !n.ending) continue;
      if (victim == notes_.size() || n.voice_serial < notes_[victim].voice_serial) victim = i;
    }
    if (victim == notes_.size()) {
      for (size_t i = 0; i < notes_.size(); ++i) {
        const Note& n = notes_[i];
        if (n.ended || !n.holds_voice) continue;
        if (victim == notes_.size() || n.voice_serial < notes_[victim].voice_serial) victim = i;
      }
    }
    if (victim < notes_.size()) end_note(victim);
  }

  void steal_one() {
    size_t victim = notes_.size();
    for (size_t i = 0; i < notes_.size(); ++i) {
      const Note& n = notes_[i];
      if (n.ended || n.key_down) continue;
      if (victim == notes_.size() || n.order < notes_[victim].order) victim = i;
    }
    if (victim == notes_.size()) {
      for (size_t i = 0; i < notes_.size(); ++i) {
        const Note& n = notes_[i];
        if (n.ended) continue;
        if (victim == notes_.size() || n.order < notes_[victim].order) victim = i;
      }
    }
    if (victim != notes_.size()) end_note(victim);
  }

  void begin_ending(Note& n) {
    n.key_down = false;
    n.pedal_held = false;
    n.ending = true;
    n.release_blocks = n.holds_voice ? ending_blocks_ : 0;
  }

  void lose_voice(Note& n) {
    n.holds_voice = false;
    n.voice_serial = 0;
    if (n.ending) n.release_blocks = 0;
  }

  void end_note(size_t index) {
    Note& n = notes_[index];
    if (n.ended) return;
    n.ended = true;
    n.ending = false;
    n.release_blocks = 0;
    n.holds_voice = false;
    n.voice_serial = 0;
    ++ended_[NoteKey{n.port, n.channel, n.key, n.id}];
  }

  int best_candidate() const {
    std::vector<size_t> down;
    std::vector<size_t> pedal;
    for (size_t i = 0; i < notes_.size(); ++i) {
      const Note& n = notes_[i];
      if (n.ended || n.ending) continue;
      if (n.key_down) down.push_back(i);
      else if (n.pedal_held) pedal.push_back(i);
    }
    const std::vector<size_t>& pool = !down.empty() ? down : pedal;
    if (pool.empty()) return -1;
    int best = int(pool[0]);
    for (size_t idx : pool) {
      if (idx == size_t(best)) continue;
      const Note& a = notes_[idx];
      const Note& b = notes_[size_t(best)];
      bool better = false;
      if (priority_ == Priority::Last)
        better = a.order > b.order;
      else if (priority_ == Priority::High)
        better = a.key > b.key || (a.key == b.key && a.order > b.order);
      else
        better = a.key < b.key || (a.key == b.key && a.order > b.order);
      if (better) best = int(idx);
    }
    return best;
  }

  void sync_mono(int old_sound, uint64_t old_serial, bool old_gated) {
    const int wanted = best_candidate();
    if (wanted == old_sound && old_gated && wanted >= 0) {
      sounding_ = wanted;
      return;
    }
    if (old_gated && old_sound >= 0) {
      Note& old = notes_[size_t(old_sound)];
      if (!old.ended) {
        if (wanted >= 0) {
          lose_voice(old);
          if (old.ending) old.release_blocks = 0;
        } else if (!old.ending) {
          lose_voice(old);
        }
      }
    }
    if (wanted < 0) {
      sounding_ = -1;
      return;
    }
    Note& target = notes_[size_t(wanted)];
    if (target.ended) {
      sounding_ = -1;
      return;
    }
    if (old_gated && old_sound >= 0) {
      target.holds_voice = true;
      target.voice_serial = mode_ == Mode::Legato ? old_serial : next_voice_serial_++;
      target.start_block = block_start_;
      target.start_frame = event_frame_;
      target.pressure_ramp.jump(target.pressure);
      target.slide_ramp.jump(target.slide);
      if (mode_ == Mode::Mono) retriggered_ = true;
    } else if (!target.holds_voice) {
      if (int(voices_held()) >= polyphony_) steal_releasing_voice();
      if (target.ended) {
        sounding_ = -1;
        return;
      }
      target.holds_voice = true;
      target.voice_serial = next_voice_serial_++;
      target.start_block = block_start_;
      target.start_frame = event_frame_;
      target.pressure_ramp.jump(target.pressure);
      target.slide_ramp.jump(target.slide);
      if (mode_ == Mode::Mono && old_sound != -1) retriggered_ = true;
    }
    sounding_ = wanted;
  }

  Mode mode_;
  Priority priority_;
  int polyphony_ = 1;
  int ending_blocks_ = 1;
  std::vector<Note> notes_;
  long next_order_ = 0;
  uint64_t next_voice_serial_ = 1;
  int sounding_ = -1;
  bool retriggered_ = false;
  long block_start_ = 0;
  long last_sample_ = 0;
  int event_frame_ = 0;
  std::vector<PendingExpression> pending_;
  std::map<NoteKey, int> ended_;
  bool sustain_[16][16] = {};
};

}
