// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/cables.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pmo::ui {

namespace {

const CanvasBox* box_of(const std::vector<CanvasBox>& boxes, uint32_t module) {
  for (const CanvasBox& b : boxes)
    if (b.module == module) return &b;
  return nullptr;
}

CanvasPoint cable_from_world(const std::vector<CanvasBox>& boxes, const PatchCable& c, bool& ok) {
  ok = false;
  const CanvasBox* b = box_of(boxes, c.from.module);
  if (b == nullptr) return {};
  const CanvasPort* p = find_canvas_port(*b, PortKind::Outlet, c.from.outlet);
  if (p == nullptr) return {};
  ok = true;
  return p->center;
}

CanvasPoint cable_to_world(const std::vector<CanvasBox>& boxes, const PatchCable& c, bool& ok) {
  ok = false;
  const CanvasBox* b = box_of(boxes, c.to.module);
  if (b == nullptr) return {};
  const CanvasPort* p = c.to.param.empty() ? find_canvas_port(*b, PortKind::Inlet, c.to.inlet)
                                          : find_canvas_port(*b, PortKind::Parameter, c.to.param);
  if (p == nullptr) return {};
  ok = true;
  return p->center;
}

std::string source_key(const PatchCable& c) {
  return std::to_string(c.from.module) + ":" + c.from.outlet;
}

CanvasPoint rounded(CanvasPoint p) {
  return {float(std::floor(p.x + 0.5f)), float(std::floor(p.y + 0.5f))};
}

std::vector<CanvasPoint> simplify_points(const std::vector<CanvasPoint>& raw, bool exact_ends) {
  if (raw.empty()) return {};
  std::vector<CanvasPoint> dedup;
  for (size_t i = 0; i < raw.size(); ++i) {
    CanvasPoint p = raw[i];
    if (!(exact_ends && (i == 0 || i + 1 == raw.size()))) p = rounded(p);
    if (dedup.empty()) {
      dedup.push_back(p);
      continue;
    }
    const CanvasPoint& prev = dedup.back();
    if (std::abs(p.x - prev.x) < 0.5f && std::abs(p.y - prev.y) < 0.5f) {
      if (exact_ends && i + 1 == raw.size()) dedup.back() = p;
      continue;
    }
    dedup.push_back(p);
  }
  if (dedup.size() <= 2) return dedup;
  std::vector<CanvasPoint> out;
  out.push_back(dedup[0]);
  for (size_t i = 1; i + 1 < dedup.size(); ++i) {
    const CanvasPoint& a = out.back();
    const CanvasPoint& b = dedup[i];
    const CanvasPoint& c = dedup[i + 1];
    const bool same_x = std::abs(a.x - b.x) < 0.01f && std::abs(b.x - c.x) < 0.01f;
    const bool same_y = std::abs(a.y - b.y) < 0.01f && std::abs(b.y - c.y) < 0.01f;
    if (same_x || same_y) continue;
    out.push_back(b);
  }
  out.push_back(dedup.back());
  return out;
}

std::vector<CanvasPoint> route_fast(size_t index, CanvasPoint p1, CanvasPoint p2, bool feedback) {
  std::vector<CanvasPoint> raw;
  if (!feedback && p2.x > p1.x + 10.0f) {
    const float mid_x = float(std::floor((p1.x + p2.x) * 0.5f + float((int(index % 5) - 2) * 5) + 0.5f));
    if (std::abs(p1.y - p2.y) <= 0.5f)
      raw = {p1, p2};
    else
      raw = {p1, {mid_x, p1.y}, {mid_x, p2.y}, p2};
  } else {
    const float drop_y = std::max(p1.y, p2.y) + 48.0f + float(int(index % 6) * 10);
    raw = {p1, {p1.x + 16.0f, p1.y}, {p1.x + 16.0f, drop_y}, {p2.x - 16.0f, drop_y}, {p2.x - 16.0f, p2.y}, p2};
  }
  return simplify_points(raw, true);
}

bool seg_hits_box(float x1, float y1, float x2, float y2, const std::vector<CanvasBox>& boxes, float pad,
                  uint32_t ignore_a, uint32_t ignore_b) {
  const float lo_x = std::min(x1, x2);
  const float hi_x = std::max(x1, x2);
  const float lo_y = std::min(y1, y2);
  const float hi_y = std::max(y1, y2);
  for (const CanvasBox& b : boxes) {
    if (b.module == ignore_a || b.module == ignore_b) continue;
    if (hi_x > b.world.x0 - pad && lo_x < b.world.x1 + pad && hi_y > b.world.y0 - pad &&
        lo_y < b.world.y1 + pad)
      return true;
  }
  return false;
}

std::vector<float> dedup_sorted(std::vector<float> arr, float tol) {
  std::sort(arr.begin(), arr.end());
  std::vector<float> out;
  for (float v : arr)
    if (out.empty() || v - out.back() > tol) out.push_back(v);
  return out;
}

int nearest_idx(const std::vector<float>& sorted, float value) {
  int best = 0;
  float best_d = std::numeric_limits<float>::infinity();
  for (int i = 0; i < int(sorted.size()); ++i) {
    const float d = std::abs(sorted[size_t(i)] - value);
    if (d < best_d) {
      best_d = d;
      best = i;
    }
  }
  return best;
}

struct MinHeap {
  std::vector<std::pair<float, int>> a;
  void push(std::pair<float, int> it) {
    a.push_back(it);
    size_t i = a.size() - 1;
    while (i > 0) {
      const size_t p = (i - 1) >> 1;
      if (a[p].first <= a[i].first) break;
      std::swap(a[p], a[i]);
      i = p;
    }
  }
  std::pair<float, int> pop() {
    const auto top = a.front();
    const auto last = a.back();
    a.pop_back();
    if (!a.empty()) {
      a[0] = last;
      size_t i = 0;
      while (true) {
        const size_t l = (i << 1) + 1;
        const size_t r = l + 1;
        size_t small = i;
        if (l < a.size() && a[l].first < a[small].first) small = l;
        if (r < a.size() && a[r].first < a[small].first) small = r;
        if (small == i) break;
        std::swap(a[i], a[small]);
        i = small;
      }
    }
    return top;
  }
  bool empty() const { return a.empty(); }
};

const std::string* map_get(const std::unordered_map<int, std::string>& map, int key) {
  const auto it = map.find(key);
  return it == map.end() ? nullptr : &it->second;
}

CableRouteResult route_full(const Patch& patch, const std::vector<CanvasBox>& boxes,
                            const std::vector<bool>& flags) {
  CableRouteResult result;
  const size_t n = patch.cables.size();
  result.routes.resize(n);
  for (size_t i = 0; i < n; ++i) {
    result.routes[i].index = i;
    result.routes[i].feedback = flags[i];
    result.routes[i].source = source_key(patch.cables[i]);
  }
  if (n == 0 || boxes.empty()) return result;
  std::vector<CanvasPoint> p1v(n), p2v(n);
  std::vector<uint8_t> valid(n, 0);
  for (size_t i = 0; i < n; ++i) {
    bool ok1 = false, ok2 = false;
    p1v[i] = cable_from_world(boxes, patch.cables[i], ok1);
    p2v[i] = cable_to_world(boxes, patch.cables[i], ok2);
    valid[i] = (ok1 && ok2) ? 1 : 0;
  }
  std::unordered_map<uint32_t, const CanvasBox*> box_by_id;
  for (const CanvasBox& b : boxes) box_by_id[b.module] = &b;

  float min_alley = 80.0f;
  for (size_t i = 0; i < boxes.size(); ++i)
    for (size_t j = 0; j < boxes.size(); ++j) {
      if (i == j) continue;
      const CanvasBox& a = boxes[i];
      const CanvasBox& b = boxes[j];
      if (a.world.y1 > b.world.y0 && a.world.y0 < b.world.y1 && b.world.x0 > a.world.x1 + 4.0f &&
          (b.world.x0 - a.world.x1) < min_alley)
        min_alley = b.world.x0 - a.world.x1;
    }
  const float clear = std::max(5.0f, std::min(12.0f, std::floor(min_alley * 0.28f)));
  const float stub = std::max(7.0f, std::min(16.0f, std::floor(min_alley * 0.36f)));

  std::vector<float> raw_xs, raw_ys;
  float min_l = std::numeric_limits<float>::infinity();
  float max_r = -std::numeric_limits<float>::infinity();
  float min_t = std::numeric_limits<float>::infinity();
  float max_b = -std::numeric_limits<float>::infinity();
  for (const CanvasBox& b : boxes) {
    min_l = std::min(min_l, b.world.x0);
    max_r = std::max(max_r, b.world.x1);
    min_t = std::min(min_t, b.world.y0);
    max_b = std::max(max_b, b.world.y1);
    raw_xs.push_back(std::round(b.world.x0 - stub));
    raw_xs.push_back(std::round(b.world.x1 + stub));
    raw_ys.push_back(std::round(b.world.y0 - stub));
    raw_ys.push_back(std::round(b.world.y1 + stub));
  }
  raw_xs.push_back(std::round(min_l - 34.0f));
  raw_xs.push_back(std::round(max_r + 34.0f));
  raw_ys.push_back(std::round(min_t - 30.0f));
  raw_ys.push_back(std::round(max_b + 32.0f));
  raw_ys.push_back(std::round(max_b + 48.0f));
  for (size_t i = 0; i < n; ++i) {
    if (!valid[i]) continue;
    raw_xs.push_back(std::round(p1v[i].x + stub));
    raw_ys.push_back(std::round(p1v[i].y));
    raw_xs.push_back(std::round(p2v[i].x - stub));
    raw_ys.push_back(std::round(p2v[i].y));
  }
  const std::vector<float> base_xs = dedup_sorted(raw_xs, 4.0f);
  const std::vector<float> base_ys = dedup_sorted(raw_ys, 4.0f);
  std::vector<float> extra_xs = base_xs;
  std::vector<float> extra_ys = base_ys;
  for (size_t i = 0; i + 1 < base_xs.size(); ++i) {
    const float gap = base_xs[i + 1] - base_xs[i];
    if (gap >= 16.0f) {
      const float mid = std::round((base_xs[i] + base_xs[i + 1]) * 0.5f);
      extra_xs.push_back(mid);
      if (gap >= 44.0f) {
        extra_xs.push_back(mid - 11.0f);
        extra_xs.push_back(mid + 11.0f);
      }
    }
  }
  for (size_t i = 0; i + 1 < base_ys.size(); ++i) {
    const float gap = base_ys[i + 1] - base_ys[i];
    if (gap >= 16.0f) {
      const float mid = std::round((base_ys[i] + base_ys[i + 1]) * 0.5f);
      extra_ys.push_back(mid);
      if (gap >= 44.0f) {
        extra_ys.push_back(mid - 11.0f);
        extra_ys.push_back(mid + 11.0f);
      }
    }
  }
  const std::vector<float> xs = dedup_sorted(extra_xs, 4.0f);
  const std::vector<float> ys = dedup_sorted(extra_ys, 4.0f);
  const int nx = int(xs.size());
  const int ny = int(ys.size());
  if (nx < 2 || ny < 2) return result;

  std::vector<uint8_t> h_free(size_t(nx - 1) * size_t(ny), 0);
  std::vector<uint8_t> v_free(size_t(nx) * size_t(ny - 1), 0);
  for (int iy = 0; iy < ny; ++iy)
    for (int ix = 0; ix + 1 < nx; ++ix)
      h_free[size_t(iy) * size_t(nx - 1) + size_t(ix)] =
          seg_hits_box(xs[size_t(ix)], ys[size_t(iy)], xs[size_t(ix + 1)], ys[size_t(iy)], boxes, clear, 0, 0) ? 0 : 1;
  for (int iy = 0; iy + 1 < ny; ++iy)
    for (int ix = 0; ix < nx; ++ix)
      v_free[size_t(iy) * size_t(nx) + size_t(ix)] =
          seg_hits_box(xs[size_t(ix)], ys[size_t(iy)], xs[size_t(ix)], ys[size_t(iy + 1)], boxes, clear, 0, 0) ? 0 : 1;

  std::unordered_map<int, std::string> h_owner, v_owner, cell_h, cell_v;
  std::vector<uint8_t> routed(n, 0);
  std::vector<size_t> ordered(n);
  for (size_t i = 0; i < n; ++i) ordered[i] = i;
  auto distance = [&](size_t i) -> float {
    if (!valid[i]) return 9999.0f;
    return std::abs(p2v[i].x - p1v[i].x) + std::abs(p2v[i].y - p1v[i].y);
  };
  std::stable_sort(ordered.begin(), ordered.end(), [&](size_t a, size_t b) {
    if (flags[a] != flags[b]) return !flags[a];
    const float da = distance(a);
    const float db = distance(b);
    if (da != db) return da < db;
    return a < b;
  });

  std::unordered_map<std::string, int> alley_track_count;
  for (size_t i : ordered) {
    if (flags[i] || !valid[i]) continue;
    const PatchCable& cable = patch.cables[i];
    const auto b1it = box_by_id.find(cable.from.module);
    const auto b2it = box_by_id.find(cable.to.module);
    if (b1it == box_by_id.end() || b2it == box_by_id.end()) continue;
    const CanvasBox& b1 = *b1it->second;
    const CanvasBox& b2 = *b2it->second;
    if (b2.world.x0 <= b1.world.x1 + 8.0f) continue;
    const CanvasPoint p1 = p1v[i];
    const CanvasPoint p2 = p2v[i];
    if (std::abs(p1.y - p2.y) <= 3.0f &&
        !seg_hits_box(p1.x, p1.y, p2.x, p1.y, boxes, 4.0f, cable.from.module, cable.to.module)) {
      if (std::abs(p1.y - p2.y) <= 0.01f)
        result.routes[i].points = simplify_points({p1, p2}, true);
      else
        result.routes[i].points = simplify_points({p1, {p2.x, p1.y}, p2}, true);
      routed[i] = 1;
      continue;
    }
    const float alley_w = b2.world.x0 - b1.world.x1;
    if (alley_w >= 12.0f && alley_w <= 150.0f) {
      const std::string alley_key =
          std::to_string(int(std::round(b1.world.x1 / 24.0f))) + "_" +
          std::to_string(int(std::round(b2.world.x0 / 24.0f)));
      const int used_n = alley_track_count[alley_key];
      const int step = std::min(8, std::max(4, int(std::floor(alley_w / 5.0f))));
      const int offset = used_n == 0 ? 0
                                     : (used_n % 2 == 1 ? int(std::ceil(used_n / 2.0f)) * step
                                                        : -int(std::ceil(used_n / 2.0f)) * step);
      const float mid_x = std::max(
          b1.world.x1 + 5.0f,
          std::min(b2.world.x0 - 5.0f, std::round((b1.world.x1 + b2.world.x0) * 0.5f + float(offset))));
      if (!seg_hits_box(p1.x, p1.y, mid_x, p1.y, boxes, 4.0f, cable.from.module, cable.to.module) &&
          !seg_hits_box(mid_x, p1.y, mid_x, p2.y, boxes, 4.0f, cable.from.module, cable.to.module) &&
          !seg_hits_box(mid_x, p2.y, p2.x, p2.y, boxes, 4.0f, cable.from.module, cable.to.module)) {
        alley_track_count[alley_key] = used_n + 1;
        result.routes[i].points = simplify_points({p1, {mid_x, p1.y}, {mid_x, p2.y}, p2}, true);
        routed[i] = 1;
        const int ix_near = nearest_idx(xs, mid_x);
        const int iy1 = nearest_idx(ys, p1.y);
        const int iy2 = nearest_idx(ys, p2.y);
        const std::string src = source_key(cable);
        for (int iy = std::min(iy1, iy2); iy < std::max(iy1, iy2); ++iy) {
          const int key = iy * nx + ix_near;
          v_owner[key] = src;
          cell_v[key] = src;
        }
      }
    }
  }

  const int total_states = nx * ny * 2;
  std::vector<float> g_score(size_t(total_states), 1e12f);
  std::vector<int> came_from(size_t(total_states), -1);
  std::vector<uint8_t> closed(size_t(total_states), 0);
  const int dirs[4][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 1}, {0, -1, 1}};

