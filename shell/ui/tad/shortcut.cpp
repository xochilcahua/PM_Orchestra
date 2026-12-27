// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/shortcut.h>

#include <algorithm>
#include <cfloat>
#include <utility>

namespace pmo::ui {

namespace {

#if defined(__APPLE__)
bool mac_symbols_enabled = true;
#else
bool mac_symbols_enabled = false;
#endif

constexpr float kSymbolWidth = 0.95f;
constexpr float kSymbolGap = 0.18f;

float text_width(ImFont* font, float size, const std::string& text) {
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
}

float part_width(ImFont* font, float size, const ShortcutPart& part) {
  return part.symbol == KeySymbol::None ? text_width(font, size, part.text) : (kSymbolWidth + kSymbolGap) * size;
}

void draw_symbol(ImDrawList* dl, KeySymbol symbol, ImVec2 min, float side, ImU32 color) {
  const float stroke = std::max(1.0f, side * 0.1f);
  const auto at = [&](float x, float y) { return ImVec2(min.x + x * side, min.y + y * side); };
  if (symbol == KeySymbol::Command) {
    const float r = side * 0.15f;
    for (const float x : {0.33f, 0.67f}) dl->AddLine(at(x, 0.18f), at(x, 0.82f), color, stroke);
    for (const float y : {0.33f, 0.67f}) dl->AddLine(at(0.18f, y), at(0.82f, y), color, stroke);
    for (const float x : {0.18f, 0.82f})
      for (const float y : {0.18f, 0.82f}) dl->AddCircle(at(x, y), r, color, 12, stroke);
  } else if (symbol == KeySymbol::Control) {
    const ImVec2 caret[] = {at(0.16f, 0.52f), at(0.5f, 0.18f), at(0.84f, 0.52f)};
    dl->AddPolyline(caret, 3, color, ImDrawFlags_None, stroke);
  } else if (symbol == KeySymbol::Shift) {
    const ImVec2 arrow[] = {at(0.5f, 0.08f), at(0.94f, 0.54f), at(0.7f, 0.54f), at(0.7f, 0.92f),
                            at(0.3f, 0.92f), at(0.3f, 0.54f),  at(0.06f, 0.54f)};
    dl->AddPolyline(arrow, 7, color, ImDrawFlags_Closed, stroke);
  } else if (symbol == KeySymbol::Option) {
    const ImVec2 path[] = {at(0.04f, 0.2f), at(0.34f, 0.2f), at(0.68f, 0.82f), at(0.96f, 0.82f)};
    dl->AddPolyline(path, 4, color, ImDrawFlags_None, stroke);
    dl->AddLine(at(0.6f, 0.2f), at(0.96f, 0.2f), color, stroke);
  }
}

}

bool mac_shortcut_symbols() { return mac_symbols_enabled; }

void set_mac_shortcut_symbols(bool enabled) { mac_symbols_enabled = enabled; }

std::vector<ShortcutPart> shortcut_parts(std::string_view shortcut, bool mac_symbols) {
  if (!mac_symbols) return {{KeySymbol::None, std::string(shortcut)}};
  constexpr std::pair<std::string_view, KeySymbol> kKeys[] = {
      {"CMD+", KeySymbol::Command}, {"CTRL+", KeySymbol::Control}, {"SHIFT+", KeySymbol::Shift}, {"OPTION+", KeySymbol::Option}};
  std::vector<ShortcutPart> parts;
  while (!shortcut.empty()) {
    const auto* key = std::find_if(std::begin(kKeys), std::end(kKeys),
                                   [&](const auto& k) { return shortcut.starts_with(k.first); });
    if (key != std::end(kKeys)) {
      parts.push_back({key->second, {}});
      shortcut.remove_prefix(key->first.size());
      continue;
    }
    if (parts.empty() || parts.back().symbol != KeySymbol::None) parts.push_back({});
    parts.back().text.push_back(shortcut.front());
    shortcut.remove_prefix(1);
  }
  return parts;
}

float shortcut_width(ImFont* font, float size, std::string_view shortcut) {
  float width = 0.0f;
  for (const ShortcutPart& part : shortcut_parts(shortcut, mac_symbols_enabled)) width += part_width(font, size, part);
  return width;
}

void draw_shortcut(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 color, std::string_view shortcut) {
  const float height = font->CalcTextSizeA(size, FLT_MAX, 0.0f, "X").y;
  const float side = kSymbolWidth * size;
  for (const ShortcutPart& part : shortcut_parts(shortcut, mac_symbols_enabled)) {
    if (part.symbol == KeySymbol::None)
      dl->AddText(font, size, at, color, part.text.c_str());
    else
      draw_symbol(dl, part.symbol, ImVec2(at.x, at.y + (height - side) * 0.5f), side, color);
    at.x += part_width(font, size, part);
  }
}

}
