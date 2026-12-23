// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/midi_mpe.h>
#include <pmo/render/notes.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace pmo::render {

namespace {

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

double number_in(const std::string& what, const std::string& text, double lo, double hi) {
  size_t used = 0;
  double value = 0.0;
  try {
    value = std::stod(text, &used);
  } catch (const std::exception&) {
    used = 0;
  }
  if (used == 0 || used != text.size() || !std::isfinite(value) || value < lo || value > hi)
    fail(what + " must be a number from " + std::to_string(lo) + " to " + std::to_string(hi) +
         ", not \"" + text + "\"");
  return value;
}

int whole_in(const std::string& what, const std::string& text, long long lo, long long hi) {
  long long value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size() || value < lo || value > hi)
    fail(what + " must be a whole number from " + std::to_string(lo) + " to " + std::to_string(hi) +
         ", not \"" + text + "\"");
  return int(value);
}

std::vector<std::string> split_tokens(const std::string& line) {
  std::istringstream in(line);
  std::vector<std::string> tokens;
  std::string token;
  while (in >> token) tokens.push_back(token);
  return tokens;
}

void parse_optional(const std::vector<std::string>& tokens, size_t from, int& channel, int& note_id,
                    float& retune, size_t line_number) {
  for (size_t i = from; i < tokens.size(); ++i) {
    const std::string& t = tokens[i];
    const size_t eq = t.find('=');
    if (eq == std::string::npos)
      fail("note script line " + std::to_string(line_number) + ": unexpected \"" + t + "\"");
    const std::string key = t.substr(0, eq);
    const std::string value = t.substr(eq + 1);
    if (key == "channel")
      channel = whole_in("channel", value, 0, 15);
    else if (key == "id")
      note_id = whole_in("note id", value, -1, std::numeric_limits<int32_t>::max());
    else if (key == "retune")
      retune = float(number_in("retune", value, -1000.0, 1000.0));
    else
      fail("note script line " + std::to_string(line_number) + ": unknown field \"" + key + "\"");
  }
}

void parse_mod_optional(const std::vector<std::string>& tokens, size_t from, Event& e,
                        size_t line_number) {
  for (size_t i = from; i < tokens.size(); ++i) {
    const std::string& t = tokens[i];
    const size_t eq = t.find('=');
    if (eq == std::string::npos)
      fail("note script line " + std::to_string(line_number) + ": unexpected \"" + t + "\"");
    const std::string key = t.substr(0, eq);
    const std::string value = t.substr(eq + 1);
    if (key == "port")
      e.port = whole_in("port", value, -1, 32767);
    else if (key == "channel")
      e.channel = whole_in("channel", value, -1, 15);
    else if (key == "key")
      e.key = whole_in("key", value, -1, 127);
    else if (key == "id")
      e.note_id = whole_in("note id", value, -1, std::numeric_limits<int32_t>::max());
    else
      fail("note script line " + std::to_string(line_number) + ": unknown field \"" + key + "\"");
  }
}

int controller_targets(const MidiMpeState& st, int channel, int* out) {
  if (st.mpe_enabled() && channel == 0) {
    int n = 0;
    const int members = std::clamp(st.member_channels(), 0, 15);
    for (int c = 0; c <= members; ++c) out[n++] = c;
    return n;
  }
  out[0] = channel;
  return 1;
}

void emit_event(std::vector<Event>& events, int frame, Event::Kind kind, int channel, int key,
                int note_id, float value, float bend_semitones = 0.0f) {
  Event e;
  e.frame = frame;
  e.kind = kind;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = note_id;
  e.value = value;
  e.bend_semitones = bend_semitones;
  events.push_back(e);
}

void emit_bend_channel(std::vector<Event>& events, const MidiMpeState& st, int frame,
                       int channel) {
  emit_event(events, frame, Event::PitchBend, channel, -1, -1,
             float(st.total_bend_normalized(channel)), float(st.tuning(channel)));
}

void emit_bend_targets(std::vector<Event>& events, const MidiMpeState& st, int frame,
                       int source_channel) {
  int targets[16];
  const int n = controller_targets(st, source_channel, targets);
  for (int i = 0; i < n; ++i) emit_bend_channel(events, st, frame, targets[i]);
}

void emit_bend_all(std::vector<Event>& events, const MidiMpeState& st, int frame) {
  for (int c = 0; c < 16; ++c) emit_bend_channel(events, st, frame, c);
}