  for (size_t i : ordered) {
    if (routed[i] || !valid[i]) continue;
    const PatchCable& cable = patch.cables[i];
    const CanvasPoint p1 = p1v[i];
    const CanvasPoint p2 = p2v[i];
    const std::string src = source_key(cable);
    const float sx = std::round(p1.x + stub);
    const float sy = std::round(p1.y);
    const float tx = std::round(p2.x - stub);
    const float ty = std::round(p2.y);
    const int six = nearest_idx(xs, sx);
    const int siy = nearest_idx(ys, sy);
    const int tix = nearest_idx(xs, tx);
    const int tiy = nearest_idx(ys, ty);
    std::fill(g_score.begin(), g_score.end(), 1e12f);
    std::fill(came_from.begin(), came_from.end(), -1);
    std::fill(closed.begin(), closed.end(), 0);
    MinHeap heap;
    const int start_st = (siy * nx + six) * 2;
    g_score[size_t(start_st)] = 0.0f;
    heap.push({std::abs(xs[size_t(tix)] - xs[size_t(six)]) + std::abs(ys[size_t(tiy)] - ys[size_t(siy)]), start_st});
    int goal_st = -1;
    while (!heap.empty()) {
      const int st = heap.pop().second;
      if (closed[size_t(st)]) continue;
      closed[size_t(st)] = 1;
      const int cell = st >> 1;
      const int c_dir = st & 1;
      const int cy = cell / nx;
      const int cx = cell - cy * nx;
      if (cx == tix && cy == tiy) {
        goal_st = st;
        break;
      }
      const float base_g = g_score[size_t(st)];
      for (int d = 0; d < 4; ++d) {
        const int nxi = cx + dirs[d][0];
        const int nyi = cy + dirs[d][1];
        const int ndir = dirs[d][2];
        if (nxi < 0 || nxi >= nx || nyi < 0 || nyi >= ny) continue;
        int free = 1;
        const std::string* owner = nullptr;
        float seg_len = 0.0f;
        if (ndir == 0) {
          const int ek = cy * (nx - 1) + std::min(cx, nxi);
          free = h_free[size_t(ek)];
          owner = map_get(h_owner, ek);
          seg_len = std::abs(xs[size_t(nxi)] - xs[size_t(cx)]);
        } else {
          const int ek = std::min(cy, nyi) * nx + cx;
          free = v_free[size_t(ek)];
          owner = map_get(v_owner, ek);
          seg_len = std::abs(ys[size_t(nyi)] - ys[size_t(cy)]);
        }
        if (!free) continue;
        float step_cost = seg_len + (ndir != c_dir ? 64.0f : 0.0f);
        if (owner != nullptr) {
          if (*owner == src && !flags[i])
            step_cost = seg_len * 0.25f + (ndir != c_dir ? 52.0f : 0.0f);
          else
            step_cost += 60000.0f;
        }
        const int n_cell = nyi * nx + nxi;
        const std::string* perp = ndir == 0 ? map_get(cell_v, n_cell) : map_get(cell_h, n_cell);
        if (perp != nullptr && *perp != src) step_cost += 60.0f;
        const int n_st = n_cell * 2 + ndir;
        if (closed[size_t(n_st)]) continue;
        const float ng = base_g + step_cost;
        if (ng < g_score[size_t(n_st)]) {
          g_score[size_t(n_st)] = ng;
          came_from[size_t(n_st)] = st;
          heap.push({ng + std::abs(xs[size_t(tix)] - xs[size_t(nxi)]) +
                         std::abs(ys[size_t(tiy)] - ys[size_t(nyi)]),
                     n_st});
        }
      }
    }
    if (goal_st < 0) {
      const float safe_y = std::round(max_b + 32.0f);
      result.routes[i].points =
          simplify_points({p1, {sx, p1.y}, {sx, safe_y}, {tx, safe_y}, {tx, p2.y}, p2}, true);
      routed[i] = 1;
      continue;
    }
    std::vector<std::pair<int, int>> grid_pts;
    int cur = goal_st;
    while (cur >= 0) {
      const int ci = cur >> 1;
      const int iy = ci / nx;
      grid_pts.push_back({ci - iy * nx, iy});
      cur = came_from[size_t(cur)];
    }
    std::reverse(grid_pts.begin(), grid_pts.end());
    const std::string tag = flags[i] ? ("c" + std::to_string(i)) : src;
    for (size_t k = 1; k < grid_pts.size(); ++k) {
      const auto a = grid_pts[k - 1];
      const auto b = grid_pts[k];
      if (a.second == b.second) {
        const int ek = a.second * (nx - 1) + std::min(a.first, b.first);
        if (!h_owner.contains(ek)) h_owner[ek] = tag;
        cell_h[a.second * nx + b.first] = tag;
      } else {
        const int ek = std::min(a.second, b.second) * nx + a.first;
        if (!v_owner.contains(ek)) v_owner[ek] = tag;
        cell_v[b.second * nx + a.first] = tag;
      }
    }
    std::vector<CanvasPoint> w_pts;
    w_pts.push_back(p1);
    const float f_x = xs[size_t(grid_pts[0].first)];
    float f_y = ys[size_t(grid_pts[0].second)];
    w_pts.push_back({f_x, p1.y});
    if (std::abs(f_y - p1.y) > 3.0f)
      w_pts.push_back({f_x, f_y});
    else
      f_y = p1.y;
    for (size_t k = 1; k + 1 < grid_pts.size(); ++k)
      w_pts.push_back({xs[size_t(grid_pts[k].first)], ys[size_t(grid_pts[k].second)]});
    const auto last = grid_pts.back();
    const float l_x = xs[size_t(last.first)];
    const float l_y = ys[size_t(last.second)];
    if (grid_pts.size() > 1) {
      if (std::abs(l_y - p2.y) <= 3.0f) {
        w_pts.push_back({l_x, p2.y});
        if (w_pts.size() >= 2 && std::abs(w_pts[w_pts.size() - 2].y - p2.y) <= 3.0f)
          w_pts[w_pts.size() - 2].y = p2.y;
      } else {
        w_pts.push_back({l_x, l_y});
        w_pts.push_back({l_x, p2.y});
      }
    }
    w_pts.push_back(p2);
    result.routes[i].points = simplify_points(w_pts, true);
    routed[i] = 1;
  }

