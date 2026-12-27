// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/cable_routing.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <queue>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace pmo::ui {

namespace {

constexpr float kBoxPad = 6.0f;
constexpr float kCloseBoxPad = 2.0f;
constexpr float kCloseLane = 4.0f;
constexpr float kBendCost = 32.0f;
constexpr float kCrossingCost = 12.0f;
constexpr float kSharedLine = 0.95f;
constexpr float kOffCentreCost = 1e-4f;
constexpr float kConflictCost = 200.0f;
constexpr float kFirstMargin = 40.0f;
constexpr float kWidestMargin = 1e4f;
constexpr float kLongWay = 1.2f;
constexpr float kLongWayMore = 80.0f;
constexpr float kHabit = 64.0f;
constexpr float kGrazeCost = 8.0f;
constexpr float kSame = 0.01f;
constexpr size_t kRefinedCables = 64;

enum Axis { Horizontal = 0, Vertical = 1 };

struct Segment {
  int axis = Horizontal;
  float fixed = 0.0f;
  float lo = 0.0f;
  float hi = 0.0f;
  bool own = false;
};

struct Range {
  float lo = 0.0f;
  float hi = 0.0f;
};

struct Ends {
  bool valid = false;
  bool feedback = false;
  int source = -1;
  int target = -1;
  CanvasPoint from{};
  CanvasPoint to{};
  float start_x = 0.0f;
  float end_x = 0.0f;
  float shortest_stub = kCableStub;
};

Segment segment_between(CanvasPoint a, CanvasPoint b) {
  if (std::abs(a.y - b.y) <= std::abs(a.x - b.x)) return {Horizontal, a.y, std::min(a.x, b.x), std::max(a.x, b.x)};
  return {Vertical, a.x, std::min(a.y, b.y), std::max(a.y, b.y)};
}

float along(CanvasPoint p, int axis) { return axis == Horizontal ? p.x : p.y; }
float across(CanvasPoint p, int axis) { return axis == Horizontal ? p.y : p.x; }

Range box_range(const Rect& r, int axis) { return axis == Horizontal ? Range{r.x0, r.x1} : Range{r.y0, r.y1}; }

std::vector<float> sorted_unique(std::vector<float> values) {
  std::sort(values.begin(), values.end());
  std::vector<float> out;
  for (const float v : values)
    if (out.empty() || v - out.back() > kSame) out.push_back(v);
  return out;
}

size_t index_of(const std::vector<float>& sorted, float value) {
  size_t best = 0;
  for (size_t i = 1; i < sorted.size(); ++i)
    if (std::abs(sorted[i] - value) < std::abs(sorted[best] - value)) best = i;
  return best;
}

void append_point(std::vector<CanvasPoint>& points, CanvasPoint p) {
  if (!points.empty() && std::abs(points.back().x - p.x) <= kSame && std::abs(points.back().y - p.y) <= kSame) return;
  if (points.size() >= 2) {
    const CanvasPoint a = points[points.size() - 2];
    const CanvasPoint b = points.back();
    const bool same_x = std::abs(a.x - b.x) <= kSame && std::abs(b.x - p.x) <= kSame;
    const bool same_y = std::abs(a.y - b.y) <= kSame && std::abs(b.y - p.y) <= kSame;
    if (same_x || same_y) {
      points.back() = p;
      return;
    }
  }
  points.push_back(p);
}

void cut_loops(std::vector<CanvasPoint>& points) {
  for (size_t i = 0; i + 1 < points.size(); ++i)
    for (size_t j = points.size() - 2; j > i + 1; --j) {
      const Segment a = segment_between(points[i], points[i + 1]);
      const Segment b = segment_between(points[j], points[j + 1]);
      if (a.axis == b.axis || a.fixed < b.lo - kSame || a.fixed > b.hi + kSame || b.fixed < a.lo - kSame ||
          b.fixed > a.hi + kSame)
        continue;
      const CanvasPoint meeting = a.axis == Horizontal ? CanvasPoint{b.fixed, a.fixed} : CanvasPoint{a.fixed, b.fixed};
      std::vector<CanvasPoint> cut;
      for (size_t p = 0; p <= i; ++p) append_point(cut, points[p]);
      append_point(cut, meeting);
      for (size_t p = j + 1; p < points.size(); ++p) append_point(cut, points[p]);
      points = std::move(cut);
      break;
    }
}

struct Line {
  bool ready = false;
  std::vector<uint8_t> wall;
  std::vector<uint8_t> conflict;
  std::vector<uint8_t> graze;
  std::vector<uint8_t> shared;
  std::vector<uint8_t> crossings;
  std::vector<uint8_t> no_corner;
};

enum class Strictness { Clean, Close, MayTouchCables, MayTouchAnything };

struct Spacing {
  float lines = kCableSeparation;
  float corners = kCrossingClearance;
};

Spacing spacing_for(Strictness strictness) {
  if (strictness == Strictness::Clean) return {};
  return {0.5f * kCableSeparation, 0.5f * kCrossingClearance};
}

bool forbids_conflicts(Strictness strictness) {
  return strictness == Strictness::Clean || strictness == Strictness::Close;
}

struct Path {
  std::vector<CanvasPoint> points;
  float length = 0.0f;
  float cost = std::numeric_limits<float>::infinity();
};

float length_of(const std::vector<CanvasPoint>& points) {
  float sum = 0.0f;
  for (size_t i = 1; i < points.size(); ++i)
    sum += std::abs(points[i].x - points[i - 1].x) + std::abs(points[i].y - points[i - 1].y);
  return sum;
}

std::vector<std::pair<int, bool>> shape_of(const std::vector<CanvasPoint>& points) {
  std::vector<std::pair<int, bool>> shape;
  for (size_t i = 1; i < points.size(); ++i) {
    const int axis = segment_between(points[i - 1], points[i]).axis;
    shape.push_back({axis, along(points[i], axis) > along(points[i - 1], axis)});
  }
  return shape;
}

std::vector<CanvasPoint> carried_along(const std::vector<CanvasPoint>& old, const Ends& ends) {
  if (old.size() < 4) return {};
  std::vector<CanvasPoint> now = old;
  const size_t n = now.size();
  const auto near = [](float a, float b) { return std::abs(a - b) <= 3.0f * kCableStub; };
  if (near(old[1].x, old[0].x)) now[1].x = now[2].x = old[1].x + ends.from.x - old[0].x;
  if (near(old[n - 2].x, old[n - 1].x)) now[n - 2].x = now[n - 3].x = old[n - 2].x + ends.to.x - old[n - 1].x;
  now[0] = ends.from;
  now[1].y = ends.from.y;
  now[n - 2].y = ends.to.y;
  now[n - 1] = ends.to;
  for (size_t i = 1; i < n; ++i)
    if (std::abs(now[i].x - now[i - 1].x) > kSame && std::abs(now[i].y - now[i - 1].y) > kSame) return {};
  return shape_of(now) == shape_of(old) ? now : std::vector<CanvasPoint>{};
}

class Grid {
 public:
  Grid(const Ends& ends, const Rect& window, std::vector<Rect> boxes, std::vector<Segment> cables, float pad, Strictness strictness,
       const std::vector<CanvasPoint>& habit)
      : ends_(ends), boxes_(std::move(boxes)), cables_(std::move(cables)), pad_(pad), strictness_(strictness),
        spacing_(spacing_for(strictness)) {
    mid_x_ = 0.5f * (ends.start_x + ends.end_x);
    collect_coordinates(habit);
    keep_within(coords_[Horizontal], window.x0, window.x1);
    keep_within(coords_[Vertical], window.y0, window.y1);
    std::sort(cables_.begin(), cables_.end(), [](const Segment& a, const Segment& b) {
      return a.axis != b.axis ? a.axis < b.axis : a.fixed < b.fixed;
    });
    first_vertical_ = std::partition_point(cables_.begin(), cables_.end(),
                                           [](const Segment& s) { return s.axis == Horizontal; });
    lines_[Horizontal].resize(coords_[Vertical].size());
    lines_[Vertical].resize(coords_[Horizontal].size());
  }

