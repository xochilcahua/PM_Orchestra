// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using gui::Rect;

struct EnvelopeValues {
  double delay = 0.0;
  double attack = 0.0;
  double decay = 0.0;
  double sustain = 0.0;
  double release = 0.0;
  double attack_curve = 0.0;
  double decay_curve = 0.0;
  double release_curve = 0.0;
};

enum class EnvelopeCurveKind { Attack, Decay, Release };

double envelope_curve_value(EnvelopeCurveKind kind, double frac, double curve);
std::string format_envelope_time(double seconds);
double parse_envelope_time(std::string_view text);

float nice_envelope_span(double total_seconds);
float envelope_hold_time(const EnvelopeValues& values, float span);
float envelope_auto_span(const EnvelopeValues& values, float span);

struct EnvelopePoint {
  float x = 0.0f;
  float y = 0.0f;
};

struct EnvelopeNode {
  float x = 0.0f;
  float y = 0.0f;
  float r = 0.0f;
  bool zero = false;
};

struct EnvelopeGeometry {
  Rect box, header, canvas, readout;
  std::array<Rect, 5> cells;
  Rect scale_readout, four_s, fit;
  float pad_left = 0.0f, pad_right = 0.0f, pad_top = 0.0f, pad_bottom = 0.0f;
  float base_y = 0.0f, peak_y = 0.0f, usable_w = 0.0f, usable_h = 0.0f;
  float hold_time = 0.0f;
  float x_delay = 0.0f, x_attack = 0.0f, x_decay = 0.0f, x_sustain = 0.0f, x_release = 0.0f;
  float y_sustain = 0.0f;
  EnvelopeNode delay_node, attack_node, decay_sustain_node, sustain_node, release_node;
  std::vector<EnvelopePoint> attack_px, decay_px, release_px;
};

EnvelopeValues read_envelope_values(const PatchEditor& editor, uint32_t module_id);
EnvelopeGeometry compute_envelope_geometry(const Rect& box, const EnvelopeValues& values, float view_span,
                                           float scale, float locked_hold = -1.0f);

struct EnvelopeControlState {
  float view_span = 4.0f;
  std::string message;
  std::function<void(std::string_view)> on_message;
  std::function<void(std::string_view)> on_before_change;
  int edit_cell = -1;
  bool edit_focus = false;
  bool edit_invalid = false;
  char edit_text[64] = {};
  int hover_cell = -1;
  int drag = 0;
  int hover_node = 0;
  int hover_curve = 0;
  float drag_start_x = 0.0f;
  float drag_start_y = 0.0f;
  float locked_span = 0.0f;
  float locked_hold = 0.0f;
  EnvelopeValues drag_start_values;
  float drag_start_u = 0.0f;
  bool edit_was_active = false;
  bool edit_refocus = false;
};

bool draw_envelope(const char* id, const Rect& rect, PatchEditor& editor, uint32_t module_id,
                   EnvelopeControlState& state, const Theme& theme, const FontSet& fonts);

}
