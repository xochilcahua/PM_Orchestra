// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_shell.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace pmo::shell::detail {

void reset_live_audio_state(Shell* s) {
  s->live_note_read.store(0, std::memory_order_relaxed);
  s->live_note_write.store(0, std::memory_order_relaxed);
  s->last_note_frame = 0;
  s->live_clock.store(0, std::memory_order_relaxed);
  for (size_t c = 0; c < 2; ++c) {
    s->meter_peak_bits[c].store(0, std::memory_order_relaxed);
    s->meter_sum_bits[c].store(0, std::memory_order_relaxed);
  }
  s->meter_frames.store(0, std::memory_order_relaxed);
  s->meter.clear();
  s->guard_total.store(0, std::memory_order_relaxed);
  s->guard_seen = 0;
}

std::optional<uint64_t> schedule_live_notes(Shell* s, const std::vector<pmo::Event>& events,
                                           std::string& error) {
  if (!s->active.load(std::memory_order_acquire) || s->engine == nullptr) {
    error = "no active Engine";
    return std::nullopt;
  }
  const uint64_t block = std::max<uint64_t>(s->max_frames, 1);
  const uint64_t alignment = std::lcm(block, uint64_t(64));
  const uint64_t clock = s->live_clock.load(std::memory_order_acquire);
  uint64_t base = clock + 2 * alignment;
  if (s->last_note_frame + 1 > base) base = s->last_note_frame + 1;
  const uint64_t start = ((base + alignment - 1) / alignment) * alignment;
  const uint32_t w = s->live_note_write.load(std::memory_order_relaxed);
  const uint32_t r = s->live_note_read.load(std::memory_order_acquire);
  if (events.size() > size_t(Shell::kLiveNoteCapacity) - size_t(w - r)) {
    error = "live note queue is full";
    return std::nullopt;
  }
  uint32_t at = w;
  uint64_t last = start;
  for (const pmo::Event& event : events) {
    const uint64_t rel = event.frame < 0 ? 0 : uint64_t(event.frame);
    LiveNoteEvent& slot = s->live_note_events[at % Shell::kLiveNoteCapacity];
    slot.frame = start + rel;
    slot.event = event;
    slot.event.frame = 0;
    last = std::max(last, slot.frame);
    ++at;
  }
  s->live_note_write.store(at, std::memory_order_release);
  s->last_note_frame = last;
  return start;
}