  Path search() {
    const size_t nx = coords_[Horizontal].size();
    const size_t states = nx * coords_[Vertical].size() * 2;
    const size_t start = node(index_of(coords_[Horizontal], ends_.start_x), index_of(coords_[Vertical], ends_.from.y));
    const size_t goal = node(index_of(coords_[Horizontal], ends_.end_x), index_of(coords_[Vertical], ends_.to.y));
    std::vector<float> cost(states, std::numeric_limits<float>::infinity());
    std::vector<int> previous(states, -1);
    std::vector<uint8_t> closed(states, 0);
    using Item = std::pair<float, size_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
    cost[start * 2 + Horizontal] = 0.0f;
    open.push({0.0f, start * 2 + Horizontal});
    while (!open.empty()) {
      const size_t state = open.top().second;
      open.pop();
      if (closed[state]) continue;
      closed[state] = 1;
      const size_t here = state / 2;
      const int axis = int(state % 2);
      if (here == goal) {
        if (axis == Horizontal) return trace(previous, state, cost[state]);
        relax(cost, previous, open, state, goal * 2 + Horizontal, corner_cost(here), goal);
        continue;
      }
      for (const int next_axis : {Horizontal, Vertical})
        for (const int step : {-1, 1}) {
          const size_t i = next_axis == Horizontal ? here % nx : here / nx;
          const size_t line = next_axis == Horizontal ? here / nx : here % nx;
          if ((step < 0 && i == 0) || (step > 0 && i + 1 == coords_[next_axis].size())) continue;
          const size_t next = next_axis == Horizontal ? here + size_t(step) : here + size_t(step) * nx;
          if (next_axis == Horizontal && step < 0 && (here == start || next == goal)) continue;
          const float edge = edge_cost(next_axis, line, step < 0 ? i - 1 : i);
          if (!std::isfinite(edge)) continue;
          const float turn = next_axis == axis ? 0.0f : corner_cost(here);
          relax(cost, previous, open, state, next * 2 + size_t(next_axis), edge + turn, goal);
        }
    }
    return {};
  }

