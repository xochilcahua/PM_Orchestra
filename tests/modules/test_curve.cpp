// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "block_checks.h"
#include "curve/curve.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::Json;
using pmo::curve_block::Curve;
using pmo::curve_block::CurveScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Curve>("in");
  int out = find_outlet<Curve>("out");
  int model = find_param<Curve>("model");
  int outside = find_param<Curve>("outside");
};

struct Pt {
  double x;
  double y;
};

int round_half_up(double x) {
  const double f = std::floor(x);
  return int((x - f) >= 0.5 ? f + 1.0 : f);
}

Json make_curve_json(const std::vector<Pt>& pts) {
  Json arr = Json::array();
  for (const Pt& p : pts) arr.push_back(Json{{"x", p.x}, {"y", p.y}});
  return Json{{"points", arr}};
}

std::vector<Pt> default_points() { return {{-1.0, -1.0}, {1.0, 1.0}}; }

std::vector<double> compute_tangents(const std::vector<Pt>& pts) {
  const size_t n = pts.size();
  std::vector<double> d(n - 1, 0.0);
  for (size_t i = 0; i + 1 < n; ++i) d[i] = (pts[i + 1].y - pts[i].y) / (pts[i + 1].x - pts[i].x);
  std::vector<double> m(n, 0.0);
  m[0] = d[0];
  m[n - 1] = d[n - 2];
  for (size_t i = 1; i + 1 < n; ++i) {
    if (d[i - 1] * d[i] > 0.0)
      m[i] = 0.5 * (d[i - 1] + d[i]);
    else
      m[i] = 0.0;
  }
  for (size_t i = 0; i + 1 < n; ++i) {
    if (d[i] == 0.0) {
      m[i] = 0.0;
      m[i + 1] = 0.0;
    } else {
      const double a = m[i] / d[i];
      const double b = m[i + 1] / d[i];
      const double s2 = a * a + b * b;
      if (s2 > 9.0) {
        const double tau = 3.0 / std::sqrt(s2);
        m[i] = tau * a * d[i];
        m[i + 1] = tau * b * d[i];
      }
    }
  }
  return m;
}

double eval_curve_ref(const std::vector<Pt>& pts, int model, int outside, double raw_x) {
  const double x = finite_ref(raw_x);
  const size_t n = pts.size();
  const double xmin = pts[0].x;
  const double xmax = pts[n - 1].x;
  const std::vector<double> m = compute_tangents(pts);
  double qx = x;
  if (x < xmin || x > xmax) {
    if (outside == 0) {
      return finite_ref(x < xmin ? pts[0].y : pts[n - 1].y);
    }
    if (outside == 1) {
      if (model == 2) return finite_ref(x < xmin ? pts[0].y : pts[n - 1].y);
      const bool left = x < xmin;
      const double edge_x = left ? xmin : xmax;
      const double edge_y = left ? pts[0].y : pts[n - 1].y;
      const double slope = (model == 0)
                               ? (left ? (pts[1].y - pts[0].y) / (pts[1].x - pts[0].x)
                                       : (pts[n - 1].y - pts[n - 2].y) /
                                             (pts[n - 1].x - pts[n - 2].x))
                               : (left ? m[0] : m[n - 1]);
      return finite_ref(edge_y + slope * (x - edge_x));
    }
    const double span = xmax - xmin;
    qx = xmin + (x - xmin) - span * std::floor((x - xmin) / span);
    if (qx >= xmax) qx = xmin;
  }
  if (qx >= xmax) return finite_ref(pts[n - 1].y);
  size_t seg = 0;
  while (seg + 1 < n - 1 && qx >= pts[seg + 1].x) ++seg;
  const double x0 = pts[seg].x;
  const double x1 = pts[seg + 1].x;
  const double y0 = pts[seg].y;
  const double y1 = pts[seg + 1].y;
  if (model == 2) return finite_ref(y0);
  const double h = x1 - x0;
  const double t = (qx - x0) / h;
  if (model == 0) return finite_ref(y0 + t * (y1 - y0));
  const double t2 = t * t;
  const double t3 = t2 * t;
  const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
  const double h10 = t3 - 2.0 * t2 + t;
  const double h01 = -2.0 * t3 + 3.0 * t2;
  const double h11 = t3 - t2;
  return finite_ref(h00 * y0 + h10 * h * m[seg] + h01 * y1 + h11 * h * m[seg + 1]);
}

template <class M = Curve>
RigResult run_curve(const Ids& ids, const LaneSignals& in, const LaneSignals& model,
                    const LaneSignals& outside, int lanes, const Json* data = nullptr,
                    int block = kBlock, float sr = kSr, bool connect_in = true) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 501});
  if (connect_in) rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  rig.set_param(ids.outside, outside);
  if (data != nullptr) rig.set_data(data->dump());
  return rig.run(int(model[0].size()));
}

