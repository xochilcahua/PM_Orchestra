// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>

namespace t38 {
inline std::atomic<long> prepares{0};
inline std::atomic<long> resets{0};
inline std::atomic<long> loads{0};
inline std::atomic<long> live{0};
inline std::atomic<float> last_data{0.0f};
}