  float cost_of(const std::vector<CanvasPoint>& points) {
    measuring_ = true;
    float cost = 0.0f;
    size_t here = node(index_of(coords_[Horizontal], ends_.start_x), index_of(coords_[Vertical], ends_.from.y));
    for (size_t p = 1; p < points.size(); ++p) {
      const bool last = p + 1 == points.size();
      const int axis = segment_between(points[p - 1], points[p]).axis;
      const float target = last ? ends_.end_x : along(points[p], axis);
      const size_t to = index_of(coords_[axis], target);
      const size_t nx = coords_[Horizontal].size();
      const size_t line = axis == Horizontal ? here / nx : here % nx;
      const size_t from = axis == Horizontal ? here % nx : here / nx;
      if (p == 1 && to < from) return std::numeric_limits<float>::infinity();
      if (last && to < from) return std::numeric_limits<float>::infinity();
      for (size_t i = std::min(from, to); i < std::max(from, to); ++i) cost += edge_cost(axis, line, i);
      here = axis == Horizontal ? node(to, line) : node(line, to);
      if (!last) cost += corner_cost(here);
    }
    return cost;
  }

 private:
  size_t node(size_t ix, size_t iy) const { return iy * coords_[Horizontal].size() + ix; }

  CanvasPoint point(size_t n) const {
    return {coords_[Horizontal][n % coords_[Horizontal].size()], coords_[Vertical][n / coords_[Horizontal].size()]};
  }

  void collect_coordinates(const std::vector<CanvasPoint>& habit) {
    std::vector<float>& xs = coords_[Horizontal];
    std::vector<float>& ys = coords_[Vertical];
    xs = {ends_.start_x, ends_.end_x, mid_x_};
    ys = {ends_.from.y, ends_.to.y};
    for (size_t i = 1; i + 1 < habit.size(); ++i) {
      xs.push_back(habit[i].x);
      ys.push_back(habit[i].y);
    }
    for (const float lane : {1.0f, 2.0f}) {
      xs.push_back(ends_.start_x + lane * kCableSeparation);
      xs.push_back(ends_.end_x - lane * kCableSeparation);
    }
    for (const Rect& b : boxes_) {
      xs.insert(xs.end(), {b.x0 - kCableStub, b.x1 + kCableStub});
      ys.insert(ys.end(), {b.y0 - kCableStub, b.y1 + kCableStub});
      if (strictness_ != Strictness::Clean) {
        xs.insert(xs.end(), {b.x0 - kCloseLane, b.x1 + kCloseLane});
        ys.insert(ys.end(), {b.y0 - kCloseLane, b.y1 + kCloseLane});
      }
      for (const Rect& other : boxes_) {
        const float gap_x = other.x0 - b.x1;
        const float gap_y = other.y0 - b.y1;
        if (gap_x > 0.0f && gap_x < 4.0f * kCableStub) xs.push_back(b.x1 + 0.5f * gap_x);
        if (gap_y > 0.0f && gap_y < 4.0f * kCableStub) ys.push_back(b.y1 + 0.5f * gap_y);
      }
    }
    for (const Segment& s : cables_) {
      std::vector<float>& coords = s.axis == Horizontal ? ys : xs;
      if (s.own)
        coords.push_back(s.fixed);
      else
        coords.insert(coords.end(), {s.fixed - spacing_.lines, s.fixed + spacing_.lines});
    }
    xs = sorted_unique(std::move(xs));
    ys = sorted_unique(std::move(ys));
  }

