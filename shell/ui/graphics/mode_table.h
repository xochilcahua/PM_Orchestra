// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>
#include <pmo/modetable.h>

namespace pmo::ui {

inline constexpr double kModeGraphDb = 60.0;

struct ModeGraphRange {
  double low = 0.5;
  double high = 16.0;
  double top_db = 6.0;
};

double mode_pitch(const modetable::Mode& mode);
ModeGraphRange mode_graph_range(const modetable::Table& table);
ModuleGraphic mode_table_graphic(const modetable::Table& table, const ModeGraphRange& range, int sounding,
                                 int highlighted);

}
