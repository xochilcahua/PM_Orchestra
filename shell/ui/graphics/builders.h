// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>
#include <graphics/graphic_job.h>

namespace pmo::ui {

ModuleGraphic envelope_graphic(const GraphicSource& source);
ModuleGraphic delay_graphic(const GraphicSource& source);
ModuleGraphic compressor_graphic(const GraphicSource& source);
ModuleGraphic drive_graphic(const GraphicSource& source);
ModuleGraphic eq_graphic(const GraphicSource& source);
ModuleGraphic blown_graphic(const GraphicSource& source);
ModuleGraphic particles_graphic(const GraphicSource& source);
ModuleGraphic strike_graphic(const GraphicSource& source);
ModuleGraphic modal_graphic(const GraphicSource& source);
ModuleGraphic additive_graphic(const GraphicSource& source);
ModuleGraphic operator_graphic(const GraphicSource& source);
ModuleGraphic wavetable_graphic(const GraphicSource& source);
ModuleGraphic analog_osc_graphic(const GraphicSource& source);
ModuleGraphic analog_filter_graphic(const GraphicSource& source);
ModuleGraphic lfo_graphic(const GraphicSource& source);
ModuleGraphic filter_graphic(const GraphicSource& source);
std::unique_ptr<GraphicJob> reverb_job(const GraphicSource& source);

}
