// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rig.h"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <string>

namespace editortest {

using namespace t18test;
using pmo::Json;

inline std::string patch_with(const std::string& modules) {
  return R"({"format": 1, "name": "Editors", "modules": [)" + modules + R"(], "cables": [], "exposed": []})";
}

inline void open_editor(WindowRig& rig, const std::string& patch, uint32_t module = 1) {
  REQUIRE(rig.load_text(patch));
  rig.select_module(module);
  rig.move(300.0f, 60.0f);
  rig.tap(ImGuiKey_I);
  rig.settle();
}

inline Json data_of(WindowRig& rig, uint32_t module = 1) {
  const Json* data = rig.ed().data_of(module);
  return data != nullptr ? *data : Json();
}

inline std::string cut_text(WindowRig& rig) {
  for (const std::string& name : rig.h().names())
    if (name.starts_with("editor/cut/")) return name.substr(11);
  return {};
}

inline void check_whole(WindowRig& rig, const std::string& prefix, const std::string& scrolled) {
  CHECK(cut_text(rig) == "");
  const Rect window = rig.rect(prefix + "window");
  for (const std::string& name : rig.h().names()) {
    if (!name.starts_with(prefix) || name.find(scrolled) != std::string::npos) continue;
    CAPTURE(name);
    CHECK(rig.rect(name).x0 >= window.x0 - 0.5f);
    CHECK(rig.rect(name).x1 <= window.x1 + 0.5f);
  }
}

inline void picture(WindowRig& rig, const std::string& name) {
  if (const char* folder = std::getenv("PMO_EDITOR_PICTURES"))
    REQUIRE(rig.h().write_png(std::string(folder) + "/" + name + ".png"));
}

inline void check_picture(WindowRig& rig, const std::string& name) {
  picture(rig, name);
  std::filesystem::create_directories(PMO_EVIDENCE_DIR);
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name;
  REQUIRE(rig.h().write_png(out + ".png"));
  const auto result = pmo::gui::check_golden(rig.ui().image(), std::string(PMO_GOLDEN_DIR) + "/" + name + ".png",
                                             out + "-diff.png", 2);
  CHECK_MESSAGE(result.ok, result.message);
}

}
