// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/table_names.h>

#include <algorithm>
#include <utility>

namespace pmo::ui {

namespace {

constexpr std::pair<std::string_view, const char*> kNames[] = {
    {"akwf_perfectwaves", "Basic waves"},
    {"akwf_saw", "Saw"},
    {"akwf_sawbright", "Bright saw"},
    {"akwf_sawgap", "Saw with gap"},
    {"akwf_sawrounded", "Round saw"},
    {"akwf_sin", "Sine"},
    {"akwf_squ", "Square"},
    {"akwf_squrounded", "Round square"},
    {"akwf_tri", "Triangle"},
    {"akwf_clavinet", "Clavinet"},
    {"akwf_eorgan", "Electric organ"},
    {"akwf_epiano", "Electric piano"},
    {"akwf_piano", "Piano"},
    {"akwf_dbass", "Double bass"},
    {"akwf_ebass", "Electric bass"},
    {"akwf_altosax", "Alto sax"},
    {"akwf_clarinett", "Clarinet"},
    {"akwf_flute", "Flute"},
    {"akwf_oboe", "Oboe"},
    {"akwf_aguitar", "Acoustic guitar"},
    {"akwf_cello", "Cello"},
    {"akwf_violin", "Violin"},
    {"akwf_bitreduced", "Bit reduced"},
    {"akwf_blended", "Blended"},
    {"akwf_distorted", "Distorted"},
    {"akwf_fmsynth", "FM synth"},
    {"akwf_oscchip", "Chip"},
    {"akwf_vgame", "Video game"},
    {"akwf_birds", "Birds"},
    {"akwf_theremin", "Theremin"},
    {"sine_to_saw", "Sine to saw"},
    {"sine_to_square", "Sine to square"},
    {"pwm", "Pulse width"},
    {"harmonic_ladder", "Harmonic ladder"},
    {"formants", "Formants"},
    {"stepped_triangle", "Stepped triangle"},
    {"sync_sweep", "Sync sweep"}};

}

std::string table_name(std::string_view factory_id) {
  const auto it = std::find_if(std::begin(kNames), std::end(kNames), [&](const auto& n) { return n.first == factory_id; });
  return it != std::end(kNames) ? it->second : std::string(factory_id);
}

}
