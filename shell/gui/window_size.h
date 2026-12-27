// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace pmo::gui {

struct WindowSize {
  uint32_t width = 0;
  uint32_t height = 0;
  bool operator==(const WindowSize&) const = default;
};

inline constexpr WindowSize kDefaultWindow{1280, 800};
inline constexpr WindowSize kMinimumWindow{900, 600};

WindowSize at_least_minimum(WindowSize size);
WindowSize load_window_size(bool standalone);
bool save_window_size(bool standalone, WindowSize size);

}
