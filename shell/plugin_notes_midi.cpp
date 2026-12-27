// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_shell.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace pmo::shell::detail {

void note_end_callback(void* context, const pmo::NoteEnd& note) {
  Shell* s = static_cast<Shell*>(context);
  if (s->out_events == nullptr || s->out_events->try_push == nullptr) return;
  long time = long(s->callback_offset) + long(note.frame);
  if (s->callback_frames > 0)
    time = std::clamp(time, 0L, long(s->callback_offset + s->callback_frames - 1));
  else
    time = std::max(time, 0L);
  clap_event_note_t event{};
  event.header.size = sizeof(event);
  event.header.time = uint32_t(time);
  event.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  event.header.type = CLAP_EVENT_NOTE_END;
  event.header.flags = 0;
  event.note_id = note.note_id;
  event.port_index = int16_t(note.port);
  event.channel = int16_t(note.channel);
  event.key = int16_t(note.key);
  event.velocity = 0.0;
  s->out_events->try_push(s->out_events, &event.header);
}

namespace {

void set_event_address(pmo::Event& e, int port, int channel, int key, int note_id) {
  e.port = port;
  e.channel = channel;
  e.key = key;
  e.note_id = note_id;
}

constexpr uint16_t kAllChannels = 0xFFFFu;

}

void reset_midi_state(Shell* s) {
  s->midi_state.reset(s->mpe_enabled);
  s->midi_pressure.fill(0.0f);
  s->midi_brightness.fill(0.0f);
  s->controllers.reset();
  s->mod_wheel.fill(pmo::controller_rest(pmo::Controller::ModWheel));
  s->expression.fill(pmo::controller_rest(pmo::Controller::Expression));
  for (pmo::Controller c : kControllers)
    s->controller_last[size_t(c)] = pmo::controller_rest(c);
  s->controller_unsent.fill(0);
  s->controller_unsent_reset.fill(0);
  s->on_screen_bend = 0;
}

namespace {

uint16_t controller_targets(const pmo::MidiMpeState& st, uint16_t sources) {
  if (!st.mpe_enabled() || (sources & 1u) == 0) return sources;
  const uint32_t zone = (2u << std::clamp(st.member_channels(), 0, 15)) - 1u;
  return uint16_t(sources | zone);
}

uint16_t zone_members(const pmo::MidiMpeState& st) {
  return st.mpe_enabled() ? uint16_t(controller_targets(st, 1u) & ~1u) : uint16_t(0);
}

template <class Fn>
void for_each_channel(uint16_t channels, Fn&& fn) {
  for (int c = 0; c < 16; ++c)
    if ((channels & (1u << c)) != 0) fn(c);
}

size_t append_controller(pmo::Event* out, size_t count, size_t cap, int frame,
                         pmo::Event::Kind kind, int channel, float value,
                         float bend_semitones = 0.0f, bool from_reset = false) {
  if (count >= cap) return count;
  pmo::Event& e = out[count++];
  e = pmo::Event{};
  e.kind = kind;
  e.frame = frame;
  set_event_address(e, 0, channel, -1, -1);
  e.value = value;
  e.bend_semitones = bend_semitones;
  e.from_reset = from_reset;
  return count;
}

size_t append_cc(pmo::Event* out, size_t count, size_t cap, int frame, int channel, int cc,
                 float value) {
  if (count >= cap) return count;
  pmo::Event& e = out[count++];
  e = pmo::Event{};
  e.kind = pmo::Event::ControlChange;
  e.frame = frame;
  set_event_address(e, 0, channel, -1, -1);
  e.index = cc;
  e.value = value;
  return count;
}

size_t append_controller_state(const Shell* s, pmo::Controller controller, pmo::Event* out,
                               size_t count, size_t cap, int frame, int channel,
                               bool from_reset = false) {
  const size_t ch = size_t(channel);
  if (controller == pmo::Controller::ModWheel)
    return append_controller(out, count, cap, frame, pmo::Event::ModWheel, channel,
                             s->mod_wheel[ch], 0.0f, from_reset);
  if (controller == pmo::Controller::Expression)
    return append_controller(out, count, cap, frame, pmo::Event::Expression, channel,
                             s->expression[ch], 0.0f, from_reset);
  return append_controller(out, count, cap, frame, pmo::Event::PitchBend, channel,
                           float(s->midi_state.total_bend_normalized(channel)),
                           float(s->midi_state.tuning(channel)), from_reset);
}

uint16_t move_controller(Shell* s, pmo::Controller controller, uint16_t sources, float value) {
  const uint16_t targets = controller_targets(s->midi_state, sources);
  if (controller == pmo::Controller::PitchBend) {
    s->on_screen_bend = uint16_t(s->on_screen_bend & ~targets);
    for_each_channel(sources, [&](int c) { s->midi_state.set_bend_normalized(c, double(value)); });
  } else {
    auto& values = controller == pmo::Controller::ModWheel ? s->mod_wheel : s->expression;
    for_each_channel(targets, [&](int c) { values[size_t(c)] = value; });
  }
  s->controller_last[size_t(controller)] = value;
  return targets;
}

void carry_on_screen_bend(Shell* s, uint16_t old_members) {
  const uint16_t members = zone_members(s->midi_state);
  const uint16_t moved = uint16_t((old_members ^ members) & s->on_screen_bend);
  const double manager = s->midi_state.bend_normalized(0);
  for_each_channel(moved, [&](int c) {
    const bool joined = (members & (1u << c)) != 0;
    s->midi_state.set_bend_normalized(c, joined ? 0.0 : manager);
  });
  if ((s->on_screen_bend & 1u) == 0) s->on_screen_bend = uint16_t(s->on_screen_bend & ~moved);
}

size_t send_controller(Shell* s, pmo::Controller controller, uint16_t channels, pmo::Event* out,
                       size_t count, size_t cap, int frame, bool from_reset = false) {
  const size_t i = size_t(controller);
  if (count + size_t(std::popcount(channels)) > cap) {
    s->controller_unsent[i] = uint16_t(s->controller_unsent[i] | channels);
    if (from_reset)
      s->controller_unsent_reset[i] = uint16_t(s->controller_unsent_reset[i] | channels);
    else
      s->controller_unsent_reset[i] = uint16_t(s->controller_unsent_reset[i] & ~channels);
    return count;
  }
  for_each_channel(channels, [&](int c) {
    count = append_controller_state(s, controller, out, count, cap, frame, c, from_reset);
  });
  s->controller_unsent[i] = uint16_t(s->controller_unsent[i] & ~channels);
  s->controller_unsent_reset[i] = uint16_t(s->controller_unsent_reset[i] & ~channels);
  s->controllers.publish(controller, s->controller_last[i]);
  return count;
}

}

