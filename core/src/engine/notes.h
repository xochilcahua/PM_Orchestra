// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace pmo {

class Notes {
 public:
  enum class Mode : uint8_t { Poly, Mono, Legato };
  enum class Priority : uint8_t { Last, Low, High };
  enum class ActionKind : uint8_t {
    StartVoice,
    ReleaseVoice,
    EndVoice,
    MoveVoice,
    RetriggerVoice,
    NoteEnd,
    Expression,
    HoldVoice,
    Controller
  };

  static constexpr size_t kMaxNotes = 2049;
  static constexpr size_t kMaxActions = kMaxNotes * 2 + 8;

  struct CcState {
    std::array<std::array<uint8_t, 128>, 16> table{};
    std::array<std::array<uint8_t, 16>, 16> touched{};
    std::array<int8_t, 128> last_channel{};
    std::array<int8_t, 32> last_14bit_channel{};

    void reset();
    void apply(int channel, int cc, int raw);
    float value(int channel_choice, int cc, bool fourteen_bit) const;
    bool is_touched(int channel, int cc) const;
    void set_touched(int channel, int cc, bool on);
  };

  struct Sound {
    float pitch = 0.0f;
    float velocity = 0.0f;
  };

  struct Action {
    uint32_t token = 0;
    int32_t id = -1;
    int16_t port = 0;
    int16_t channel = 0;
    int16_t key = 0;
    ActionKind kind = ActionKind::NoteEnd;
    uint8_t which = 0;
  };

  struct Note {
    uint64_t order = 0;
    uint32_t token = 0;
    int32_t id = -1;
    int8_t port = 0;
    int8_t channel = 0;
    int16_t key = 0;
    float velocity = 0.0f;
    float retune = 0.0f;
    float tuning = 0.0f;
    float pressure = 0.0f;
    float slide = 0.0f;
    float release_velocity = 0.0f;
    float pitch_bend = 0.0f;
    float bend_semitones = 0.0f;
    float mod_wheel = 0.0f;
    float expression = 1.0f;
    uint8_t key_down : 1 = 1;
    uint8_t pedal_held : 1 = 0;
    uint8_t ending : 1 = 0;
    uint8_t voice : 2 = 0;
    uint8_t reserved : 3 = 0;
  };

  explicit Notes(Mode mode = Mode::Poly, Priority priority = Priority::Last);

  void note_on(int port, int channel, int key, int id, float velocity, float retune = 0.0f,
               float tuning = 0.0f, float pressure = 0.0f, float slide = 0.0f);
  void note_off(int port, int channel, int key, int id, float release_velocity = 0.0f);
  void choke(int port, int channel, int key, int id);
  void expression(int port, int channel, int key, int id, int which, float value);
  void pitch_bend(int port, int channel, int key, int id, float normalized, float semitones);
  void mod_wheel(int port, int channel, int key, int id, float value, bool update_cc = true);
  void expression_pedal(int port, int channel, int key, int id, float value, bool update_cc = true);
  void control_change(int channel, int cc, float value);
  void control_change_raw(int channel, int cc, int raw);
  float cc_value(int channel_choice, int cc, bool fourteen_bit) const;
  const CcState& cc_state() const { return cc_state_; }
  void reset_controllers(int port, int channel, int key, int id);
  void sustain(int port, int channel, bool on);
  void sustain(int channel, bool on) { sustain(0, channel, on); }
  void configure(Mode mode, Priority priority, int max_polyphony = 0);
  void set_mode(Mode mode);
  void set_priority(Priority priority);
  bool voice_ended(uint32_t token, bool restart_mono = true);
  void reconcile_pending_mono();
  bool voice_stolen(uint32_t token);

  void reset();
  void end_all();
  bool has_orphans() const { return orphans_; }
  void copy_sustain_from(const Notes& other) { sustain_ = other.sustain_; }
  void copy_controllers_from(const Notes& other) {
    controllers_ = other.controllers_;
    cc_state_ = other.cc_state_;
  }
  size_t flush_orphans();

  bool next_action(Action& out);
  size_t sounding(Sound* out, size_t capacity) const;
  size_t active_count() const { return count_; }
  std::span<const Note> notes() const { return std::span<const Note>(notes_.data(), count_); }
  const Note* find(uint32_t token) const;

 private:
  static constexpr size_t kLinearScan = 32;
  static constexpr uint8_t kVoiceNone = 0;
  static constexpr uint8_t kVoiceSounding = 1;
  static constexpr uint8_t kVoiceReleasing = 2;
  static constexpr size_t kTableSize = 4096;
  static constexpr uint32_t kTombToken = 0xFFFFFFFEu;

  struct TableEntry {
    uint32_t token = 0;
    uint16_t index = 0;
    uint16_t padding = 0;
  };

  struct ChannelController {
    float pitch_bend = 0.0f;
    float bend_semitones = 0.0f;
    float mod_wheel = 0.0f;
    float expression = 1.0f;
  };

  bool matches(const Note& note, int port, int channel, int key, int id) const;
  void emit(ActionKind kind, const Note& note, uint8_t which = 0);
  void controller(int port, int channel, int key, int id, int which, float value, float semitones,
                  bool update_cc = true);
  void reset_channel_controllers();
  uint32_t next_token();
  size_t find_index(uint32_t token) const;
  void table_maintain_add(uint32_t token, size_t index);
  void table_maintain_remove(uint32_t token, size_t index, uint32_t moved, bool has_moved);
  void table_insert(uint32_t token, size_t index);
  void table_erase(uint32_t token);
  void table_rebuild();
  void remove_at(size_t index);
  void finish_note(size_t index, bool end_voice);
  bool pedal_down(int port, int channel) const;
  size_t best_candidate() const;
  void reconcile_mono(uint32_t old_sounding, bool old_had_voice);
  void release_if_sounding(Note& note);
  void evict_oldest();

  Mode mode_ = Mode::Poly;
  Priority priority_ = Priority::Last;
  size_t count_ = 0;
  uint32_t next_token_ = 1;
  uint64_t next_order_ = 1;
  uint32_t sounding_token_ = 0;
  std::array<std::array<bool, 16>, 16> sustain_{};
  std::array<std::array<ChannelController, 16>, 16> controllers_{};
  CcState cc_state_{};
  size_t action_count_ = 0;
  size_t action_read_ = 0;
  size_t tombstones_ = 0;
  bool orphans_ = false;
  bool table_stale_ = true;
  std::array<Note, kMaxNotes> notes_{};
  std::array<Action, kMaxActions> actions_{};
  std::array<uint16_t, kMaxNotes> scratch_{};
  std::array<uint16_t, kMaxNotes> scratch2_{};
  std::array<uint32_t, kMaxNotes> kept_tokens_{};
  std::array<uint8_t, kMaxNotes> victims_{};
  std::array<TableEntry, kTableSize> table_{};
};

}
