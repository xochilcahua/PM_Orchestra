// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/font.h>

#include <tad/tokens.h>

#include <cstring>

namespace pmo::ui {

namespace tad_embedded {
extern const unsigned char kSansRegular[];
extern const unsigned int kSansRegularSize;
extern const unsigned char kSansSemiBold[];
extern const unsigned int kSansSemiBoldSize;
extern const unsigned char kMonoRegular[];
extern const unsigned int kMonoRegularSize;
extern const unsigned char kMonoSemiBold[];
extern const unsigned int kMonoSemiBoldSize;
}

namespace {

const ImWchar kGlyphRanges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0};

ImFont* add_font(ImGuiIO& io, const unsigned char* data, unsigned int size, const char* name) {
  ImFontConfig cfg;
  cfg.FontDataOwnedByAtlas = false;
  cfg.PixelSnapH = true;
  cfg.OversampleH = 1;
  cfg.OversampleV = 1;
  cfg.SizePixels = float(kTokens.font.size.label);
  std::strncpy(cfg.Name, name, sizeof(cfg.Name) - 1);
  cfg.Name[sizeof(cfg.Name) - 1] = '\0';
  return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), int(size), cfg.SizePixels, &cfg, kGlyphRanges);
}

}

ImFont* FontSet::get(FontRole role) const {
  switch (role) {
    case FontRole::Ui: return ui;
    case FontRole::UiBold: return ui_bold;
    case FontRole::Mono: return mono;
    case FontRole::MonoBold: return mono_bold;
  }
  return nullptr;
}

bool FontSet::complete() const { return ui != nullptr && ui_bold != nullptr && mono != nullptr && mono_bold != nullptr; }

const char* tad_font_filename(FontRole role) {
  switch (role) {
    case FontRole::Ui: return kTokens.font.family.ui;
    case FontRole::UiBold: return kTokens.font.family.ui_bold;
    case FontRole::Mono: return kTokens.font.family.mono;
    case FontRole::MonoBold: return kTokens.font.family.mono_bold;
  }
  return "";
}

FontSet load_tad_fonts(ImGuiIO& io, bool replace_existing) {
  if (replace_existing) io.Fonts->Clear();
  FontSet out;
  out.ui = add_font(io, tad_embedded::kSansRegular, tad_embedded::kSansRegularSize, kTokens.font.family.ui);
  out.ui_bold = add_font(io, tad_embedded::kSansSemiBold, tad_embedded::kSansSemiBoldSize, kTokens.font.family.ui_bold);
  out.mono = add_font(io, tad_embedded::kMonoRegular, tad_embedded::kMonoRegularSize, kTokens.font.family.mono);
  out.mono_bold = add_font(io, tad_embedded::kMonoSemiBold, tad_embedded::kMonoSemiBoldSize, kTokens.font.family.mono_bold);
  return out;
}

}
