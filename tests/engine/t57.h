// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <vector>

namespace t57 {
inline std::atomic<long> prepares{0};
inline std::atomic<long> live{0};
inline std::atomic<int> last_prepared{0};
inline std::array<float, 8192> tap{};
struct NoteInRecord {
  float pitch = 0.0f;
  float gate = 0.0f;
  float pressure = 0.0f;
  float slide = 0.0f;
};
struct NoteInLog {
  std::vector<NoteInRecord> lanes;
};
inline NoteInLog* note_in_log = nullptr;
}