void expect_rejected(const Json& bad, const char* context) {
  std::string error;
  const auto loaded = pmo::load_data(pmo::entry_of<Curve>(), bad, pmo::Setup{kSr, kBlock}, error);
  CAPTURE(context);
  CAPTURE(error);
  CHECK(loaded == nullptr);
  CHECK(error.rfind("curve: ", 0) == 0);
}

void expect_accepted(const Json& good, const char* context) {
  std::string error;
  const auto loaded = pmo::load_data(pmo::entry_of<Curve>(), good, pmo::Setup{kSr, kBlock}, error);
  CAPTURE(context);
  CAPTURE(error);
  CHECK(loaded != nullptr);
}

std::vector<float> run_data_swap(const Ids& ids, float sr, int frames_total,
                                 const std::vector<std::pair<int, const void*>>& swaps,
                                 const std::vector<float>& input_vals) {
  constexpr int kBlk = 16;
  const auto entry = pmo::entry_of<Curve>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{sr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> in_buf(static_cast<size_t>(kBlk), pmo::f4(0.0f));
  std::vector<pmo::f4> model_buf(static_cast<size_t>(kBlk), pmo::f4(0.0f));
  std::vector<pmo::f4> out_buf(static_cast<size_t>(kBlk), pmo::f4(0.0f));
  std::vector<pmo::f4> outside_buf(static_cast<size_t>(kBlk), pmo::f4(0.0f));

  const int n_in = int(Curve::info.inlets.size());
  const int n_p = int(Curve::info.params.size());
  const int n_o = int(Curve::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  in_ptrs[size_t(ids.in)] = in_buf.data();
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = model_buf.data();
  p_ptrs[size_t(ids.outside)] = outside_buf.data();
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), nullptr);
  out_ptrs[size_t(ids.out)] = out_buf.data();
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) conn[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), pmo::kAllLanes);
  pmo::Rng rngs[4];
  pmo::Transport tr;
  pmo::GroupSignals sig;
  sig.frames = kBlk;
  sig.inlets = in_ptrs.data();
  sig.connected = conn.get();
  sig.params = p_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  const pmo::DenormalGuard guard;
  const int frames_rendered = (frames_total + kBlk - 1) / kBlk * kBlk;
  std::vector<float> out(static_cast<size_t>(frames_rendered), 0.0f);
  const void* cur_data = swaps.empty() ? nullptr : swaps[0].second;
  size_t next_swap = 0;
  for (int base = 0; base < frames_total; base += kBlk) {
    while (next_swap < swaps.size() && base >= swaps[next_swap].first) {
      cur_data = swaps[next_swap].second;
      ++next_swap;
    }
    for (int i = 0; i < kBlk; ++i) {
      const int at = std::min(base + i, frames_total - 1);
      in_buf[size_t(i)] = pmo::f4(input_vals[size_t(at)]);
    }
    sig.data = cur_data;
    inst->process(0, 1, sig);
    for (int i = 0; i < kBlk; ++i) out[size_t(base + i)] = out_buf[size_t(i)][0];
  }
  out.resize(static_cast<size_t>(frames_total));
  return out;
}

std::vector<float> run_data_swap(const Ids& ids, float sr, int frames_total,
                                 const std::vector<std::pair<int, const void*>>& swaps,
                                 float input_val) {
  return run_data_swap(ids, sr, frames_total, swaps,
                       std::vector<float>(static_cast<size_t>(frames_total), input_val));
}

LaneSignals run_group_swap_with_reset(const Ids& ids, float sr, int frames_total,
                                      const void* first_data, const void* second_data, int swap_at,
                                      int reset_at, bool reset_lane_1, float input_val) {
  constexpr int kBlk = 16;
  const auto entry = pmo::entry_of<Curve>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{sr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> in_buf(static_cast<size_t>(kBlk), pmo::f4(input_val));
  std::vector<pmo::f4> model_buf(static_cast<size_t>(kBlk), pmo::f4(0.0f));
  std::vector<pmo::f4> out_buf(static_cast<size_t>(kBlk), pmo::f4(0.0f));
  std::vector<pmo::f4> outside_buf(static_cast<size_t>(kBlk), pmo::f4(0.0f));

  const int n_in = int(Curve::info.inlets.size());
  const int n_p = int(Curve::info.params.size());
  const int n_o = int(Curve::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  in_ptrs[size_t(ids.in)] = in_buf.data();
  std::vector<const pmo::f4*> p_ptrs(static_cast<size_t>(n_p), nullptr);
  p_ptrs[size_t(ids.model)] = model_buf.data();
  p_ptrs[size_t(ids.outside)] = outside_buf.data();
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_o), nullptr);
  out_ptrs[size_t(ids.out)] = out_buf.data();
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) conn[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(static_cast<size_t>(n_p), pmo::kAllLanes);
  pmo::Rng rngs[4];
  pmo::Transport tr;
  pmo::GroupSignals sig;
  sig.frames = kBlk;
  sig.inlets = in_ptrs.data();
  sig.connected = conn.get();
  sig.params = p_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  const pmo::DenormalGuard guard;
  LaneSignals out(4, std::vector<float>(static_cast<size_t>(frames_total), 0.0f));
  for (int base = 0; base < frames_total; base += kBlk) {
    if (reset_lane_1 && base == reset_at) inst->reset(0, pmo::LaneBits(0b0010));
    sig.data = base < swap_at ? first_data : second_data;
    inst->process(0, pmo::kAllLanes, sig);
    for (int i = 0; i < kBlk; ++i)
      for (int l = 0; l < 4; ++l) out[size_t(l)][size_t(base + i)] = out_buf[size_t(i)][l];
  }
  return out;
}

}