  std::map<std::string, std::vector<const CableRoute*>> by_src;
  for (const CableRoute& route : result.routes) {
    if (route.feedback || route.points.empty()) continue;
    by_src[route.source].push_back(&route);
  }
  std::set<std::string> seen_junction;
  auto junction_on = [&](const std::vector<CanvasPoint>& pa, const std::vector<CanvasPoint>& pb,
                         const std::string& source) {
    for (size_t i = 1; i + 1 < pa.size(); ++i) {
      const float vx = pa[i].x;
      const float vy = pa[i].y;
      if (std::abs(vx - pa[0].x) <= 8.0f && std::abs(vy - pa[0].y) <= 8.0f) continue;
      for (size_t j = 0; j + 1 < pb.size(); ++j) {
        const float bx1 = pb[j].x, by1 = pb[j].y;
        const float bx2 = pb[j + 1].x, by2 = pb[j + 1].y;
        const bool hit =
            (std::abs(by1 - by2) < 0.01f && std::abs(vy - by1) < 0.01f &&
             vx >= std::min(bx1, bx2) - 0.01f && vx <= std::max(bx1, bx2) + 0.01f) ||
            (std::abs(bx1 - bx2) < 0.01f && std::abs(vx - bx1) < 0.01f &&
             vy >= std::min(by1, by2) - 0.01f && vy <= std::max(by1, by2) + 0.01f);
        if (!hit) continue;
        const std::string key = std::to_string(vx) + "," + std::to_string(vy);
        if (seen_junction.insert(key).second) result.junctions.push_back({{vx, vy}, source});
      }
    }
  };
  for (const auto& entry : by_src) {
    const auto& polys = entry.second;
    if (polys.size() < 2) continue;
    for (size_t a = 0; a < polys.size(); ++a)
      for (size_t b = a + 1; b < polys.size(); ++b) {
        junction_on(polys[a]->points, polys[b]->points, entry.first);
        junction_on(polys[b]->points, polys[a]->points, entry.first);
      }
  }

