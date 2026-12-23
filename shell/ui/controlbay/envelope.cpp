// SPDX-License-Identifier: GPL-3.0-or-later
#include <controlbay/envelope.h>

#include <envelope/envelope.h>
#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

float line_height(float size) { return size * 1.35f; }

double js_round(double v) { return std::floor(v + 0.5); }

double round2d(double v) { return std::round(v * 100.0) / 100.0; }
double round3d(double v) { return std::round(v * 1000.0) / 1000.0; }
double round4d(double v) { return std::round(v * 10000.0) / 10000.0; }

Color blend(Color fg, Color bg, float alpha) {
  auto ch = [alpha](uint8_t f, uint8_t b) {
    return uint8_t(std::clamp(int(std::lround(float(f) * alpha + float(b) * (1.0f - alpha))), 0, 255));
  };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
}

void dashed_line(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c, float width, float dash,
                 float gap) {
  const float dx = x1 - x0, dy = y1 - y0;
  const float len = std::sqrt(dx * dx + dy * dy);
  if (len <= 0.0f) return;
  const float ux = dx / len, uy = dy / len;
  for (float pos = 0.0f; pos < len; pos += dash + gap) {
    const float end = std::min(len, pos + dash);
    dl->AddLine(ImVec2(x0 + ux * pos, y0 + uy * pos), ImVec2(x0 + ux * end, y0 + uy * end), to_u32(c), width);
  }
}

void draw_curve_aa(ImDrawList* dl, const std::vector<ImVec2>& pts, Color color, float thickness) {
  if (pts.size() < 2) return;
  const ImU32 col = to_u32(color);
  const float aa = dl->_FringeScale;
  if (thickness <= aa) {
    dl->AddPolyline(pts.data(), int(pts.size()), col, 0, thickness);
    return;
  }
  const int n = int(pts.size());
  const ImVec2 uv = dl->_Data->TexUvWhitePixel;
  std::vector<ImVec2> normals;
  normals.resize(size_t(n));
  for (int i = 0; i < n - 1; ++i) {
    float dx = pts[size_t(i + 1)].x - pts[size_t(i)].x;
    float dy = pts[size_t(i + 1)].y - pts[size_t(i)].y;
    const double len2 = double(dx) * double(dx) + double(dy) * double(dy);
    if (len2 > 0.0) {
      const double inv = 1.0 / std::sqrt(len2);
      dx = float(double(dx) * inv);
      dy = float(double(dy) * inv);
    }
    normals[size_t(i)] = ImVec2(dy, -dx);
  }
  normals[size_t(n - 1)] = normals[size_t(n - 2)];
  const float half_inner = (thickness - aa) * 0.5f;
  const float outer = half_inner + aa;
  std::vector<ImVec2> temp;
  temp.resize(size_t(n) * 4);
  temp[0] = ImVec2(pts[0].x + normals[0].x * outer, pts[0].y + normals[0].y * outer);
  temp[1] = ImVec2(pts[0].x + normals[0].x * half_inner, pts[0].y + normals[0].y * half_inner);
  temp[2] = ImVec2(pts[0].x - normals[0].x * half_inner, pts[0].y - normals[0].y * half_inner);
  temp[3] = ImVec2(pts[0].x - normals[0].x * outer, pts[0].y - normals[0].y * outer);
  for (int i1 = 0; i1 < n - 1; ++i1) {
    const int i2 = i1 + 1;
    const ImVec2& n1 = normals[size_t(i1)];
    const ImVec2& n2 = normals[size_t(i2)];
    float dm_x = (n1.x + n2.x) * 0.5f;
    float dm_y = (n1.y + n2.y) * 0.5f;
    const float d2 = dm_x * dm_x + dm_y * dm_y;
    if (d2 > 0.000001f) {
      float inv = 1.0f / d2;
      if (inv > 100.0f) inv = 100.0f;
      dm_x *= inv;
      dm_y *= inv;
    }
    const float ox = dm_x * outer, oy = dm_y * outer;
    const float ix = dm_x * half_inner, iy = dm_y * half_inner;
    const ImVec2 p = pts[size_t(i2)];
    temp[size_t(i2 * 4 + 0)] = ImVec2(p.x + ox, p.y + oy);
    temp[size_t(i2 * 4 + 1)] = ImVec2(p.x + ix, p.y + iy);
    temp[size_t(i2 * 4 + 2)] = ImVec2(p.x - ix, p.y - iy);
    temp[size_t(i2 * 4 + 3)] = ImVec2(p.x - ox, p.y - oy);
  }
  const int idx_count = (n - 1) * 18;
  const int vtx_count = n * 4;
  dl->PrimReserve(idx_count, vtx_count);
  const unsigned int base = dl->_VtxCurrentIdx;
  ImDrawIdx* iw = dl->_IdxWritePtr;
  for (int i1 = 0; i1 < n - 1; ++i1) {
    const unsigned int a = base + unsigned(i1 * 4);
    const unsigned int b = a + 4u;
    iw[0] = ImDrawIdx(b + 1); iw[1] = ImDrawIdx(a + 1); iw[2] = ImDrawIdx(a + 2);
    iw[3] = ImDrawIdx(a + 2); iw[4] = ImDrawIdx(b + 2); iw[5] = ImDrawIdx(b + 1);
    iw[6] = ImDrawIdx(b + 1); iw[7] = ImDrawIdx(a + 1); iw[8] = ImDrawIdx(a + 0);
    iw[9] = ImDrawIdx(a + 0); iw[10] = ImDrawIdx(b + 0); iw[11] = ImDrawIdx(b + 1);
    iw[12] = ImDrawIdx(b + 2); iw[13] = ImDrawIdx(a + 2); iw[14] = ImDrawIdx(a + 3);
    iw[15] = ImDrawIdx(a + 3); iw[16] = ImDrawIdx(b + 3); iw[17] = ImDrawIdx(b + 2);
    iw += 18;
  }
  dl->_IdxWritePtr = iw;
  const ImU32 trans = col & ~IM_COL32_A_MASK;
  ImDrawVert* vw = dl->_VtxWritePtr;
  for (int i = 0; i < n; ++i) {
    vw[0].pos = temp[size_t(i * 4 + 0)]; vw[0].uv = uv; vw[0].col = trans;
    vw[1].pos = temp[size_t(i * 4 + 1)]; vw[1].uv = uv; vw[1].col = col;
    vw[2].pos = temp[size_t(i * 4 + 2)]; vw[2].uv = uv; vw[2].col = col;
    vw[3].pos = temp[size_t(i * 4 + 3)]; vw[3].uv = uv; vw[3].col = trans;
    vw += 4;
  }
  dl->_VtxWritePtr = vw;
  dl->_VtxCurrentIdx += (ImDrawIdx)vtx_count;
}

