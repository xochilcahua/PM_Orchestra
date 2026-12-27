// SPDX-License-Identifier: GPL-3.0-or-later
#include "fresh.h"

#include <patchbay/cable_layer.h>
#include <patchbay/cable_routing.h>
#include <patchbay/cables.h>
#include <patchbay/placement.h>

#include <chrono>
#include <map>
#include <queue>
#include <random>

using namespace t18test;
using pmo::Patch;
using pmo::PatchCable;

namespace {

constexpr float kEps = 0.05f;

struct Piece {
  CanvasPoint a, b;
  size_t cable;
  bool horizontal() const { return std::abs(a.y - b.y) <= std::abs(a.x - b.x); }
  float fixed() const { return horizontal() ? a.y : a.x; }
  float lo() const { return horizontal() ? std::min(a.x, b.x) : std::min(a.y, b.y); }
  float hi() const { return horizontal() ? std::max(a.x, b.x) : std::max(a.y, b.y); }
};

std::vector<Piece> pieces_of(const CableRouteResult& r) {
  std::vector<Piece> out;
  for (const CableRoute& route : r.routes)
    for (size_t i = 1; i < route.points.size(); ++i) out.push_back({route.points[i - 1], route.points[i], route.index});
  return out;
}

float length_of(const std::vector<CanvasPoint>& p) {
  float sum = 0.0f;
  for (size_t i = 1; i < p.size(); ++i) sum += std::abs(p[i].x - p[i - 1].x) + std::abs(p[i].y - p[i - 1].y);
  return sum;
}

std::string target_of(const PatchCable& c) {
  return std::to_string(c.to.module) + "/" + c.to.inlet + "/" + c.to.param;
}

int cables_into(const Patch& patch, const std::string& target) {
  int n = 0;
  for (const PatchCable& c : patch.cables) n += target_of(c) == target ? 1 : 0;
  return n;
}

float shortest_possible(const std::vector<CanvasBox>& boxes, CanvasPoint from, CanvasPoint to) {
  std::vector<float> xs{from.x, to.x}, ys{from.y, to.y};
  for (const CanvasBox& b : boxes) {
    xs.insert(xs.end(), {b.world.x0 - 12.0f, b.world.x1 + 12.0f});
    ys.insert(ys.end(), {b.world.y0 - 12.0f, b.world.y1 + 12.0f});
  }
  std::sort(xs.begin(), xs.end());
  std::sort(ys.begin(), ys.end());
  const size_t nx = xs.size();
  const auto blocked = [&](CanvasPoint a, CanvasPoint b) {
    const Rect r{std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
    for (const CanvasBox& box : boxes)
      if (r.x1 > box.world.x0 && r.x0 < box.world.x1 && r.y1 > box.world.y0 && r.y0 < box.world.y1) return true;
    return false;
  };
  const auto at = [&](size_t n) { return CanvasPoint{xs[n % nx], ys[n / nx]}; };
  std::vector<float> best(nx * ys.size(), 1e9f);
  std::priority_queue<std::pair<float, size_t>, std::vector<std::pair<float, size_t>>, std::greater<>> open;
  for (size_t n = 0; n < best.size(); ++n)
    if (at(n).x == from.x && at(n).y == from.y) {
      best[n] = 0.0f;
      open.push({0.0f, n});
    }
  while (!open.empty()) {
    const auto [cost, n] = open.top();
    open.pop();
    if (cost > best[n]) continue;
    if (at(n).x == to.x && at(n).y == to.y) return cost;
    const size_t ix = n % nx, iy = n / nx;
    for (const auto& [ok, m] : {std::pair{ix > 0, n - 1}, std::pair{ix + 1 < nx, n + 1}, std::pair{iy > 0, n - nx},
                                std::pair{iy + 1 < ys.size(), n + nx}}) {
      if (!ok || blocked(at(n), at(m))) continue;
      const float c = cost + std::abs(at(n).x - at(m).x) + std::abs(at(n).y - at(m).y);
      if (c < best[m]) {
        best[m] = c;
        open.push({c, m});
      }
    }
  }
  return 1e9f;
}

struct Layout {
  PatchEditor ed{pmo::Registry::global()};
  std::vector<CanvasBox> boxes;
};

void fill_random(Layout& out, int seed, int modules, int cables, float room) {
  std::mt19937 rng{unsigned(seed)};
  const auto pick = [&](int n) { return int(std::uniform_int_distribution<int>(0, n - 1)(rng)); };
  const char* types[] = {"lfo", "vca", "envelope", "analog_osc", "reverb", "delay", "voice_mix", "noise", "drive"};
  for (int i = 0; i < modules; ++i) {
    const float x = 24.0f * float(pick(14 + 4 * modules));
    const float y = 24.0f * float(pick(10 + 3 * modules));
    std::vector<Rect> placed;
    for (const CanvasBox& b : layout_canvas_boxes(out.ed.patch(), pmo::Registry::global())) placed.push_back({b.world.x0 - room, b.world.y0 - room, b.world.x1 + room, b.world.y1 + room});
    const uint32_t id = out.ed.add_module(types[pick(9)], x, y);
    const std::vector<CanvasBox> boxes = layout_canvas_boxes(out.ed.patch(), pmo::Registry::global());
    const CanvasPoint shift = nearest_free_offset({boxes.back().world}, placed, {0.0f, 0.0f}, {x, y}, 24.0f);
    out.ed.move_module(id, x + shift.x, y + shift.y);
  }
  for (int tries = 0; tries < cables * 6 && int(out.ed.patch().cables.size()) < cables; ++tries) {
    const auto& ms = out.ed.patch().modules;
    const auto& from = ms[size_t(pick(modules))];
    const auto& to = ms[size_t(pick(modules))];
    const pmo::ModuleInfo* fi = pmo::Registry::global().find(from.type)->info;
    const pmo::ModuleInfo* ti = pmo::Registry::global().find(to.type)->info;
    if (fi->outlets.empty()) continue;
    const std::string outlet = fi->outlets[size_t(pick(int(fi->outlets.size())))].id;
    if (!ti->inlets.empty() && pick(3) > 0)
      out.ed.add_cable(from.id, outlet, to.id, ti->inlets[size_t(pick(int(ti->inlets.size())))].id, "");
    else if (!ti->params.empty())
      out.ed.add_cable(from.id, outlet, to.id, "", ti->params[size_t(pick(int(ti->params.size())))].id);
  }
  out.boxes = layout_canvas_boxes(out.ed.patch(), pmo::Registry::global());
}

struct Faults {
  int through_box = 0;
  int shared_line = 0;
  int bad_dot = 0;
  int missing_dot = 0;
  int bad_gap = 0;
  int long_way = 0;
};

int directions_at(const std::vector<Piece>& pieces, const Patch& patch, CanvasPoint p, const std::string& source) {
  bool d[4] = {};
  for (const Piece& s : pieces) {
    const PatchCable& c = patch.cables[s.cable];
    if (std::to_string(c.from.module) + ":" + c.from.outlet != source) continue;
    const float across = s.horizontal() ? p.y : p.x, at = s.horizontal() ? p.x : p.y;
    if (std::abs(across - s.fixed()) > kEps || at < s.lo() - kEps || at > s.hi() + kEps) continue;
    if (s.lo() < at - kEps) d[s.horizontal() ? 0 : 2] = true;
    if (s.hi() > at + kEps) d[s.horizontal() ? 1 : 3] = true;
  }
  return int(d[0]) + int(d[1]) + int(d[2]) + int(d[3]);
}

Faults faults_of(const Patch& patch, const std::vector<CanvasBox>& boxes, const CableRouteResult& r) {
  Faults f;
  const std::vector<Piece> pieces = pieces_of(r);
  const auto source = [&](size_t i) {
    return std::to_string(patch.cables[i].from.module) + ":" + patch.cables[i].from.outlet;
  };
  for (const CableRoute& route : r.routes) {
    const PatchCable& c = patch.cables[route.index];
    for (size_t i = 1; i < route.points.size(); ++i) {
      const CanvasPoint a = route.points[i - 1], b = route.points[i];
      for (const CanvasBox& box : boxes) {
        const bool end_piece = (i == 1 && box.module == c.from.module) ||
                               (i + 1 == route.points.size() && box.module == c.to.module);
        if (end_piece) continue;
        if (std::max(a.x, b.x) > box.world.x0 && std::min(a.x, b.x) < box.world.x1 &&
            std::max(a.y, b.y) > box.world.y0 && std::min(a.y, b.y) < box.world.y1)
          ++f.through_box;
      }
    }
    const float best = shortest_possible(boxes, {route.points.front().x + 14.0f, route.points.front().y},
                                         {route.points.back().x - 14.0f, route.points.back().y}) +
                       28.0f;
    if (best < 1e8f && length_of(route.points) > 1.35f * best + 150.0f) {
      ++f.long_way;
      MESSAGE("cable " << route.index << " length " << length_of(route.points) << " best " << best);
    }
  }
  for (size_t i = 0; i < pieces.size(); ++i)
    for (size_t j = i + 1; j < pieces.size(); ++j) {
      const Piece &a = pieces[i], &b = pieces[j];
      if (a.horizontal() != b.horizontal() || source(a.cable) == source(b.cable)) continue;
      if (std::abs(a.fixed() - b.fixed()) > 3.0f) continue;
      const float shared = std::min(a.hi(), b.hi()) - std::max(a.lo(), b.lo());
      const bool same_inlet = target_of(patch.cables[a.cable]) == target_of(patch.cables[b.cable]);
      const float merge = 32.0f + 8.0f * float(cables_into(patch, target_of(patch.cables[a.cable])));
      if (shared > (same_inlet && a.horizontal() ? merge : kEps)) {
        ++f.shared_line;
        MESSAGE("cables " << a.cable << " and " << b.cable << " share " << shared << (a.horizontal() ? " h " : " v ")
                          << a.fixed() << " " << a.lo() << ".." << a.hi() << " / " << b.lo() << ".." << b.hi());
      }
    }
  for (const CableJunction& j : r.junctions)
    if (directions_at(pieces, patch, j.point, j.source) < 3) ++f.bad_dot;
  for (const Piece& p : pieces)
    for (const CanvasPoint end : {p.a, p.b}) {
      if (directions_at(pieces, patch, end, source(p.cable)) < 3) continue;
      bool found = false;
      for (const CableJunction& j : r.junctions)
        found = found || (std::abs(j.point.x - end.x) < kEps && std::abs(j.point.y - end.y) < kEps);
      if (!found) ++f.missing_dot;
    }
  for (const CableCrossing& c : r.crossings)
    for (const CableRoute& route : r.routes)
      for (const CanvasPoint& p : route.points)
        if (std::abs(p.x - c.point.x) < 5.5f && std::abs(p.y - c.point.y) < 5.5f) ++f.bad_gap;
  return f;
}

void check_clean(const Patch& patch, const std::vector<CanvasBox>& boxes, const CableRouteResult& r) {
  const Faults f = faults_of(patch, boxes, r);
  CHECK(f.through_box == 0);
  CHECK(f.shared_line == 0);
  CHECK(f.bad_dot == 0);
  CHECK(f.missing_dot == 0);
  CHECK(f.bad_gap == 0);
  CHECK(f.long_way == 0);
}

}

TEST_CASE("V11 a single Cable takes the shortest way round the Modules, for random layouts") {
  pmo::ensure_builtin_modules();
  for (int seed = 0; seed < 300; ++seed) {
    CAPTURE(seed);
    Layout l;
    fill_random(l, seed, 10, 1, float(seed % 3) * 24.0f);
    if (l.ed.patch().cables.empty()) continue;
    const CableRouteResult r = route_cables(l.ed.patch(), l.boxes);
    const std::vector<CanvasPoint>& p = r.routes[0].points;
    const float best = shortest_possible(l.boxes, {p.front().x + 14.0f, p.front().y}, {p.back().x - 14.0f, p.back().y}) + 28.0f;
    CHECK(length_of(p) <= 1.05f * best + 60.0f);
    CHECK(r.junctions.empty());
    check_clean(l.ed.patch(), l.boxes, r);
  }
}

TEST_CASE("V11 many Cables: short routes, no shared lines, dots only where three directions meet") {
  pmo::ensure_builtin_modules();
  for (int seed = 0; seed < 200; ++seed) {
    CAPTURE(seed);
    Layout l;
    fill_random(l, 1000 + seed, 12, 6 + seed % 20, 48.0f);
    check_clean(l.ed.patch(), l.boxes, route_cables(l.ed.patch(), l.boxes));
  }
}

TEST_CASE("V11 routing time for 100 Modules and 200 Cables") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  REQUIRE(ed.load(slurp(std::string(PMO_T5_FIXTURE_DIR) + "/stress100_200.json")).ok);
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  const auto start = std::chrono::steady_clock::now();
  const CableRouteResult r = route_cables(ed.patch(), boxes);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  std::printf("BENCH v11_route_all_100_200 ms=%.2f\n", ms);
  CHECK(r.routes.size() == 200);
}