  static void keep_within(std::vector<float>& coords, float lo, float hi) {
    std::erase_if(coords, [&](float v) { return v < lo || v > hi; });
  }

  static size_t first_at_least(const std::vector<float>& coords, float value) {
    return size_t(std::lower_bound(coords.begin(), coords.end(), value) - coords.begin());
  }

  void mark(std::vector<uint8_t>& flags, const std::vector<float>& coords, float lo, float hi) const {
    const auto first = std::upper_bound(coords.begin(), coords.end(), lo);
    size_t i = first == coords.begin() ? 0 : size_t(first - coords.begin()) - 1;
    for (; i + 1 < coords.size() && coords[i] < hi; ++i) flags[i] = 1;
  }

  const Line& line_at(int axis, size_t index) {
    Line& line = lines_[axis][index];
    if (line.ready) return line;
    line.ready = true;
    const std::vector<float>& coords = coords_[axis];
    const float fixed = coords_[1 - axis][index];
    for (std::vector<uint8_t>* flags :
         {&line.wall, &line.conflict, &line.graze, &line.shared, &line.crossings, &line.no_corner})
      flags->assign(coords.size(), 0);
    for (const Rect& b : boxes_) {
      const Range side = box_range(b, 1 - axis);
      if (fixed <= side.lo - pad_ || fixed >= side.hi + pad_) continue;
      const Range span = box_range(b, axis);
      mark(line.wall, coords, span.lo - pad_, span.hi + pad_);
    }
    const auto begin_of = [&](int a) { return a == Horizontal ? cables_.cbegin() : first_vertical_; };
    const auto end_of = [&](int a) { return a == Horizontal ? first_vertical_ : cables_.cend(); };
    const auto by_position = [](const Segment& s, float value) { return s.fixed < value; };
    const float lines = spacing_.lines;
    const float clear = spacing_.corners;
    for (auto it = std::lower_bound(begin_of(axis), end_of(axis), fixed - lines, by_position);
         it != end_of(axis) && it->fixed < fixed + lines; ++it) {
      const Segment& s = *it;
      if (s.own && std::abs(fixed - s.fixed) <= kSame) {
        for (size_t i = first_at_least(coords, s.lo - kSame); i + 1 < coords.size() && coords[i + 1] <= s.hi + kSame;
             ++i)
          line.shared[i] = 1;
      } else if (std::abs(fixed - s.fixed) < lines - kSame) {
        const float reach = s.own ? 0.0f : clear;
        mark(line.conflict, coords, s.lo - reach, s.hi + reach);
      }
    }
    for (auto it = begin_of(1 - axis); it != end_of(1 - axis); ++it) {
      const Segment& s = *it;
      if (s.own || fixed <= s.lo - clear || fixed >= s.hi + clear) continue;
      const size_t after = first_at_least(coords, s.fixed + kSame);
      for (size_t i = after; i < coords.size() && coords[i] < s.fixed + clear - kSame; ++i) line.no_corner[i] = 1;
      for (size_t i = after; i > 0 && coords[i - 1] > s.fixed - clear + kSame; --i) line.no_corner[i - 1] = 1;
      if (fixed < s.lo + clear || fixed > s.hi - clear)
        mark(line.graze, coords, s.fixed - kSame, s.fixed + kSame);
      else if (after > 0 && after < coords.size() && line.crossings[after - 1] < 255)
        ++line.crossings[after - 1];
    }
    return line;
  }

