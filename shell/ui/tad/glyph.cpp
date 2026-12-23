// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/glyph.h>

#include <tad/tokens.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

struct GlyphData {
  const char* name;
  Glyph glyph;
};

std::vector<GlyphAccentPoint> accents(std::initializer_list<GlyphAccentPoint> pts) { return std::vector<GlyphAccentPoint>(pts); }

const std::vector<GlyphData>& builtin_data() {
  static const std::vector<GlyphData> data = {
      {"default_glyph", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 44 120 L 196 120", "M 120 44 L 120 196", "M 72 72 L 168 72 L 168 168 L 72 168 Z" }, accents({ {120, 120, 4.5} })}},
      {"marimba", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 34 78 L 206 78 L 206 96 L 34 96 Z", "M 58 96 L 58 186 L 84 186 L 84 96", "M 106 96 L 106 206 L 134 206 L 134 96", "M 156 96 L 156 172 L 182 172 L 182 96", "M 120 26 L 120 62", "M 102 62 L 138 62" }, accents({ {120, 62, 4.2} })}},
      {"tree", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 120 214 L 120 112", "M 86 214 L 154 214", "M 120 162 L 76 122", "M 120 148 L 166 108", "M 120 112 C 92 86 64 88 44 114", "M 120 112 C 148 86 176 88 196 114", "M 120 112 C 102 74 94 50 120 24 C 146 50 138 74 120 112" }, accents({ {120, 112, 4.2} })}},
      {"glass_bowl", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 48 92 C 48 164 82 192 120 192 C 158 192 192 164 192 92 Z", "M 120 192 L 120 214", "M 84 214 L 156 214", "M 76 62 C 96 48 144 48 164 62", "M 94 42 C 108 34 132 34 146 42" }, accents({ {120, 92, 4.2} })}},
      {"brass", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 38 110 L 144 110 L 198 62 L 198 178 L 144 130 L 38 130 Z", "M 74 110 L 74 84", "M 96 110 L 96 84", "M 118 110 L 118 84", "M 68 84 L 124 84" }, accents({ {198, 120, 4.5} })}},
      {"koto", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 36 86 L 204 86 L 204 154 L 36 154 Z", "M 36 104 L 204 104", "M 36 120 L 204 120", "M 36 136 L 204 136", "M 106 86 L 106 154", "M 146 86 L 146 154" }, accents({ {126, 120, 4.2} })}},
      {"acid", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 36 164 L 84 76 L 120 164 L 164 76 L 204 164", "M 36 184 L 204 184" }, accents({ {120, 164, 4.5} })}},
      {"bell", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 120 34 L 120 56", "M 120 56 C 84 56 68 96 64 148 L 48 186 L 192 186 L 176 148 C 172 96 156 56 120 56 Z", "M 60 166 L 180 166", "M 120 186 L 120 202" }, accents({ {120, 198, 4.5} })}},
      {"organ", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 44 194 L 196 194", "M 58 194 L 58 96 L 78 96 L 78 194", "M 86 194 L 86 64 L 106 64 L 106 194", "M 114 194 L 114 38 L 134 38 L 134 194", "M 142 194 L 142 74 L 162 74 L 162 194", "M 170 194 L 170 112 L 186 112 L 186 194" }, accents({ {124, 38, 4.2} })}},
      {"flute", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 32 108 L 208 108 L 208 132 L 32 132 Z", "M 72 108 L 72 132", "M 104 108 L 104 132", "M 136 108 L 136 132", "M 168 108 L 168 132" }, accents({ {52, 120, 4.2} })}},
      {"pad", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 36 144 C 76 76 164 76 204 144", "M 36 164 C 76 96 164 96 204 164", "M 36 124 C 76 56 164 56 204 124" }, accents({ {120, 92, 4.2} })}},
      {"fx_chain", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 34 120 L 64 120", "M 64 92 L 110 92 L 110 148 L 64 148 Z", "M 110 120 L 130 120", "M 130 92 L 176 92 L 176 148 L 130 148 Z", "M 176 120 L 206 120" }, accents({ {120, 120, 4.2} })}},
      {"midi_seq", Glyph{{ 0.0f, 0.0f, 240.0f, 240.0f }, 1.5f, { "M 36 68 L 204 68 L 204 172 L 36 172 Z", "M 78 68 L 78 172", "M 120 68 L 120 172", "M 162 68 L 162 172", "M 36 120 L 204 120" }, accents({ {57, 94, 4.2}, {141, 146, 4.2} })}},  };
  return data;
}

struct Point {
  float x = 0.0f;
  float y = 0.0f;
};

std::vector<Point> sample_path(const std::string& d, bool& closed) {
  std::vector<Point> out;
  closed = false;
  size_t i = 0;
  auto skip = [&] {
    while (i < d.size() && (std::isspace(static_cast<unsigned char>(d[i])) || d[i] == ',')) ++i;
  };
  auto number = [&]() -> float {
    skip();
    char* end = nullptr;
    const float v = std::strtof(d.c_str() + i, &end);
    if (end == d.c_str() + i) return 0.0f;
    i = size_t(end - d.c_str());
    return v;
  };
  auto is_num_start = [&](char c) { return std::isdigit(static_cast<unsigned char>(c)) || c == '-' || c == '+' || c == '.'; };
  char cmd = 0;
  Point cur{};
  Point start{};
  while (true) {
    skip();
    if (i >= d.size()) break;
    if (std::isalpha(static_cast<unsigned char>(d[i]))) {
      cmd = d[i++];
    } else if (!is_num_start(d[i])) {
      ++i;
      continue;
    }
    switch (cmd) {
      case 'M':
      case 'm': {
        Point p{number(), number()};
        if (cmd == 'm') { p.x += cur.x; p.y += cur.y; }
        cur = p;
        start = p;
        out.push_back(p);
        cmd = cmd == 'm' ? 'l' : 'L';
        break;
      }
      case 'L':
      case 'l': {
        Point p{number(), number()};
        if (cmd == 'l') { p.x += cur.x; p.y += cur.y; }
        cur = p;
        out.push_back(p);
        break;
      }
      case 'H':
      case 'h': {
        Point p{number(), cur.y};
        if (cmd == 'h') p.x += cur.x;
        cur = p;
        out.push_back(p);
        break;
      }
      case 'V':
      case 'v': {
        Point p{cur.x, number()};
        if (cmd == 'v') p.y += cur.y;
        cur = p;
        out.push_back(p);
        break;
      }
      case 'C':
      case 'c': {
        Point c1{number(), number()}, c2{number(), number()}, p{number(), number()};
        if (cmd == 'c') { c1.x += cur.x; c1.y += cur.y; c2.x += cur.x; c2.y += cur.y; p.x += cur.x; p.y += cur.y; }
        for (int k = 1; k <= 24; ++k) {
          const float t = float(k) / 24.0f;
          const float u = 1.0f - t;
          const float x = u * u * u * cur.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * p.x;
          const float y = u * u * u * cur.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * p.y;
          out.push_back({x, y});
        }
        cur = p;
        break;
      }
      case 'Q':
      case 'q': {
        Point c1{number(), number()}, p{number(), number()};
        if (cmd == 'q') { c1.x += cur.x; c1.y += cur.y; p.x += cur.x; p.y += cur.y; }
        for (int k = 1; k <= 16; ++k) {
          const float t = float(k) / 16.0f;
          const float u = 1.0f - t;
          const float x = u * u * cur.x + 2 * u * t * c1.x + t * t * p.x;
          const float y = u * u * cur.y + 2 * u * t * c1.y + t * t * p.y;
          out.push_back({x, y});
        }
        cur = p;
        break;
      }
      case 'Z':
      case 'z': {
        out.push_back(start);
        cur = start;
        closed = true;
        cmd = 0;
        break;
      }
      default:
        ++i;
        break;
    }
  }
  return out;
}

}

const std::vector<std::string>& glyph_names() {
  static const std::vector<std::string> names = [] {
    std::vector<std::string> out;
    for (const GlyphData& g : builtin_data()) out.emplace_back(g.name);
    return out;
  }();
  return names;
}

const Glyph& glyph(std::string_view name) {
  for (const GlyphData& g : builtin_data())
    if (name == g.name) return g.glyph;
  return default_glyph();
}

const Glyph& default_glyph() { return builtin_data().front().glyph; }

void draw_glyph(ImDrawList* dl, const Glyph& g, float x0, float y0, float x1, float y1, ImU32 ink, ImU32 accent,
                float stroke_px) {
  if (dl == nullptr) return;
  const float vbw = g.view_box[2];
  const float vbh = g.view_box[3];
  if (!(vbw > 0.0f) || !(vbh > 0.0f)) return;
  const float scale = std::min((x1 - x0) / vbw, (y1 - y0) / vbh);
  const float ox = x0 + ((x1 - x0) - vbw * scale) * 0.5f - g.view_box[0] * scale;
  const float oy = y0 + ((y1 - y0) - vbh * scale) * 0.5f - g.view_box[1] * scale;
  const float thickness = stroke_px > 0.0f ? stroke_px : kTokens.stroke.glyph_default;
  for (const std::string& path : g.paths) {
    bool closed = false;
    std::vector<Point> pts = sample_path(path, closed);
    if (pts.size() < 2) continue;
    std::vector<ImVec2> screen;
    screen.reserve(pts.size());
    for (const Point& p : pts) screen.push_back(ImVec2(ox + p.x * scale, oy + p.y * scale));
    if (closed) {
      screen.pop_back();
      dl->AddPolyline(screen.data(), int(screen.size()), ink, ImDrawFlags_Closed, thickness);
    } else {
      dl->AddPolyline(screen.data(), int(screen.size()), ink, 0, thickness);
    }
  }
  for (const GlyphAccentPoint& ap : g.accent_points) {
    const ImVec2 c(ox + ap.x * scale, oy + ap.y * scale);
    dl->AddCircleFilled(c, std::max(0.5f, ap.r * scale), accent);
  }
}

bool draw_glyph(ImDrawList* dl, std::string_view name, float x0, float y0, float x1, float y1, ImU32 ink, ImU32 accent,
                float stroke_px) {
  for (const GlyphData& g : builtin_data()) {
    if (name == g.name) {
      draw_glyph(dl, g.glyph, x0, y0, x1, y1, ink, accent, stroke_px);
      return true;
    }
  }
  return false;
}

}