namespace {

struct Wire {
  int from;
  const char* outlet;
  int to;
  const char* port;
  bool param = false;
};

void build(PatchEditor& ed, const std::vector<std::tuple<const char*, double, double>>& modules,
           const std::vector<Wire>& wires) {
  std::vector<uint32_t> ids;
  for (const auto& [type, x, y] : modules) ids.push_back(ed.add_module(type, x, y));
  for (const Wire& w : wires)
    REQUIRE(ed.add_cable(ids[size_t(w.from)], w.outlet, ids[size_t(w.to)], w.param ? "" : w.port,
                         w.param ? w.port : ""));
}

void build_picture_4(PatchEditor& ed) {
  build(ed,
        {{"note_in", 56, 56},
         {"lfo", 56, 293},
         {"envelope", 428, 56},
         {"vca", 809, 56},
         {"additive", 428, 532},
         {"voice_mix", 558, 775},
         {"chorus", 344, 968},
         {"reverb", 724, 968}},
        {{0, "gate", 2, "gate"},
         {0, "velocity", 2, "velocity"},
         {0, "velocity", 4, "centroid", true},
         {0, "pitch", 4, "pitch"},
         {0, "pressure", 4, "bumps", true},
         {1, "out", 4, "fine", true},
         {2, "out", 3, "gain", true},
         {4, "out", 3, "in"},
         {3, "out", 5, "left"},
         {3, "out", 5, "right"},
         {5, "left", 6, "left"},
         {5, "right", 6, "right"},
         {6, "left", 7, "left"},
         {6, "right", 7, "right"}});
}

void build_picture_10(PatchEditor& ed) {
  build(ed, {{"additive", 56, 70}, {"blown", 52, 425}, {"audio_out", 348, 25}, {"lfo", 494, 277}}, {});
  const auto width = [&](uint32_t id) {
    for (const CanvasBox& b : layout_canvas_boxes(ed.patch(), pmo::Registry::global()))
      if (b.module == id) return double(b.world.w());
    return 0.0;
  };
  ed.move_module(1, 324.0 - width(1), 70.0);
  ed.move_module(2, 320.0 - width(2), 425.0);
  REQUIRE(ed.add_cable(1, "out", 3, "left", ""));
  REQUIRE(ed.add_cable(1, "aux", 4, "reset", ""));
  REQUIRE(ed.add_cable(2, "out", 4, "", "rate"));
}

void slide(CanvasBox& box, float dx, float dy) {
  box.world = {box.world.x0 + dx, box.world.y0 + dy, box.world.x1 + dx, box.world.y1 + dy};
  for (std::vector<CanvasPort>* ports : {&box.inlets, &box.outlets, &box.parameters})
    for (CanvasPort& p : *ports) {
      p.center = {p.center.x + dx, p.center.y + dy};
      p.pin = {p.pin.x0 + dx, p.pin.y0 + dy, p.pin.x1 + dx, p.pin.y1 + dy};
    }
}

float best_length(const std::vector<CanvasPoint>& p) {
  return std::abs(p.front().x - p.back().x) + std::abs(p.front().y - p.back().y);
}

}

