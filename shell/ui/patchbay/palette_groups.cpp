// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/patchbay.h>

#include <string_view>

namespace pmo::ui {

namespace {
constexpr PaletteEntry kTable[] = {
    {"note_in", "Voices and I/O"},          {"voice_mix", "Voices and I/O"},
    {"audio_in", "Voices and I/O"},         {"audio_out", "Voices and I/O"},
    {"envelope", "Modulation"},             {"lfo", "Modulation"},
    {"analog_osc", "Oscillators"},          {"wavetable", "Oscillators"},
    {"operator", "Oscillators"},            {"additive", "Oscillators"},
    {"noise", "Oscillators"},               {"strike", "Physical modeling"},
    {"particles", "Physical modeling"},     {"modal", "Physical modeling"},
    {"blown", "Physical modeling"},
    {"filter", "Filters"},                  {"analog_filter", "Filters"},
    {"eq", "Filters"},                      {"drive", "Effects"},
    {"chorus", "Effects"},                  {"phaser", "Effects"},
    {"freq_shifter", "Effects"},            {"delay", "Effects"},
    {"reverb", "Effects"},                  {"compressor", "Effects"},
    {"vca", "Utilities"},                   {"mixer", "Utilities"},
};
}

const std::vector<const char*>& palette_group_order() {
  static const std::vector<const char*> order = {"Voices and I/O", "Modulation", "Oscillators", "Physical modeling",
                                                 "Filters",        "Effects",    "Utilities",   "Other"};
  return order;
}

std::span<const PaletteEntry> palette_entries() { return kTable; }

const char* palette_group_of(std::string_view type) {
  for (const auto& e : kTable)
    if (type == e.type) return e.group;
  return "Other";
}

}
