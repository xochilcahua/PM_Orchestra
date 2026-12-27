// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "click_fade.h"

#include <pmo/engine.h>

#include "notes.h"
#include "param_source.h"

#include <sst/voicemanager/voicemanager.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

namespace pmo {

using Signal = std::vector<f4>;

inline constexpr LaneBits kOneLane = 1;
inline constexpr double kStructuralFadeSeconds = 0.005;

class StructuralMailbox;

struct MailboxStats {
  std::atomic<long> live{0};
  std::atomic<long> full{0};
};

class StructuralMailbox {
 public:
  StructuralMailbox(size_t capacity, std::atomic<bool>* notify, std::shared_ptr<MailboxStats> stats);
  ~StructuralMailbox();
  void post(uint32_t module, int param, int value);
  std::vector<StructuralRequest> take();

 private:
  struct Slot {
    std::atomic<uint8_t> state{0};
    std::atomic<uint64_t> key{0};
    std::atomic<int> param{0};
    std::atomic<int> value{0};
    std::atomic<uint64_t> seq{0};
  };
  std::unique_ptr<Slot[]> slots_;
  size_t capacity_ = 0;
  std::atomic<uint64_t> seq_{0};
  std::atomic<bool>* notify_ = nullptr;
  std::shared_ptr<MailboxStats> stats_owner_;
  MailboxStats* stats_ = nullptr;
};

struct NoteRamp {
  float from = 0.0f;
  float target = 0.0f;
  uint64_t start = 0;
  int length = 0;
  bool moving(uint64_t sample) const { return length > 0 && sample < start + uint64_t(length); }
  float at(uint64_t sample) const {
    if (length <= 0 || sample >= start + uint64_t(length)) return target;
    if (sample < start) return from;
    const double t = double(sample - start + 1) / double(length);
    return float(double(from) + (double(target) - double(from)) * t);
  }
  void jump(float value) {
    from = target = value;
    start = 0;
    length = 0;
  }
  void set(float value, uint64_t sample, int ramp_frames) {
    if (!moving(sample) && target == value) return;
    from = sample == 0 ? target : at(sample - 1);
    target = value;
    start = sample;
    length = ramp_frames;
  }
};

struct CcInLane {
  NoteRamp ramp;
  int last_cc = -1;
  int last_channel = -1;
  int last_res = -1;
  bool initialized = false;
};

struct PendingCc {
  int frame = 0;
  uint8_t channel = 0;
  uint8_t cc = 0;
  uint8_t raw = 0;
};

struct Node {
  uint32_t id = 0;
  const ModuleInfo* info = nullptr;
  std::shared_ptr<ModuleInstance> instance;
  std::shared_ptr<const void> data;
  std::shared_ptr<const Json> data_json;
  bool runs_per_voice = false;
  bool follows_notes = false;
  bool signal_per_voice = false;
  bool is_note_in = false;
  bool is_voice_mix = false;
  bool is_cc_in = false;
  int note_bend_to_pitch = -1;
  float note_bend_choice = 1.0f;
  int groups = 1;
  std::shared_ptr<TapSlot> tap;
  std::vector<CcInLane> cc_lanes;
  std::vector<Signal> outlets;
  std::vector<ParamSource> params;
  std::vector<std::array<Rng, kLanes>> rngs;
  bool bypass = false;
  std::vector<int> bypass_src;
  bool fade_pass = false;
  bool crossfade = false;
  bool fade_capable = false;
  bool input_fade = false;
  Node* fade_old = nullptr;
  int fade_pos = 0;
  int fade_frames = 0;
  std::vector<Signal> fade_out;
  std::vector<f4*> fade_ptrs;
  std::vector<GroupSignals> fade_signals;
  std::vector<Signal> fade_in;
  std::vector<const f4*> fade_in_ptrs;
  std::shared_ptr<ModuleInstance> shadow;
  std::vector<Signal> shadow_out;
  std::vector<f4*> shadow_ptrs;
  std::vector<const f4*> shadow_in_ptrs;
  Signal shadow_zero;
  std::vector<std::array<Rng, kLanes>> shadow_rngs;
};

struct NodeIo {
  std::vector<const f4*> inlet_ptrs;
  std::vector<const f4*> param_ptrs;
  std::vector<f4*> outlet_ptrs;
  std::unique_ptr<bool[]> connected;
  std::vector<LaneBits> steady;
  std::vector<f4> before_swap;
  bool swapped = true;
  std::vector<GroupSignals> signals;
};

struct CableSignal {
  const f4* from = nullptr;
  float amount = 1.0f;
  bool per_voice = false;
};

struct SourceSignal {
  const f4* from = nullptr;
  bool per_voice = false;
  float amount = 1.0f;
};

struct BoundaryInput {
  const f4* from = nullptr;
  bool per_voice = false;
  float amount = 1.0f;
};

struct BoundaryPlan {
  bool voice_mix = false;
  std::array<BoundaryInput, 3> in{};
  int n_in = 0;
  f4* out[2] = {nullptr, nullptr};
  int node_index = -1;
  int max_tail_param = -1;
};

struct MonoQueue {
  std::vector<float> val;
  std::vector<uint32_t> pos;
  uint32_t cap = 0;
  uint32_t head = 0;
  uint32_t count = 0;
  void init(uint32_t size) {
    cap = size + 1;
    val.assign(cap, 0.0f);
    pos.assign(cap, 0);
    head = count = 0;
  }
  void clear() { head = count = 0; }
  bool empty() const { return count == 0; }
  uint32_t back_index() const { return (head + count - 1) % cap; }
  void push_max(float v, uint32_t block) {
    while (count > 0) {
      const uint32_t i = back_index();
      if (val[i] <= v)
        --count;
      else
        break;
    }
    const uint32_t at = (head + count) % cap;
    val[at] = v;
    pos[at] = block;
    ++count;
  }
  void push_min(float v, uint32_t block) {
    while (count > 0) {
      const uint32_t i = back_index();
      if (val[i] >= v)
        --count;
      else
        break;
    }
    const uint32_t at = (head + count) % cap;
    val[at] = v;
    pos[at] = block;
    ++count;
  }
  void expire(uint32_t block, uint32_t window) {
    while (count > 0 && uint64_t(pos[head]) + uint64_t(window) <= uint64_t(block)) {
      head = (head + 1) % cap;
      --count;
    }
  }
  float front() const { return val[head]; }
  uint32_t front_pos() const { return pos[head]; }
};

struct BoundaryState {
  int polyphony = 0;
  int window_blocks = 0;
  int block = 0;
  uint32_t window = 0;
  float threshold = 3.16227766e-5f;
  uint32_t peak_blocks = 1;
  std::array<ClickFade, 2> fades{};
  std::vector<MonoQueue> minq, maxq;
  std::vector<uint32_t> seen, silence_from;
  std::vector<uint64_t> quiet_run;
  std::vector<uint8_t> bad;
  std::vector<float> block_min, block_max;
  std::vector<std::array<LastSamples, 2>> lasts;
  std::vector<std::array<RecentPeak, 2>> peaks;
  void prepare(int p, int block_frames, int blocks_in_window, float sample_rate);
  void reset_lane(int lane);
  void restart_silence_check(int lane);
  bool silence_check_full(int lane) const { return seen[size_t(lane)] - silence_from[size_t(lane)] >= window; }
  void fade_out_lane(int lane);
};

struct Op {
  enum class Kind : uint8_t {
    Feedback,
    Broadcast,
    Params,
    Sum,
    Modulate,
    Boundary,
    NoteIn,
    CcIn,
    Bypass,
    Run,
    Tap,
    Out
  } kind;
  Node* node = nullptr;
  NodeIo* io = nullptr;
  int node_index = -1;
  int param = 0;
  int boundary = -1;
  const f4* from = nullptr;
  f4* to = nullptr;
  bool per_voice = false;
  bool feedback_per_voice = false;
  int feedback_frames = 0;
  std::vector<CableSignal> cables = {};
};

struct PendingExpression {
  int port = 0;
  int channel = 0;
  int key = 0;
  int note_id = -1;
  int frame = 0;
  int index = 0;
  float value = 0.0f;
};

struct Voice {
  bool in_use = false;
  int lane = -1;
  int port = 0;
  int channel = 0;
  int key = 0;
  int note_id = -1;
  uint32_t note_token = 0;
  uint64_t serial = 0;
  float velocity = 0.0f;
  float release_velocity = 0.0f;
  float retune = 0.0f;
  bool gated = false;
  uint64_t gate_off_frame = 0;
  float tuning = 0.0f;
  float pressure = 0.0f;
  float slide = 0.0f;
  float pitch_bend = 0.0f;
  float bend_semitones = 0.0f;
  float mod_wheel = 0.0f;
  float expression = 1.0f;
  NoteRamp pressure_ramp;
  NoteRamp slide_ramp;
  NoteRamp pitch_bend_ramp;
  NoteRamp mod_wheel_ramp;
  NoteRamp expression_ramp;
  uint32_t note_start_block = 0;
  int note_start_frame = 0;
  bool gliding = false;
  float glide_from = 0.0f;
  uint64_t glide_start = 0;
  uint64_t glide_len = 0;
  std::array<float, kControlSlots> mod{};
  std::array<uint8_t, kControlSlots> mod_set{};
};

struct VoiceConfig {
  using voice_t = Voice;
  static constexpr size_t maxVoiceCount = 128;
};

struct Responder {
  using InitEntry = sst::voicemanager::VoiceInitInstructionsEntry<VoiceConfig>;
  using BeginEntry = sst::voicemanager::VoiceBeginBufferEntry<VoiceConfig>;
  using WorkingEntry = sst::voicemanager::VoiceInitBufferEntry<VoiceConfig>;
  explicit Responder(CompiledSchedule::Impl* s) : impl(s) {}
  CompiledSchedule::Impl* impl;
  std::function<void(Voice*)> end_callback;
  void setVoiceEndCallback(std::function<void(Voice*)> f) { end_callback = std::move(f); }
  void retriggerVoiceWithNewNoteID(Voice* v, int32_t noteid, float velocity);
  void moveVoice(Voice* v, uint16_t port, uint16_t channel, uint16_t key, float velocity);
  void moveAndRetriggerVoice(Voice* v, uint16_t port, uint16_t channel, uint16_t key, float velocity);
  void discardHostVoice(int32_t voice_id);
  int32_t beginVoiceCreationTransaction(BeginEntry::buffer_t& buf, uint16_t port, uint16_t channel,
                                        uint16_t key, int32_t noteid, float velocity);
  void endVoiceCreationTransaction(uint16_t port, uint16_t channel, uint16_t key, int32_t noteid,
                                   float velocity);
  void terminateVoice(Voice* v);
  int32_t initializeMultipleVoices(int32_t voices, const InitEntry::buffer_t& instructions,
                                   WorkingEntry::buffer_t& working, uint16_t port, uint16_t channel,
                                   uint16_t key, int32_t noteid, float velocity, float retune);
  void releaseVoice(Voice* v, float velocity);
  void setNoteExpression(Voice* v, int32_t expression, double value);
  void setVoicePolyphonicParameterModulation(Voice* v, uint32_t parameter, double value);
  void setVoiceMonophonicParameterModulation(Voice* v, uint32_t parameter, double value);
  void setPolyphonicAftertouch(Voice* v, int8_t value);
  void setVoiceMIDIMPEChannelPitchBend(Voice* v, uint16_t value);
  void setVoiceMIDIMPEChannelPressure(Voice* v, int8_t value);
  void setVoiceMIDIMPETimbre(Voice* v, int8_t value);
};

struct MonoResponder {
  void setMIDIPitchBend(int16_t, int16_t) {}
  void setMIDI1CC(int16_t, int16_t, int8_t) {}
  void setMIDIChannelPressure(int16_t, int16_t) {}
};

using VoiceManager =
    sst::voicemanager::VoiceManager<VoiceConfig, Responder, MonoResponder>;

struct CompiledSchedule::Impl {
  int block = 0;
  double host_rate = 0.0;
  double internal_rate = 0.0;
  int octaves = 0;
  bool safety_limiter = true;
  bool mono = false;
  bool legato = false;
  double glide_time = 0.0;
  NotePriority note_priority = NotePriority::Last;
  int polyphony = 8;
  int groups = 1;
  uint64_t seed = 0;
  std::array<uint64_t, 2> output_signature{};