TEST_CASE("V11 picture 10: the Cable from AUX goes straight over with two bends and shares no line") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  build_picture_10(ed);
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  const CableRouteResult r = route_cables(ed.patch(), boxes);
  check_clean(ed.patch(), boxes, r);
  for (const CableRoute& route : r.routes) {
    CAPTURE(route.index);
    CHECK(route.points.size() == 4);
    CHECK(length_of(route.points) == doctest::Approx(best_length(route.points)));
  }
  CHECK(r.junctions.empty());
}

TEST_CASE("V11 picture 4: no detour round the outside, dots only at branches, Module over Module included") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  build_picture_4(ed);
  const std::vector<CanvasBox> boxes = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  const CableRouteResult r = route_cables(ed.patch(), boxes);
  const Faults f = faults_of(ed.patch(), boxes, r);
  CHECK(f.shared_line == 0);
  CHECK(f.bad_dot == 0);
  CHECK(f.missing_dot == 0);
  CHECK(f.bad_gap == 0);
  float right = 0.0f, bottom = 0.0f;
  for (const CanvasBox& b : boxes) {
    right = std::max(right, b.world.x1);
    bottom = std::max(bottom, b.world.y1);
  }
  for (const CableRoute& route : r.routes) {
    CAPTURE(route.index);
    CHECK(length_of(route.points) <= 2.0f * best_length(route.points) + 420.0f);
    for (const CanvasPoint& p : route.points) {
      CHECK(p.x <= right + 40.0f);
      CHECK(p.y <= bottom);
    }
  }
}

