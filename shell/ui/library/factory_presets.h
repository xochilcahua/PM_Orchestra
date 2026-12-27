// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <span>
#include <string_view>

namespace pmo::ui {

struct FactoryPreset {
  std::string_view id;
  std::string_view text;
};

std::span<const FactoryPreset> factory_presets();

}
