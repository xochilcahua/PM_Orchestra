// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/tap_views.h>

#include <pmo/gui/ui.h>
#include <tad/fill.h>
#include <tad/focus.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

namespace pmo::ui {

namespace {

constexpr float kPadX = 5.0f;
constexpr float kPadY = 4.0f;
constexpr float kHeaderFont = 9.0f;
constexpr float kScopeHeaderH = 13.0f;
constexpr float kTraceWidth = 1.5f;
constexpr float kBadgePadX = 3.0f;
constexpr float kBadgeGap = 3.0f;
constexpr float kMeterBarH = 12.0f;
constexpr float kMeterRowGap = 4.0f;
constexpr float kMeterTextH = 13.0f;

Color faded(Color c, float alpha) {
  c.a = uint8_t(std::lround(float(c.a) * alpha));
  return c;
}

float param_of(const PatchModule& module, const ModuleInfo& info, std::string_view id) {
  const auto it = module.params.find(std::string(id));
  if (it != module.params.end()) return float(it->second);
  for (const ParamInfo& p : info.params)
    if (id == p.id) return p.def;
  return 0.0f;
}

float text_width(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

float draw_badge_right(ImDrawList* dl, ImFont* font, float font_size, float right_x, float top_y,
                       float height, float scale, const char* text, Color bg, Color fg,
                       const char* widget_name) {
  const float tw = text_width(font, font_size, text);
  const float pad_x = kBadgePadX * scale;
  const float bw = tw + 2.0f * pad_x;
  const Rect r{right_x - bw, top_y, right_x, top_y + height};
  fill::rect(dl, r.x0, r.y0, r.x1, r.y1, bg);
  if (font != nullptr) {
    const float ty = r.y0 + (r.h() - font_size) * 0.5f;
    dl->AddText(font, font_size, ImVec2(r.x0 + pad_x, ty), to_u32(fg), text);
  }
  if (widget_name != nullptr) pmo::gui::name_rect(widget_name, r);
  return r.x0;
}

void flush_polyline(ImDrawList* dl, std::vector<ImVec2>& pts, ImU32 color, float width) {
  if (pts.size() >= 2) {
    dl->AddPolyline(pts.data(), int(pts.size()), color, ImDrawFlags_None, width);
  } else if (pts.size() == 1) {
    const float half = std::max(0.5f, width * 0.5f);
    fill::rect(dl, pts[0].x - half, pts[0].y - half, pts[0].x + half, pts[0].y + half, color);
  }
  pts.clear();
}

}

TapViewStore::~TapViewStore() { clear_watched(); }

void TapViewStore::set_hub(std::shared_ptr<TapHub> hub) {
  if (hub_ == hub) return;
  clear_watched();
  scopes_.clear();
  meters_.clear();
  hub_ = std::move(hub);
}

void TapViewStore::clear_watched() {
  for (auto& [id, entry] : watched_) {
    (void)id;
    if (const std::shared_ptr<TapSlot> slot = entry.slot.lock()) slot->set_watched(false);
  }
  watched_.clear();
}

void TapViewStore::sync_watched(const std::vector<WatchedTap>& visible) {
  std::map<uint32_t, WatchedEntry> next;
  for (const WatchedTap& item : visible) {
    const std::shared_ptr<TapSlot> slot = hub_ ? hub_->find(item.module, item.kind) : nullptr;
    if (slot) slot->set_watched(!item.bypassed);
    WatchedEntry entry;
    entry.kind = item.kind;
    entry.bypassed = item.bypassed;
    entry.held = item.held;
    entry.slot = slot;
    next[item.module] = std::move(entry);
  }
  for (const auto& [id, prev] : watched_) {
    const std::shared_ptr<TapSlot> prev_slot = prev.slot.lock();
    if (!prev_slot) continue;
    const auto it = next.find(id);
    if (it == next.end() || it->second.slot.lock().get() != prev_slot.get()) {
      prev_slot->set_watched(false);
    }
  }
  watched_ = std::move(next);
  std::erase_if(scopes_, [&](const auto& pair) { return !watched_.contains(pair.first); });
  std::erase_if(meters_, [&](const auto& pair) { return !watched_.contains(pair.first); });
}

bool TapViewStore::is_shown(uint32_t module) const { return watched_.contains(module); }

bool TapViewStore::has_pending() const {
  if (!hub_ || watched_.empty()) return false;
  for (const auto& [id, entry] : watched_) {
    if (entry.bypassed) continue;
    const std::shared_ptr<TapSlot> slot = hub_->find(id, entry.kind);
    if (!slot) continue;
    if (entry.kind == TapKind::Scope) {
      const auto it = scopes_.find(id);
      if (it == scopes_.end()) return true;
      if (it->second.generation != slot->generation()) return true;
      if (entry.held) continue;
      if (it->second.seen_write_pos != slot->write_pos()) return true;
    } else {
      const auto it = meters_.find(id);
      if (it == meters_.end()) return true;
      if (it->second.dirty) return true;
      if (it->second.generation != slot->generation()) return true;
      if (it->second.hold.remaining_seconds > 0.0) return true;
      MeterReading probe{};
      if (slot->read_meter(probe, false) && probe.seq != it->second.seen_seq &&
          (probe.frames > 0u || probe.bad_count > 0u))
        return true;
    }
  }
  return false;
}

TapViewStore::ScopeState& TapViewStore::scope_state(uint32_t module) { return scopes_[module]; }

TapViewStore::MeterState& TapViewStore::meter_state(uint32_t module) { return meters_[module]; }

void TapViewStore::reset_scope(ScopeState& state, const TapSlot& slot) {
  state.generation = slot.generation();
  state.last_read = 0;
  state.seen_write_pos = 0;
  state.ring_count = 0;
  state.sample_rate = slot.internal_rate() > 0.0 ? slot.internal_rate() : 48000.0;
  const uint32_t max_win = slot.max_window();
  if (state.max_window != max_win) {
    state.max_window = max_win;
    state.ring.assign(max_win, 0.0f);
    state.scratch.assign(max_win, 0.0f);
  }
  if (!state.hold_active) {
    state.snapshot_count = 0;
    state.has_bad = false;
    state.snapshot_rate = state.sample_rate;
    if (state.snapshot.size() != max_win) state.snapshot.assign(max_win, 0.0f);
  }
}

void TapViewStore::pull_scope(ScopeState& state, const TapSlot& slot) {
  if (state.max_window == 0u || state.scratch.empty()) return;
  uint64_t out_start = 0;
  bool torn = false;
  const uint32_t got = slot.read_scope(state.last_read, state.scratch.data(), state.max_window,
                                       out_start, torn);
  if (torn || got == 0u) return;
  const size_t n = size_t(got);
  const size_t cap = size_t(state.max_window);
  if (out_start > state.seen_write_pos || n >= cap) {
    const size_t take = std::min(n, cap);
    std::memcpy(state.ring.data(), state.scratch.data() + (n - take), take * sizeof(float));
    state.ring_count = take;
  } else if (state.ring_count + n <= cap) {
    std::memcpy(state.ring.data() + state.ring_count, state.scratch.data(), n * sizeof(float));
    state.ring_count += n;
  } else {
    const size_t keep = cap - n;
    const size_t drop = state.ring_count - keep;
    std::memmove(state.ring.data(), state.ring.data() + drop, keep * sizeof(float));
    std::memcpy(state.ring.data() + keep, state.scratch.data(), n * sizeof(float));
    state.ring_count = cap;
  }
  state.seen_write_pos = state.last_read;
}

void TapViewStore::draw_scope(ImDrawList* dl, const Theme& theme, const FontSet& fonts,
                              const Rect& frame, float scale, const PatchModule& module,
                              const ModuleInfo& info, GraphicDetail detail) {
  const ColorTokens& col = theme.colors().color;
  const bool bypassed = module.bypass.value_or(false);
  const double time_s = double(param_of(module, info, "time"));
  const int trig_idx = std::clamp(int(std::lround(param_of(module, info, "trigger"))), 0, 3);
  const auto trigger = ScopeTrigger(trig_idx);
  const float level = param_of(module, info, "level");
  const float v_scale = std::max(0.01f, param_of(module, info, "scale"));
  const bool hold = int(std::lround(param_of(module, info, "hold"))) != 0;

  const std::string prefix = "patchbay/box/" + std::to_string(module.id) + "/scope";
  ScopeState& state = scope_state(module.id);
  const std::shared_ptr<TapSlot> slot = hub_ ? hub_->find(module.id, TapKind::Scope) : nullptr;
  if (slot) {
    if (state.generation != slot->generation()) {
      state.hold_active = hold && state.hold_active;
      reset_scope(state, *slot);
    }
    if (!bypassed) {
      if (hold && !state.hold_active) {
        pull_scope(state, *slot);
        state.snapshot_count = state.ring_count;
        state.snapshot_rate = state.sample_rate;
        if (state.snapshot.size() < state.snapshot_count) state.snapshot.resize(state.max_window);
        if (state.snapshot_count > 0 && state.snapshot.size() >= state.snapshot_count) {
          std::memcpy(state.snapshot.data(), state.ring.data(),
                      state.snapshot_count * sizeof(float));
        }
        state.hold_active = true;
      } else if (!hold) {
        state.hold_active = false;
        pull_scope(state, *slot);
      }
    } else {
      state.hold_active = hold;
    }
  } else {
    state.hold_active = hold;
  }

  const float pad_x = kPadX * scale;
  const float pad_y = kPadY * scale;
  const float header_h = detail == GraphicDetail::Full ? kScopeHeaderH * scale : 0.0f;
  const Rect plot{frame.x0 + pad_x, frame.y0 + pad_y + header_h, frame.x1 - pad_x,
                  frame.y1 - pad_y};
  pmo::gui::name_rect((prefix + "/graph").c_str(), plot);

  dl->PushClipRect({frame.x0 - 1.0f, frame.y0 - 1.0f}, {frame.x1 + 1.0f, frame.y1 + 1.0f}, true);
  const float hairline = std::max(1.0f, scale);
  if (detail != GraphicDetail::Outline) {
    fill::rect(dl, frame.x0, frame.y0, frame.x1, frame.y1, col.bg);
    fill::outline(dl, frame, col.border_subtle, scale);
    if (plot.h() > 2.0f && plot.w() > 2.0f) {
      const float fracs[5] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
      for (int i = 0; i < 5; ++i) {
        const float y = std::round(plot.y1 - fracs[i] * plot.h());
        const Color gc = i == 2 ? col.border_subtle : faded(col.border_subtle, 0.45f);
        fill::rect(dl, plot.x0, y, plot.x1, y + hairline, gc);
      }
      if (trigger != ScopeTrigger::Free) {
        const float tx = std::round(plot.x0 + 0.1f * plot.w());
        fill::rect(dl, tx, plot.y0, tx + hairline, plot.y1, faded(col.accent, 0.45f));
      }
    }
  }

  const std::span<const float> source =
      state.hold_active ? std::span<const float>(state.snapshot.data(), state.snapshot_count)
                        : std::span<const float>(state.ring.data(), state.ring_count);
  const double active_rate = state.hold_active ? state.snapshot_rate : state.sample_rate;
  const uint32_t max_win = state.hold_active
                               ? uint32_t(std::max<size_t>(1, state.snapshot_count))
                               : (state.max_window > 0u ? state.max_window
                                                        : uint32_t(std::max<size_t>(1, source.size())));
  const uint32_t wanted_frames = scope_window_frames(time_s, active_rate, max_win);
  bool has_bad = false;
  if (!source.empty() && wanted_frames > 0u && plot.w() > 1.0f && plot.h() > 1.0f) {
    const ScopeWindow win =
        scope_choose_window(source, wanted_frames, trigger, level, active_rate);
    const std::span<const float> shown = source.subspan(win.start, win.count);
    const int plot_w = std::max(1, int(std::lround(plot.w())));
    const ImU32 trace_col = to_u32(bypassed ? col.ink_muted : col.accent);
    const ImU32 bad_col = to_u32(col.status_error);
    const float trace_t = std::max(1.0f, kTraceWidth * scale);

    dl->PushClipRect({plot.x0, plot.y0}, {plot.x1, plot.y1}, true);
    if (win.count > size_t(plot_w)) {
      scope_build_columns(shown, v_scale, plot_w, state.columns, has_bad);
      bool have_prev = false;
      float prev_min = 0.0f;
      float prev_max = 0.0f;
      for (int i = 0; i < plot_w; ++i) {
        const ScopeColumn& c = state.columns[size_t(i)];
        const float x = plot.x0 + float(i);
        if (c.has_bad) {
          fill::rect(dl, x, plot.y0, x + hairline, plot.y1, bad_col);
        }
        if (c.has_value) {
          float lo = c.y_min;
          float hi = c.y_max;
          if (have_prev) {
            if (prev_max < lo) lo = prev_max;
            if (prev_min > hi) hi = prev_min;
          }
          const float y0 = plot.y1 - hi * plot.h();
          const float y1 = std::max(y0 + hairline, plot.y1 - lo * plot.h());
          fill::rect(dl, x, y0, x + hairline, y1, trace_col);
          prev_min = c.y_min;
          prev_max = c.y_max;
          have_prev = true;
        } else {
          have_prev = false;
        }
      }
    } else {
      std::vector<ImVec2> seg;
      seg.reserve(shown.size());
      const float x_denom = float(std::max<size_t>(1, shown.size() - 1));
      const float bad_denom =
          shown.size() == size_t(wanted_frames) ? float(std::max<uint32_t>(1u, wanted_frames)) : x_denom;
      for (size_t i = 0; i < shown.size(); ++i) {
        const float sample = shown[i];
        if (!scope_is_finite(sample)) {
          has_bad = true;
          flush_polyline(dl, seg, trace_col, trace_t);
          const float bx = plot.x0 + (shown.size() > 1 ? float(i) / bad_denom : 0.0f) * plot.w();
          fill::rect(dl, bx, plot.y0, bx + hairline, plot.y1, bad_col);
          continue;
        }
        const float px = plot.x0 + (shown.size() > 1 ? float(i) / x_denom : 0.0f) * plot.w();
        const float py = plot.y1 - scope_normalize_y(sample, v_scale) * plot.h();
        seg.push_back(ImVec2(px, py));
      }
      flush_polyline(dl, seg, trace_col, trace_t);
    }
    dl->PopClipRect();
  } else if (detail == GraphicDetail::Outline) {
    const float y = std::round(plot.y1 - scope_normalize_y(0.0f, v_scale) * plot.h());
    fill::rect(dl, plot.x0, y, plot.x1, y + hairline, col.ink_muted);
  }
  state.has_bad = has_bad;

  if (detail == GraphicDetail::Full) {
    const float font_size = kHeaderFont * scale;
    const float top_y = frame.y0 + 2.0f * scale;
    const float badge_h = 10.0f * scale;
    float badge_right = frame.x1 - pad_x;
    bool drew_badge = false;
    Rect badge_union{badge_right, top_y, badge_right, top_y + badge_h};
    auto add_badge = [&](const char* text, Color bg, Color fg) {
      const float left = draw_badge_right(dl, fonts.mono_bold, font_size * 0.9f, badge_right, top_y,
                                          badge_h, scale, text, bg, fg, nullptr);
      if (!drew_badge) {
        badge_union = {left, top_y, badge_right, top_y + badge_h};
        drew_badge = true;
      } else {
        badge_union.x0 = std::min(badge_union.x0, left);
      }
      badge_right = left - kBadgeGap * scale;
    };
    if (state.has_bad) add_badge("NaN", col.status_error, strongest_ink_on(col.status_error));
    if (bypassed) add_badge("BYPASSED", col.border_subtle, col.ink_muted);
    if (state.hold_active) add_badge("HELD", col.badge_bg, col.badge_text);
    if (drew_badge) pmo::gui::name_rect((prefix + "/badge").c_str(), badge_union);

    const std::string header = scope_time_text(time_s) + "  " + scope_scale_text(v_scale) + "  " +
                               scope_trigger_label(trigger);
    if (fonts.mono != nullptr) {
      dl->PushClipRect({frame.x0 + pad_x, top_y}, {badge_right, top_y + badge_h + 2.0f * scale},
                       true);
      dl->AddText(fonts.mono, font_size, ImVec2(frame.x0 + pad_x, top_y), to_u32(col.ink_muted),
                  header.c_str());
      dl->PopClipRect();
    }
  }
  dl->PopClipRect();
}

bool TapViewStore::draw_meter(ImDrawList* dl, const Theme& theme, const FontSet& fonts,
                              const Rect& frame, float scale, const PatchModule& module,
                              const ModuleInfo& info, GraphicDetail detail, double now_seconds,
                              bool input_blocked) {
  const ColorTokens& col = theme.colors().color;
  const bool bypassed = module.bypass.value_or(false);
  const int scale_idx = std::clamp(int(std::lround(param_of(module, info, "scale"))), 0, 1);
  const auto meter_scale = MeterScale(scale_idx);
  const double hold_seconds = std::max(0.0, double(param_of(module, info, "hold")));

  const std::string prefix = "patchbay/box/" + std::to_string(module.id) + "/meter";
  MeterState& state = meter_state(module.id);
  const int imgui_frame = ImGui::GetFrameCount();
  if (state.last_imgui_frame != imgui_frame) {
    state.last_imgui_frame = imgui_frame;
    state.frame_draw_index = 0;
  } else {
    ++state.frame_draw_index;
  }
  state.dirty = false;
  const std::shared_ptr<TapSlot> slot = hub_ ? hub_->find(module.id, TapKind::Meter) : nullptr;
  if (slot) {
    if (state.generation != slot->generation()) {
      state.generation = slot->generation();
      state.seen_seq = 0;
      state.reading = {};
      state.hold = {};
      state.last_time = now_seconds;
    }
    const double dt = state.last_time >= 0.0 ? std::max(0.0, now_seconds - state.last_time) : 0.0;
    state.last_time = now_seconds;
    if (!bypassed) {
      MeterReading reading{};
      if (slot->read_meter(reading, false) && reading.seq != state.seen_seq &&
          (reading.frames > 0u || reading.bad_count > 0u)) {
        MeterReading acked{};
        if (slot->read_meter(acked, true)) {
          state.reading = acked;
          state.seen_seq = acked.seq;
          meter_update_hold(state.hold, acked.peak, hold_seconds, dt, acked.bad_count);
        }
      } else if (hold_seconds <= 0.0) {
        state.hold.hold_peak = 0.0f;
        state.hold.remaining_seconds = 0.0;
      } else if (state.hold.remaining_seconds > 0.0) {
        state.hold.remaining_seconds = std::min(state.hold.remaining_seconds, hold_seconds);
        if (state.hold.remaining_seconds > dt) {
          state.hold.remaining_seconds -= dt;
        } else {
          state.hold.remaining_seconds = 0.0;
          state.hold.hold_peak = 0.0f;
        }
      }
    }
  } else {
    state.last_time = now_seconds;
  }

  const float pad_x = kPadX * scale;
  const float pad_y = kPadY * scale;
  const float bar_h = kMeterBarH * scale;
  const float row_gap = kMeterRowGap * scale;
  const float text_h = kMeterTextH * scale;
  const Rect bar{frame.x0 + pad_x, frame.y0 + pad_y + scale, frame.x1 - pad_x,
                 frame.y0 + pad_y + scale + bar_h};
  pmo::gui::name_rect((prefix + "/bar").c_str(), bar);

  const float peak = bypassed ? 0.0f : state.reading.peak;
  const float rms = bypassed ? 0.0f : state.reading.rms;
  const float last = bypassed ? 0.0f : state.reading.last;
  const bool clipping = !bypassed && meter_is_clipping(peak);
  const bool bad = !bypassed && state.hold.bad_count > 0u;

  dl->PushClipRect({frame.x0 - 1.0f, frame.y0 - 1.0f}, {frame.x1 + 1.0f, frame.y1 + 1.0f}, true);
  if (detail != GraphicDetail::Outline) {
    fill::rect(dl, frame.x0, frame.y0, frame.x1, frame.y1, col.bg);
    fill::outline(dl, frame, col.border_subtle, scale);
  }
  fill::rect(dl, bar.x0, bar.y0, bar.x1, bar.y1, col.border_subtle);
  const float peak_w = bar.w() * meter_bar_fraction(peak, meter_scale);
  const float rms_w = bar.w() * meter_bar_fraction(rms, meter_scale);
  if (peak_w > 0.0f) {
    const Color pk_col = clipping ? col.status_error : col.ink_muted;
    fill::rect(dl, bar.x0, bar.y0, bar.x0 + peak_w, bar.y1, pk_col);
  }
  if (rms_w > 0.0f) {
    const Color rms_col = clipping ? col.status_error : col.ink;
    fill::rect(dl, bar.x0, bar.y0, bar.x0 + rms_w, bar.y1, rms_col);
  }
  if (!bypassed && hold_seconds > 0.0 && state.hold.hold_peak > 0.0f) {
    const float hx = bar.x0 + bar.w() * meter_bar_fraction(state.hold.hold_peak, meter_scale);
    const float tick_w = std::max(1.0f, 1.5f * scale);
    const Rect hold_rect{hx - tick_w * 0.5f, bar.y0 - scale, hx + tick_w * 0.5f, bar.y1 + scale};
    const Color hold_col = meter_is_clipping(state.hold.hold_peak) ? col.status_error : col.accent;
    fill::rect(dl, hold_rect.x0, hold_rect.y0, hold_rect.x1, hold_rect.y1, hold_col);
    pmo::gui::name_rect((prefix + "/hold").c_str(), hold_rect);
  }

  bool consumed = false;
  if (detail == GraphicDetail::Full) {
    const float font_size = kHeaderFont * scale;
    const float row2_y = bar.y1 + row_gap + scale;
    const float row3_y = row2_y + text_h + row_gap;

    const std::string pk_text = "PK " + meter_format_level(peak, meter_scale);
    const std::string rms_text = "RMS " + meter_format_level(rms, meter_scale);
    const float pk_w = text_width(fonts.mono, font_size, pk_text);
    const float rms_w_txt = text_width(fonts.mono, font_size, rms_text);
    const Rect pk_rect{bar.x0, row2_y, bar.x0 + pk_w, row2_y + text_h};
    const Rect rms_rect{bar.x1 - rms_w_txt, row2_y, bar.x1, row2_y + text_h};
    pmo::gui::name_rect((prefix + "/peak").c_str(), pk_rect);
    pmo::gui::name_rect((prefix + "/rms").c_str(), rms_rect);
    if (fonts.mono != nullptr) {
      dl->AddText(fonts.mono, font_size, ImVec2(pk_rect.x0, row2_y + (text_h - font_size) * 0.5f),
                  to_u32(clipping ? col.status_error : col.ink), pk_text.c_str());
      dl->AddText(fonts.mono, font_size, ImVec2(rms_rect.x0, row2_y + (text_h - font_size) * 0.5f),
                  to_u32(col.ink_muted), rms_text.c_str());
    }

    const float badge_h = text_h - scale;
    const float badge_y = row3_y + 0.5f * scale;
    const char* reset_text = "RST";
    const float reset_w = text_width(fonts.mono_bold, font_size * 0.9f, reset_text) +
                          2.0f * (kBadgePadX + 1.0f) * scale;
    const Rect reset_rect{bar.x1 - reset_w, badge_y, bar.x1, badge_y + badge_h};
    const std::string reset_name = prefix + "/reset";
    pmo::gui::name_rect(reset_name.c_str(), reset_rect);
    ImGui::PushID(reset_name.c_str());
    ImGui::PushID(state.frame_draw_index);
    if (input_blocked) ImGui::BeginDisabled();
    ImGui::SetCursorScreenPos(ImVec2(reset_rect.x0, reset_rect.y0));
    const bool pressed = ImGui::InvisibleButton("##reset", ImVec2(reset_rect.w(), reset_rect.h()),
                                                ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered();
    const bool focused = keyboard_focused();
    if (input_blocked) ImGui::EndDisabled();
    ImGui::PopID();
    ImGui::PopID();
    const Color rst_bd = hovered ? col.accent : col.border_subtle;
    const Color rst_fg = hovered ? col.accent : col.ink_muted;
    fill::rect(dl, reset_rect.x0, reset_rect.y0, reset_rect.x1, reset_rect.y1, col.panel);
    fill::outline(dl, reset_rect, rst_bd, scale);
    if (fonts.mono_bold != nullptr) {
      const float rfs = font_size * 0.9f;
      const float tw = text_width(fonts.mono_bold, rfs, reset_text);
      dl->AddText(fonts.mono_bold, rfs,
                  ImVec2(reset_rect.x0 + (reset_rect.w() - tw) * 0.5f,
                         reset_rect.y0 + (reset_rect.h() - rfs) * 0.5f),
                  to_u32(rst_fg), reset_text);
    }
    if (focused) draw_focus_ring(dl, reset_rect, theme);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (reset_rect.contains(mouse.x, mouse.y)) consumed = true;
    if (!input_blocked && pressed) {
      meter_reset_hold(state.hold, state.reading.peak);
      state.reading.bad_count = 0u;
      state.dirty = true;
    }

    float badge_right = reset_rect.x0 - kBadgeGap * scale;
    if (clipping) {
      const std::string clip_name = prefix + "/clip";
      badge_right = draw_badge_right(dl, fonts.mono_bold, font_size * 0.85f, badge_right, badge_y,
                                     badge_h, scale, "CLIP", col.status_error,
                                     strongest_ink_on(col.status_error), clip_name.c_str()) -
                    kBadgeGap * scale;
    }
    if (bad) {
      const std::string bad_name = prefix + "/bad";
      badge_right = draw_badge_right(dl, fonts.mono_bold, font_size * 0.85f, badge_right, badge_y,
                                     badge_h, scale, "NaN/INF", col.status_warning,
                                     strongest_ink_on(col.status_warning), bad_name.c_str()) -
                    kBadgeGap * scale;
    }
    if (bypassed) {
      badge_right = draw_badge_right(dl, fonts.mono_bold, font_size * 0.85f, badge_right, badge_y,
                                     badge_h, scale, "BYPASSED", col.border_subtle, col.ink_muted,
                                     nullptr) -
                    kBadgeGap * scale;
    }

    const std::string val_text = "VAL " + meter_format_value(last);
    const float val_w = text_width(fonts.mono, font_size, val_text);
    const Rect val_rect{bar.x0, row3_y, std::min(bar.x0 + val_w, badge_right), row3_y + text_h};
    pmo::gui::name_rect((prefix + "/value").c_str(), val_rect);
    if (fonts.mono != nullptr && val_rect.w() > 0.0f) {
      dl->PushClipRect({val_rect.x0, val_rect.y0}, {val_rect.x1 + 1.0f, val_rect.y1}, true);
      dl->AddText(fonts.mono, font_size, ImVec2(val_rect.x0, row3_y + (text_h - font_size) * 0.5f),
                  to_u32(col.ink), val_text.c_str());
      dl->PopClipRect();
    }
  }
  dl->PopClipRect();
  return consumed;
}

}