size_t map_midi(Shell* s, const clap_event_midi_t* midi, int frame, pmo::Event* out, size_t cap) {
  const uint8_t status = midi->data[0];
  if (status < 0x80) return 0;
  const uint8_t type = status & 0xF0;
  const int channel = int(status & 0x0F);
  const uint16_t source = uint16_t(1u << channel);
  size_t count = 0;
  auto add = [&](pmo::Event::Kind kind, int ch, int key, int note_id, float value) -> pmo::Event* {
    if (count >= cap) return nullptr;
    pmo::Event& e = out[count++];
    e = pmo::Event{};
    e.kind = kind;
    e.frame = frame;
    set_event_address(e, 0, ch, key, note_id);
    e.value = value;
    return &e;
  };
  if (type == 0x90 || type == 0x80) {
    const int key = midi->data[1] & 0x7F;
    const int raw_vel = midi->data[2] & 0x7F;
    if (type == 0x90 && raw_vel > 0) {
      const float velocity = float(double(raw_vel) / 127.0);
      pmo::Event* on = add(pmo::Event::NoteOn, channel, key, -1, velocity);
      if (on != nullptr) on->velocity = velocity;
      if (s->midi_pressure[size_t(channel)] != 0.0f) {
        pmo::Event* e = add(pmo::Event::NoteExpression, channel, key, -1,
                            s->midi_pressure[size_t(channel)]);
        if (e != nullptr) e->index = 2;
      }
      if (s->midi_brightness[size_t(channel)] != 0.0f) {
        pmo::Event* e = add(pmo::Event::NoteExpression, channel, key, -1,
                            s->midi_brightness[size_t(channel)]);
        if (e != nullptr) e->index = 3;
      }
    } else {
      const float release = float(double(raw_vel) / 127.0);
      pmo::Event* off = add(pmo::Event::NoteOff, channel, key, -1, release);
      if (off != nullptr) off->release_velocity = release;
    }
    return count;
  }
  if (type == 0xB0) {
    const int cc = midi->data[1] & 0x7F;
    const int val = midi->data[2] & 0x7F;
    const uint16_t cc_targets = controller_targets(s->midi_state, source);
    if (cc == 1 || cc == 11) {
      const pmo::Controller controller =
          cc == 1 ? pmo::Controller::ModWheel : pmo::Controller::Expression;
      const uint16_t targets =
          move_controller(s, controller, source, float(double(val) / 127.0));
      count = send_controller(s, controller, targets, out, count, cap, frame);
      return count;
    }
    if (cc == 121) {
      for_each_channel(cc_targets, [&](int c) { s->midi_state.reset_controllers(c); });
      for (pmo::Controller controller : kControllers) {
        const uint16_t targets =
            move_controller(s, controller, source, pmo::controller_rest(controller));
        count = send_controller(s, controller, targets, out, count, cap, frame, true);
      }
      for_each_channel(cc_targets, [&](int c) {
        count = append_cc(out, count, cap, frame, c, 121, 0.0f);
      });
      return count;
    }
    if (cc == 64) {
      pmo::Event* e = add(pmo::Event::Sustain, channel, -1, -1, val >= 64 ? 1.0f : 0.0f);
      if (e != nullptr) e->channel = channel;
      for_each_channel(cc_targets, [&](int c) {
        count = append_cc(out, count, cap, frame, c, cc, float(val));
      });
      return count;
    }
    if (cc == 74) {
      s->midi_brightness[size_t(channel)] = float(double(val) / 127.0);
      pmo::Event* e = add(pmo::Event::NoteExpression, channel, -1, -1,
                          s->midi_brightness[size_t(channel)]);
      if (e != nullptr) e->index = 3;
      for_each_channel(cc_targets, [&](int c) {
        count = append_cc(out, count, cap, frame, c, cc, float(val));
      });
      return count;
    }
    if (cc == 101 || cc == 100 || cc == 99 || cc == 98 || cc == 6 || cc == 38) {
      const uint16_t old_members = zone_members(s->midi_state);
      if (s->midi_state.handle_control_change(channel, cc, val)) {
        carry_on_screen_bend(s, old_members);
        count = send_controller(s, pmo::Controller::PitchBend, kAllChannels, out, count, cap, frame);
      }
      for_each_channel(cc_targets, [&](int c) {
        count = append_cc(out, count, cap, frame, c, cc, float(val));
      });
      return count;
    }
    if (cc == 123) {
      pmo::Event* e = add(pmo::Event::NoteOff, channel, -1, -1, 0.0f);
      if (e != nullptr) e->release_velocity = 0.0f;
      return count;
    }
    if (cc < 120) {
      for_each_channel(cc_targets, [&](int c) {
        count = append_cc(out, count, cap, frame, c, cc, float(val));
      });
    }
    return count;
  }
  if (type == 0xD0) {
    const int val = midi->data[1] & 0x7F;
    s->midi_pressure[size_t(channel)] = float(double(val) / 127.0);
    pmo::Event* e =
        add(pmo::Event::NoteExpression, channel, -1, -1, s->midi_pressure[size_t(channel)]);
    if (e != nullptr) e->index = 2;
    return count;
  }
  if (type == 0xA0) {
    const int key = midi->data[1] & 0x7F;
    const int val = midi->data[2] & 0x7F;
    s->midi_pressure[size_t(channel)] = float(double(val) / 127.0);
    pmo::Event* e = add(pmo::Event::NoteExpression, channel, key, -1,
                        s->midi_pressure[size_t(channel)]);
    if (e != nullptr) e->index = 2;
    return count;
  }
  if (type == 0xE0) {
    const int lsb = midi->data[1] & 0x7F;
    const int msb = midi->data[2] & 0x7F;
    const int raw = lsb | (msb << 7);
    const uint16_t targets = move_controller(s, pmo::Controller::PitchBend, source,
                                             float(double(raw - 8192) / 8192.0));
    return send_controller(s, pmo::Controller::PitchBend, targets, out, count, cap, frame);
  }
  return 0;
}

