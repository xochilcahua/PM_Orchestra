// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/placement.h>

#include <patchbay/module_box.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace pmo::ui {

namespace {

constexpr float kGap = 24.0f;
constexpr float kColumnGap = 48.0f;
constexpr float kRowGap = 32.0f;
constexpr float kFirstX = 72.0f;
constexpr float kFirstY = 72.0f;
constexpr float kMoveGap = 12.0f;

float step_down(float v, float step) { return std::floor(v / step) * step; }
float step_near(float v, float step) { return std::round(v / step) * step; }

Rect reserved_rect(const PatchModule& m, const Registry& registry) {
  const CanvasSize size = module_reserved_size(m, registry);
  const float x = float(m.pos[0]);
  const float y = float(m.pos[1]);
  return {x, y, x + size.width, y + size.height};
}

bool closer_than(const Rect& a, const Rect& b, float gap) {
  return a.x0 < b.x1 + gap && b.x0 < a.x1 + gap && a.y0 < b.y1 + gap && b.y0 < a.y1 + gap;
}

bool within(const Rect& inner, const Rect& outer) {
  return inner.x0 >= outer.x0 && inner.x1 <= outer.x1 && inner.y0 >= outer.y0 && inner.y1 <= outer.y1;
}

CanvasPoint free_place(CanvasSize size, CanvasPoint wanted, const std::vector<Rect>& taken, const Rect& preferred,
                       float step) {
  const CanvasPoint start{step_near(wanted.x, step), step_near(wanted.y, step)};
  std::vector<float> xs{start.x};
  std::vector<float> ys{start.y};
  for (const Rect& r : taken) {
    for (const float x : {step_down(r.x0 - kGap - size.width, step), step_up(r.x1 + kGap, step)})
      xs.push_back(x);
    for (const float y : {step_down(r.y0 - kGap - size.height, step), step_up(r.y1 + kGap, step)})
      ys.push_back(y);
  }
  const auto nearest_first = [](std::vector<float>& values, float from) {
    std::sort(values.begin(), values.end(),
              [from](float a, float b) { return std::pair(std::abs(a - from), a) < std::pair(std::abs(b - from), b); });
    values.erase(std::unique(values.begin(), values.end()), values.end());
  };
  nearest_first(xs, start.x);
  nearest_first(ys, start.y);
  CanvasPoint best = start;
  bool best_preferred = false;
  float best_distance = std::numeric_limits<float>::max();
  for (const float x : xs)
    for (const float y : ys) {
      const Rect at{x, y, x + size.width, y + size.height};
      const bool shown = within(at, preferred);
      const float distance = std::hypot(x - start.x, y - start.y);
      if (best_preferred && !shown) continue;
      if (shown == best_preferred && distance >= best_distance) continue;
      const bool free =
          std::none_of(taken.begin(), taken.end(), [&](const Rect& o) { return closer_than(at, o, kGap - 1.0f); });
      if (!free) continue;
      best = {x, y};
      best_preferred = shown;
      best_distance = distance;
    }
  return best;
}

struct Span {
  float lo = 0.0f;
  float hi = 0.0f;
};

float nearest_free_on_line(std::vector<Span>& blocked, float wanted, float origin, float step) {
  float up = origin + step_near(wanted - origin, step);
  float down = up;
  std::sort(blocked.begin(), blocked.end(), [](const Span& a, const Span& b) { return a.lo < b.lo; });
  for (const Span& s : blocked)
    if (up > s.lo && up < s.hi) up = origin + step_up(s.hi - origin, step);
  std::sort(blocked.begin(), blocked.end(), [](const Span& a, const Span& b) { return a.hi > b.hi; });
  for (const Span& s : blocked)
    if (down > s.lo && down < s.hi) down = origin + step_down(s.lo - origin, step);
  return std::abs(down - wanted) < std::abs(up - wanted) ? down : up;
}

}

float step_up(float value, float step) { return std::ceil(value / step) * step; }