TEST_CASE("curve: ports, group, Parameter ranges, defaults and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Curve::info.type) == "curve");
  CHECK(std::string(Curve::info.group) == "Math");
  CHECK(Curve::info.inlets.size() == 1);
  CHECK(Curve::info.outlets.size() == 1);
  CHECK(Curve::info.params.size() == 2);
  CHECK(std::string(Curve::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Curve::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Curve::info.params[size_t(ids.model)];
  CHECK(std::string(model.label) == "Shape");
  check_choice_options(model, {"Linear", "Smooth", "Step"});
  CHECK(model.def == 0.0f);

  const auto& outside = Curve::info.params[size_t(ids.outside)];
  CHECK(std::string(outside.label) == "Outside");
  check_choice_options(outside, {"Hold", "Line", "Wrap"});
  CHECK(outside.def == 0.0f);
}

TEST_CASE("curve: all ten worked examples match exact values") {
  const Ids ids;
  constexpr int kFrames = 16;
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals one = const_lanes(1, kFrames, 1.0f);
  const LaneSignals two = const_lanes(1, kFrames, 2.0f);

  {
    const RigResult r = run_curve(ids, const_lanes(1, kFrames, -0.25f), zero, zero, 1);
    require_close_abs(r.outlets[size_t(ids.out)][0][0], -0.25, 1e-6);
  }
  {
    const RigResult r = run_curve(ids, const_lanes(1, kFrames, -1.5f), zero, zero, 1);
    require_close_abs(r.outlets[size_t(ids.out)][0][0], -1.0, 1e-6);
  }
  {
    const RigResult r = run_curve(ids, const_lanes(1, kFrames, 1.5f), zero, zero, 1);
    require_close_abs(r.outlets[size_t(ids.out)][0][0], 1.0, 1e-6);
  }
  {
    const RigResult r = run_curve(ids, const_lanes(1, kFrames, 1.5f), zero, one, 1);
    require_close_abs(r.outlets[size_t(ids.out)][0][0], 1.5, 1e-6);
  }
  {
    const RigResult r = run_curve(ids, const_lanes(1, kFrames, 1.25f), zero, two, 1);
    require_close_abs(r.outlets[size_t(ids.out)][0][0], -0.75, 1e-6);
  }
  {
    const RigResult r = run_curve(ids, const_lanes(1, kFrames, -1.25f), zero, two, 1);
    require_close_abs(r.outlets[size_t(ids.out)][0][0], 0.75, 1e-6);
  }
  const Json tri = make_curve_json({{0.0, 0.0}, {0.5, 1.0}, {1.0, 0.0}});
  {
    const RigResult r = run_curve(ids, const_lanes(1, kFrames, 0.75f), zero, zero, 1, &tri);
    require_close_abs(r.outlets[size_t(ids.out)][0][0], 0.5, 1e-6);
  }
  {
    LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
    in[0][0] = 0.49f;
    in[0][1] = 0.5f;
    in[0][2] = 1.0f;
    const RigResult r = run_curve(ids, in, two, zero, 1, &tri);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_close_abs(out[0], 0.0, 1e-6);
    require_close_abs(out[1], 1.0, 1e-6);
    require_close_abs(out[2], 0.0, 1e-6);
  }
  const Json plateau = make_curve_json({{0.0, 0.0}, {0.5, 1.0}, {1.0, 1.0}});
  {
    const RigResult r = run_curve(ids, const_lanes(1, kFrames, 0.75f), one, zero, 1, &plateau);
    require_close_abs(r.outlets[size_t(ids.out)][0][0], 1.0, 1e-6);
  }
  {
    const RigResult r =
        run_curve(ids, const_lanes(1, kFrames, std::numeric_limits<float>::quiet_NaN()), zero, zero,
                  1);
    CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][0]) == pmot::bits(0.0f));
  }
}

