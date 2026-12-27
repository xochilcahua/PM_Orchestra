// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pmo/patch.h>

#include <string>

namespace pmo::random_changes {

struct CompareOptions {
  bool ignore_clap_slots = false;
  bool ignore_all_exposed_params = false;
};

bool patches_equal(const pmo::Patch& expected, const pmo::Patch& actual, const CompareOptions& options,
                   std::string& diff);

bool patch_texts_equal(const std::string& expected_text, const std::string& actual_text,
                       const CompareOptions& options, std::string& diff);

}