CanvasPoint nearest_free_offset(const std::vector<Rect>& block, const std::vector<Rect>& others, CanvasPoint wanted,
                                CanvasPoint anchor, float step) {
  const CanvasPoint origin{-anchor.x, -anchor.y};
  std::vector<Rect> blocked;
  for (const Rect& b : block)
    for (const Rect& o : others)
      blocked.push_back({o.x0 - kMoveGap - b.x1, o.y0 - kMoveGap - b.y1, o.x1 + kMoveGap - b.x0,
                         o.y1 + kMoveGap - b.y0});
  std::vector<float> xs{origin.x + step_near(wanted.x - origin.x, step)};
  for (const Rect& r : blocked) {
    xs.push_back(origin.x + step_down(r.x0 - origin.x, step));
    xs.push_back(origin.x + step_up(r.x1 - origin.x, step));
  }
  std::sort(xs.begin(), xs.end(), [&](float a, float b) {
    return std::pair(std::abs(a - wanted.x), a) < std::pair(std::abs(b - wanted.x), b);
  });
  CanvasPoint best = wanted;
  float best_distance = std::numeric_limits<float>::max();
  std::vector<Span> spans;
  for (const float x : xs) {
    if (std::abs(x - wanted.x) >= best_distance) break;
    spans.clear();
    for (const Rect& r : blocked)
      if (x > r.x0 && x < r.x1) spans.push_back({r.y0, r.y1});
    const float y = nearest_free_on_line(spans, wanted.y, origin.y, step);
    const float distance = std::hypot(x - wanted.x, y - wanted.y);
    if (distance >= best_distance) continue;
    best = {x, y};
    best_distance = distance;
  }
  return best;
}

CanvasSize module_reserved_size(const PatchModule& module, const Registry& registry) {
  CanvasSize reserved{};
  const RegistryEntry* entry = registry.find(module.type);
  if (entry == nullptr || entry->info == nullptr) return reserved;
  for (const ModuleDensity density : {ModuleDensity::Expanded, ModuleDensity::Compact, ModuleDensity::Minimal}) {
    const CanvasSize size = module_box_size(module, *entry->info, density);
    reserved.width = std::max(reserved.width, size.width);
    reserved.height = std::max(reserved.height, size.height);
  }
  return reserved;
}

void place_columns(Patch& patch, const std::vector<std::vector<uint32_t>>& columns, const Registry& registry) {
  float x = kFirstX;
  for (const std::vector<uint32_t>& column : columns) {
    float y = kFirstY;
    float width = 0.0f;
    for (const uint32_t id : column)
      for (PatchModule& m : patch.modules) {
        if (m.id != id) continue;
        m.pos = {double(x), double(y)};
        const CanvasSize size = module_reserved_size(m, registry);
        y = step_up(y + size.height + kRowGap, kCanvasGridMinor);
        width = std::max(width, size.width);
      }
    x = step_up(x + width + kColumnGap, kCanvasGridMinor);
  }
}

void move_clear_of_others(Patch& patch, const std::set<uint32_t>& group, const Registry& registry, float step) {
  std::vector<Rect> others;
  std::vector<Rect> own;
  for (const PatchModule& m : patch.modules)
    (group.contains(m.id) ? own : others).push_back(reserved_rect(m, registry));
  float down = 0.0f;
  bool moved = true;
  while (moved) {
    moved = false;
    for (const Rect& r : own)
      for (const Rect& o : others) {
        const Rect at{r.x0, r.y0 + down, r.x1, r.y1 + down};
        if (!closer_than(at, o, 0.0f)) continue;
        down = step_up(o.y1 + kGap - r.y0, step);
        moved = true;
      }
  }
  for (PatchModule& m : patch.modules)
    if (group.contains(m.id)) m.pos[1] += double(down);
}

CanvasPoint nearest_free_place(const Patch& patch, const Registry& registry, std::string_view type,
                               CanvasPoint wanted, float step) {
  PatchModule probe;
  probe.type = std::string(type);
  const CanvasSize size = module_reserved_size(probe, registry);
  std::vector<Rect> taken;
  for (const PatchModule& m : patch.modules) taken.push_back(reserved_rect(m, registry));
  constexpr float kFar = std::numeric_limits<float>::max();
  return free_place(size, wanted, taken, {-kFar, -kFar, kFar, kFar}, step);
}

void place_group_free(Patch& patch, const std::set<uint32_t>& group, const Registry& registry, const Rect& preferred,
                      float step) {
  std::vector<Rect> taken;
  constexpr float kFar = std::numeric_limits<float>::max();
  Rect whole{kFar, kFar, -kFar, -kFar};
  for (const PatchModule& m : patch.modules) {
    const Rect r = reserved_rect(m, registry);
    if (!group.contains(m.id)) {
      taken.push_back(r);
      continue;
    }
    whole = {std::min(whole.x0, r.x0), std::min(whole.y0, r.y0), std::max(whole.x1, r.x1), std::max(whole.y1, r.y1)};
  }
  if (whole.x1 <= whole.x0 || whole.y1 <= whole.y0) return;
  const CanvasPoint at = free_place({whole.w(), whole.h()}, {whole.x0, whole.y0}, taken, preferred, step);
  for (PatchModule& m : patch.modules)
    if (group.contains(m.id)) m.pos = {m.pos[0] + double(at.x - whole.x0), m.pos[1] + double(at.y - whole.y0)};
}

}
