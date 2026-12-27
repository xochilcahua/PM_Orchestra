// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "patch_generator.h"
#include "random.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pmo::random_changes {

struct RunOptions {
  std::string gallery_dir;
  std::string out_dir;
};

std::optional<Failure> run_seed(uint64_t seed, const std::vector<FactoryPresetEntry>& presets,
                                const RunOptions& options, bool& threaded_out, int& steps_out);

std::string dump_failure_patch(const Failure& failure, const std::string& out_dir);
void print_failure(const Failure& failure, const std::string& patch_path);

}
