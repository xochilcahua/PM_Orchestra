// SPDX-License-Identifier: GPL-3.0-or-later
#include "rasterizer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pmo::gui {

namespace {

struct Vtx {
  double x, y;
  float u, v;
  uint8_t c[4];
};

inline int div255(int v) { return (v + 127) / 255; }

inline double edge(double ax, double ay, double bx, double by, double px, double py) {
  if (ax < bx || (ax == bx && ay < by)) return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
  return -((ax - bx) * (py - by) - (ay - by) * (px - bx));
}

inline bool top_left(double ax, double ay, double bx, double by) {
  const double dx = bx - ax, dy = by - ay;
  return dy < 0 || (dy == 0 && dx > 0);
}

struct Tex {
  const uint8_t* px = nullptr;
  int w = 0, h = 0, bpp = 4;
};

inline void sample(const Tex& t, float u, float v, uint8_t out[4]) {
  int x = int(std::floor(u * float(t.w)));
  int y = int(std::floor(v * float(t.h)));
  x = std::min(std::max(x, 0), t.w - 1);
  y = std::min(std::max(y, 0), t.h - 1);
  const uint8_t* p = t.px + (size_t(y) * size_t(t.w) + size_t(x)) * size_t(t.bpp);
  if (t.bpp == 4) {
    std::memcpy(out, p, 4);
  } else {
    out[0] = out[1] = out[2] = 255;
    out[3] = p[0];
  }
}

void draw_triangle(Image& im, const Tex& tex, int cx0, int cy0, int cx1, int cy1, Vtx a, Vtx b, Vtx c) {
  double area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
  if (area == 0.0) return;
  if (area < 0.0) {
    std::swap(b, c);
    area = -area;
  }
  const double minx = std::min({a.x, b.x, c.x}), maxx = std::max({a.x, b.x, c.x});
  const double miny = std::min({a.y, b.y, c.y}), maxy = std::max({a.y, b.y, c.y});
  const int x0 = std::max(cx0, int(std::floor(minx - 0.5)));
  const int x1 = std::min(cx1, int(std::ceil(maxx + 0.5)));
  const int y0 = std::max(cy0, int(std::floor(miny - 0.5)));
  const int y1 = std::min(cy1, int(std::ceil(maxy + 0.5)));
  if (x0 >= x1 || y0 >= y1) return;

  const bool tl_ab = top_left(a.x, a.y, b.x, b.y);
  const bool tl_bc = top_left(b.x, b.y, c.x, c.y);
  const bool tl_ca = top_left(c.x, c.y, a.x, a.y);
  const bool flat_color = std::memcmp(a.c, b.c, 4) == 0 && std::memcmp(a.c, c.c, 4) == 0;
  const bool flat_uv = a.u == b.u && a.u == c.u && a.v == b.v && a.v == c.v;
  const double inv_area = 1.0 / area;

  uint8_t flat_tex[4];
  if (flat_uv) sample(tex, a.u, a.v, flat_tex);

  for (int y = y0; y < y1; ++y) {
    const double py = double(y) + 0.5;
    for (int x = x0; x < x1; ++x) {
      const double px = double(x) + 0.5;
      const double w_c = edge(a.x, a.y, b.x, b.y, px, py);
      const double w_a = edge(b.x, b.y, c.x, c.y, px, py);
      const double w_b = edge(c.x, c.y, a.x, a.y, px, py);
      if (w_c < 0 || w_a < 0 || w_b < 0) continue;
      if ((w_c == 0 && !tl_ab) || (w_a == 0 && !tl_bc) || (w_b == 0 && !tl_ca)) continue;

      uint8_t col[4];
      if (flat_color) {
        std::memcpy(col, a.c, 4);
      } else {
        const double ba = w_a * inv_area, bb = w_b * inv_area, bc = w_c * inv_area;
        for (int k = 0; k < 4; ++k) {
          const double v = ba * a.c[k] + bb * b.c[k] + bc * c.c[k];
          col[k] = uint8_t(std::min(255.0, std::max(0.0, std::floor(v + 0.5))));
        }
      }
      uint8_t t[4];
      if (flat_uv) {
        std::memcpy(t, flat_tex, 4);
      } else {
        const double ba = w_a * inv_area, bb = w_b * inv_area, bc = w_c * inv_area;
        sample(tex, float(ba * a.u + bb * b.u + bc * c.u), float(ba * a.v + bb * b.v + bc * c.v), t);
      }
      const int sr = div255(t[0] * col[0]), sg = div255(t[1] * col[1]), sb = div255(t[2] * col[2]);
      const int sa = div255(t[3] * col[3]);
      if (sa == 0) continue;
      uint8_t* d = &im.rgba[(size_t(y) * size_t(im.width) + size_t(x)) * 4];
      if (sa == 255) {
        d[0] = uint8_t(sr);
        d[1] = uint8_t(sg);
        d[2] = uint8_t(sb);
      } else {
        d[0] = uint8_t(div255(sr * sa + d[0] * (255 - sa)));
        d[1] = uint8_t(div255(sg * sa + d[1] * (255 - sa)));
        d[2] = uint8_t(div255(sb * sa + d[2] * (255 - sa)));
      }
      d[3] = 255;
    }
  }
}

}

