// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <algorithm>
#include <cmath>

namespace pmo {

class CurveMap {
 public:
  CurveMap(double min, double max, const Curve& curve)
      : kind_(curve.kind), min_(min), max_(max), a_(double(curve.a)), b_(double(curve.b)) {
    const double range = max - min;
    if (!(range > 0.0)) {
      kind_ = Curve::Kind::Linear;
    } else if (kind_ == Curve::Kind::Logarithmic) {
      up_ = min > 0.0 ? Bend(range, std::sqrt(min * max) - min) : Bend(range, range * 0.5);
    } else if (kind_ == Curve::Kind::Middle) {
      up_ = Bend(range, a_ - min);
    } else if (kind_ == Curve::Kind::TwoSided) {
      if (min < 0.0 && max > 0.0) {
        up_ = Bend(max, a_);
        down_ = Bend(-min, a_);
      } else {
        kind_ = Curve::Kind::Linear;
      }
    } else if (kind_ == Curve::Kind::Core && !(a_ >= min && a_ < b_ && b_ <= max)) {
      kind_ = Curve::Kind::Linear;
    } else if (kind_ == Curve::Kind::Core) {
      low_end_ = a_ > min ? kSqueezedEnd : 0.0;
      high_end_ = b_ < max ? 1.0 - kSqueezedEnd : 1.0;
    }
  }

  double value(double slot) const {
    if (!(slot > 0.0)) return min_;
    if (slot >= 1.0) return max_;
    double v = 0.0;
    switch (kind_) {
      case Curve::Kind::Linear: v = min_ + slot * (max_ - min_); break;
      case Curve::Kind::Logarithmic:
      case Curve::Kind::Middle: v = min_ + up_.rise(slot); break;
      case Curve::Kind::TwoSided:
        v = slot < 0.5 ? -down_.rise(1.0 - 2.0 * slot) : up_.rise(2.0 * slot - 1.0);
        break;
      case Curve::Kind::Core:
        if (slot < low_end_)
          v = min_ + (a_ - min_) * (slot / low_end_);
        else if (slot > high_end_)
          v = b_ + (max_ - b_) * ((slot - high_end_) / (1.0 - high_end_));
        else
          v = a_ + (b_ - a_) * ((slot - low_end_) / (high_end_ - low_end_));
        break;
    }
    return std::clamp(v, min_, max_);
  }

  double slot(double value) const {
    if (!(max_ > min_) || !(value > min_)) return 0.0;
    if (value >= max_) return 1.0;
    double s = 0.0;
    switch (kind_) {
      case Curve::Kind::Linear: s = (value - min_) / (max_ - min_); break;
      case Curve::Kind::Logarithmic:
      case Curve::Kind::Middle: s = up_.travel(value - min_); break;
      case Curve::Kind::TwoSided:
        s = value < 0.0 ? 0.5 - 0.5 * down_.travel(-value) : 0.5 + 0.5 * up_.travel(value);
        break;
      case Curve::Kind::Core:
        if (value < a_)
          s = low_end_ * (value - min_) / (a_ - min_);
        else if (value > b_)
          s = high_end_ + (1.0 - high_end_) * (value - b_) / (max_ - b_);
        else
          s = low_end_ + (high_end_ - low_end_) * (value - a_) / (b_ - a_);
        break;
    }
    return std::clamp(s, 0.0, 1.0);
  }

 private:
  static constexpr double kSqueezedEnd = 0.05;

  struct Bend {
    double height = 1.0;
    double rate = 0.0;
    double growth = 0.0;

    Bend() = default;
    Bend(double full, double half_way) : height(full) {
      const double ratio = half_way > 0.0 && half_way < full ? (full - half_way) / half_way : 1.0;
      if (std::fabs(ratio - 1.0) < 1e-6) return;
      rate = 2.0 * std::log2(ratio);
      growth = ratio * ratio - 1.0;
    }
    double rise(double travel) const {
      return rate == 0.0 ? height * travel : height * (std::exp2(rate * travel) - 1.0) / growth;
    }
    double travel(double rise) const {
      return rate == 0.0 ? rise / height : std::log2(1.0 + rise / height * growth) / rate;
    }
  };

  Curve::Kind kind_;
  double min_, max_, a_, b_;
  double low_end_ = 0.0, high_end_ = 1.0;
  Bend up_, down_;
};

inline float param_from_slot(const ParamInfo& p, const CurveMap& map, float slot) {
  if (!(slot > 0.0f)) return p.min;
  if (slot >= 1.0f) return p.max;
  if (p.unit == Unit::Choice) return float(int(slot * p.max + 0.5f));
  if (p.curve.kind == Curve::Kind::Linear) return p.min + slot * (p.max - p.min);
  return float(map.value(double(slot)));
}

inline float param_from_slot(const ParamInfo& p, float slot) {
  return param_from_slot(p, CurveMap(double(p.min), double(p.max), p.curve), slot);
}

inline float slot_from_param(const ParamInfo& p, float value) {
  if (!(p.max > p.min)) return 0.0f;
  if (p.unit != Unit::Choice && p.curve.kind != Curve::Kind::Linear)
    return float(CurveMap(double(p.min), double(p.max), p.curve).slot(double(value)));
  float s = (value - p.min) / (p.max - p.min);
  if (!(s > 0.0f)) s = 0.0f;
  if (s > 1.0f) s = 1.0f;
  return s;
}

inline double stored_or_from_slot(const ParamInfo& p, double stored, float slot) {
  return std::isnan(slot) || slot_from_param(p, float(stored)) == slot ? stored : double(param_from_slot(p, slot));
}

}