  struct Segment {
    float fixed = 0.0f;
    float lo = 0.0f;
    float hi = 0.0f;
    std::string tag;
  };
  std::vector<Segment> h_list, v_list;
  for (const CableRoute& route : result.routes) {
    if (route.points.empty()) continue;
    const std::string tag = route.feedback ? ("c" + std::to_string(route.index)) : route.source;
    for (size_t k = 1; k < route.points.size(); ++k) {
      const CanvasPoint a = route.points[k - 1];
      const CanvasPoint b = route.points[k];
      if (std::abs(a.y - b.y) < 0.01f)
        h_list.push_back({a.y, std::min(a.x, b.x), std::max(a.x, b.x), tag});
      else if (std::abs(a.x - b.x) < 0.01f)
        v_list.push_back({a.x, std::min(a.y, b.y), std::max(a.y, b.y), tag});
    }
  }
  std::set<std::string> seen_crossing;
  for (const Segment& h : h_list)
    for (const Segment& v : v_list) {
      if (v.tag == h.tag) continue;
      if (v.fixed > h.lo + 4.0f && v.fixed < h.hi - 4.0f && h.fixed > v.lo + 4.0f && h.fixed < v.hi - 4.0f) {
        const std::string key = std::to_string(v.fixed) + "," + std::to_string(h.fixed);
        if (seen_crossing.insert(key).second) result.crossings.push_back({{v.fixed, h.fixed}});
      }
    }
  return result;
}

}