void raster_update_textures(ImDrawData* dd) {
  if (!dd->Textures) return;
  for (ImTextureData* tex : *dd->Textures) {
    switch (tex->Status) {
      case ImTextureStatus_WantCreate:
      case ImTextureStatus_WantUpdates:
        tex->SetTexID(ImTextureID(reinterpret_cast<uintptr_t>(tex)));
        tex->SetStatus(ImTextureStatus_OK);
        break;
      case ImTextureStatus_WantDestroy:
        tex->SetTexID(ImTextureID_Invalid);
        tex->SetStatus(ImTextureStatus_Destroyed);
        break;
      default:
        break;
    }
  }
}

void raster_render(ImDrawData* dd, float scale, Rgba clear, Image& im) {
  for (size_t i = 0; i < im.rgba.size(); i += 4) {
    im.rgba[i + 0] = clear.r;
    im.rgba[i + 1] = clear.g;
    im.rgba[i + 2] = clear.b;
    im.rgba[i + 3] = clear.a;
  }
  if (!dd || !dd->Valid) return;

  for (const ImDrawList* dl : dd->CmdLists) {
    for (const ImDrawCmd& cmd : dl->CmdBuffer) {
      if (cmd.UserCallback) {
        if (cmd.UserCallback != ImDrawCallback_ResetRenderState) cmd.UserCallback(dl, &cmd);
        continue;
      }
      if (cmd.ElemCount == 0) continue;
      const int cx0 = std::max(0, int(cmd.ClipRect.x * scale));
      const int cy0 = std::max(0, int(cmd.ClipRect.y * scale));
      const int cx1 = std::min(im.width, int(cmd.ClipRect.z * scale));
      const int cy1 = std::min(im.height, int(cmd.ClipRect.w * scale));
      if (cx0 >= cx1 || cy0 >= cy1) continue;

      Tex tex;
      const ImTextureData* td = reinterpret_cast<const ImTextureData*>(uintptr_t(cmd.GetTexID()));
      if (!td || !td->Pixels) continue;
      tex.px = td->Pixels;
      tex.w = td->Width;
      tex.h = td->Height;
      tex.bpp = td->BytesPerPixel;

      const ImDrawVert* vtx = dl->VtxBuffer.Data + cmd.VtxOffset;
      const ImDrawIdx* idx = dl->IdxBuffer.Data + cmd.IdxOffset;
      auto make = [&](ImDrawIdx k) {
        const ImDrawVert& v = vtx[k];
        Vtx r;
        r.x = double(v.pos.x * scale);
        r.y = double(v.pos.y * scale);
        r.u = v.uv.x;
        r.v = v.uv.y;
        r.c[0] = uint8_t((v.col >> IM_COL32_R_SHIFT) & 0xFF);
        r.c[1] = uint8_t((v.col >> IM_COL32_G_SHIFT) & 0xFF);
        r.c[2] = uint8_t((v.col >> IM_COL32_B_SHIFT) & 0xFF);
        r.c[3] = uint8_t((v.col >> IM_COL32_A_SHIFT) & 0xFF);
        return r;
      };
      for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3)
        draw_triangle(im, tex, cx0, cy0, cx1, cy1, make(idx[i]), make(idx[i + 1]), make(idx[i + 2]));
    }
  }
}

}
