// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/engine.h>

#include <string>
#include <vector>

namespace pmo::render {

std::vector<Event> parse_notes(const std::string& text);

}
