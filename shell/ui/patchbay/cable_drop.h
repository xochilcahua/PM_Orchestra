// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/cables.h>

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace pmo::ui {

struct CableDrop {
  enum class Kind { Nowhere, Unchanged, Refused, Connect };

  Kind kind = Kind::Nowhere;
  CableEndpoint landing;
  CableConnection connection;
  std::set<size_t> replaced;
  std::string reason;
};

CableDrop plan_cable_drop(const PatchEditor& editor, const CableEndpoint& anchor, std::optional<size_t> carried,
                          const CanvasHit& hit);
std::set<size_t> cables_into(const Patch& patch, uint32_t module, std::string_view inlet, std::string_view param);
std::string port_label(const PatchEditor& editor, const CableEndpoint& end);
std::string replaced_cables_text(const PatchEditor& editor, const std::set<size_t>& replaced);

}