void emit_value_targets(std::vector<Event>& events, const MidiMpeState& st, int frame,
                        Event::Kind kind, int source_channel, float value) {
  int targets[16];
  const int n = controller_targets(st, source_channel, targets);
  for (int i = 0; i < n; ++i)
    emit_event(events, frame, kind, targets[i], -1, -1, value);
}

void emit_reset_targets(std::vector<Event>& events, MidiMpeState& st, int frame,
                        int source_channel) {
  int targets[16];
  const int n = controller_targets(st, source_channel, targets);
  for (int i = 0; i < n; ++i) st.reset_controllers(targets[i]);
  for (int i = 0; i < n; ++i) emit_bend_channel(events, st, frame, targets[i]);
  for (int i = 0; i < n; ++i)
    emit_event(events, frame, Event::ModWheel, targets[i], -1, -1, 0.0f);
  for (int i = 0; i < n; ++i)
    emit_event(events, frame, Event::Expression, targets[i], -1, -1, 1.0f);
}

}

std::vector<ScriptItem> parse_script(const std::string& text) {
  std::vector<ScriptItem> parsed;
  std::istringstream input(text);
  std::string line;
  size_t line_number = 0;
  while (std::getline(input, line)) {
    ++line_number;
    const size_t hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::vector<std::string> tok = split_tokens(line);
    if (tok.empty()) continue;
    const int sample = whole_in("sample index", tok[0], 0, std::numeric_limits<int>::max());
    if (tok.size() < 2)
      fail("note script line " + std::to_string(line_number) + ": a command is needed after the sample");
    const std::string& command = tok[1];
    ScriptItem item;
    item.frame = sample;
    if (command == "midi" || command == "mpe") {
      if (tok.size() != 5)
        fail("note script line " + std::to_string(line_number) +
             ": midi needs a status, data1 and data2");
      item.midi = true;
      item.mpe = command == "mpe";
      item.status = uint8_t(whole_in("midi status", tok[2], 128, 255));
      item.data1 = uint8_t(whole_in("midi data1", tok[3], 0, 127));
      item.data2 = uint8_t(whole_in("midi data2", tok[4], 0, 127));
      parsed.push_back(item);
      continue;
    }
    Event e;
    e.frame = sample;
    e.channel = 0;
    e.note_id = -1;
    e.retune = 0.0f;
    if (command == "note_on") {
      if (tok.size() < 4)
        fail("note script line " + std::to_string(line_number) + ": note_on needs a key and a velocity");
      e.kind = Event::NoteOn;
      e.key = whole_in("note key", tok[2], 0, 127);
      e.velocity = float(number_in("velocity", tok[3], 0.0, 1.0));
      parse_optional(tok, 4, e.channel, e.note_id, e.retune, line_number);
    } else if (command == "note_off") {
      if (tok.size() < 4)
        fail("note script line " + std::to_string(line_number) +
             ": note_off needs a key and a release velocity");
      e.kind = Event::NoteOff;
      e.key = whole_in("note key", tok[2], 0, 127);
      e.release_velocity = float(number_in("release velocity", tok[3], 0.0, 1.0));
      parse_optional(tok, 4, e.channel, e.note_id, e.retune, line_number);
    } else if (command == "expr") {
      if (tok.size() < 5)
        fail("note script line " + std::to_string(line_number) + ": expr needs a key, a name and a value");
      e.kind = Event::NoteExpression;
      e.key = whole_in("note key", tok[2], 0, 127);
      if (tok[3] == "tuning") {
        e.index = 1;
        e.value = float(number_in("tuning", tok[4], -1000.0, 1000.0));
      } else if (tok[3] == "pressure") {
        e.index = 2;
        e.value = float(number_in("pressure", tok[4], 0.0, 1.0));
      } else if (tok[3] == "brightness") {
        e.index = 3;
        e.value = float(number_in("brightness", tok[4], 0.0, 1.0));
      } else {
        fail("note script line " + std::to_string(line_number) + ": unknown expression \"" + tok[3] + "\"");
      }
      parse_optional(tok, 5, e.channel, e.note_id, e.retune, line_number);
    } else if (command == "slot") {
      if (tok.size() != 4)
        fail("note script line " + std::to_string(line_number) + ": slot needs a slot and a value");
      e.kind = Event::Slot;
      e.index = whole_in("slot", tok[2], 0, 63);
      e.value = float(number_in("slot value", tok[3], 0.0, 1.0));
    } else if (command == "mod") {
      if (tok.size() < 4)
        fail("note script line " + std::to_string(line_number) + ": mod needs a slot and an amount");
      e.kind = Event::ParamMod;
      e.index = whole_in("slot", tok[2], 0, 63);
      e.value = float(number_in("mod amount", tok[3], -1000.0, 1000.0));
      e.port = -1;
      e.channel = -1;
      e.key = -1;
      e.note_id = -1;
      parse_mod_optional(tok, 4, e, line_number);
    } else {
      fail("note script line " + std::to_string(line_number) + ": unknown command \"" + command + "\"");
    }
    item.event = e;
    parsed.push_back(item);
  }
  std::stable_sort(parsed.begin(), parsed.end(),
                   [](const ScriptItem& a, const ScriptItem& b) { return a.frame < b.frame; });
  return parsed;
}