namespace {

const LiveNoteEvent* peek_live_note(Shell* s, uint64_t block_start, uint64_t block_end, uint64_t& rel) {
  const uint32_t r = s->live_note_read.load(std::memory_order_relaxed);
  const uint32_t w = s->live_note_write.load(std::memory_order_acquire);
  if (r == w) return nullptr;
  const LiveNoteEvent& slot = s->live_note_events[r % Shell::kLiveNoteCapacity];
  if (slot.frame >= block_end) return nullptr;
  rel = slot.frame <= block_start ? 0 : slot.frame - block_start;
  return &slot;
}

void pop_live_note(Shell* s) {
  const uint32_t r = s->live_note_read.load(std::memory_order_relaxed);
  s->live_note_read.store(r + 1, std::memory_order_release);
}

void atomic_max_float_bits(std::atomic<uint32_t>& target, float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  uint32_t current = target.load(std::memory_order_relaxed);
  while (bits > current && !target.compare_exchange_weak(current, bits, std::memory_order_relaxed)) {
  }
}

void atomic_add_double_bits(std::atomic<uint64_t>& target, double value) {
  uint64_t current = target.load(std::memory_order_relaxed);
  for (;;) {
    double current_value = 0.0;
    std::memcpy(&current_value, &current, sizeof(current));
    const double next_value = current_value + value;
    uint64_t next = 0;
    std::memcpy(&next, &next_value, sizeof(next));
    if (target.compare_exchange_weak(current, next, std::memory_order_relaxed)) return;
  }
}

void update_meters(Shell* s, const float* left, const float* right, int frames, bool live) {
  if (frames <= 0) return;
  const float* channels[2] = {left, right};
  float peaks[2] = {0.0f, 0.0f};
  float rms[2] = {0.0f, 0.0f};
  for (size_t c = 0; c < 2; ++c) {
    float peak = 0.0f;
    double sum = 0.0;
    const float* samples = channels[c];
    for (int i = 0; i < frames; ++i) {
      const float x = samples[i];
      const float magnitude = std::fabs(x);
      if (magnitude > peak) peak = magnitude;
      sum += double(x) * double(x);
    }
    peaks[c] = peak;
    rms[c] = sum > 0.0 ? float(std::sqrt(sum / double(frames))) : 0.0f;
    if (live) {
      atomic_max_float_bits(s->meter_peak_bits[c], peak);
      if (sum > 0.0) atomic_add_double_bits(s->meter_sum_bits[c], sum);
    }
  }
  if (live) s->meter_frames.fetch_add(uint64_t(frames), std::memory_order_relaxed);
  s->meter.publish(peaks[0], peaks[1], rms[0], rms[1]);
}

uint32_t ap_count(const clap_plugin_t*, bool) { return 1; }
bool ap_get(const clap_plugin_t*, uint32_t index, bool is_input, clap_audio_port_info_t* info) {
  if (index != 0) return false;
  std::memset(info, 0, sizeof(*info));
  info->id = is_input ? 0 : 1;
  std::snprintf(info->name, sizeof(info->name), "%s", is_input ? "Audio In" : "Audio Out");
  info->flags = CLAP_AUDIO_PORT_IS_MAIN;
  info->channel_count = 2;
  info->port_type = CLAP_PORT_STEREO;
  info->in_place_pair = CLAP_INVALID_ID;
  return true;
}

pmo::Transport clap_transport(const clap_event_transport_t* transport) {
  pmo::Transport out{};
  if (transport == nullptr) return out;
  out.playing = (transport->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
  out.tempo = (transport->flags & CLAP_TRANSPORT_HAS_TEMPO) != 0 && std::isfinite(transport->tempo) &&
                      transport->tempo > 0.0
                  ? transport->tempo
                  : 120.0;
  out.beat = (transport->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) != 0
                 ? double(transport->song_pos_beats) / double(CLAP_BEATTIME_FACTOR)
                 : 0.0;
  return out;
}

}

const clap_plugin_audio_ports_t kAudioPorts = {ap_count, ap_get};

clap_process_status pl_process(const clap_plugin_t* p, const clap_process_t* pr) {
  Shell* s = self(p);
  if (s == nullptr || pr == nullptr || s->engine == nullptr) return CLAP_PROCESS_ERROR;
  const int frames = int(pr->frames_count);
  const float* in_l = s->silence_l.data();
  const float* in_r = s->silence_r.data();
  if (pr->audio_inputs_count > 0 && pr->audio_inputs != nullptr) {
    const clap_audio_buffer_t& ib = pr->audio_inputs[0];
    if (ib.data32 != nullptr && ib.channel_count > 0 && ib.data32[0] != nullptr) {
      in_l = ib.data32[0];
      in_r = ib.channel_count > 1 && ib.data32[1] != nullptr ? ib.data32[1] : ib.data32[0];
    }
  }
  float* out_l = s->scratch_l.data();
  float* out_r = s->scratch_r.data();
  if (pr->audio_outputs_count > 0 && pr->audio_outputs != nullptr) {
    clap_audio_buffer_t& ob = pr->audio_outputs[0];
    if (ob.data32 != nullptr && ob.channel_count > 0 && ob.data32[0] != nullptr) {
      out_l = ob.data32[0];
      out_r = ob.channel_count > 1 && ob.data32[1] != nullptr ? ob.data32[1] : s->scratch_r.data();
    }
  }
  const pmo::Transport base = clap_transport(pr->transport);
  s->out_events = pr->out_events;
  auto process_range = [&](int offset, int count, pmo::Event* events, size_t n_events) {
    if (count <= 0 && n_events == 0) return;
    const float* in[2] = {in_l + offset, in_r + offset};
    float* out[2] = {out_l + offset, out_r + offset};
    pmo::Transport t = base;
    if (t.playing) t.beat += double(offset) * t.tempo / (60.0 * s->sample_rate);
    s->callback_offset = offset;
    s->callback_frames = count;
    s->engine->process(in, out, count, t,
                       std::span<const pmo::Event>(events, n_events));
    request_main_if_pending(s);
  };
  const uint32_t n_events =
      pr->in_events != nullptr && pr->in_events->size != nullptr ? pr->in_events->size(pr->in_events)
                                                                : 0;
  const bool live = s->live_enabled.load(std::memory_order_relaxed);
  const uint64_t block_start = live ? s->live_clock.load(std::memory_order_relaxed) : 0;
  const uint64_t block_end = block_start + uint64_t(std::max(frames, 0));
  int at = 0;
  constexpr size_t kLiveEventCapacity = 128;
  pmo::Event live_events[kLiveEventCapacity];
  const bool controllers_unsent =
      std::ranges::any_of(s->controller_unsent, [](uint16_t channels) { return channels != 0; });
  const size_t edit_share =
      controllers_unsent ? kLiveEventCapacity - kControllerReserve : kLiveEventCapacity;
  const size_t edits = std::min(s->engine->queued_edits(), edit_share);
  const size_t live_count = drain_on_screen_controllers(s, live_events, kLiveEventCapacity, edits);
  if (live_count > edits) process_range(0, 0, live_events + edits, live_count - edits);
  auto play_laptop_key = [&](uint8_t status, uint8_t first, uint8_t second) {
    clap_event_midi_t midi{};
    midi.data[0] = status;
    midi.data[1] = first;
    midi.data[2] = second;
    pmo::Event mapped[4];
    process_range(0, 0, mapped, map_midi(s, &midi, 0, mapped, 4));
  };
  s->laptop_notes.take([&](pmo::LiveNote note) { play_laptop_key(note.velocity > 0 ? 0x90 : 0x80, note.key, note.velocity); },
                       [&] { play_laptop_key(0xB0, 123, 0); });
  uint32_t event_index = 0;
  for (;;) {
    const clap_event_header_t* host_event = nullptr;
    int host_time = frames;
    while (event_index < n_events && host_event == nullptr) {
      host_event = pr->in_events->get(pr->in_events, event_index);
      if (host_event == nullptr) {
        ++event_index;
        continue;
      }
      const int time = int(host_event->time);
      host_time = frames > 0 ? std::clamp(time, 0, frames - 1) : 0;
    }
    uint64_t live_rel = 0;
    const LiveNoteEvent* live_event =
        live && frames > 0 ? peek_live_note(s, block_start, block_end, live_rel) : nullptr;
    if (host_event == nullptr && live_event == nullptr) break;
    const bool choose_live =
        live_event != nullptr && (host_event == nullptr || int64_t(live_rel) <= int64_t(host_time));
    const int next_time = choose_live ? int(live_rel) : host_time;
    if (next_time > at) {
      process_range(at, next_time - at, nullptr, 0);
      at = next_time;
    }
    if (choose_live) {
      pmo::Event event = live_event->event;
      event.frame = 0;
      pop_live_note(s);
      process_range(at, 0, &event, 1);
    } else {
      pmo::Event mapped[128];
      const size_t count = map_event(s, host_event, mapped, 128);
      if (count > 0) process_range(at, 0, mapped, count);
      ++event_index;
    }
  }
  if (at < frames) process_range(at, frames - at, nullptr, 0);
  update_meters(s, out_l, out_r, frames, live);
  if (live) {
    s->live_clock.store(block_end, std::memory_order_release);
    const uint64_t current_guard = s->engine->voice_guard_events();
    const uint64_t delta =
        current_guard >= s->guard_seen ? current_guard - s->guard_seen : current_guard;
    s->guard_seen = current_guard;
    if (delta > 0) s->guard_total.fetch_add(delta, std::memory_order_relaxed);
  }
  s->out_events = nullptr;
  return CLAP_PROCESS_CONTINUE;
}

}
