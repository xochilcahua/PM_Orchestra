// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "random.h"

#include <pmo/patch.h>
#include <pmo/registry.h>

#include <cstdint>
#include <string>
#include <vector>

namespace pmo::random_changes {

struct FactoryPresetEntry {
  std::string name;
  std::string json;
};

std::vector<FactoryPresetEntry> load_factory_presets(const std::string& gallery_dir);

double random_param_value(const pmo::ParamInfo& param, Random& rng);
double random_cable_amount(Random& rng);
std::string random_label(Random& rng, const char* prefix);

bool make_random_cable(const pmo::Patch& patch, const pmo::Registry& registry, Random& rng,
                       pmo::PatchCable& out);

pmo::Patch build_random_patch(const pmo::Registry& registry, Random& rng, double host_rate,
                              bool keep_shape = false, const pmo::PatchSettings* shape_from = nullptr);

std::string make_damaged_state(const std::string& valid_state, Random& rng, std::string& description);

}
