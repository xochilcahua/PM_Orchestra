// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/probe_lane.h>
#include <modal/modal.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace pmo::ui {

namespace {

constexpr float kLowestHz = 20.0f;
constexpr float kHighestHz = 20000.0f;
constexpr float kFloorDb = -48.0f;
constexpr int kFrames = 4;

struct Ringing {
  float hz = 0.0f;
  float level = 0.0f;
};

float across(float hz) { return std::log(hz / kLowestHz) / std::log(kHighestHz / kLowestHz); }

std::vector<Ringing> ringing_modes(const modal::Bank& bank) {
  std::vector<Ringing> modes;
  for (size_t m = 0; m < size_t(bank.used); ++m) {
    const float g = bank.g[m];
    if (g <= 0.0f) continue;
    const float level = 0.5f * (std::abs(bank.left[m]) + std::abs(bank.right[m])) * 2.0f * g / (1.0f + g * g);
    modes.push_back({std::atan(g) * kGraphicSampleRate / std::numbers::pi_v<float>, level});
  }
  return modes;
}

std::string upper(std::string text) {
  for (char& c : text) c = c == '_' ? ' ' : c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
  return text;
}

}

ModuleGraphic modal_graphic(const GraphicSource& s) {
  LaneProbe<modal::ModalScalar> probe(s, false);
  probe.play(kFrames);
  const modal::ModalScalar& body = probe.body;

  const auto* table = static_cast<const modetable::Table*>(s.data);
  if (table == nullptr) table = &modal::default_table();
  const bool coupled = table->table_b && !table->table_b->modes.empty();
  const std::vector<Ringing> a = ringing_modes(body.bank_a());
  const std::vector<Ringing> b = coupled ? ringing_modes(body.bank_b()) : std::vector<Ringing>{};
  float loudest = 0.0f;
  for (const auto* modes : {&a, &b})
    for (const Ringing& mode : *modes) loudest = std::max(loudest, mode.level);
  ModuleGraphic g;
  g.axis = 0.0f;
  g.caption = upper(table->name) + (coupled ? " + " + upper(table->table_b->name) : "");
  for (float hz : {100.0f, 1000.0f, 10000.0f}) g.columns.push_back(across(hz));
  const auto add = [&](const std::vector<Ringing>& modes, GraphicInk ink) {
    for (const Ringing& mode : modes) {
      if (mode.level <= 0.0f || mode.hz < kLowestHz || mode.hz > kHighestHz) continue;
      const float height = 1.0f - 20.0f * std::log10(mode.level / loudest) / kFloorDb;
      if (height > 0.0f) g.bars.push_back({across(mode.hz), 0.0f, height, 0.0f, ink});
    }
  };
  add(b, GraphicInk::Muted);
  add(a, GraphicInk::Ink);
  return g;
}

}
