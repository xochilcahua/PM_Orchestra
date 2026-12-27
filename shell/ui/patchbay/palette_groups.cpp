// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay.h>

#include <string_view>

namespace pmo::ui {

namespace {
constexpr PaletteEntry kTable[] = {
    {"note_in", "Voices and I/O"},          {"voice_mix", "Voices and I/O"},
    {"audio_in", "Voices and I/O"},         {"audio_out", "Voices and I/O"},
    {"crossfade", "Voices and I/O"},        {"pan", "Voices and I/O"},
    {"mid_side", "Voices and I/O"},
    {"cc_in", "MIDI"},
    {"envelope", "Modulation"},             {"lfo", "Modulation"},
    {"hold", "Modulation"},                 {"slew", "Modulation"},
    {"values", "Modulation"},               {"random", "Modulation"},
    {"quantizer", "Modulation"},            {"follower", "Modulation"},
    {"table", "Modulation"},                {"segments", "Modulation"},
    {"math", "Math"},                       {"range", "Math"},
    {"function", "Math"},                   {"convert", "Math"},
    {"accumulate", "Math"},                 {"statistics", "Math"},
    {"curve", "Math"},                      {"expression", "Math"},
    {"compare", "Logic"},                   {"logic", "Logic"},
    {"select", "Logic"},                    {"route", "Logic"},
    {"edge", "Logic"},                      {"chance", "Logic"},
    {"clock", "Clock"},                     {"transport", "Clock"},
    {"divider", "Clock"},                   {"counter", "Clock"},
    {"timer", "Clock"},                     {"rhythm", "Clock"},
    {"gate_length", "Clock"},               {"gate_delay", "Clock"},
    {"sequencer", "Clock"},
    {"analog_osc", "Oscillators"},          {"wavetable", "Oscillators"},
    {"operator", "Oscillators"},            {"additive", "Oscillators"},
    {"noise", "Oscillators"},               {"strike", "Physical modeling"},
    {"particles", "Physical modeling"},     {"modal", "Physical modeling"},
    {"blown", "Physical modeling"},         {"string", "Physical modeling"},
    {"filter", "Filters"},                  {"analog_filter", "Filters"},
    {"eq", "Filters"},                      {"one_pole", "Filters"},
    {"drive", "Effects"},
    {"chorus", "Effects"},                  {"phaser", "Effects"},
    {"freq_shifter", "Effects"},            {"delay", "Effects"},
    {"comb", "Effects"},                    {"reverb", "Effects"},
    {"compressor", "Effects"},
    {"vca", "Utilities"},                   {"mixer", "Utilities"},
    {"scope", "Looking"},                   {"meter", "Looking"},
};
}

const std::vector<const char*>& palette_group_order() {
  static const std::vector<const char*> order = {"Voices and I/O",    "MIDI",              "Modulation", "Math",
                                                 "Logic",             "Clock",             "Oscillators",
                                                 "Physical modeling", "Filters",           "Effects",    "Utilities",
                                                 "Looking",           "Other"};
  return order;
}

std::span<const PaletteEntry> palette_entries() { return kTable; }

const char* palette_group_of(std::string_view type) {
  for (const auto& e : kTable)
    if (type == e.type) return e.group;
  return "Other";
}

}