size_t drain_on_screen_controllers(Shell* s, pmo::Event* out, size_t cap, size_t count) {
  const uint16_t sources = uint16_t(~zone_members(s->midi_state));
  for (pmo::Controller controller : kControllers) {
    const size_t i = size_t(controller);
    uint16_t channels = s->controller_unsent[i];
    uint16_t reset_channels = uint16_t(s->controller_unsent_reset[i] & channels);
    float value = 0.0f;
    if (s->controllers.take(controller, value)) {
      const uint16_t moved = move_controller(s, controller, sources, value);
      channels = uint16_t(channels | moved);
      reset_channels = uint16_t(reset_channels & ~moved);
      if (controller == pmo::Controller::PitchBend) s->on_screen_bend = kAllChannels;
    }
    const uint16_t live_channels = uint16_t(channels & ~reset_channels);
    if (reset_channels != 0)
      count = send_controller(s, controller, reset_channels, out, count, cap, 0, true);
    if (live_channels != 0)
      count = send_controller(s, controller, live_channels, out, count, cap, 0, false);
  }
  return count;
}

size_t map_event(Shell* s, const clap_event_header_t* h, pmo::Event* out, size_t cap) {
  if (h == nullptr || cap == 0 || h->space_id != CLAP_CORE_EVENT_SPACE_ID) return 0;
  const uint32_t type = h->type;
  if (type == CLAP_EVENT_NOTE_ON || type == CLAP_EVENT_NOTE_OFF || type == CLAP_EVENT_NOTE_CHOKE) {
    if (h->size < sizeof(clap_event_note_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_note_t*>(h);
    if (type == CLAP_EVENT_NOTE_ON) {
      if (e->port_index != 0 || e->channel < 0 || e->channel > 15 || e->key < 0 || e->key > 127 ||
          e->note_id < -1 || !std::isfinite(e->velocity))
        return 0;
    } else {
      if (e->port_index < -1 || e->port_index > 0 || e->channel < -1 || e->channel > 15 ||
          e->key < -1 || e->key > 127 || e->note_id < -1 || !std::isfinite(e->velocity))
        return 0;
    }
    pmo::Event& ev = out[0];
    ev = pmo::Event{};
    ev.frame = 0;
    ev.port = e->port_index;
    ev.channel = e->channel;
    ev.key = e->key;
    ev.note_id = e->note_id;
    const double velocity = std::clamp(e->velocity, 0.0, 1.0);
    if (type == CLAP_EVENT_NOTE_ON) {
      ev.kind = pmo::Event::NoteOn;
      ev.velocity = float(velocity);
      ev.retune = 0.0f;
    } else if (type == CLAP_EVENT_NOTE_OFF) {
      ev.kind = pmo::Event::NoteOff;
      ev.release_velocity = float(velocity);
    } else {
      ev.kind = pmo::Event::NoteChoke;
    }
    return 1;
  }
  if (type == CLAP_EVENT_NOTE_EXPRESSION) {
    if (h->size < sizeof(clap_event_note_expression_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_note_expression_t*>(h);
    int index = 0;
    if (e->expression_id == CLAP_NOTE_EXPRESSION_TUNING) index = 1;
    else if (e->expression_id == CLAP_NOTE_EXPRESSION_PRESSURE) index = 2;
    else if (e->expression_id == CLAP_NOTE_EXPRESSION_BRIGHTNESS) index = 3;
    else return 0;
    if (e->port_index < -1 || e->port_index > 0 || e->channel < -1 || e->channel > 15 ||
        e->key < -1 || e->key > 127 || e->note_id < -1 || !std::isfinite(e->value))
      return 0;
    double value = e->value;
    if (index == 1) value = std::clamp(value, -120.0, 120.0);
    else value = std::clamp(value, 0.0, 1.0);
    pmo::Event& ev = out[0];
    ev = pmo::Event{};
    ev.kind = pmo::Event::NoteExpression;
    ev.index = index;
    ev.value = float(value);
    set_event_address(ev, e->port_index, e->channel, e->key, e->note_id);
    return 1;
  }
  if (type == CLAP_EVENT_PARAM_VALUE) {
    if (h->size < sizeof(clap_event_param_value_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_param_value_t*>(h);
    uint32_t slot = 0;
    if (!slot_index(e->param_id, slot) || !std::isfinite(e->value)) return 0;
    const double value = std::clamp(e->value, 0.0, 1.0);
    pmo::SlotState::write_host(s->slots[slot], float(value));
    pmo::Event& ev = out[0];
    ev = pmo::Event{};
    ev.kind = pmo::Event::Slot;
    ev.index = int(slot);
    ev.value = float(value);
    return 1;
  }
  if (type == CLAP_EVENT_PARAM_MOD) {
    if (h->size < sizeof(clap_event_param_mod_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_param_mod_t*>(h);
    uint32_t slot = 0;
    if (!slot_index(e->param_id, slot) || !std::isfinite(e->amount)) return 0;
    if (e->port_index < -1 || e->port_index > 0 || e->channel < -1 || e->channel > 15 ||
        e->key < -1 || e->key > 127 || e->note_id < -1)
      return 0;
    pmo::Event& ev = out[0];
    ev = pmo::Event{};
    ev.kind = pmo::Event::ParamMod;
    ev.index = int(slot);
    ev.value = float(std::clamp(e->amount, -1000.0, 1000.0));
    set_event_address(ev, e->port_index, e->channel, e->key, e->note_id);
    return 1;
  }
  if (type == CLAP_EVENT_MIDI) {
    if (h->size < sizeof(clap_event_midi_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_midi_t*>(h);
    if (e->port_index != 0) return 0;
    return map_midi(s, e, 0, out, cap);
  }
  return 0;
}

}