const CanvasPort* find_canvas_port(const CanvasBox& box, PortKind kind, std::string_view id) {
  const std::vector<CanvasPort>* list = kind == PortKind::Inlet    ? &box.inlets
                                        : kind == PortKind::Outlet ? &box.outlets
                                                                   : &box.parameters;
  for (const CanvasPort& p : *list)
    if (p.id == id) return &p;
  return nullptr;
}

CanvasPoint port_world_center(const std::vector<CanvasBox>& boxes, const CableEndpoint& endpoint, bool* found) {
  if (found != nullptr) *found = false;
  for (const CanvasBox& b : boxes) {
    if (b.module != endpoint.module) continue;
    const CanvasPort* p = find_canvas_port(b, endpoint.kind, endpoint.port);
    if (p == nullptr) return {};
    if (found != nullptr) *found = true;
    return p->center;
  }
  return {};
}

CableConnection resolve_cable_connection(const PatchEditor& editor, const CableEndpoint& anchor,
                                         const CableEndpoint& target) {
  CableConnection out;
  const bool anchor_out = anchor.kind == PortKind::Outlet;
  const bool target_out = target.kind == PortKind::Outlet;
  if (!anchor_out && !target_out) {
    out.reason = "A Cable runs from an Outlet to an Inlet or a Parameter.";
    return out;
  }
  CableEndpoint from = anchor;
  CableEndpoint to = target;
  if (!anchor_out && target_out) {
    from = target;
    to = anchor;
    out.reversed = true;
  }
  const std::string to_inlet = to.kind == PortKind::Inlet ? to.port : "";
  const std::string to_param = to.kind == PortKind::Parameter ? to.port : "";
  const CableCheck check = editor.check_cable(from.module, from.port, to.module, to_inlet, to_param);
  out.ok = check.ok;
  out.reason = check.reason;
  if (out.ok) {
    out.from_module = from.module;
    out.from_outlet = from.port;
    out.to_module = to.module;
    out.to_inlet = to_inlet;
    out.to_param = to_param;
  }
  return out;
}