TEST_CASE("curve: matches double-precision reference for all Models, Outside modes and edges") {
  const Ids ids;
  const std::vector<Pt> steep = {{-1.0, 0.0}, {-0.5, 0.01}, {0.0, 1.0}, {0.5, 1.0}, {1.0, 0.5}};
  const std::vector<Pt> neg_slope = {{-0.6, 0.8}, {0.2, -0.4}, {0.8, -0.9}};
  std::vector<Pt> sixteen;
  for (int i = 0; i < 16; ++i) {
    const double x = -1.0 + 2.0 * double(i) / 15.0;
    const double y = std::sin(double(i) * 0.9) * 0.9;
    sixteen.push_back({x, y});
  }
  const std::vector<std::vector<Pt>> curves = {default_points(), steep, neg_slope, sixteen};

  std::vector<float> test_x;
  for (int i = -200; i <= 200; ++i) test_x.push_back(float(i) * 0.015f);
  test_x.push_back(-1.0f);
  test_x.push_back(-0.6f);
  test_x.push_back(-0.5f);
  test_x.push_back(0.0f);
  test_x.push_back(0.2f);
  test_x.push_back(0.5f);
  test_x.push_back(0.8f);
  test_x.push_back(1.0f);
  test_x.push_back(-0.6001f);
  test_x.push_back(0.8001f);
  while (test_x.size() % size_t(kBlock) != 0) test_x.push_back(0.0f);
  const int frames = int(test_x.size());

  for (size_t ci = 0; ci < curves.size(); ++ci) {
    const Json data = make_curve_json(curves[ci]);
    for (int model = 0; model < 3; ++model) {
      for (int outside = 0; outside < 3; ++outside) {
        const RigResult r =
            run_curve(ids, {test_x}, const_lanes(1, frames, float(model)),
                      const_lanes(1, frames, float(outside)), 1, &data);
        require_finite_bounded(r);
        const auto& out = r.outlets[size_t(ids.out)][0];
        for (int i = 0; i < frames; ++i) {
          const double exp = eval_curve_ref(curves[ci], model, outside, double(test_x[size_t(i)]));
          CAPTURE(ci);
          CAPTURE(model);
          CAPTURE(outside);
          CAPTURE(i);
          const double tol = (model == 2) ? 1e-6 : 2e-5;
          if (model == 2 || outside == 2) {
            const double first = curves[ci].front().x;
            const double period = curves[ci].back().x - first;
            const double raw = double(test_x[size_t(i)]);
            const double x = outside == 2 ? first + std::remainder(raw - first, period) : raw;
            const bool on_knot =
                std::any_of(curves[ci].begin(), curves[ci].end(),
                            [&](const Pt& p) {
                              return std::fabs(x - p.x) < 1e-5 ||
                                     (outside == 2 && std::fabs(x + period - p.x) < 1e-5);
                            });
            if (on_knot) continue;
          }
          require_close_abs(out[size_t(i)], exp, tol);
        }
      }
    }
  }

  const Json steep_json = make_curve_json(steep);
  const double m0_clamped = compute_tangents(steep)[0];
  const double d0_raw = (steep[1].y - steep[0].y) / (steep[1].x - steep[0].x);
  CHECK(std::fabs(m0_clamped - d0_raw) > 0.01);
  const RigResult r_smooth_line = run_curve(ids, const_lanes(1, 16, -2.0f), const_lanes(1, 16, 1.0f),
                                            const_lanes(1, 16, 1.0f), 1, &steep_json);
  const double exp_m_ext = steep[0].y + m0_clamped * (-2.0 - steep[0].x);
  const double wrong_d_ext = steep[0].y + d0_raw * (-2.0 - steep[0].x);
  require_close_abs(r_smooth_line.outlets[size_t(ids.out)][0][0], exp_m_ext, 1e-5);
  CHECK(std::fabs(double(r_smooth_line.outlets[size_t(ids.out)][0][0]) - wrong_d_ext) > 0.01);

  const RigResult r_step_line = run_curve(ids, const_lanes(1, 16, 2.0f), const_lanes(1, 16, 2.0f),
                                          const_lanes(1, 16, 1.0f), 1, &steep_json);
  require_close_abs(r_step_line.outlets[size_t(ids.out)][0][0], 0.5, 1e-6);

  const Json plateau = make_curve_json({{0.0, 0.0}, {0.5, 1.0}, {1.0, 1.0}});
  LaneSignals dense_in(1, std::vector<float>(256, 0.0f));
  for (int i = 0; i < 256; ++i) dense_in[0][size_t(i)] = float(i) / 255.0f;
  const RigResult r_mono =
      run_curve(ids, dense_in, const_lanes(1, 256, 1.0f), const_lanes(1, 256, 0.0f), 1, &plateau);
  for (int i = 0; i < 256; ++i) {
    const float v = r_mono.outlets[size_t(ids.out)][0][size_t(i)];
    CHECK(v >= -1e-6f);
    CHECK(v <= 1.0f + 1e-6f);
    if (i > 0) CHECK(v >= r_mono.outlets[size_t(ids.out)][0][size_t(i - 1)] - 1e-6f);
  }
}

