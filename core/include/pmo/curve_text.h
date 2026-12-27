// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <cstdio>
#include <string>

namespace pmo {

inline std::string curve_text(const Curve& curve) {
  char text[96];
  switch (curve.kind) {
    case Curve::Kind::Linear: return "Linear";
    case Curve::Kind::Logarithmic: return "Logarithmic";
    case Curve::Kind::Middle: std::snprintf(text, sizeof text, "%g at the middle", double(curve.a)); return text;
    case Curve::Kind::TwoSided:
      std::snprintf(text, sizeof text, "0 at the middle, %g half way to the end", double(curve.a));
      return text;
    case Curve::Kind::Core:
      std::snprintf(text, sizeof text, "Linear from %g to %g, ends squeezed", double(curve.a), double(curve.b));
      return text;
  }
  return "Linear";
}

}
