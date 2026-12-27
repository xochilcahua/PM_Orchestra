// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <graphics/graphic.h>
#include <graphics/meter_view.h>
#include <graphics/scope_view.h>
#include <pmo/patch.h>
#include <pmo/tap.h>

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace pmo::ui {

struct WatchedTap {
  uint32_t module = 0;
  TapKind kind = TapKind::Scope;
  bool bypassed = false;
  bool held = false;
};

class TapViewStore {
 public:
  TapViewStore() = default;
  ~TapViewStore();
  TapViewStore(const TapViewStore&) = delete;
  TapViewStore& operator=(const TapViewStore&) = delete;

  void set_hub(std::shared_ptr<TapHub> hub);
  const std::shared_ptr<TapHub>& hub() const { return hub_; }

  void sync_watched(const std::vector<WatchedTap>& visible);
  void clear_watched();
  bool is_shown(uint32_t module) const;
  bool has_pending() const;

  void draw_scope(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const Rect& frame,
                  float scale, const PatchModule& module, const ModuleInfo& info,
                  GraphicDetail detail);
  bool draw_meter(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const Rect& frame,
                  float scale, const PatchModule& module, const ModuleInfo& info,
                  GraphicDetail detail, double now_seconds, bool input_blocked);

 private:
  struct ScopeState {
    uint64_t generation = 0;
    uint64_t last_read = 0;
    uint64_t seen_write_pos = 0;
    uint32_t max_window = 0;
    std::vector<float> ring;
    std::vector<float> snapshot;
    std::vector<float> scratch;
    std::vector<ScopeColumn> columns;
    size_t ring_count = 0;
    size_t snapshot_count = 0;
    bool hold_active = false;
    bool has_bad = false;
    double sample_rate = 48000.0;
    double snapshot_rate = 48000.0;
  };

  struct MeterState {
    uint64_t generation = 0;
    uint64_t seen_seq = 0;
    MeterReading reading{};
    MeterHoldState hold{};
    double last_time = -1.0;
    int last_imgui_frame = -1;
    int frame_draw_index = 0;
    bool dirty = false;
  };

  struct WatchedEntry {
    TapKind kind = TapKind::Scope;
    bool bypassed = false;
    bool held = false;
    std::weak_ptr<TapSlot> slot;
  };

  ScopeState& scope_state(uint32_t module);
  MeterState& meter_state(uint32_t module);
  void reset_scope(ScopeState& state, const TapSlot& slot);
  void pull_scope(ScopeState& state, const TapSlot& slot);

  std::shared_ptr<TapHub> hub_;
  std::map<uint32_t, WatchedEntry> watched_;
  std::map<uint32_t, ScopeState> scopes_;
  std::map<uint32_t, MeterState> meters_;
};

}