TEST_CASE("curve: data validation rejects every damaged shape and accepts valid edges") {
  expect_accepted(make_curve_json({{-1.0, -1.0}, {1.0, 1.0}}), "default 2-point");
  expect_accepted(make_curve_json({{0.0, -1.0}, {0.0001, 1.0}}), "exact 1e-4 spacing");
  {
    Json sixteen = Json::array();
    for (int i = 0; i < 16; ++i)
      sixteen.push_back(Json{{"x", -1.0 + 2.0 * double(i) / 15.0}, {"y", 0.0}});
    expect_accepted(Json{{"points", sixteen}}, "16 points");
  }
  {
    Json with_extra = make_curve_json({{-1.0, 0.0}, {1.0, 0.5}});
    with_extra["future_key"] = Json{{"keep", true}};
    expect_accepted(with_extra, "unknown top-level key ignored");
  }

  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double pinf = std::numeric_limits<double>::infinity();
  const double ninf = -std::numeric_limits<double>::infinity();

  expect_rejected(Json(nullptr), "data is null");
  expect_rejected(Json::array(), "data is array");
  expect_rejected(Json("points"), "data is string");
  expect_rejected(Json(42), "data is number");
  expect_rejected(Json(true), "data is bool");
  expect_rejected(Json{{"other", 1}}, "missing points key");
  expect_rejected(Json{{"points", Json::object()}}, "points is object");
  expect_rejected(Json{{"points", Json::array()}}, "0 points");
  expect_rejected(make_curve_json({{0.0, 0.0}}), "1 point");
  {
    Json seventeen = Json::array();
    for (int i = 0; i < 17; ++i)
      seventeen.push_back(Json{{"x", -1.0 + 2.0 * double(i) / 16.0}, {"y", 0.0}});
    expect_rejected(Json{{"points", seventeen}}, "17 points");
  }
  expect_rejected(Json{{"points", Json{1, Json{{"x", 1.0}, {"y", 1.0}}}}}, "point not object");
  expect_rejected(Json{{"points", Json{Json{{"y", 0.0}}, Json{{"x", 1.0}, {"y", 1.0}}}}},
                  "point missing x");
  expect_rejected(Json{{"points", Json{Json{{"x", -1.0}}, Json{{"x", 1.0}, {"y", 1.0}}}}},
                  "point missing y");
  expect_rejected(
      Json{{"points", Json{Json{{"x", "0"}, {"y", 0.0}}, Json{{"x", 1.0}, {"y", 1.0}}}}},
      "x is string");
  expect_rejected(
      Json{{"points", Json{Json{{"x", false}, {"y", 0.0}}, Json{{"x", 1.0}, {"y", 1.0}}}}},
      "x is bool");
  expect_rejected(
      Json{{"points", Json{Json{{"x", nullptr}, {"y", 0.0}}, Json{{"x", 1.0}, {"y", 1.0}}}}},
      "x is null");
  expect_rejected(
      Json{{"points", Json{Json{{"x", -1.0}, {"y", "0"}}, Json{{"x", 1.0}, {"y", 1.0}}}}},
      "y is string");
  expect_rejected(
      Json{{"points", Json{Json{{"x", -1.0}, {"y", true}}, Json{{"x", 1.0}, {"y", 1.0}}}}},
      "y is bool");
  expect_rejected(
      Json{{"points", Json{Json{{"x", -1.0}, {"y", nullptr}}, Json{{"x", 1.0}, {"y", 1.0}}}}},
      "y is null");
  expect_rejected(make_curve_json({{nan, 0.0}, {1.0, 1.0}}), "x is NaN");
  expect_rejected(make_curve_json({{pinf, 0.0}, {1.0, 1.0}}), "x is +inf");
  expect_rejected(make_curve_json({{ninf, 0.0}, {1.0, 1.0}}), "x is -inf");
  expect_rejected(make_curve_json({{-1.0, nan}, {1.0, 1.0}}), "y is NaN");
  expect_rejected(make_curve_json({{-1.0, pinf}, {1.0, 1.0}}), "y is +inf");
  expect_rejected(make_curve_json({{-1.0, ninf}, {1.0, 1.0}}), "y is -inf");
  expect_rejected(make_curve_json({{-1.0001, 0.0}, {1.0, 1.0}}), "x below -1");
  expect_rejected(make_curve_json({{-1.0, 0.0}, {1.0001, 1.0}}), "x above 1");
  expect_rejected(make_curve_json({{-1.0, -1.0001}, {1.0, 1.0}}), "y below -1");
  expect_rejected(make_curve_json({{-1.0, 0.0}, {1.0, 1.0001}}), "y above 1");
  expect_rejected(make_curve_json({{0.5, 0.0}, {0.5, 1.0}}), "duplicate x");
  expect_rejected(make_curve_json({{0.5, 0.0}, {0.25, 1.0}}), "decreasing x");
  expect_rejected(make_curve_json({{0.0, 0.0}, {0.00009, 1.0}}), "spacing below 1e-4");
  expect_rejected(make_curve_json({{-1.0, 0.0}, {0.0, 0.5}, {0.00005, 1.0}}),
                  "interior spacing below 1e-4");
}