TEST_CASE("V11 Modules packed as tightly as they can be: still no Cable through a Module and no wrong dot") {
  pmo::ensure_builtin_modules();
  int shared_lines = 0;
  for (int seed = 0; seed < 100; ++seed) {
    CAPTURE(seed);
    Layout l;
    fill_random(l, 5000 + seed, 12, 6 + seed % 12, 0.0f);
    const Faults f = faults_of(l.ed.patch(), l.boxes, route_cables(l.ed.patch(), l.boxes));
    CHECK(f.through_box == 0);
    shared_lines += f.shared_line;
    CHECK(f.bad_dot == 0);
    CHECK(f.missing_dot == 0);
    CHECK(f.bad_gap == 0);
  }
  CHECK(shared_lines <= 1);
}

TEST_CASE("V11 a dragged Module's Cables do not flicker between routes") {
  pmo::ensure_builtin_modules();
  PatchEditor ed(pmo::Registry::global());
  build_picture_4(ed);
  const std::vector<CanvasBox> start = layout_canvas_boxes(ed.patch(), pmo::Registry::global());
  int quick_returns = 0;
  for (const uint32_t module : {4u, 5u, 6u, 7u}) {
    CAPTURE(module);
    std::vector<CanvasBox> boxes = start;
    CableRouter router;
    router.update(ed.patch(), boxes);
    std::map<size_t, std::vector<std::pair<int, std::string>>> shapes;
    for (int step = 0; step < 300; ++step) {
      for (CanvasBox& b : boxes)
        if (b.module == module) slide(b, 1.0f, 0.5f);
      router.update(ed.patch(), boxes);
      for (const CableRoute& route : router.result().routes) {
        std::string shape;
        for (size_t i = 1; i < route.points.size(); ++i) {
          const CanvasPoint a = route.points[i - 1], b = route.points[i];
          shape += std::abs(a.y - b.y) <= std::abs(a.x - b.x) ? (b.x > a.x ? 'R' : 'L') : (b.y > a.y ? 'D' : 'U');
        }
        std::vector<std::pair<int, std::string>>& seen = shapes[route.index];
        if (seen.empty() || seen.back().second != shape) seen.push_back({step, shape});
      }
    }
    for (const auto& [cable, seen] : shapes) {
      CAPTURE(cable);
      for (size_t i = 2; i < seen.size(); ++i)
        if (seen[i].second == seen[i - 2].second && seen[i].first - seen[i - 1].first < 8) {
          CHECK(seen[i].first - seen[i - 1].first > 1);
          ++quick_returns;
        }
    }
  }
  CHECK(quick_returns <= 5);
}

TEST_CASE("V11 the human's two pictures drawn in light and dark") {
  const char* folder = std::getenv("PMO_V11_PICTURES");
  if (folder == nullptr) return;
  for (const ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark})
    for (const int picture : {4, 10}) {
      FreshRig rig(1280, 1000, 1.0f, mode, mode == ThemeMode::Light ? "#C93B2B" : "#2E8B57");
      PatchEditor ed(pmo::Registry::global());
      picture == 4 ? build_picture_4(ed) : build_picture_10(ed);
      REQUIRE(rig.load_text(ed.save()));
      rig.app().set_inspector_open(false);
      rig.settle();
      rig.bay().fit_view();
      rig.settle();
      CHECK(rig.h().write_png(std::string(folder) + "/A-picture" + std::to_string(picture) +
                              (mode == ThemeMode::Light ? "-light.png" : "-dark.png")));
    }
}
