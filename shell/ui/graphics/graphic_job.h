// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>

namespace pmo::ui {

class GraphicJob {
 public:
  virtual ~GraphicJob() = default;
  virtual bool step() = 0;
  virtual ModuleGraphic result() = 0;
  virtual bool reuse(const GraphicSource&) { return false; }
};

std::unique_ptr<GraphicJob> start_graphic(const GraphicSource& source);

}
