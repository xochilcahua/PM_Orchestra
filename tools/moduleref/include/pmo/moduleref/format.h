// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <span>
#include <string>

namespace pmo::moduleref {

std::string format_markdown(std::span<const ModuleInfo> modules);

}