void draw_envelope_fill(ImDrawList* dl, const EnvelopeGeometry& g, Color color) {
  std::vector<ImVec2> top;
  top.reserve(g.attack_px.size() + g.decay_px.size() + g.release_px.size());
  for (const auto& p : g.attack_px) top.push_back(ImVec2(p.x, p.y));
  for (size_t i = 1; i < g.decay_px.size(); ++i) top.push_back(ImVec2(g.decay_px[i].x, g.decay_px[i].y));
  top.push_back(ImVec2(g.x_sustain, g.y_sustain));
  for (size_t i = 1; i < g.release_px.size(); ++i) top.push_back(ImVec2(g.release_px[i].x, g.release_px[i].y));
  struct Quad {
    ImVec2 p[4];
  };
  std::vector<Quad> quads;
  quads.reserve(top.size());
  for (size_t i = 0; i + 1 < top.size(); ++i) {
    const ImVec2 a = top[i], b = top[i + 1];
    if (!(b.x > a.x)) continue;
    if (a.y >= g.base_y && b.y >= g.base_y) continue;
    Quad q;
    q.p[0] = a;
    q.p[1] = b;
    q.p[2] = ImVec2(b.x, g.base_y);
    q.p[3] = ImVec2(a.x, g.base_y);
    quads.push_back(q);
  }
  if (quads.empty()) return;
  const ImU32 col = to_u32(color);
  const ImVec2 uv = dl->_Data->TexUvWhitePixel;
  const int vtx_count = int(quads.size()) * 4;
  const int idx_count = int(quads.size()) * 6;
  dl->PrimReserve(idx_count, vtx_count);
  const unsigned int base = dl->_VtxCurrentIdx;
  ImDrawIdx* iw = dl->_IdxWritePtr;
  for (size_t i = 0; i < quads.size(); ++i) {
    const unsigned int a = base + unsigned(i * 4);
    iw[0] = ImDrawIdx(a + 0); iw[1] = ImDrawIdx(a + 1); iw[2] = ImDrawIdx(a + 2);
    iw[3] = ImDrawIdx(a + 0); iw[4] = ImDrawIdx(a + 2); iw[5] = ImDrawIdx(a + 3);
    iw += 6;
  }
  dl->_IdxWritePtr = iw;
  ImDrawVert* vw = dl->_VtxWritePtr;
  for (const Quad& q : quads) {
    for (int k = 0; k < 4; ++k) {
      vw[k].pos = q.p[k];
      vw[k].uv = uv;
      vw[k].col = col;
    }
    vw += 4;
  }
  dl->_VtxWritePtr = vw;
  dl->_VtxCurrentIdx += (ImDrawIdx)vtx_count;
}

float text_width(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

ImVec2 text_size(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return ImVec2(0.0f, size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

ImFont* font_of(ImFont* f) { return f != nullptr ? f : ImGui::GetFont(); }

std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

std::string trim(std::string_view s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return std::string(s.substr(a, b - a));
}

std::string format_edit_number(double v, int digits) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*f", digits, v);
  std::string s = buf;
  const size_t dot = s.find('.');
  if (dot != std::string::npos) {
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
  }
  if (s == "-0") s = "0";
  return s;
}

double param_value(const PatchEditor& ed, uint32_t module_id, const char* name, double fallback) {
  const PatchModule* m = ed.find_module(module_id);
  if (m != nullptr) {
    const auto it = m->params.find(name);
    if (it != m->params.end()) return it->second;
  }
  const ParamInfo* p = ed.param_info(module_id, name);
  return p != nullptr ? double(p->def) : fallback;
}

double time_to_norm(double t, double span) {
  if (t <= 0.0) return 0.0;
  const float x = float(std::min(1.0, t / span));
  if (x <= 0.0f) return 0.0;
  return double(pmo::math::exp2(pmo::math::log2(x) * 0.72f));
}

double norm_to_time(double u, double span) {
  if (u <= 0.0) return 0.0;
  const float x = float(std::max(0.0, u));
  return double(pmo::math::exp2(pmo::math::log2(x) * (1.0f / 0.72f))) * span;
}

float point_segment_distance(const ImVec2& p, const ImVec2& a, const ImVec2& b) {
  const float vx = b.x - a.x, vy = b.y - a.y;
  const float wx = p.x - a.x, wy = p.y - a.y;
  const float len2 = vx * vx + vy * vy;
  float t = len2 > 0.0f ? (wx * vx + wy * vy) / len2 : 0.0f;
  t = std::clamp(t, 0.0f, 1.0f);
  const float dx = p.x - (a.x + vx * t), dy = p.y - (a.y + vy * t);
  return std::sqrt(dx * dx + dy * dy);
}

float polyline_distance(const ImVec2& p, const std::vector<EnvelopePoint>& pts) {
  float best = std::numeric_limits<float>::infinity();
  for (size_t i = 0; i + 1 < pts.size(); ++i)
    best = std::min(best, point_segment_distance(p, ImVec2(pts[i].x, pts[i].y), ImVec2(pts[i + 1].x, pts[i + 1].y)));
  return best;
}

struct HeaderTools {
  Rect scale;
  Rect four;
  Rect fit;
};

HeaderTools header_tools(const Rect& header, std::string_view scale_text, const Theme& theme, const FontSet& fonts) {
  const float s = theme.scale();
  const float micro = theme.font_size(FontSize::Micro);
  const float lh = line_height(micro);
  const float inset = 12.0f * s;
  const float gap = 10.0f * s;
  const float pad_x = 3.0f * s;
  const float pad_y = 2.0f * s;
  const float fit_w = text_width(font_of(fonts.mono_bold), micro, "FIT") + 2.0f * pad_x;
  const float four_w = text_width(font_of(fonts.mono_bold), micro, "4S") + 2.0f * pad_x;
  const float scale_w = text_width(font_of(fonts.mono), micro, scale_text);
  const float cy = header.cy();
  HeaderTools out;
  out.fit = {header.x1 - inset - fit_w, cy - lh * 0.5f - pad_y, header.x1 - inset, cy + lh * 0.5f + pad_y};
  out.four = {out.fit.x0 - gap - four_w, out.fit.y0, out.fit.x0 - gap, out.fit.y1};
  out.scale = {out.four.x0 - gap - scale_w, cy - lh * 0.5f, out.four.x0 - gap, cy + lh * 0.5f};
  return out;
}

}

std::string format_envelope_time(double seconds) {
  if (seconds == 0.0) return "0ms";
  if (seconds < 1.0) {
    const long long ms = static_cast<long long>(std::floor(seconds * 1000.0 + 0.5));
    return std::to_string(ms) + "ms";
  }
  char buf[32];
  if (seconds >= 10.0)
    std::snprintf(buf, sizeof buf, "%.1fs", seconds);
  else
    std::snprintf(buf, sizeof buf, "%.2fs", seconds);
  return buf;
}

double parse_envelope_time(std::string_view text) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  std::string s = trim(text);
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  size_t i = 0;
  bool digits = false;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
    ++i;
    digits = true;
  }
  if (i < s.size() && s[i] == '.') {
    ++i;
    bool after = false;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
      ++i;
      after = true;
      digits = true;
    }
    if (!after) return nan;
  }
  if (!digits) return nan;
  const size_t num_end = i;
  while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
  const std::string unit = s.substr(i);
  const double num = std::strtod(s.substr(0, num_end).c_str(), nullptr);
  if (!std::isfinite(num)) return nan;
  if (unit.empty() || unit == "s" || unit == "sec") return num;
  if (unit == "ms") return num / 1000.0;
  return nan;
}