std::vector<bool> cable_feedback_flags(const Patch& patch) {
  std::map<uint32_t, std::vector<uint32_t>> next;
  std::vector<bool> flags(patch.cables.size(), false);
  auto reaches = [&](uint32_t from, uint32_t to) {
    if (from == to) return true;
    std::vector<uint32_t> stack{from};
    std::set<uint32_t> seen;
    while (!stack.empty()) {
      const uint32_t cur = stack.back();
      stack.pop_back();
      if (cur == to) return true;
      if (!seen.insert(cur).second) continue;
      const auto it = next.find(cur);
      if (it == next.end()) continue;
      for (uint32_t n : it->second) stack.push_back(n);
    }
    return false;
  };
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    const PatchCable& c = patch.cables[i];
    flags[i] = reaches(c.to.module, c.from.module);
    if (!flags[i]) next[c.from.module].push_back(c.to.module);
  }
  return flags;
}

std::vector<CanvasPoint> route_fast_cable(size_t index, CanvasPoint from, CanvasPoint to, bool feedback) {
  return route_fast(index, from, to, feedback);
}

CableRouteResult route_cables(const Patch& patch, const std::vector<CanvasBox>& boxes) {
  const std::vector<bool> flags = cable_feedback_flags(patch);
  if (boxes.size() < 24) return route_full(patch, boxes, flags);
  CableRouteResult result;
  result.routes.resize(patch.cables.size());
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    CableRoute& route = result.routes[i];
    route.index = i;
    route.feedback = flags[i];
    route.source = source_key(patch.cables[i]);
    bool ok1 = false, ok2 = false;
    const CanvasPoint p1 = cable_from_world(boxes, patch.cables[i], ok1);
    const CanvasPoint p2 = cable_to_world(boxes, patch.cables[i], ok2);
    if (!ok1 || !ok2) continue;
    route.points = route_fast(i, p1, p2, route.feedback);
  }
  return result;
}

