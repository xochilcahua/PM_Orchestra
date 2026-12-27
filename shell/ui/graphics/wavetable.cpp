// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/builders.h>
#include <graphics/sampling.h>
#include <graphics/table_names.h>
#include <wavetable/wavetable.h>

#include <nlohmann/json.hpp>

namespace pmo::ui {

namespace {

constexpr int kSteps = 256;

std::string table_caption(const PatchModule& module) {
  if (!module.data) return "NO TABLE";
  const auto name = module.data->find("factory");
  if (name == module.data->end() || !name->is_string()) return "IMPORTED";
  std::string text = table_name(name->get<std::string>());
  for (char& c : text) c = c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
  return text;
}

}

ModuleGraphic wavetable_graphic(const GraphicSource& s) {
  ModuleGraphic g;
  g.axis = 0.5f;
  g.caption = table_caption(s.module);
  const auto* data = static_cast<const wavetable::WavetableData*>(s.data);
  if (data == nullptr || data->frames <= 0) return g;
  const float at = std::clamp(s.value("frame"), 0.0f, float(data->frames - 1));
  const int frame = int(at);
  const int next = std::min(frame + 1, data->frames - 1);
  const int model = s.choice("warp_model");
  const float amount = s.value("warp_amount");
  GraphicLine line;
  line.ink = GraphicInk::Ink;
  line.points = sample_curve(kSteps, {}, [&](float phase) {
    const float warped = wrapped(double(wavetable::warp_phase(model, amount, phase)));
    const float low = wavetable::read_frame_raw(*data, frame, warped);
    return bipolar(low + (wavetable::read_frame_raw(*data, next, warped) - low) * (at - float(frame)));
  });
  g.lines.push_back(std::move(line));
  return g;
}

}