double envelope_curve_value(EnvelopeCurveKind kind, double frac, double curve) {
  const float f = float(std::clamp(frac, 0.0, 1.0));
  const float c = float(kind == EnvelopeCurveKind::Attack ? curve : -curve);
  return double(pmo::envelope::curve_shape<float>(f, c));
}

float nice_envelope_span(double total_seconds) {
  static const double kStops[] = {0.5, 1.0, 2.0, 4.0, 8.0, 12.0, 20.0, 30.0, 60.0, 120.0};
  const double target = std::max(0.45, double(total_seconds) * 1.15);
  for (double stop : kStops)
    if (stop >= target) return float(stop);
  return 120.0f;
}

float envelope_hold_time(const EnvelopeValues& values, float span) {
  const double active = values.delay + values.attack + values.decay + values.release;
  const double hold = std::max(0.22, std::min(double(span) * 0.16, std::max(0.22, active * 0.2)));
  return float(hold);
}

float envelope_auto_span(const EnvelopeValues& values, float span) {
  const double active = values.delay + values.attack + values.decay + values.release;
  const double hold = double(envelope_hold_time(values, span));
  if (active + hold > double(span) * 0.96) return nice_envelope_span(active + hold);
  return span;
}

EnvelopeValues read_envelope_values(const PatchEditor& editor, uint32_t module_id) {
  EnvelopeValues v;
  v.delay = param_value(editor, module_id, "delay", 0.0);
  v.attack = param_value(editor, module_id, "attack", 0.01);
  v.decay = param_value(editor, module_id, "decay", 0.1);
  v.sustain = param_value(editor, module_id, "sustain", 0.5);
  v.release = param_value(editor, module_id, "release", 0.2);
  v.attack_curve = param_value(editor, module_id, "attack_curve", 0.0);
  v.decay_curve = param_value(editor, module_id, "decay_curve", 0.0);
  v.release_curve = param_value(editor, module_id, "release_curve", 0.0);
  return v;
}