std::vector<CanvasPoint> route_preview_points(CanvasPoint outlet, CanvasPoint target) {
  const float mid_x = float(std::floor((outlet.x + target.x) * 0.5f + 0.5f));
  return simplify_points({outlet, {mid_x, outlet.y}, {mid_x, target.y}, target}, true);
}

double polyline_distance(const std::vector<CanvasPoint>& points, CanvasPoint p) {
  if (points.empty()) return std::numeric_limits<double>::infinity();
  if (points.size() == 1) {
    const double dx = double(p.x - points[0].x);
    const double dy = double(p.y - points[0].y);
    return std::sqrt(dx * dx + dy * dy);
  }
  double best = std::numeric_limits<double>::infinity();
  for (size_t i = 1; i < points.size(); ++i) {
    const double ax = points[i - 1].x, ay = points[i - 1].y;
    const double bx = points[i].x, by = points[i].y;
    const double vx = bx - ax, vy = by - ay;
    const double len2 = vx * vx + vy * vy;
    double t = 0.0;
    if (len2 > 1e-12) t = std::clamp(((double(p.x) - ax) * vx + (double(p.y) - ay) * vy) / len2, 0.0, 1.0);
    const double px = ax + t * vx;
    const double py = ay + t * vy;
    const double dx = double(p.x) - px;
    const double dy = double(p.y) - py;
    best = std::min(best, std::sqrt(dx * dx + dy * dy));
  }
  return best;
}

