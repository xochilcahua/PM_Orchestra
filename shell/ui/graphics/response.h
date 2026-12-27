// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>
#include <pmo/dsp/svf.h>

#include <functional>

namespace pmo::ui {

struct ResponseRange {
  float low_db = 0.0f;
  float high_db = 0.0f;
  float height(float db) const;
};

inline constexpr ResponseRange kFilterRange{-36.0f, 24.0f};
inline constexpr ResponseRange kGainRange{-15.0f, 15.0f};
inline constexpr float kHighestNote = 135.0f;

float svf_response_db(dsp::SvfMode mode, float note, float cutoff_note, float q, float gain_db);
GraphicLine response_line(const ResponseRange& range, const std::vector<float>& extra_notes,
                          const std::function<float(float note)>& db_at);
std::vector<float> response_columns();

}
