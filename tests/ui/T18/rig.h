// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <file_request.h>
#include <pmo/gui/golden.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "harness.h"

namespace t18test {

using namespace pmo::ui;
using t17test::inside;
using t17test::overlaps;
using t17test::rgba_eq;
using t17test::slurp;
using t17test::WindowRig;

inline Rect grown(const Rect& r, float by) { return {r.x0 - by, r.y0 - by, r.x1 + by, r.y1 + by}; }

inline bool pixel_is(const WindowRig& rig, int x, int y, const Color& want) {
  WindowRig& r = const_cast<WindowRig&>(rig);
  if (x < 0 || y < 0 || x >= r.width() || y >= r.height()) return false;
  return rgba_eq(rig.px(x, y), want);
}

inline bool ring_around(const WindowRig& rig, const Rect& r) {
  const Color accent = const_cast<WindowRig&>(rig).h().theme().colors().color.accent;
  const float o = 2.0f * const_cast<WindowRig&>(rig).h().theme().scale();
  const int cx = int(r.cx()), cy = int(r.cy());
  int sides = 0;
  sides += pixel_is(rig, cx, int(r.y0 - o), accent) ? 1 : 0;
  sides += pixel_is(rig, cx, int(r.y1 + o - 0.5f), accent) ? 1 : 0;
  sides += pixel_is(rig, int(r.x0 - o), cy, accent) ? 1 : 0;
  sides += pixel_is(rig, int(r.x1 + o - 0.5f), cy, accent) ? 1 : 0;
  return sides >= 2;
}

inline Rect uncovered(WindowRig& rig) {
  Rect stage = rig.app().workspace_rect(float(rig.width()), float(rig.height()), rig.h().theme());
  stage.x1 = rig.rect("inspector/handle").x0;
  return stage;
}

inline void set_scale(WindowRig& rig, int percent) {
  rig.h().theme().set_scale_percent(percent);
  rig.settle();
  rig.settle();
}

inline void load_synth(WindowRig& rig) {
  rig.click("patchbay/starter/synth");
  rig.settle();
  REQUIRE(rig.bay().boxes().size() == 6);
}

inline uint32_t id_of(WindowRig& rig, std::string_view type) {
  for (const pmo::PatchModule& m : rig.ed().patch().modules)
    if (m.type == type) return m.id;
  return 0;
}

inline std::string box(uint32_t id);

inline std::string knob_of(WindowRig& rig, uint32_t id) {
  for (const std::string& name : rig.h().names())
    if (name.starts_with(box(id) + "/param/") && name.ends_with("/svg") && rig.rect(name).w() > 0.0f) return name;
  return {};
}

inline std::string box(uint32_t id) { return "patchbay/box/" + std::to_string(id); }

inline std::filesystem::path fresh_dir(const std::string& name) {
  const std::filesystem::path dir = std::filesystem::path(PMO_TEST_TMP_DIR) / "t18" / name;
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  return dir;
}

struct FakePanel {
  std::vector<FileRequest> asked;
  std::optional<FileAnswer> pending;

  FilePanel panel() {
    return [this](const FileRequest& request, FileAnswer answer) {
      asked.push_back(request);
      if (pending) return false;
      pending = std::move(answer);
      return true;
    };
  }

  void answer(std::optional<std::filesystem::path> path) {
    REQUIRE(pending.has_value());
    const FileAnswer reply = std::move(*pending);
    pending.reset();
    reply(std::move(path));
  }
};

inline void turn_snap_off(WindowRig& rig) {
  rig.click("inspector/tabs_switcher/seg/2");
  rig.settle();
  rig.click("settings/app/snap_to_grid/seg/0");
  rig.click("inspector/tabs_switcher/seg/0");
  rig.settle();
  REQUIRE_FALSE(rig.bay().snap_to_grid());
}

}
