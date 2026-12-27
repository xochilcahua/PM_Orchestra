// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>

#include <string>
#include <string_view>

namespace pmo::wavetable {
struct FactoryTable;
}

namespace pmo::ui {

std::string table_name(std::string_view factory_id);
GraphicLine table_preview(const wavetable::FactoryTable& table);

}