TEST_CASE("curve: live data swap crossfades linearly over 5 ms and first block never fades") {
  const Ids ids;
  std::string err;
  const auto entry = pmo::entry_of<Curve>();
  const auto a =
      pmo::load_data(entry, make_curve_json({{-1.0, -1.0}, {1.0, -1.0}}), pmo::Setup{kSr, kBlock},
                     err);
  const auto b =
      pmo::load_data(entry, make_curve_json({{-1.0, 1.0}, {1.0, 1.0}}), pmo::Setup{kSr, kBlock},
                     err);
  const auto c =
      pmo::load_data(entry, make_curve_json({{-1.0, -0.5}, {1.0, -0.5}}), pmo::Setup{kSr, kBlock},
                     err);
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);
  REQUIRE(c != nullptr);

  for (float sr : {48000.0f, 44100.0f}) {
    const int fade_len = round_half_up(0.005 * double(sr));
    const int swap_at = 256;
    const int total = swap_at + fade_len + 256;
    const std::vector<float> out =
        run_data_swap(ids, sr, total, {{0, a.get()}, {swap_at, b.get()}}, 0.0f);
    for (int i = 0; i < swap_at; ++i) {
      CAPTURE(sr);
      CAPTURE(i);
      CHECK(pmot::bits(out[size_t(i)]) == pmot::bits(-1.0f));
    }
    const double max_step = 2.0 / double(fade_len) + 1e-4;
    for (int i = swap_at; i < swap_at + fade_len; ++i) {
      const double step = double(out[size_t(i)]) - double(out[size_t(i - 1)]);
      CAPTURE(sr);
      CAPTURE(i);
      CHECK(step >= -1e-6);
      CHECK(step <= max_step);
    }
    require_close_abs(out[size_t(swap_at + fade_len / 2)], 0.0, max_step);
    for (int i = swap_at + fade_len; i < total; ++i) {
      CAPTURE(sr);
      CAPTURE(i);
      require_close_abs(out[size_t(i)], 1.0, 1e-6);
    }
  }

  const int fade_len = round_half_up(0.005 * double(kSr));
  const std::vector<float> to_null =
      run_data_swap(ids, kSr, 256 + fade_len + 128, {{0, b.get()}, {256, nullptr}}, -0.5f);
  const double max_null_step = 1.5 / double(fade_len) + 1e-4;
  for (int i = 256; i < 256 + fade_len; ++i) {
    const double diff = std::fabs(double(to_null[size_t(i)]) - double(to_null[size_t(i - 1)]));
    CAPTURE(i);
    CHECK(diff <= max_null_step);
  }
  for (int i = 256 + fade_len; i < int(to_null.size()); ++i)
    require_close_abs(to_null[size_t(i)], -0.5, 1e-6);

  const std::vector<float> mid_swap =
      run_data_swap(ids, kSr, 128 + 64 + fade_len + 128,
                    {{0, a.get()}, {128, b.get()}, {192, c.get()}}, 0.0f);
  pmot::module_checks::require_clean(mid_swap);
  for (int i = 192 + fade_len; i < int(mid_swap.size()); ++i)
    require_close_abs(mid_swap[size_t(i)], -0.5, 1e-6);
}

TEST_CASE("curve: connected against unconnected Inlet and audio-rate evaluation") {
  const Ids ids;
  constexpr int kFrames = 128;
  const Json data = make_curve_json({{-1.0, 0.75}, {1.0, -0.25}});
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const RigResult r_unconn = run_curve(ids, zero, zero, zero, 1, &data, kBlock, kSr, false);
  const RigResult r_conn =
      run_curve(ids, const_lanes(1, kFrames, 0.5f), zero, zero, 1, &data, kBlock, kSr, true);
  for (int i = 0; i < kFrames; ++i) {
    require_close_abs(r_unconn.outlets[size_t(ids.out)][0][size_t(i)], 0.25, 1e-6);
    require_close_abs(r_conn.outlets[size_t(ids.out)][0][size_t(i)], 0.0, 1e-6);
  }

  const LaneSignals sweep = sweep_lanes(1, 256, -1.5f, 1.5f);
  const RigResult r_audio =
      run_curve(ids, sweep, const_lanes(1, 256, 0.0f), const_lanes(1, 256, 1.0f), 1, &data);
  const std::vector<Pt> pts = {{-1.0, 0.75}, {1.0, -0.25}};
  for (int i = 0; i < 256; ++i) {
    const double exp = eval_curve_ref(pts, 0, 1, double(sweep[0][size_t(i)]));
    CAPTURE(i);
    require_close_abs(r_audio.outlets[size_t(ids.out)][0][size_t(i)], exp, 1e-5);
  }
}