  float edge_cost(int axis, size_t line_index, size_t i) {
    const Line& line = line_at(axis, line_index);
    if (line.wall[i] && strictness_ != Strictness::MayTouchAnything) return std::numeric_limits<float>::infinity();
    if ((line.conflict[i] || (line.graze[i] && !measuring_)) && forbids_conflicts(strictness_))
      return std::numeric_limits<float>::infinity();
    const float length = coords_[axis][i + 1] - coords_[axis][i];
    float cost = length * (line.shared[i] ? kSharedLine : 1.0f) + kCrossingCost * float(line.crossings[i]);
    if (axis == Vertical) cost += length * kOffCentreCost * std::abs(coords_[Horizontal][line_index] - mid_x_);
    if (line.wall[i]) cost += kConflictCost + 400.0f * length;
    if (line.graze[i]) cost += measuring_ ? kGrazeCost : kConflictCost;
    if (line.conflict[i]) cost += kConflictCost + 40.0f * length;
    return cost;
  }

  float corner_cost(size_t n) {
    const size_t ix = n % coords_[Horizontal].size();
    const size_t iy = n / coords_[Horizontal].size();
    if (!line_at(Horizontal, iy).no_corner[ix] && !line_at(Vertical, ix).no_corner[iy]) return kBendCost;
    if (measuring_) return kBendCost + kGrazeCost;
    return forbids_conflicts(strictness_) ? std::numeric_limits<float>::infinity() : kBendCost + kConflictCost;
  }

  template <class Queue>
  void relax(std::vector<float>& cost, std::vector<int>& previous, Queue& open, size_t from, size_t to, float step,
             size_t goal) {
    const float total = cost[from] + step;
    if (!(total < cost[to])) return;
    cost[to] = total;
    previous[to] = int(from);
    const CanvasPoint a = point(to / 2);
    const CanvasPoint b = point(goal);
    const float dx = std::abs(a.x - b.x);
    const float dy = std::abs(a.y - b.y);
    float bends = 0.0f;
    if (to % 2 == Vertical)
      bends = to / 2 == goal || dx > kSame || dy > kSame ? 1.0f : 0.0f;
    else if (dy > kSame)
      bends = 2.0f;
    open.push({total + dx + dy + bends * kBendCost, to});
  }

  Path trace(const std::vector<int>& previous, size_t state, float cost) const {
    std::vector<CanvasPoint> reversed;
    for (int s = int(state); s >= 0; s = previous[size_t(s)]) reversed.push_back(point(size_t(s) / 2));
    Path path;
    path.cost = cost;
    append_point(path.points, ends_.from);
    for (auto it = reversed.rbegin(); it != reversed.rend(); ++it) append_point(path.points, *it);
    append_point(path.points, ends_.to);
    cut_loops(path.points);
    path.length = length_of(path.points);
    return path;
  }

  const Ends& ends_;
  std::vector<Rect> boxes_;
  std::vector<Segment> cables_;
  std::vector<Segment>::const_iterator first_vertical_;
  float pad_;
  Strictness strictness_;
  Spacing spacing_;
  float mid_x_ = 0.0f;
  bool measuring_ = false;
  std::array<std::vector<float>, 2> coords_;
  std::array<std::vector<Line>, 2> lines_;
};

bool contains(const Rect& r, float x, float y, float pad) {
  return x > r.x0 - pad && x < r.x1 + pad && y > r.y0 - pad && y < r.y1 + pad;
}

class Router {
 public:
  Router(const Patch& patch, const std::vector<CanvasBox>& boxes, CableRouteResult& result)
      : boxes_(boxes), result_(result) {
    std::unordered_map<uint32_t, const CanvasBox*> by_id;
    for (const CanvasBox& b : boxes) by_id[b.module] = &b;
    std::map<std::pair<uint32_t, std::string>, int> sources;
    std::map<std::pair<uint32_t, std::string>, int> targets;
    ends_.resize(patch.cables.size());
    for (size_t i = 0; i < patch.cables.size(); ++i) {
      const PatchCable& c = patch.cables[i];
      Ends& e = ends_[i];
      e.feedback = result.routes[i].feedback;
      e.source = sources.try_emplace({c.from.module, c.from.outlet}, int(sources.size())).first->second;
      const std::string port = c.to.param.empty() ? "i:" + c.to.inlet : "p:" + c.to.param;
      e.target = targets.try_emplace({c.to.module, port}, int(targets.size())).first->second;
      const auto from = by_id.find(c.from.module);
      const auto to = by_id.find(c.to.module);
      if (from == by_id.end() || to == by_id.end()) continue;
      const CanvasPort* outlet = find_canvas_port(*from->second, PortKind::Outlet, c.from.outlet);
      const CanvasPort* inlet = c.to.param.empty()
                                    ? find_canvas_port(*to->second, PortKind::Inlet, c.to.inlet)
                                    : find_canvas_port(*to->second, PortKind::Parameter, c.to.param);
      if (outlet == nullptr || inlet == nullptr) continue;
      e.valid = true;
      e.from = outlet->center;
      e.to = inlet->center;
      const float right = std::max(from->second->world.x1, e.from.x);
      const float left = std::min(to->second->world.x0, e.to.x);
      e.start_x = right + stub_length(right, e.from.y, 1.0f);
      e.end_x = left - stub_length(left, e.to.y, -1.0f);
      e.shortest_stub = std::min(e.start_x - right, left - e.end_x);
    }
  }