EnvelopeGeometry compute_envelope_geometry(const Rect& box, const EnvelopeValues& values, float view_span,
                                           float scale, float locked_hold) {
  const float s = std::max(scale, 0.01f);
  EnvelopeGeometry g;
  g.box = box;
  const float border = kTokens.stroke.border * s;
  const float header_h = 30.0f * s;
  const float micro = 10.0f * s;
  const float strip_h = kTokens.stroke.hairline * s + (line_height(micro) + 10.0f * s);
  g.header = {box.x0 + border, box.y0 + border, box.x1 - border, box.y0 + border + header_h};
  g.readout = {box.x0 + border, box.y1 - border - strip_h, box.x1 - border, box.y1 - border};
  g.canvas = {box.x0 + border, g.header.y1, box.x1 - border, g.readout.y0};
  const float cell_w = g.readout.w() / 5.0f;
  for (int i = 0; i < 5; ++i) {
    const float x0 = g.readout.x0 + float(i) * cell_w;
    const float x1 = i == 4 ? g.readout.x1 : x0 + cell_w;
    g.cells[size_t(i)] = {x0, g.readout.y0, x1, g.readout.y1};
  }
  g.pad_left = 18.0f * s;
  g.pad_right = 16.0f * s;
  g.pad_top = 14.0f * s;
  g.pad_bottom = 22.0f * s;
  g.base_y = g.canvas.y1 - g.pad_bottom;
  g.peak_y = g.canvas.y0 + g.pad_top;
  g.usable_w = std::max(80.0f * s, g.canvas.w() - g.pad_left - g.pad_right);
  g.usable_h = std::max(24.0f * s, g.base_y - g.peak_y);
  const double span = std::max(double(view_span), 0.001);
  const double delay = std::clamp(values.delay, 0.0, 30.0);
  const double attack = std::clamp(values.attack, 0.0, 30.0);
  const double decay = std::clamp(values.decay, 0.0, 30.0);
  const double sustain = std::clamp(values.sustain, 0.0, 1.0);
  const double release = std::clamp(values.release, 0.0, 30.0);
  const double ac = std::clamp(values.attack_curve, -1.0, 1.0);
  const double dc = std::clamp(values.decay_curve, -1.0, 1.0);
  const double rc = std::clamp(values.release_curve, -1.0, 1.0);
  g.hold_time = locked_hold >= 0.0f ? locked_hold : envelope_hold_time(values, float(span));
  auto x_abs = [&](double t) {
    return float(double(g.canvas.x0) + double(g.pad_left) + time_to_norm(t, span) * double(g.usable_w));
  };
  g.x_delay = x_abs(delay);
  g.x_attack = std::max(g.x_delay + (attack > 0.0 ? 4.0f * s : 0.0f), x_abs(delay + attack));
  g.x_decay = std::max(g.x_attack + (decay > 0.0 ? 4.0f * s : 0.0f), x_abs(delay + attack + decay));
  g.y_sustain = g.base_y - float(sustain) * g.usable_h;
  g.x_sustain = std::min(g.canvas.x1 - g.pad_right,
                         std::max(g.x_decay + 12.0f * s, x_abs(delay + attack + decay + g.hold_time)));
  g.x_release = std::min(g.canvas.x1 - g.pad_right,
                         std::max(g.x_sustain + (release > 0.0 ? 4.0f * s : 0.0f),
                                  x_abs(delay + attack + decay + g.hold_time + release)));
  g.delay_node = {g.x_delay, g.base_y, (delay > 0.0 ? 4.3f : 3.4f) * s, delay <= 0.0};
  g.attack_node = {g.x_attack, g.peak_y, 4.3f * s, false};
  g.decay_sustain_node = {g.x_decay, g.y_sustain, 4.3f * s, false};
  g.sustain_node = {g.x_sustain, g.y_sustain, 4.3f * s, false};
  g.release_node = {g.x_release, g.base_y, 4.3f * s, false};
  constexpr int kSteps = 40;
  g.attack_px.reserve(kSteps + 1);
  g.decay_px.reserve(kSteps + 1);
  g.release_px.reserve(kSteps + 1);
  for (int i = 0; i <= kSteps; ++i) {
    const double frac = double(i) / double(kSteps);
    const double sa = envelope_curve_value(EnvelopeCurveKind::Attack, frac, ac);
    const double sd = envelope_curve_value(EnvelopeCurveKind::Decay, frac, dc);
    const double sr = envelope_curve_value(EnvelopeCurveKind::Release, frac, rc);
    g.attack_px.push_back({g.x_delay + (g.x_attack - g.x_delay) * float(frac),
                           g.base_y + (g.peak_y - g.base_y) * float(sa)});
    g.decay_px.push_back({g.x_attack + (g.x_decay - g.x_attack) * float(frac),
                          g.peak_y + (g.y_sustain - g.peak_y) * float(sd)});
    g.release_px.push_back({g.x_sustain + (g.x_release - g.x_sustain) * float(frac),
                            g.y_sustain + (g.base_y - g.y_sustain) * float(sr)});
  }
  return g;
}

