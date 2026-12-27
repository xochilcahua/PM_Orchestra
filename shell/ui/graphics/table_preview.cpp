// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/sampling.h>
#include <graphics/table_names.h>
#include <wavetable/wavetable.h>

#include <algorithm>

namespace pmo::ui {

namespace {

constexpr int kPreviewSteps = 32;

}

GraphicLine table_preview(const wavetable::FactoryTable& table) {
  const int frame = table.frames / 2;
  std::vector<float> samples;
  if (table.generated_kind >= 0) {
    samples = wavetable::generated_frame(table.generated_kind, frame, table.frames);
  } else {
    const int16_t* from = table.pcm + ptrdiff_t(frame) * table.frame_length;
    for (int i = 0; i < table.frame_length; ++i) samples.push_back(float(from[i]) / 32768.0f);
  }
  GraphicLine line;
  line.ink = GraphicInk::Ink;
  line.points = sample_curve(kPreviewSteps, {}, [&](float phase) {
    return bipolar(samples[std::min(samples.size() - 1, size_t(phase * float(samples.size())))]);
  });
  return line;
}

}
