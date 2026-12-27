// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>

namespace pmo::ui {

struct ProbeSignal {
  std::string_view port;
  std::vector<float> samples;
};

std::vector<std::vector<float>> probe_module(const GraphicSource& source, float sample_rate, int frames,
                                             const std::vector<ProbeSignal>& inlets,
                                             const std::vector<ProbeSignal>& params = {});

}