  void route(size_t i, const std::vector<CanvasPoint>& before = {}) {
    if (!ends_[i].valid) return;
    Path best = best_path(i);
    const std::vector<CanvasPoint> habit = carried_along(before, ends_[i]);
    if (!habit.empty() && shape_of(habit) != shape_of(best.points)) {
      const Path kept = search(i, 0.5f * length_of(habit), Strictness::Close, habit);
      if (kept.cost <= best.cost + kHabit) best = kept;
    }
    result_.routes[i].points = std::move(best.points);
  }

  void reroute(size_t i) {
    result_.routes[i].points.clear();
    route(i);
  }

  std::vector<size_t> easiest_first(std::vector<size_t> indices) const {
    const auto key = [&](size_t i) {
      const Ends& e = ends_[i];
      const float dx = std::abs(e.from.x - e.to.x);
      const float dy = std::abs(e.from.y - e.to.y);
      return std::tuple{e.feedback, dy > kSame || e.end_x < e.start_x, dx + dy, i};
    };
    std::sort(indices.begin(), indices.end(), [&](size_t a, size_t b) { return key(a) < key(b); });
    return indices;
  }

 private:
  float stub_length(float edge, float y, float direction) const {
    float gap = 3.0f * kCableStub;
    for (const CanvasBox& b : boxes_) {
      if (y <= b.world.y0 - kBoxPad || y >= b.world.y1 + kBoxPad) continue;
      const float distance = direction > 0.0f ? b.world.x0 - edge : edge - b.world.x1;
      if (distance > 0.0f) gap = std::min(gap, distance);
    }
    return std::max(2.0f, gap / 3.0f);
  }

  Path best_path(size_t i) const {
    const Ends& e = ends_[i];
    const float direct = std::abs(e.end_x - e.start_x) + std::abs(e.to.y - e.from.y);
    Path clean = shortest(i, direct, Strictness::Clean);
    if (!clean.points.empty() && clean.length <= kLongWay * direct + kLongWayMore) return clean;
    Path close = shortest(i, direct, Strictness::Close);
    if (!close.points.empty() && close.cost < clean.cost - kLongWayMore) return close;
    if (!clean.points.empty()) return clean;
    for (const Strictness strictness : {Strictness::MayTouchCables, Strictness::MayTouchAnything}) {
      Path path = shortest(i, direct, strictness);
      if (!path.points.empty()) return path;
    }
    Path straight;
    const float mid = 0.5f * (e.from.x + e.to.x);
    for (const CanvasPoint p : {e.from, CanvasPoint{mid, e.from.y}, CanvasPoint{mid, e.to.y}, e.to})
      append_point(straight.points, p);
    return straight;
  }

  Path shortest(size_t i, float direct, Strictness strictness) const {
    float margin = kFirstMargin;
    Path path = search(i, margin, strictness);
    const float widest = strictness == Strictness::Clean ? 4.0f * kFirstMargin : kWidestMargin;
    while (path.points.empty() && margin < widest) {
      margin *= 4.0f;
      path = search(i, margin, strictness);
    }
    if (path.points.empty() || path.length <= direct + 2.0f * margin) return path;
    return search(i, 0.5f * (path.length - direct) + 1.0f, strictness);
  }