TEST_CASE("curve: bad samples on Inlet stay finite within 1e6 and recover immediately") {
  const Ids ids;
  constexpr int kFrames = 128;
  const Json data = make_curve_json({{-1.0, -0.5}, {0.0, 0.5}, {1.0, 0.9}});
  const std::vector<Pt> pts = {{-1.0, -0.5}, {0.0, 0.5}, {1.0, 0.9}};
  for (int model = 0; model < 3; ++model) {
    for (int outside = 0; outside < 3; ++outside) {
      for (float bad : bad_inlet_values()) {
        LaneSignals in = const_lanes(1, kFrames, 0.25f);
        for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
        const RigResult r =
            run_curve(ids, in, const_lanes(1, kFrames, float(model)),
                      const_lanes(1, kFrames, float(outside)), 1, &data);
        require_finite_bounded(r);
        const double exp = eval_curve_ref(pts, model, outside, 0.25);
        for (int i = 16; i < kFrames; ++i) {
          CAPTURE(model);
          CAPTURE(outside);
          CAPTURE(i);
          require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 2e-5);
        }
      }
    }
  }
  const RigResult r_nan_const = run_curve(
      ids, const_lanes(1, kFrames, std::numeric_limits<float>::quiet_NaN()),
      const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 0.0f), 1, &data);
  require_close_abs(r_nan_const.outlets[size_t(ids.out)][0][0], 0.5, 1e-6);
}