bool draw_envelope(const char* id, const Rect& rect, PatchEditor& editor, uint32_t module_id,
                   EnvelopeControlState& state, const Theme& theme, const FontSet& fonts) {
  const PatchModule* mod = editor.find_module(module_id);
  const ModuleInfo* info = editor.info_of(module_id);
  if (mod == nullptr || info == nullptr || std::string_view(info->type) != "envelope") return false;
  const ParamInfo* p_delay = editor.param_info(module_id, "delay");
  const ParamInfo* p_attack = editor.param_info(module_id, "attack");
  const ParamInfo* p_decay = editor.param_info(module_id, "decay");
  const ParamInfo* p_sustain = editor.param_info(module_id, "sustain");
  const ParamInfo* p_release = editor.param_info(module_id, "release");
  const ParamInfo* p_ac = editor.param_info(module_id, "attack_curve");
  const ParamInfo* p_dc = editor.param_info(module_id, "decay_curve");
  const ParamInfo* p_rc = editor.param_info(module_id, "release_curve");
  if (p_delay == nullptr || p_attack == nullptr || p_decay == nullptr || p_sustain == nullptr ||
      p_release == nullptr || p_ac == nullptr || p_dc == nullptr || p_rc == nullptr)
    return false;

  const float s = theme.scale();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& col = theme.colors().color;
  const float border = kTokens.stroke.border * s;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  bool changed = false;

  EnvelopeValues values = read_envelope_values(editor, module_id);
  if (state.drag == 0) state.view_span = envelope_auto_span(values, state.view_span);
  float geo_span = state.drag != 0 ? state.locked_span : state.view_span;
  float geo_locked = state.drag != 0 ? state.locked_hold : -1.0f;
  EnvelopeGeometry g = compute_envelope_geometry(rect, values, geo_span, s, geo_locked);
  std::string scale_text = upper(format_envelope_time(geo_span));
  HeaderTools tools = header_tools(g.header, scale_text, theme, fonts);

  ImGui::PushID(id);
  auto refresh = [&] {
    if (state.drag == 0) state.view_span = envelope_auto_span(values, state.view_span);
    geo_span = state.drag != 0 ? state.locked_span : state.view_span;
    geo_locked = state.drag != 0 ? state.locked_hold : -1.0f;
    g = compute_envelope_geometry(rect, values, geo_span, s, geo_locked);
    scale_text = upper(format_envelope_time(geo_span));
    tools = header_tools(g.header, scale_text, theme, fonts);
  };

  auto record_before = [&](std::string_view label) {
    if (state.on_before_change) state.on_before_change(label);
  };
  auto apply_param = [&](const char* name, double value) {
    editor.set_param(module_id, name, value);
    changed = true;
  };

  bool four_hovered = false, four_focused = false, fit_hovered = false, fit_focused = false;
  auto invisible = [&](const char* label, const Rect& r, bool& hovered, bool& focused) {
    ImGui::SetCursorScreenPos(ImVec2(r.x0, r.y0));
    const bool pressed = ImGui::InvisibleButton(label, ImVec2(r.w(), r.h()), ImGuiButtonFlags_EnableNav);
    hovered = ImGui::IsItemHovered();
    focused = ImGui::IsItemFocused();
    return pressed;
  };
  const bool four_pressed = invisible("##4s", tools.four, four_hovered, four_focused);
  const bool fit_pressed = invisible("##fit", tools.fit, fit_hovered, fit_focused);
  if (four_pressed) {
    state.view_span = 4.0f;
    refresh();
  }
  if (fit_pressed) {
    const double total = values.delay + values.attack + values.decay + values.release;
    state.view_span = std::max(0.5f, nice_envelope_span(total + std::max(0.25, total * 0.2)));
    refresh();
  }

  bool canvas_hovered = false, canvas_focused = false, canvas_active = false, canvas_activated = false,
       canvas_deactivated = false;
  ImGui::SetCursorScreenPos(ImVec2(g.canvas.x0, g.canvas.y0));
  ImGui::InvisibleButton("##canvas", ImVec2(g.canvas.w(), g.canvas.h()), ImGuiButtonFlags_EnableNav);
  canvas_hovered = ImGui::IsItemHovered();
  canvas_focused = ImGui::IsItemFocused();
  canvas_active = ImGui::IsItemActive();
  canvas_activated = ImGui::IsItemActivated();
  canvas_deactivated = ImGui::IsItemDeactivated();
  (void)canvas_focused;

  if (canvas_hovered && state.drag == 0 && ImGui::GetIO().MouseWheel != 0.0f) {
    const float delta = std::clamp(ImGui::GetIO().MouseWheel, -40.0f, 40.0f);
    const double raw = double(state.view_span) * std::exp(double(delta) * 0.0045);
    const double rounded = std::round(raw * 1000.0) / 1000.0;
    state.view_span = float(std::clamp(rounded, 0.25, 120.0));
    refresh();
  }

  auto node_hit = [&](float radius_scale) {
    struct Entry {
      int kind;
      EnvelopeNode node;
    };
    const Entry nodes[] = {{5, g.release_node}, {4, g.sustain_node}, {3, g.decay_sustain_node},
                           {2, g.attack_node},  {1, g.delay_node}};
    for (const Entry& e : nodes) {
      const float dx = mouse.x - e.node.x, dy = mouse.y - e.node.y;
      const float hit = radius_scale * s;
      if (dx * dx + dy * dy <= hit * hit) return e.kind;
    }
    return 0;
  };

  auto curve_hit = [&]() {
    const float limit = 9.0f * s;
    if (polyline_distance(mouse, g.release_px) <= limit) return 3;
    if (point_segment_distance(mouse, ImVec2(g.x_decay, g.y_sustain), ImVec2(g.x_sustain, g.y_sustain)) <= limit)
      return 4;
    if (polyline_distance(mouse, g.decay_px) <= limit) return 2;
    if (polyline_distance(mouse, g.attack_px) <= limit) return 1;
    return 0;
  };

  if (canvas_activated && state.drag == 0) {
    const int nk = node_hit(12.0f);
    if (nk != 0) {
      const EnvelopeNode* n = nullptr;
      if (nk == 1) n = &g.delay_node;
      if (nk == 2) n = &g.attack_node;
      if (nk == 3) n = &g.decay_sustain_node;
      if (nk == 4) n = &g.sustain_node;
      if (nk == 5) n = &g.release_node;
      state.drag = nk;
      record_before("EDIT ENVELOPE");
      state.locked_span = geo_span;
      state.locked_hold = g.hold_time;
      state.drag_start_x = mouse.x;
      state.drag_start_y = mouse.y;
      state.drag_start_values = values;
      state.drag_start_u = (n->x - g.canvas.x0 - g.pad_left) / g.usable_w;
      state.hover_node = nk;
    } else {
      const int ck = curve_hit();
      if (ck != 0) {
        state.drag = ck + 5;
        record_before("BEND ENVELOPE");
        state.locked_span = geo_span;
        state.locked_hold = g.hold_time;
        state.drag_start_x = mouse.x;
        state.drag_start_y = mouse.y;
        state.drag_start_values = values;
        if (ck == 4) state.drag_start_u = (g.x_decay - g.canvas.x0 - g.pad_left) / g.usable_w;
        state.hover_curve = ck;
      }
    }
  }

  if ((canvas_active || canvas_deactivated) && state.drag != 0) {
    const float dx = mouse.x - state.drag_start_x;
    const float dy = mouse.y - state.drag_start_y;
    const bool shift = ImGui::GetIO().KeyShift;
    if ((state.drag >= 1 && state.drag <= 5) || state.drag == 9) {
      const float fine = shift ? 0.25f : 1.0f;
      if (std::fabs(dx) > 2.0f * s || std::fabs(dy) > 2.0f * s) {
        const double target = norm_to_time(std::max(0.0, double(state.drag_start_u) + double(dx) * double(fine) /
                                                                                    double(g.usable_w)),
                                           double(state.locked_span));
        const EnvelopeValues& sv = state.drag_start_values;
        if (state.drag == 1) {
          const double v = round3d(std::clamp(target, double(p_delay->min), double(p_delay->max)));
          if (v != values.delay) {
            apply_param("delay", v);
            values.delay = v;
          }
        } else if (state.drag == 2) {
          const double v = round3d(std::clamp(target - sv.delay, double(p_attack->min), double(p_attack->max)));
          if (v != values.attack) {
            apply_param("attack", v);
            values.attack = v;
          }
        } else if (state.drag == 3 || state.drag == 9) {
          const double d = round3d(std::clamp(target - sv.delay - sv.attack, double(p_decay->min),
                                              double(p_decay->max)));
          const double su = round3d(std::clamp(sv.sustain - double(dy) * double(fine) / double(g.usable_h),
                                               double(p_sustain->min), double(p_sustain->max)));
          if (d != values.decay) {
            apply_param("decay", d);
            values.decay = d;
          }
          if (su != values.sustain) {
            apply_param("sustain", su);
            values.sustain = su;
          }
        } else if (state.drag == 4) {
          const double su = round3d(std::clamp(sv.sustain - double(dy) * double(fine) / double(g.usable_h),
                                               double(p_sustain->min), double(p_sustain->max)));
          if (su != values.sustain) {
            apply_param("sustain", su);
            values.sustain = su;
          }
        } else if (state.drag == 5) {
          const double base = sv.delay + sv.attack + sv.decay + double(state.locked_hold);
          const double v = round3d(std::clamp(target - base, double(p_release->min), double(p_release->max)));
          if (v != values.release) {
            apply_param("release", v);
            values.release = v;
          }
        }
      }
    } else if (state.drag >= 6 && state.drag <= 8) {
      const double fine = shift ? 0.3 : 1.0;
      if (state.drag == 6) {
        const double v = round2d(std::clamp(state.drag_start_values.attack_curve +
                                                double(dy) * fine / 65.0,
                                            double(p_ac->min), double(p_ac->max)));
        if (v != values.attack_curve) {
          apply_param("attack_curve", v);
          values.attack_curve = v;
        }
      } else if (state.drag == 7) {
        const double v = round2d(std::clamp(state.drag_start_values.decay_curve -
                                                double(dy) * fine / 65.0,
                                            double(p_dc->min), double(p_dc->max)));
        if (v != values.decay_curve) {
          apply_param("decay_curve", v);
          values.decay_curve = v;
        }
      } else if (state.drag == 8) {
        const double v = round2d(std::clamp(state.drag_start_values.release_curve -
                                                double(dy) * fine / 65.0,
                                            double(p_rc->min), double(p_rc->max)));
        if (v != values.release_curve) {
          apply_param("release_curve", v);
          values.release_curve = v;
        }
      }
    }
  }
  if (canvas_deactivated && state.drag != 0) {
    state.drag = 0;
    state.locked_span = 0.0f;
    state.locked_hold = 0.0f;
    state.hover_node = 0;
    state.hover_curve = 0;
  }

  if (state.drag == 0) {
    state.hover_node = 0;
    state.hover_curve = 0;
    if (canvas_hovered) {
      state.hover_node = node_hit(12.0f);
      if (state.hover_node == 0) state.hover_curve = curve_hit();
    }
  }

  refresh();
  g.scale_readout = tools.scale;
  g.four_s = tools.four;
  g.fit = tools.fit;

  pmo::gui::name_rect(id, rect);
  pmo::gui::name_rect((std::string(id) + "/header").c_str(), g.header);
  pmo::gui::name_rect((std::string(id) + "/canvas").c_str(), g.canvas);
  pmo::gui::name_rect((std::string(id) + "/readout").c_str(), g.readout);
  for (int i = 0; i < 5; ++i)
    pmo::gui::name_rect((std::string(id) + "/cell/" + std::to_string(i)).c_str(), g.cells[size_t(i)]);
  pmo::gui::name_rect((std::string(id) + "/scale").c_str(), tools.scale);
  pmo::gui::name_rect((std::string(id) + "/4s").c_str(), tools.four);
  pmo::gui::name_rect((std::string(id) + "/fit").c_str(), tools.fit);

  fill_rect(dl, rect.x0 + float(kTokens.shadow.element_flat.dx) * s,
            rect.y0 + float(kTokens.shadow.element_flat.dy) * s,
            rect.x1 + float(kTokens.shadow.element_flat.dx) * s,
            rect.y1 + float(kTokens.shadow.element_flat.dy) * s, col.shadow_offset);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, col.panel);
  fill_border(dl, rect, col.border, border);
  fill_rect(dl, g.header.x0, g.header.y0, g.header.x1, g.header.y1, col.module_header_bg);

  dl->PushClipRect(ImVec2(g.header.x0, g.header.y0), ImVec2(g.header.x1, g.header.y1), true);
  const float label_size = theme.font_size(FontSize::Label);
  const char* title = "ENVELOPE (DADSR)";
  const ImVec2 title_ts = text_size(font_of(fonts.ui_bold), label_size, title);
  dl->AddText(font_of(fonts.ui_bold), label_size,
              ImVec2(g.header.x0 + 12.0f * s, g.header.cy() - title_ts.y * 0.5f), to_u32(col.module_header_text), title);
  const Color dim = blend(col.module_header_text, col.module_header_bg, 0.75f);
  const float micro = theme.font_size(FontSize::Micro);
  const float scale_ts_h = text_size(font_of(fonts.mono), micro, scale_text).y;
  dl->AddText(font_of(fonts.mono), micro,
              ImVec2(tools.scale.x0, tools.scale.cy() - scale_ts_h * 0.5f), to_u32(dim), scale_text.c_str());
  auto draw_tool = [&](const Rect& r, const char* text, bool hovered) {
    const Color c = hovered ? col.module_header_text : dim;
    const ImVec2 ts = text_size(font_of(fonts.mono_bold), micro, text);
    const float tx = r.x0 + 3.0f * s;
    const float ty = r.cy() - ts.y * 0.5f;
    dl->AddText(font_of(fonts.mono_bold), micro, ImVec2(tx, ty), to_u32(c), text);
    if (hovered) fill_rect(dl, tx, ty + ts.y + 1.0f * s, tx + ts.x, ty + ts.y + 1.0f * s + 1.0f * s, c);
  };
  draw_tool(tools.four, "4S", four_hovered);
  draw_tool(tools.fit, "FIT", fit_hovered);
  if (four_focused) fill_border(dl, tools.four, col.accent, 1.0f * s);
  if (fit_focused) fill_border(dl, tools.fit, col.accent, 1.0f * s);
  dl->PopClipRect();

  pmo::gui::name_rect((std::string(id) + "/node/delay").c_str(),
                      {g.delay_node.x - g.delay_node.r, g.delay_node.y - g.delay_node.r,
                       g.delay_node.x + g.delay_node.r, g.delay_node.y + g.delay_node.r});
  pmo::gui::name_rect((std::string(id) + "/node/attack").c_str(),
                      {g.attack_node.x - g.attack_node.r, g.attack_node.y - g.attack_node.r,
                       g.attack_node.x + g.attack_node.r, g.attack_node.y + g.attack_node.r});
  pmo::gui::name_rect((std::string(id) + "/node/decay_sustain").c_str(),
                      {g.decay_sustain_node.x - g.decay_sustain_node.r,
                       g.decay_sustain_node.y - g.decay_sustain_node.r,
                       g.decay_sustain_node.x + g.decay_sustain_node.r,
                       g.decay_sustain_node.y + g.decay_sustain_node.r});
  pmo::gui::name_rect((std::string(id) + "/node/sustain").c_str(),
                      {g.sustain_node.x - g.sustain_node.r, g.sustain_node.y - g.sustain_node.r,
                       g.sustain_node.x + g.sustain_node.r, g.sustain_node.y + g.sustain_node.r});
  pmo::gui::name_rect((std::string(id) + "/node/release").c_str(),
                      {g.release_node.x - g.release_node.r, g.release_node.y - g.release_node.r,
                       g.release_node.x + g.release_node.r, g.release_node.y + g.release_node.r});

  dl->PushClipRect(ImVec2(g.canvas.x0, g.canvas.y0), ImVec2(g.canvas.x1, g.canvas.y1), true);
  const float line_t = std::max(1.0f, kTokens.stroke.hairline * s);
  for (int k = 0; k < 3; ++k) {
    const float frac = k == 0 ? 0.0f : k == 1 ? 0.5f : 1.0f;
    const float y = g.base_y - frac * g.usable_h;
    const Color c = frac == 0.0f ? col.ink_muted : col.border_subtle;
    if (k == 1)
      dashed_line(dl, g.canvas.x0 + g.pad_left, y, g.canvas.x1 - g.pad_right, y, c, line_t, 3.0f * s, 4.0f * s);
    else
      dl->AddLine(ImVec2(g.canvas.x0 + g.pad_left, y), ImVec2(g.canvas.x1 - g.pad_right, y), to_u32(c), line_t);
  }
  const double span = std::max(double(geo_span), 0.001);
  const float axis_font = theme.font_size(FontSize::Micro);
  const Color axis_col = blend(col.ink_muted, col.panel, 0.85f);
  const float times[] = {0.0f, 0.125f, 0.25f, 0.5f, 1.0f};
  for (int i = 0; i < 5; ++i) {
    const float local =
        g.pad_left + float(time_to_norm(double(times[i]) * span, span)) * g.usable_w;
    const float tx = g.canvas.x0 + std::round(local) + 0.5f;
    const std::string text = i == 0 ? "0s" : format_envelope_time(span * double(times[i]));
    const ImVec2 ts = text_size(font_of(fonts.mono), axis_font, text);
    float draw_x = tx;
    if (i == 4)
      draw_x = tx - ts.x;
    else if (i > 0)
      draw_x = tx - ts.x * 0.5f;
    const float draw_y = g.canvas.y1 - 6.0f * s - ts.y;
    dl->AddText(font_of(fonts.mono), axis_font, ImVec2(draw_x, draw_y), to_u32(axis_col), text.c_str());
  }
  if (values.delay > 0.0001)
    dashed_line(dl, g.canvas.x0 + g.pad_left, g.base_y, g.x_delay, g.base_y, col.accent, 1.8f * s, 4.0f * s,
                3.0f * s);

  {
    Color fill = col.accent;
    fill.a = uint8_t(std::lround(0.065 * 255.0));
    draw_envelope_fill(dl, g, fill);
  }
  const int active_curve = state.drag >= 6 && state.drag <= 8 ? state.drag - 5 : (state.drag == 9 ? 4 : 0);
  auto draw_curve = [&](const std::vector<EnvelopePoint>& pts, int curve_id) {
    std::vector<ImVec2> v;
    v.reserve(pts.size());
    for (const auto& p : pts) v.push_back(ImVec2(p.x, p.y));
    const bool highlight = active_curve == curve_id || (state.drag == 0 && state.hover_curve == curve_id);
    draw_curve_aa(dl, v, col.accent, (highlight ? 2.8f : 2.0f) * s);
  };
  draw_curve(g.attack_px, 1);
  draw_curve(g.decay_px, 2);
  const std::vector<EnvelopePoint> sustain_bar = {{g.x_decay, g.y_sustain}, {g.x_sustain, g.y_sustain}};
  draw_curve(sustain_bar, 4);
  draw_curve(g.release_px, 3);

  auto draw_node = [&](const EnvelopeNode& n, int kind) {
    const bool dragging = state.drag == kind;
    const bool hovered = state.hover_node == kind;
    const Color fill = dragging ? col.accent : col.panel;
    const Color stroke = (n.zero && !hovered && !dragging) ? col.ink_muted : col.accent;
    const float stroke_w = (hovered || dragging) ? 2.1f * s : (n.zero ? 1.4f * s : 1.85f * s);
    dl->AddCircleFilled(ImVec2(n.x, n.y), n.r, to_u32(fill), 24);
    dl->AddCircle(ImVec2(n.x, n.y), n.r, to_u32(stroke), 24, stroke_w);
    if (hovered || dragging) dl->AddCircleFilled(ImVec2(n.x, n.y), 1.7f * s, to_u32(col.accent), 16);
  };
  draw_node(g.delay_node, 1);
  draw_node(g.attack_node, 2);
  draw_node(g.decay_sustain_node, 3);
  draw_node(g.sustain_node, 4);
  draw_node(g.release_node, 5);
  dl->PopClipRect();

  fill_rect(dl, g.readout.x0, g.readout.y0, g.readout.x1, g.readout.y1, col.panel);
  fill_rect(dl, g.readout.x0, g.readout.y0, g.readout.x1, g.readout.y0 + kTokens.stroke.hairline * s,
            col.border_subtle);
  state.hover_cell = -1;
  static const char* kCells[5] = {"DLY", "A", "D", "S", "R"};
  const char* kParams[5] = {"delay", "attack", "decay", "sustain", "release"};
  const double vals[5] = {values.delay, values.attack, values.decay, values.sustain, values.release};
  const ParamInfo* const params[5] = {p_delay, p_attack, p_decay, p_sustain, p_release};
  const float cell_font = theme.font_size(FontSize::Micro);
  for (int i = 0; i < 5; ++i) {
    const Rect cell = g.cells[size_t(i)];
    const bool editing = state.edit_cell == i;
    bool hovered = false, focused = false, pressed = false;
    if (!editing) {
      ImGui::PushID(i);
      pressed = invisible("##cell", cell, hovered, focused);
      const ImGuiID owner_id = ImGui::GetItemID();
      ImGui::PopID();
      if ((hovered || focused) && !ImGui::GetIO().WantTextInput) {
        for (const ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_Backspace, ImGuiKey_Delete})
          ImGui::SetKeyOwner(key, owner_id);
      }
      if (hovered) state.hover_cell = i;
      if (pressed) {
        state.edit_cell = i;
        state.edit_focus = true;
        state.edit_invalid = false;
        state.edit_was_active = false;
        state.edit_text[0] = '\0';
        if (i == 3) {
          const std::string t = std::to_string(int(js_round(vals[i] * 100.0)));
          std::snprintf(state.edit_text, sizeof state.edit_text, "%s", t.c_str());
        } else {
          const std::string t = format_edit_number(vals[i], 3);
          std::snprintf(state.edit_text, sizeof state.edit_text, "%s", t.c_str());
        }
      } else if (focused && ImGui::IsKeyPressed(ImGuiKey_Enter)) {
        state.edit_cell = i;
        state.edit_focus = true;
        state.edit_invalid = false;
        state.edit_was_active = false;
        state.edit_text[0] = '\0';
        if (i == 3) {
          const std::string t = std::to_string(int(js_round(vals[i] * 100.0)));
          std::snprintf(state.edit_text, sizeof state.edit_text, "%s", t.c_str());
        } else {
          const std::string t = format_edit_number(vals[i], 3);
          std::snprintf(state.edit_text, sizeof state.edit_text, "%s", t.c_str());
        }
      } else if ((hovered || focused) && !ImGui::GetIO().WantTextInput &&
                 (ImGui::IsKeyPressed(ImGuiKey_Backspace) || ImGui::IsKeyPressed(ImGuiKey_Delete))) {
        ImGui::NavMoveRequestCancel();
        record_before("RESET ENVELOPE");
        apply_param(kParams[i], double(params[i]->def));
      }
    }
    const bool is_editing = state.edit_cell == i;
    const Color bg = !is_editing && hovered ? col.surface_elevated : col.panel;
    fill_rect(dl, cell.x0, cell.y0, cell.x1, cell.y1, bg);
    if (i < 4) fill_rect(dl, cell.x1 - kTokens.stroke.hairline * s, cell.y0, cell.x1, cell.y1, col.border_subtle);
    const Color key_color = hovered && !is_editing ? col.accent : col.ink_muted;
    const ImVec2 key_ts = text_size(font_of(fonts.mono_bold), cell_font, kCells[i]);
    const float ty = cell.cy() - key_ts.y * 0.5f;
    dl->AddText(font_of(fonts.mono_bold), cell_font, ImVec2(cell.x0 + 6.0f * s, ty), to_u32(key_color), kCells[i]);
    if (!is_editing) {
      const std::string text =
          i == 3 ? std::to_string(int(js_round(vals[i] * 100.0))) + "%" : format_envelope_time(vals[i]);
      const ImVec2 ts = text_size(font_of(fonts.mono_bold), cell_font, text);
      dl->AddText(font_of(fonts.mono_bold), cell_font, ImVec2(cell.x1 - 6.0f * s - ts.x, ty), to_u32(col.ink),
                  text.c_str());
    } else {
      ImGui::PushID(i);
      const float key_w = key_ts.x;
      const float edit_x = cell.x0 + 6.0f * s + key_w + 4.0f * s;
      const float edit_w = std::max(20.0f * s, cell.x1 - 6.0f * s - edit_x);
      const float pad_y = std::max(0.0f, (cell.h() - cell_font) * 0.5f - 1.0f * s);
      ImGui::SetCursorScreenPos(ImVec2(edit_x, cell.y0));
      ImGui::SetNextItemWidth(edit_w);
      ImGui::PushFont(font_of(fonts.mono), cell_font);
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f * s, pad_y));
      ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
      const Color transparent{col.panel.r, col.panel.g, col.panel.b, 0};
      ImGui::PushStyleColor(ImGuiCol_FrameBg, to_vec4(transparent));
      ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, to_vec4(transparent));
      ImGui::PushStyleColor(ImGuiCol_FrameBgActive, to_vec4(transparent));
      ImGui::PushStyleColor(ImGuiCol_Border, to_vec4(col.accent));
      ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(state.edit_invalid ? col.status_error : col.accent));
      ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(col.accent));
      if (state.edit_focus) {
        ImGui::SetKeyboardFocusHere();
        state.edit_focus = false;
      }
      const bool enter = ImGui::InputText("##cell_edit", state.edit_text, sizeof state.edit_text,
                                          ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
      const bool active = ImGui::IsItemActive();
      const bool deactivated = ImGui::IsItemDeactivated();
      const ImVec2 emin = ImGui::GetItemRectMin(), emax = ImGui::GetItemRectMax();
      pmo::gui::name_rect((std::string(id) + "/edit").c_str(), {emin.x, emin.y, emax.x, emax.y});
      ImGui::PopStyleColor(6);
      ImGui::PopStyleVar(3);
      ImGui::PopFont();
      ImGui::PopID();
      const bool was_active = state.edit_was_active;
      state.edit_was_active = active;
      const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape);
      if (escape) {
        state.edit_cell = -1;
        state.edit_focus = false;
        state.edit_invalid = false;
        state.edit_was_active = false;
      } else if (enter || (was_active && !active && deactivated)) {
        if (i == 3) {
          std::string text = trim(state.edit_text);
          text.erase(std::remove(text.begin(), text.end(), '%'), text.end());
          char* end = nullptr;
          const double p = std::strtod(text.c_str(), &end);
          const bool valid = end != text.c_str() && *end == '\0' && std::isfinite(p) && p >= 0.0 && p <= 100.0;
          if (valid) {
            const double nv = p / 100.0;
            if (nv != values.sustain) {
              record_before("SET SUSTAIN");
              apply_param("sustain", nv);
            }
          }
        } else {
          const double sec = parse_envelope_time(state.edit_text);
          const bool valid = !std::isnan(sec) && sec >= double(params[i]->min) && sec <= double(params[i]->max);
          if (valid) {
            const double nv = round4d(sec);
            const double cur = i == 0 ? values.delay : i == 1 ? values.attack : i == 2 ? values.decay : values.release;
            if (nv != cur) {
              record_before(std::string("SET ") + kCells[i]);
              apply_param(kParams[i], nv);
            }
          } else {
            state.message = "ENVELOPE TIME MUST BE 0 S TO 30 S";
            if (state.on_message) state.on_message(state.message);
          }
        }
        state.edit_cell = -1;
        state.edit_focus = false;
        state.edit_invalid = false;
        state.edit_was_active = false;
      }
    }
  }
  ImGui::PopID();
  (void)changed;
  return true;
}

}
