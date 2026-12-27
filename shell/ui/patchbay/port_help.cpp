// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/port_help.h>

#include <patchbay/bypass.h>
#include <patchbay/cable_drop.h>

#include <algorithm>
#include <span>

namespace pmo::ui {

namespace {

struct Help {
  std::string_view module, port, text;
};

constexpr Help kInlets[] = {
    {"accumulate", "in", "the speed to add in Sum mode, or the signal to watch in Rate mode"},
    {"accumulate", "reset", "jumps back to Low when it opens (Sum mode only)"},
    {"additive", "pitch", "a note number, 60 is middle C"},
    {"additive", "fm", "audio that moves the frequency, for FM sounds"},
    {"analog_filter", "in", "the sound to filter"},
    {"analog_osc", "pitch", "semitones, added to Coarse"},
    {"analog_osc", "fm", "audio that moves the frequency, for FM sounds"},
    {"analog_osc", "pm", "audio that shifts the phase, for FM sounds"},
    {"analog_osc", "sync", "starts the wave again with each cycle of another Oscillator"},
    {"analog_osc", "reset", "starts the wave again when it opens"},
    {"audio_out", "left", "what you hear on the left"},
    {"audio_out", "right", "what you hear on the right, follows Left while free"},
    {"blown", "in", "a sound or push sent into the pipe"},
    {"chance", "in", "the gate to flip a coin for"},
    {"clock", "reset", "starts the step pair again on a pulse in Free mode; ignored in Tempo mode"},
    {"comb", "in", "the sound or hit to echo and ring"},
    {"compare", "a", "the first value to check"},
    {"compare", "b", "added to Value to set the line to check against"},
    {"compressor", "sidechain", "a second sound that drives the compression"},
    {"convert", "in", "the value to convert"},
    {"counter", "up", "steps the count up by 1 on a pulse"},
    {"counter", "down", "steps the count down by 1 on a pulse"},
    {"counter", "reset", "sets the count back to 0 on a pulse"},
    {"crossfade", "left_a", "first sound, left"},
    {"crossfade", "right_a", "first sound, right, follows Left A while free"},
    {"crossfade", "left_b", "second sound, left"},
    {"crossfade", "right_b", "second sound, right, follows Left B while free"},
    {"curve", "in", "the signal to bend through the curve"},
    {"divider", "clock", "the clock pulses to divide or multiply"},
    {"divider", "reset", "starts the count over on a pulse"},
    {"drive", "in", "the sound to distort"},
    {"edge", "in", "the signal to watch for crossings or jumps"},
    {"envelope", "gate", "opens while a key is held"},
    {"envelope", "velocity", "how hard the key was hit, sets the peak"},
    {"expression", "a", "first input, named a in the formula"},
    {"expression", "b", "second input, named b in the formula"},
    {"expression", "c", "third input, named c in the formula"},
    {"expression", "d", "fourth input, named d in the formula"},
    {"filter", "in", "the sound to filter"},
    {"follower", "in", "the sound or signal to track"},
    {"freq_shifter", "in", "the sound to shift"},
    {"function", "in", "the value to transform"},
    {"gate_delay", "in", "the gate to delay"},
    {"gate_length", "in", "the gate or pulse to reshape"},
    {"hold", "in", "the value to catch and keep"},
    {"hold", "trigger", "catches or follows In when it opens"},
    {"lfo", "reset", "starts the wave again when it opens"},
    {"logic", "a", "the first gate or trigger"},
    {"logic", "b", "the second gate or trigger; resets Toggle and Latch"},
    {"math", "a", "the first value"},
    {"math", "b", "the second value, added to the Value knob"},
    {"meter", "in", "the signal to measure and pass through"},
    {"mid_side", "a", "Left in To Mid/Side, Mid in To Left/Right"},
    {"mid_side", "b", "Right in To Mid/Side, Side in To Left/Right"},
    {"modal", "in", "the hit or sound that makes it ring"},
    {"noise", "clock", "takes a new random value each time it opens"},
    {"one_pole", "in", "the sound or signal to filter"},
    {"operator", "pitch", "a note number, 60 is middle C"},
    {"operator", "fm", "audio that moves the frequency, for FM sounds"},
    {"operator", "pm", "audio that shifts the phase, for FM sounds"},
    {"operator", "sync", "starts the wave again with each cycle of another Oscillator"},
    {"operator", "reset", "starts the wave again when it opens"},
    {"pan", "in", "the mono sound to place in stereo"},
    {"particles", "shake", "how hard it is shaken, 0 to 1"},
    {"quantizer", "in", "the note number to snap to the scale"},
    {"quantizer", "trigger", "locks changes to each pulse while cabled"},
    {"random", "clock", "steps on each pulse; overrides Rate while cabled"},
    {"random", "reset", "jumps back to step 1 in Pattern mode; ignored in other Models"},
    {"range", "in", "the value to move to a new range"},
    {"rhythm", "clock", "moves to the next step on a pulse"},
    {"rhythm", "reset", "starts the pattern over on a pulse"},
    {"route", "in", "the signal to send out; Blend is the one for sound"},
    {"scope", "in", "the signal to show and pass through"},
    {"segments", "gate", "opens while a key is held; One-Shot runs to the end"},
    {"segments", "velocity", "how hard the key was hit, scales target levels"},
    {"select", "in1", "input 1 to pick from; Blend is the one for sound"},
    {"select", "in2", "input 2 to pick from; Blend is the one for sound"},
    {"select", "in3", "input 3 to pick from; Blend is the one for sound"},
    {"select", "in4", "input 4 to pick from; Blend is the one for sound"},
    {"select", "in5", "input 5 to pick from; Blend is the one for sound"},
    {"select", "in6", "input 6 to pick from; Blend is the one for sound"},
    {"select", "in7", "input 7 to pick from; Blend is the one for sound"},
    {"select", "in8", "input 8 to pick from; Blend is the one for sound"},
    {"sequencer", "clock", "moves to the next step on a pulse"},
    {"sequencer", "reset", "jumps back to the first step on a pulse"},
    {"slew", "in", "the value to smooth as it moves"},
    {"statistics", "in", "the signal to measure"},
    {"strike", "gate", "hits once when it opens"},
    {"strike", "velocity", "how hard it hits, 0 to 1"},
    {"string", "in", "the hit or sound that makes it ring"},
    {"table", "in", "the sound or control signal to record"},
    {"table", "write",
     "records from the start while above 0.5; One Shot stops at Length; 2 MB per Voice"},
    {"table", "position", "where to read, 0 to 1, added to Position"},
    {"timer", "start", "starts timing; measures between Starts while Stop is free"},
    {"timer", "stop", "stops timing and updates Time when cabled"},
    {"vca", "in", "the sound to make louder or softer"},
    {"voice_mix", "left", "the sound of each Voice, left"},
    {"voice_mix", "right", "the sound of each Voice, right, follows Left while free"},
    {"voice_mix", "pan", "places each Voice, -1 left to 1 right"},
    {"wavetable", "pitch", "semitones, added to Coarse"},
    {"wavetable", "fm", "audio that moves the frequency, for FM sounds"},
    {"wavetable", "pm", "audio that shifts the phase, for FM sounds"},
    {"wavetable", "phase", "a place in the wave, 0 to 1, instead of its own"},
    {"wavetable", "reset", "starts the wave again when it opens"},
    {"mixer", "in1_l", "first sound, left"},
    {"mixer", "in1_r", "first sound, right, follows Left while free"},
    {"mixer", "in2_l", "second sound, left"},
    {"mixer", "in2_r", "second sound, right, follows Left while free"},
    {"mixer", "in3_l", "third sound, left"},
    {"mixer", "in3_r", "third sound, right, follows Left while free"},
    {"mixer", "in4_l", "fourth sound, left"},
    {"mixer", "in4_r", "fourth sound, right, follows Left while free"},
    {"", "left", "the sound, left side"},
    {"", "right", "the sound, right side, follows Left while free"},
};

constexpr Help kOutlets[] = {
    {"accumulate", "out", "the running total or rate of change"},
    {"additive", "aux", "the same note with organ harmonics"},
    {"audio_in", "left", "the sound coming in, left"},
    {"audio_in", "right", "the sound coming in, right"},
    {"cc_in", "out", "the CC value from 0 to 1, smoothed"},
    {"chance", "out", "the gate when it passes"},
    {"chance", "other", "the gate when it does not pass"},
    {"clock", "out", "pulses at the start of each step"},
    {"clock", "phase", "where the step is, 0 to below 1"},
    {"comb", "out", "the delayed or ringing sound"},
    {"compare", "out", "1 when the test is true, else 0"},
    {"compare", "not", "0 when the test is true, else 1"},
    {"compressor", "envelope", "how loud the sound is, to move a knob"},
    {"convert", "out", "the converted value"},
    {"counter", "out", "the count times Step"},
    {"counter", "wrap", "pulses when the count wraps or hits an end"},
    {"crossfade", "left", "the blended sound, left"},
    {"crossfade", "right", "the blended sound, right"},
    {"curve", "out", "the bent signal"},
    {"divider", "out", "the divided or multiplied clock pulses"},
    {"edge", "rise", "pulses when In climbs above Threshold"},
    {"edge", "fall", "pulses when In drops to or below Threshold"},
    {"edge", "change", "pulses when In moves by more than Change By"},
    {"envelope", "out", "shape from 0 to 1, for a VCA's Gain"},
    {"expression", "out", "the result of the formula"},
    {"filter", "lp", "only the lows"},
    {"filter", "bp", "only the band around Cutoff"},
    {"filter", "hp", "only the highs"},
    {"follower", "out", "how loud In is, scaled by Gain"},
    {"freq_shifter", "up", "the sound shifted up"},
    {"freq_shifter", "down", "the sound shifted down"},
    {"function", "out", "the transformed value"},
    {"gate_delay", "out", "the delayed gate, 1 or 0"},
    {"gate_length", "out", "the reshaped gate, 1 or 0"},
    {"gate_length", "end", "pulses when Out falls"},
    {"hold", "out", "the kept value"},
    {"lfo", "out", "a slow wave, to move a knob"},
    {"lfo", "phase", "where the wave is, 0 to 1"},
    {"logic", "out", "1 when true, else 0"},
    {"logic", "not", "0 when true, else 1"},
    {"math", "out", "the result of combining A and B"},
    {"meter", "out", "a copy of In, unchanged"},
    {"mid_side", "out_a", "Mid in To Mid/Side, Left in To Left/Right"},
    {"mid_side", "out_b", "Side in To Mid/Side, Right in To Left/Right"},
    {"noise", "out", "hiss, or a random value with Clock"},
    {"note_in", "pitch", "the key as a note number, 60 is middle C"},
    {"note_in", "gate", "1 while a key is held, else 0"},
    {"note_in", "velocity", "how hard the key was hit, 0 to 1"},
    {"note_in", "pressure", "how hard the key is pressed down, 0 to 1"},
    {"note_in", "slide", "finger position on an MPE keyboard, 0 to 1"},
    {"note_in", "release_velocity", "how fast the key was let go, 0 to 1"},
    {"note_in", "pitch_bend", "the pitch wheel, -1 to 1"},
    {"note_in", "mod_wheel", "the modulation wheel, 0 to 1"},
    {"note_in", "expression", "the expression pedal, 0 to 1"},
    {"one_pole", "out", "the filtered signal"},
    {"pan", "left", "the sound on the left"},
    {"pan", "right", "the sound on the right"},
    {"particles", "out", "the grains, a burst for each hit"},
    {"particles", "random", "a new random value at each grain"},
    {"quantizer", "out", "the nearest scale note plus Transpose"},
    {"quantizer", "change", "pulses when Out moves to a new note"},
    {"random", "out", "random values between -1 and 1, scaled by Amount"},
    {"range", "out", "the value in the new range"},
    {"rhythm", "out", "pulses on each hit step"},
    {"rhythm", "rest", "pulses on each rest step"},
    {"rhythm", "phase", "where the pattern is, 0 to below 1"},
    {"route", "out1", "output 1; Blend is the one for sound"},
    {"route", "out2", "output 2; Blend is the one for sound"},
    {"route", "out3", "output 3; Blend is the one for sound"},
    {"route", "out4", "output 4; Blend is the one for sound"},
    {"route", "out5", "output 5; Blend is the one for sound"},
    {"route", "out6", "output 6; Blend is the one for sound"},
    {"route", "out7", "output 7; Blend is the one for sound"},
    {"route", "out8", "output 8; Blend is the one for sound"},
    {"scope", "out", "a copy of In, unchanged"},
    {"segments", "out", "shape from 0 to 1, for a VCA's Gain or a knob"},
    {"select", "out", "the chosen signal; Blend is the one for sound"},
    {"sequencer", "value", "the current step's value plus Offset"},
    {"sequencer", "gate", "high during gated steps, shaped by Gate Length"},
    {"sequencer", "pulse", "pulses when a gated step starts"},
    {"sequencer", "phase", "where the sequence is, 0 to below 1"},
    {"slew", "out", "the smoothed value"},
    {"statistics", "out", "the average, lowest or highest over the window"},
    {"strike", "out", "the hit, to make a Modal ring"},
    {"table", "out", "the recorded signal; needs 2 MB per Voice at 48 kHz"},
    {"timer", "out", "the measured time in seconds"},
    {"timer", "rate", "cycles per second from Time"},
    {"timer", "running", "seconds since the last Start, up to 1000 s"},
    {"transport", "tempo", "the host tempo in beats per minute"},
    {"transport", "beat", "the host song position in beats"},
    {"transport", "phase", "where the beat is, 0 to below 1"},
    {"transport", "playing", "1 while the host plays, else 0"},
    {"values", "out1", "the Value 1 knob as a signal"},
    {"values", "out2", "the Value 2 knob as a signal"},
    {"values", "out3", "the Value 3 knob as a signal"},
    {"values", "out4", "the Value 4 knob as a signal"},
    {"voice_mix", "left", "all Voices together, left"},
    {"voice_mix", "right", "all Voices together, right"},
    {"", "phase", "where the wave is, 0 to 1, for Sync or Phase"},
    {"", "left", "the finished sound, left side"},
    {"", "right", "the finished sound, right side"},
    {"", "out", "the finished sound"},
};

std::string_view find_help(std::span<const Help> table, std::string_view module, std::string_view port) {
  for (const std::string_view owner : {module, std::string_view()}) {
    const auto found = std::ranges::find_if(table, [&](const Help& h) { return h.module == owner && h.port == port; });
    if (found != table.end()) return found->text;
  }
  return {};
}

std::string described(std::string_view label, std::string_view text) {
  return text.empty() ? std::string(label) : std::string(label) + ": " + std::string(text);
}

std::string_view added(Unit unit) {
  switch (unit) {
    case Unit::Semitones: return "a Cable adds semitones to the knob";
    case Unit::Decibels: return "a Cable adds decibels to the knob";
    case Unit::Seconds: return "a Cable adds seconds to the knob";
    case Unit::Hertz: return "a Cable adds Hz to the knob";
    default: return "a Cable adds to the knob";
  }
}

}

std::string port_help(const ModuleInfo& info, PortKind kind, std::string_view port) {
  if (kind == PortKind::Parameter) {
    const auto param = std::ranges::find_if(info.params, [&](const ParamInfo& p) { return port == p.id; });
    return param == info.params.end() ? std::string() : described(param->label, added(param->unit));
  }
  const bool inlet = kind == PortKind::Inlet;
  const std::span<const PortInfo> ports = inlet ? info.inlets : info.outlets;
  const auto found = std::ranges::find_if(ports, [&](const PortInfo& p) { return port == p.id; });
  if (found == ports.end()) return {};
  return described(found->label,
                   inlet ? find_help(kInlets, info.type, port) : find_help(kOutlets, info.type, port));
}

std::string modulation_help(const PatchEditor& editor, uint32_t module, std::string_view param) {
  std::string sources;
  for (const PatchCable& cable : editor.patch().cables) {
    if (cable.to.module != module || cable.to.param != param) continue;
    if (!sources.empty()) sources += ", ";
    sources += bypass_module_label(editor, cable.from.module) + " " +
               port_label(editor, {cable.from.module, PortKind::Outlet, cable.from.outlet});
  }
  if (sources.empty()) return {};
  std::string text = "MODULATED BY " + sources;
  for (char& c : text)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return text;
}

Rect modulation_target(const Rect& mark) {
  const float around = mark.w();
  return {mark.x0 - around, mark.y0 - around, mark.x1 + around, mark.y1 + around};
}

}