  std::vector<std::shared_ptr<Node>> nodes;
  std::deque<NodeIo> ios;
  std::deque<Signal> signals;
  std::array<Signal, 2> audio_in;
  std::array<Signal, 2> audio_out;
  bool reads_audio_in = false;
  std::vector<Op> ops;
  std::vector<BoundaryPlan> boundary_plans;
  std::vector<BoundaryState> boundaries;
  std::array<std::vector<ParamSource*>, kControlSlots> slots;
  std::array<float, kControlSlots> slot_value{};
  std::array<float, kControlSlots> slot_global_mod{};
  Transport transport;
  uint64_t scrub_events = 0;
  uint64_t guard_events = 0;
  std::string text;

  Responder responder{this};
  MonoResponder mono_responder;
  std::unique_ptr<VoiceManager> vm;
  std::shared_ptr<StructuralMailbox> mailbox_holder;
  SlotCounts snapshot_counts{};
  StructuralMailbox* mailbox = nullptr;
  int structural_count = 0;
  int fade_frames = 0;
  std::array<Voice, 128> voices;
  std::array<int, 128> lane_owner;
  Notes notes;
  bool detaching = false;
  bool suppress_release = false;
  bool guard_reconcile = false;
  uint64_t sample_time = 0;
  uint64_t next_voice_serial = 1;
  uint32_t block_index = 0;
  int current_event_frame = 0;
  std::vector<float> note_out;
  std::vector<float> note_out_extra;
  std::vector<float> note_out_bend;
  uint8_t note_out_extra_used = 0;
  bool note_out_has_bend = false;
  std::array<PendingExpression, 1024> pending_expressions{};
  size_t pending_expression_count = 0;
  std::vector<Node*> cc_in_nodes;
  std::vector<std::shared_ptr<TapSlot>> taps;
  Notes::CcState cc_playback_state{};
  bool cc_snapshot_valid = false;
  std::array<PendingCc, 256> pending_cc{};
  size_t pending_cc_count = 0;
  bool pending_cc_overflow = false;
  std::array<f4, kMaxFrames> zeros{};
  bool note_block_dirty = false;
  bool note_out_dirty = true;
  int note_end_frame = 0;
  int max_silent_query_lane = 0;
  void* note_end_ctx = nullptr;
  NoteEndFn note_end_fn = nullptr;

