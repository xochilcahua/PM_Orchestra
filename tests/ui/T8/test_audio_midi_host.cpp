// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <settings/app_settings.h>
#include <tad/tokens.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "harness.h"

using namespace pmo::ui;
using t8test::Harness;
using t8test::Rect;

namespace {

class SingleChoiceHost final : public AudioMidiHost {
 public:
  std::vector<AudioMidiRow> rows() const override {
    return {{"device", AudioMidiRowKind::Devices, "OUTPUT DEVICE:", {{"only", "ONLY DEVICE"}}, "only"}};
  }
  bool select(const AudioMidiRow&, const AudioMidiOption& option, std::string& error) override {
    ++select_calls;
    last_option = option.id;
    error.clear();
    return true;
  }
  std::string error() const override { return {}; }
  int select_calls = 0;
  std::string last_option;
};

}

TEST_CASE("app settings: picking the already shown host entry still selects it") {
  Harness h(800, 600);
  AppSettings settings;
  SingleChoiceHost audio;
  AppSettingsPanelState state;
  AppSettingsPanelResult result;
  const Rect rect{24.0f, 24.0f, 280.0f, 560.0f};
  const Rect viewport{0.0f, 0.0f, 800.0f, 600.0f};
  h.set_scene([&] {
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(rect.x0, rect.y0), ImVec2(rect.x1, rect.y1),
                                              to_u32(h.theme().colors().color.panel));
    result = draw_app_settings("settings/app", rect, viewport, HostMode::Standalone, settings, &audio, state,
                               h.theme(), h.fonts());
  });
  h.settle();
  REQUIRE(h.has("settings/app/device"));
  h.click("settings/app/device");
  REQUIRE(h.has("settings/app/device/popup"));
  REQUIRE(h.has("settings/app/device/option/0"));
  h.click("settings/app/device/option/0");
  CHECK(audio.select_calls == 1);
  CHECK(audio.last_option == "only");
}
