// SPDX-License-Identifier: GPL-3.0-or-later
#include "segments.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <cmath>
#include <stdexcept>
#include <string>

namespace pmo::segments_block {
namespace {

std::atomic<uint64_t> g_segments_revision{0};

SegmentPoint make_point(double time, float level, float shape, bool falling) {
  SegmentPoint pt;
  pt.time = time;
  pt.level = level;
  pt.shape = shape;
  const float b = shape * -3.0f;
  pt.b = falling ? -b : b;
  pt.u = pt.b * 0.6931471805599453f;
  pt.direct_den = pmo::math::exp2(pt.b) - 1.0f;
  pt.small_den = pmo::dsp::curve_series(pt.u);
  pt.use_small = pmo::math::abs(pt.b) < 0.25f;
  if (pt.direct_den == 0.0f) pt.direct_den = 1.0f;
  if (pt.small_den == 0.0f) pt.small_den = 1.0f;
  return pt;
}

double require_finite_number(const Json& obj, const char* key, const char* context) {
  if (!obj.contains(key)) {
    throw std::runtime_error(std::string("segments: missing ") + context + key);
  }
  const Json& v = obj.at(key);
  if (!v.is_number()) {
    throw std::runtime_error(std::string("segments: ") + context + key + " must be a number");
  }
  const double d = v.get<double>();
  if (!std::isfinite(d)) {
    throw std::runtime_error(std::string("segments: ") + context + key + " must be finite");
  }
  return d;
}

int require_int_range(const Json& obj, const char* key, int min_v, int max_v) {
  if (!obj.contains(key)) {
    throw std::runtime_error(std::string("segments: missing ") + key);
  }
  const Json& v = obj.at(key);
  if (!v.is_number_integer()) {
    throw std::runtime_error(std::string("segments: ") + key + " must be an integer");
  }
  const int64_t raw = v.get<int64_t>();
  if (raw < int64_t(min_v) || raw > int64_t(max_v)) {
    throw std::runtime_error(std::string("segments: ") + key + " is out of range");
  }
  return int(raw);
}

}

const SegmentsData& default_data() {
  static const SegmentsData data = [] {
    SegmentsData d;
    d.count = 4;
    d.sustain = 2;
    d.loop_start = 1;
    d.loop_end = 2;
    d.points[0] = make_point(0.0, 0.0f, 0.0f, false);
    d.points[1] = make_point(0.01, 1.0f, 0.0f, false);
    d.points[2] = make_point(0.1, 0.5f, 0.0f, true);
    d.points[3] = make_point(0.2, 0.0f, 0.0f, true);
    d.revision = 0;
    return d;
  }();
  return data;
}

std::shared_ptr<const SegmentsData> load_segments_data(const Json& data, const Setup&) {
  if (!data.is_object()) {
    throw std::runtime_error("segments: data must be an object");
  }
  if (!data.contains("points") || !data.at("points").is_array()) {
    throw std::runtime_error("segments: points must be an array");
  }
  const Json& pts = data.at("points");
  const size_t n = pts.size();
  if (n < size_t(kMinPoints) || n > size_t(kMaxPoints)) {
    throw std::runtime_error("segments: points must have 2 to 8 entries");
  }
  auto out = std::make_shared<SegmentsData>();
  out->count = int(n);
  for (size_t i = 0; i < n; ++i) {
    const Json& p = pts[i];
    if (!p.is_object()) {
      throw std::runtime_error("segments: each point must be an object");
    }
    const double time = require_finite_number(p, "time", "point ");
    const double level = require_finite_number(p, "level", "point ");
    const double shape = require_finite_number(p, "shape", "point ");
    if (i == 0) {
      if (time != 0.0) throw std::runtime_error("segments: points[0].time must be 0");
    } else if (time < 0.0 || time > kMaxSegmentSeconds) {
      throw std::runtime_error("segments: point time must be in [0, 30]");
    }
    if (level < 0.0 || level > 1.0) {
      throw std::runtime_error("segments: point level must be in [0, 1]");
    }
    if (shape < -1.0 || shape > 1.0) {
      throw std::runtime_error("segments: point shape must be in [-1, 1]");
    }
    const float level_f = float(level);
    const bool falling = i > 0 && level_f < out->points[i - 1].level;
    out->points[i] = make_point(time, level_f, float(shape), falling);
  }
  out->sustain = require_int_range(data, "sustain", 0, out->count - 1);
  out->loop_start = require_int_range(data, "loop_start", 0, out->count - 2);
  out->loop_end = require_int_range(data, "loop_end", 1, out->count - 1);
  if (out->loop_start >= out->loop_end) {
    throw std::runtime_error("segments: loop_start must be less than loop_end");
  }
  out->revision = ++g_segments_revision;
  return out;
}

PMO_MODULE(Segments);

}