std::vector<Event> parse_notes(const std::string& text) {
  const std::vector<ScriptItem> parsed = parse_script(text);
  std::vector<Event> events;
  MidiMpeState midi_state;
  midi_state.reset(false);
  bool mpe_started = false;
  std::array<float, 16> pressure{};
  std::array<float, 16> brightness{};
  auto emit_expr = [&](int frame, int channel, int key, int index, float value) {
    emit_event(events, frame, Event::NoteExpression, channel, key, -1, value);
    events.back().index = index;
  };
  for (const ScriptItem& item : parsed) {
    if (!item.midi) {
      events.push_back(item.event);
      continue;
    }
    const int frame = item.frame;
    if (item.mpe && !mpe_started) {
      mpe_started = true;
      midi_state.enable_mpe();
      emit_bend_all(events, midi_state, frame);
    }
    const int status = item.status;
    const int data1 = item.data1;
    const int data2 = item.data2;
    const int type = status & 0xF0;
    const int channel = status & 0x0F;
    if (type == 0x90 || type == 0x80) {
      if (type == 0x90 && data2 > 0) {
        emit_event(events, frame, Event::NoteOn, channel, data1, -1,
                   float(double(data2) / 127.0));
        events.back().velocity = float(double(data2) / 127.0);
        if (pressure[size_t(channel)] != 0.0f)
          emit_expr(frame, channel, data1, 2, pressure[size_t(channel)]);
        if (brightness[size_t(channel)] != 0.0f)
          emit_expr(frame, channel, data1, 3, brightness[size_t(channel)]);
      } else {
        emit_event(events, frame, Event::NoteOff, channel, data1, -1,
                   float(double(data2) / 127.0));
        events.back().release_velocity = float(double(data2) / 127.0);
      }
      continue;
    }
    if (type == 0xB0) {
      const int cc = data1;
      const int value = data2;
      if (cc == 1) {
        emit_value_targets(events, midi_state, frame, Event::ModWheel, channel,
                           float(double(value) / 127.0));
        continue;
      }
      if (cc == 11) {
        emit_value_targets(events, midi_state, frame, Event::Expression, channel,
                           float(double(value) / 127.0));
        continue;
      }
      if (cc == 121) {
        emit_reset_targets(events, midi_state, frame, channel);
        continue;
      }
      if (cc == 64) {
        emit_event(events, frame, Event::Sustain, channel, -1, -1,
                   value >= 64 ? 1.0f : 0.0f);
        continue;
      }
      if (cc == 74) {
        brightness[size_t(channel)] = float(double(value) / 127.0);
        emit_expr(frame, channel, -1, 3, brightness[size_t(channel)]);
        continue;
      }
      if (cc == 123) {
        emit_event(events, frame, Event::NoteOff, channel, -1, -1, 0.0f);
        continue;
      }
      if (midi_state.handle_control_change(channel, cc, value))
        emit_bend_all(events, midi_state, frame);
      continue;
    }
    if (type == 0xD0) {
      pressure[size_t(channel)] = float(double(data1) / 127.0);
      emit_expr(frame, channel, -1, 2, pressure[size_t(channel)]);
      continue;
    }
    if (type == 0xA0) {
      pressure[size_t(channel)] = float(double(data2) / 127.0);
      emit_expr(frame, channel, data1, 2, pressure[size_t(channel)]);
      continue;
    }
    if (type == 0xE0) {
      midi_state.handle_pitch_bend(channel, data1 | (data2 << 7));
      emit_bend_targets(events, midi_state, frame, channel);
      continue;
    }
  }
  return events;
}

}