int hit_test_cables(const CableRouteResult& routes, CanvasPoint world, float radius) {
  int best = -1;
  double best_d = double(radius);
  for (const CableRoute& route : routes.routes) {
    if (route.points.size() < 2) continue;
    const double d = polyline_distance(route.points, world);
    if (d < best_d - 1e-6 || (std::abs(d - best_d) <= 1e-6 && d <= double(radius))) {
      best_d = d;
      best = int(route.index);
    }
  }
  return best;
}

CableHighlight selected_cable_highlight(const Patch& patch, int index) {
  CableHighlight out;
  if (index < 0 || size_t(index) >= patch.cables.size()) return out;
  const PatchCable& c = patch.cables[size_t(index)];
  out.cables.insert(size_t(index));
  out.ports.insert({c.from.module, PortKind::Outlet, c.from.outlet});
  if (c.to.param.empty())
    out.ports.insert({c.to.module, PortKind::Inlet, c.to.inlet});
  else
    out.ports.insert({c.to.module, PortKind::Parameter, c.to.param});
  return out;
}

CableHighlight trace_cable_highlight(const Patch& patch, const std::set<uint32_t>& selected_modules) {
  CableHighlight out;
  if (selected_modules.empty()) return out;
  auto bypassed = [&](uint32_t module) {
    for (const PatchModule& m : patch.modules)
      if (m.id == module) return m.bypass.value_or(false);
    return false;
  };
  auto mark = [&](const PatchCable& c) {
    out.ports.insert({c.from.module, PortKind::Outlet, c.from.outlet});
    if (c.to.param.empty())
      out.ports.insert({c.to.module, PortKind::Inlet, c.to.inlet});
    else
      out.ports.insert({c.to.module, PortKind::Parameter, c.to.param});
  };
  auto signal_cable = [](const PatchCable& c) { return c.to.param.empty(); };
  std::vector<uint32_t> down_q;
  std::set<uint32_t> visited_down;
  for (size_t i = 0; i < patch.cables.size(); ++i) {
    const PatchCable& c = patch.cables[i];
    const bool from_sel = selected_modules.contains(c.from.module);
    const bool to_sel = selected_modules.contains(c.to.module);
    if (!from_sel && !to_sel) continue;
    out.cables.insert(i);
    mark(c);
    if (from_sel && signal_cable(c) && bypassed(c.to.module) && visited_down.insert(c.to.module).second)
      down_q.push_back(c.to.module);
  }
  for (size_t q = 0; q < down_q.size(); ++q) {
    const uint32_t cur = down_q[q];
    for (size_t i = 0; i < patch.cables.size(); ++i) {
      const PatchCable& c = patch.cables[i];
      if (c.from.module != cur || !signal_cable(c)) continue;
      out.cables.insert(i);
      mark(c);
      if (bypassed(c.to.module) && visited_down.insert(c.to.module).second) down_q.push_back(c.to.module);
    }
  }
  return out;
}

}