  Path search(size_t i, float margin, Strictness strictness,
              const std::vector<CanvasPoint>& measured = {}) const {
    const Ends& e = ends_[i];
    const Rect window{std::min(e.start_x, e.end_x) - margin, std::min(e.from.y, e.to.y) - margin,
                      std::max(e.start_x, e.end_x) + margin, std::max(e.from.y, e.to.y) + margin};
    const float wanted = strictness == Strictness::Clean ? kBoxPad : kCloseBoxPad;
    const float tight = std::max(1.0f, std::min(wanted, e.shortest_stub - 0.5f));
    std::vector<Rect> walls;
    for (const CanvasBox& b : boxes_) {
      const Rect& r = b.world;
      if (r.x1 < window.x0 || r.x0 > window.x1 || r.y1 < window.y0 || r.y0 > window.y1) continue;
      if (contains(r, e.start_x, e.from.y, tight) || contains(r, e.end_x, e.to.y, tight)) continue;
      walls.push_back(r);
    }
    Grid grid(e, window, std::move(walls), cables_around(i, window), tight, strictness, measured);
    return measured.empty() ? grid.search() : Path{measured, length_of(measured), grid.cost_of(measured)};
  }

  std::vector<Segment> cables_around(size_t i, const Rect& window) const {
    const Ends& mine = ends_[i];
    std::vector<Segment> out;
    const float reach = kCableSeparation;
    const auto add = [&](Segment s) {
      const Range w = box_range(window, s.axis);
      const Range side = box_range(window, 1 - s.axis);
      if (s.hi <= s.lo || s.hi < w.lo - reach || s.lo > w.hi + reach ||
          s.fixed < side.lo - reach || s.fixed > side.hi + reach) return;
      out.push_back(s);
    };
    int sharing_target = 0;
    for (size_t k = 0; k < ends_.size(); ++k)
      if (k != i && ends_[k].valid && ends_[k].target == mine.target && ends_[k].source != mine.source)
        ++sharing_target;
    const float merge = std::abs(mine.to.x - mine.end_x) + 2.0f + kCableSeparation * float(sharing_target + 1);
    for (size_t k = 0; k < ends_.size(); ++k) {
      if (k == i || !ends_[k].valid) continue;
      const Ends& other = ends_[k];
      const bool own = other.source == mine.source;
      const bool same_target = other.target == mine.target;
      if (!own) {
        add({Horizontal, other.from.y, other.from.x, other.start_x, false});
        if (!same_target) add({Horizontal, other.to.y, other.end_x, other.to.x, false});
      }
      const std::vector<CanvasPoint>& points = result_.routes[k].points;
      for (size_t p = 1; p < points.size(); ++p) {
        Segment s = segment_between(points[p - 1], points[p]);
        s.own = own;
        if (!own && same_target && s.axis == Horizontal && std::abs(s.fixed - mine.to.y) <= kSame)
          s.hi = std::min(s.hi, mine.to.x - merge);
        if (!own && same_target && s.axis == Vertical && std::abs(s.fixed - mine.end_x) <= merge) {
          if (std::abs(s.lo - mine.to.y) <= kSame) s.lo += 2.0f * kCrossingClearance;
          if (std::abs(s.hi - mine.to.y) <= kSame) s.hi -= 2.0f * kCrossingClearance;
        }
        add(s);
      }
    }
    return out;
  }

