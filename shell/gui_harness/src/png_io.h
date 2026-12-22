// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>

#include <string>
#include <vector>

namespace pmo::gui::detail {
std::vector<uint8_t> encode_png(const Image&);
bool write_png_file(const std::string& path, const Image&);
}