  Impl();
  ~Impl();
  ParamSource* find_param(uint32_t module, int index);
  void render_block();
  void apply_event(const Event& event);
  void note_on(int port, int channel, int key, int noteid, float velocity, float retune,
               int frame);
  void note_off(int port, int channel, int key, int noteid, float release_velocity, int frame);
  void note_expression(int port, int channel, int key, int noteid, int expression, float value,
                       int frame);
  void controller(int port, int channel, int key, int noteid, int which, float value,
                  float semitones, int frame, bool update_cc = true);
  void control_change(int channel, int cc, float value, int frame);
  void note_choke(int port, int channel, int key, int noteid, int frame);
  void set_slot_value(int slot, float value, int frame, bool at_block_start);
  void set_param_mod(int slot, float amount, int port, int channel, int key, int noteid, int frame,
                     bool at_block_start);
  void update_slot(int slot, int frame, bool at_block_start);
  void sustain(int port, int channel, bool on, int frame);
  float key_pitch_at(const Voice& v, uint64_t sample) const;
  float pitch_at(const Voice& v, uint64_t sample) const;
  uint64_t glide_end(const Voice& v) const;
  void set_glide(Voice& v, float from, uint64_t sample);
  void write_pitch(const Voice& v, int lane, int from, uint64_t block_start);
  void drain_notes();
  void execute_action(const Notes::Action& action);
  Voice* voice_for_token(uint32_t token);
  Voice* gated_voice();
  void start_voice_action(uint32_t token);
  void start_poly_voice(Notes::Note note);
  void start_mono_voice(Notes::Note note);
  void apply_note_to_voice(Voice* v, const Notes::Note& note);
  void notify_note_end(const Notes::Action& note);
  Voice* allocate_voice(const Notes::Note& note);
  void voice_release(Voice* v, float velocity);
  void voice_expression(Voice* v, int expression, float value);
  void voice_controller(Voice* v, int which, const Notes::Note& note);
  void refresh_note_out_extras();
  void end_voice_physical(Voice* v, bool correction);
  void end_voice_natural(Voice* v, bool correction, bool restart_mono = true);
  void detach_vm();
  void reset_lane_state(int lane);
  void clear_node_outputs_lane(int lane);
  void clear_feedback_lane(int lane);
  void reset_modules_lane(int lane);
  void reset_boundaries_lane(int lane);
  void fill_note_lane_new_voice(const Voice& v);
  void init_lane_slot_values(int lane);
  void prepare_next_note_block();
  void render_boundary(int bi);
  void end_of_block();
  void guard_lane(int lane);
  void add_correction_for_lane(int lane);
  void post_structural(uint32_t module, int param, const ParamInfo& info, float value);
  bool take_graph_from(Impl& next, bool reset_values);
  bool in_poly() const { return !(mono || polyphony == 1); }
  void apply_voice_settings(bool next_mono, bool next_legato, NotePriority next_priority,
                            double next_glide_time);
  void end_all_voices();
  void reset_state();
  bool has_active_fades() const;
  std::vector<uint8_t> active_lanes() const;
};

}
