// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/engine.h>

#include "bypass.h"

#include <string_view>

namespace pmo {

bool can_bypass(std::string_view type) {
  const BypassRule rule = bypass_rule_for(type);
  return rule.kind != BypassKind::Forbidden && rule.kind != BypassKind::Unset;
}

}