  const std::vector<CanvasBox>& boxes_;
  CableRouteResult& result_;
  std::vector<Ends> ends_;
};

struct Placed {
  Segment line;
  int net = 0;
};

void find_junctions(const std::vector<Placed>& placed, const std::vector<std::string>& nets,
                    CableRouteResult& result) {
  std::vector<std::vector<Segment>> by_net(nets.size());
  for (const Placed& p : placed) by_net[size_t(p.net)].push_back(p.line);
  for (size_t net = 0; net < nets.size(); ++net) {
    std::vector<CanvasPoint> meeting;
    for (const Segment& h : by_net[net]) {
      if (h.axis != Horizontal) continue;
      for (const Segment& v : by_net[net]) {
        if (v.axis != Vertical) continue;
        if (v.fixed < h.lo - kSame || v.fixed > h.hi + kSame || h.fixed < v.lo - kSame || h.fixed > v.hi + kSame)
          continue;
        meeting.push_back({v.fixed, h.fixed});
      }
    }
    std::sort(meeting.begin(), meeting.end(),
              [](CanvasPoint a, CanvasPoint b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    const CanvasPoint* last = nullptr;
    for (const CanvasPoint& p : meeting) {
      if (last != nullptr && std::abs(last->x - p.x) <= kSame && std::abs(last->y - p.y) <= kSame) continue;
      last = &p;
      std::array<bool, 4> leaves{};
      for (const Segment& s : by_net[net]) {
        if (std::abs(across(p, s.axis) - s.fixed) > kSame) continue;
        const float at = along(p, s.axis);
        if (at < s.lo - kSame || at > s.hi + kSame) continue;
        if (s.lo < at - kSame) leaves[size_t(s.axis) * 2] = true;
        if (s.hi > at + kSame) leaves[size_t(s.axis) * 2 + 1] = true;
      }
      if (std::count(leaves.begin(), leaves.end(), true) >= 3) result.junctions.push_back({p, nets[net]});
    }
  }
}

void find_crossings(const std::vector<Placed>& placed, CableRouteResult& result) {
  std::vector<const Placed*> verticals;
  for (const Placed& p : placed)
    if (p.line.axis == Vertical) verticals.push_back(&p);
  std::sort(verticals.begin(), verticals.end(),
            [](const Placed* a, const Placed* b) { return a->line.fixed < b->line.fixed; });
  const float clear = kCrossingClearance - kSame;
  for (const Placed& h : placed) {
    if (h.line.axis != Horizontal) continue;
    auto it = std::lower_bound(verticals.begin(), verticals.end(), h.line.lo + clear,
                               [](const Placed* v, float x) { return v->line.fixed < x; });
    for (; it != verticals.end() && (*it)->line.fixed <= h.line.hi - clear; ++it) {
      const Placed& v = **it;
      if (v.net == h.net || h.line.fixed < v.line.lo + clear || h.line.fixed > v.line.hi - clear) continue;
      result.crossings.push_back({{v.line.fixed, h.line.fixed}});
    }
  }
  std::vector<CanvasPoint> corners;
  for (const CableRoute& route : result.routes) corners.insert(corners.end(), route.points.begin(), route.points.end());
  std::sort(corners.begin(), corners.end(), [](CanvasPoint a, CanvasPoint b) { return a.x < b.x; });
  std::erase_if(result.crossings, [&](const CableCrossing& c) {
    auto corner = std::lower_bound(corners.begin(), corners.end(), c.point.x - clear,
                                   [](CanvasPoint p, float x) { return p.x < x; });
    for (; corner != corners.end() && corner->x < c.point.x + clear; ++corner)
      if (std::abs(corner->y - c.point.y) < clear) return true;
    return false;
  });
  const auto before = [](const CableCrossing& a, const CableCrossing& b) {
    return a.point.x != b.point.x ? a.point.x < b.point.x : a.point.y < b.point.y;
  };
  const auto same = [](const CableCrossing& a, const CableCrossing& b) {
    return a.point.x == b.point.x && a.point.y == b.point.y;
  };
  std::sort(result.crossings.begin(), result.crossings.end(), before);
  result.crossings.erase(std::unique(result.crossings.begin(), result.crossings.end(), same), result.crossings.end());
}

void find_meetings(CableRouteResult& result) {
  result.junctions.clear();
  result.crossings.clear();
  std::map<std::string, int> net_of;
  std::vector<std::string> nets;
  std::vector<Placed> placed;
  for (const CableRoute& route : result.routes) {
    const auto [it, added] = net_of.try_emplace(route.source, int(nets.size()));
    if (added) nets.push_back(route.source);
    for (size_t p = 1; p < route.points.size(); ++p)
      placed.push_back({segment_between(route.points[p - 1], route.points[p]), it->second});
  }
  find_junctions(placed, nets, result);
  find_crossings(placed, result);
}

}

void reroute_cables(const Patch& patch, const std::vector<CanvasBox>& boxes, const std::vector<size_t>& indices,
                    CableRouteResult& result) {
  Router router(patch, boxes, result);
  std::map<size_t, std::vector<CanvasPoint>> before;
  for (const size_t i : indices) before[i] = std::exchange(result.routes[i].points, {});
  for (const size_t i : router.easiest_first(indices)) router.route(i, before[i]);
  find_meetings(result);
}

void route_all_cables(const Patch& patch, const std::vector<CanvasBox>& boxes, CableRouteResult& result) {
  Router router(patch, boxes, result);
  std::vector<size_t> all(patch.cables.size());
  for (size_t i = 0; i < all.size(); ++i) {
    all[i] = i;
    result.routes[i].points.clear();
  }
  all = router.easiest_first(all);
  for (const size_t i : all) router.route(i);
  if (all.size() <= kRefinedCables)
    for (const size_t i : all) router.reroute(i);
  find_meetings(result);
}

}
