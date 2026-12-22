// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/module.h>

namespace pmo::detail {

void deinterleave(const f4* src, int frames, float* rows, ptrdiff_t stride) {
  int i = 0;
  for (; i + 4 <= frames; i += 4) {
    simde__m128 a = src[i].v, b = src[i + 1].v, c = src[i + 2].v, d = src[i + 3].v;
    SIMDE_MM_TRANSPOSE4_PS(a, b, c, d);
    f4(a).store(rows + i);
    f4(b).store(rows + stride + i);
    f4(c).store(rows + 2 * stride + i);
    f4(d).store(rows + 3 * stride + i);
  }
  for (; i < frames; ++i) {
    float lanes[kLanes];
    src[i].store(lanes);
    for (int l = 0; l < kLanes; ++l) rows[l * stride + i] = lanes[l];
  }
}

void interleave(const float* rows, ptrdiff_t stride, int frames, LaneBits active, f4* dst) {
  const m4 keep((active & 1) != 0, (active & 2) != 0, (active & 4) != 0, (active & 8) != 0);
  int i = 0;
  for (; i + 4 <= frames; i += 4) {
    simde__m128 a = f4::load(rows + i).v, b = f4::load(rows + stride + i).v;
    simde__m128 c = f4::load(rows + 2 * stride + i).v, d = f4::load(rows + 3 * stride + i).v;
    SIMDE_MM_TRANSPOSE4_PS(a, b, c, d);
    dst[i] = select(keep, f4(a), f4(0.0f));
    dst[i + 1] = select(keep, f4(b), f4(0.0f));
    dst[i + 2] = select(keep, f4(c), f4(0.0f));
    dst[i + 3] = select(keep, f4(d), f4(0.0f));
  }
  for (; i < frames; ++i)
    dst[i] = select(keep, f4(rows[i], rows[stride + i], rows[2 * stride + i], rows[3 * stride + i]), f4(0.0f));
}

}