TEST_CASE("curve: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  const Json data =
      make_curve_json({{-1.0, -0.8}, {-0.3, 0.2}, {0.1, -0.4}, {0.6, 0.9}, {1.0, 0.1}});
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 5101);
    std::vector<float> models(static_cast<size_t>(lanes), 0.0f);
    std::vector<float> outsides(static_cast<size_t>(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) {
      models[size_t(l)] = float(l % 3);
      outsides[size_t(l)] = float((l / 3) % 3);
    }
    const RigResult rs =
        run_curve<CurveScalar>(ids, in, const_per_lane(models, kFrames),
                               const_per_lane(outsides, kFrames), lanes, &data);
    const RigResult rv = run_curve<Curve>(ids, in, const_per_lane(models, kFrames),
                                          const_per_lane(outsides, kFrames), lanes, &data);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("curve: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const Json data = make_curve_json({{-1.0, -0.5}, {-0.2, 0.8}, {0.4, -0.3}, {1.0, 0.9}});
  const LaneSignals in = random_lane_signals(4, kFrames, -2.5f, 2.5f, 5201);
  const LaneSignals model = const_per_lane({0, 1, 2, 1}, kFrames);
  const LaneSignals outside = const_per_lane({0, 1, 2, 2}, kFrames);
  const RigResult r1 = run_curve(ids, in, model, outside, 4, &data, 1);
  const RigResult r64 = run_curve(ids, in, model, outside, 4, &data, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("curve: rapid swaps every 16 frames with moving input and 16 to 2 points stay smooth") {
  const Ids ids;
  const int fade_len = round_half_up(0.005 * double(kSr));
  std::vector<Pt> pts16;
  for (int i = 0; i < 16; ++i)
    pts16.push_back({-1.0 + 2.0 * double(i) / 15.0, (i % 2 == 0) ? -0.9 : 0.9});
  const std::vector<Pt> pts2 = {{-1.0, 0.8}, {1.0, -0.8}};
  std::string err;
  const auto entry = pmo::entry_of<Curve>();
  const auto c16 = pmo::load_data(entry, make_curve_json(pts16), pmo::Setup{kSr, kBlock}, err);
  const auto c2 = pmo::load_data(entry, make_curve_json(pts2), pmo::Setup{kSr, kBlock}, err);
  REQUIRE(c16 != nullptr);
  REQUIRE(c2 != nullptr);

  const int total = 320 + fade_len + 64;
  std::vector<std::pair<int, const void*>> swaps;
  for (int b = 0; b < 20; ++b)
    swaps.push_back({b * 16, (b % 2 == 0) ? c16.get() : c2.get()});
  swaps.push_back({320, c2.get()});

  const std::vector<float> out_const = run_data_swap(ids, kSr, total, swaps, 0.0f);
  pmot::module_checks::require_clean(out_const);
  const double fade_budget = 2.0 / double(fade_len) + 1e-4;
  for (int i = 1; i < total; ++i) {
    const double diff = std::fabs(double(out_const[size_t(i)]) - double(out_const[size_t(i - 1)]));
    CAPTURE(i);
    CHECK(diff <= fade_budget);
  }
  const double target_const = eval_curve_ref(pts2, 0, 0, 0.0);
  for (int i = 320 + fade_len; i < total; ++i)
    require_close_abs(out_const[size_t(i)], target_const, 1e-5);

  std::vector<float> moving(static_cast<size_t>(total), 0.0f);
  for (int i = 0; i < total; ++i)
    moving[size_t(i)] = float(0.9 * std::sin(2.0 * 3.141592653589793 * double(i) / 512.0));
  const std::vector<float> out_move = run_data_swap(ids, kSr, total, swaps, moving);
  pmot::module_checks::require_clean(out_move);
  for (int i = 1; i < total; ++i) {
    const double d16 = std::fabs(eval_curve_ref(pts16, 0, 0, double(moving[size_t(i)])) -
                                 eval_curve_ref(pts16, 0, 0, double(moving[size_t(i - 1)])));
    const double d2 = std::fabs(eval_curve_ref(pts2, 0, 0, double(moving[size_t(i)])) -
                                eval_curve_ref(pts2, 0, 0, double(moving[size_t(i - 1)])));
    const double allowed = fade_budget + std::max(d16, d2);
    const double diff = std::fabs(double(out_move[size_t(i)]) - double(out_move[size_t(i - 1)]));
    CAPTURE(i);
    CHECK(diff <= allowed);
  }
  for (int i = 320 + fade_len; i < total; ++i) {
    CAPTURE(i);
    require_close_abs(out_move[size_t(i)], eval_curve_ref(pts2, 0, 0, double(moving[size_t(i)])),
                      1e-5);
  }
}

TEST_CASE("curve: resetting one Lane during a fade snaps that Lane and leaves others bit-identical") {
  const Ids ids;
  const int fade_len = round_half_up(0.005 * double(kSr));
  const int total = 16 + fade_len + 64;
  std::string err;
  const auto entry = pmo::entry_of<Curve>();
  const auto a = pmo::load_data(entry, make_curve_json({{-1.0, -1.0}, {1.0, -1.0}}),
                                pmo::Setup{kSr, kBlock}, err);
  const auto b = pmo::load_data(entry, make_curve_json({{-1.0, 1.0}, {1.0, 1.0}}),
                                pmo::Setup{kSr, kBlock}, err);
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);

  const LaneSignals plain =
      run_group_swap_with_reset(ids, kSr, total, a.get(), b.get(), 16, 64, false, 0.0f);
  const LaneSignals with_reset =
      run_group_swap_with_reset(ids, kSr, total, a.get(), b.get(), 16, 64, true, 0.0f);
  for (int lane : {0, 2, 3}) {
    CAPTURE(lane);
    require_bit_exact(LaneSignals{plain[size_t(lane)]}, LaneSignals{with_reset[size_t(lane)]});
  }
  for (int i = 64; i < total; ++i) {
    CAPTURE(i);
    CHECK(pmot::bits(with_reset[1][size_t(i)]) == pmot::bits(1.0f));
  }
  CHECK(plain[1][64] < 0.0f);
}

TEST_CASE("curve: Wrap with input 1e6 and span 1e-4 stays finite and inside point range") {
  const Ids ids;
  constexpr int kFrames = 16;
  const Json narrow = make_curve_json({{0.0, -1.0}, {0.0001, 1.0}});
  const Json wide = make_curve_json(default_points());
  const std::vector<float> extremes = {1.0e6f, -1.0e6f, 1.0e30f, -1.0e30f};
  for (int model = 0; model < 3; ++model) {
    for (float x : extremes) {
      const RigResult rn =
          run_curve(ids, const_lanes(1, kFrames, x), const_lanes(1, kFrames, float(model)),
                    const_lanes(1, kFrames, 2.0f), 1, &narrow);
      require_finite_bounded(rn, 1.0);
      const RigResult rw =
          run_curve(ids, const_lanes(1, kFrames, x), const_lanes(1, kFrames, float(model)),
                    const_lanes(1, kFrames, 2.0f), 1, &wide);
      require_finite_bounded(rw, 1.0);
      if (model == 0) require_close_abs(rw.outlets[size_t(ids.out)][0][0], 0.0, 1e-5);
    }
  }
}

TEST_CASE("curve: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Curve>();
}

TEST_CASE("curve: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  std::vector<Pt> sixteen;
  for (int i = 0; i < 16; ++i)
    sixteen.push_back({-1.0 + 2.0 * double(i) / 15.0, std::sin(double(i) * 0.7)});
  const Json data = make_curve_json(sixteen);
  ModuleRig rig =
      ModuleRig::of<Curve>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr, 1.2));
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.outside, const_lanes(16, kFrames, 2.0f));
  rig.set_data(data.dump());
  check_bench_budget(rig, 1.0, "curve");
}
