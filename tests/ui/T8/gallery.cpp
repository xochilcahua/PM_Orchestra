// SPDX-License-Identifier: GPL-3.0-or-later
#include "gallery.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/registry.h>
#include <tad/tokens.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>

namespace t8test {

using namespace pmo::ui;

namespace {

bool load_fixture(const char* relative, pmo::Patch& patch) {
  const std::string path = std::string(PMO_SOURCE_DIR) + "/" + relative;
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  const pmo::LoadResult r = pmo::load_patch(text, pmo::Registry::global(), patch);
  return r.ok;
}

float text_w(const FontSet& fonts, float size, std::string_view text) {
  return fonts.mono->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

void fill_rect(ImDrawList* dl, const pmo::gui::Rect& r, Color c) {
  dl->AddRectFilled(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), to_u32(c));
}

void draw_frame(ImDrawList* dl, const pmo::gui::Rect& r, const Theme& theme) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float dx = float(kTokens.shadow.element_flat.dx) * s;
  const float dy = float(kTokens.shadow.element_flat.dy) * s;
  fill_rect(dl, {r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy}, c.shadow_offset);
  fill_rect(dl, r, c.panel);
  dl->AddRect(ImVec2(r.x0 + 0.5f * s, r.y0 + 0.5f * s), ImVec2(r.x1 - 0.5f * s, r.y1 - 0.5f * s),
              to_u32(c.border), 0.0f, 0, kTokens.stroke.border * s);
}

struct Slot {
  float x;
  float width;
  float pad;
  float content_h;
  std::string key;
};

void place_panel_slot(const Slot& slot, const Theme& theme, const pmo::gui::Rect& viewport, ImDrawList* bg,
                      float top, float& bottom) {
  const pmo::gui::Rect frame{slot.x, top, slot.x + slot.width, top + slot.content_h + 2.0f * slot.pad};
  const float frame_h = frame.y1 - frame.y0;
  (void)frame_h;
  draw_frame(bg, frame, theme);
  pmo::gui::name_rect(("gallery/panel/" + slot.key).c_str(), frame);
  pmo::gui::name_rect(("gallery/content/" + slot.key).c_str(),
                 {frame.x0 + slot.pad, frame.y0 + slot.pad, frame.x1 - slot.pad, frame.y1 - slot.pad});
  bottom = std::max(bottom, frame.y1);
  (void)viewport;
}

}

bool init_gallery(GalleryScene& scene, GalleryPage page) {
  scene = GalleryScene{};
  scene.page = page;
  if (!load_fixture("tests/ui/fixtures/three.json", scene.default_patch)) return false;
  if (!load_fixture("tests/patch/fixtures/good/07_settings_low.json", scene.low_patch)) return false;
  if (!load_fixture("tests/patch/fixtures/good/08_settings_high.json", scene.high_patch)) return false;

  scene.patch_low_state.restart_warning = true;
  scene.patch_high_state.restart_warning = true;

  scene.app_standalone = AppSettings();
  scene.app_no_device = AppSettings();
  scene.app_plugin = AppSettings();
  scene.fake_no_device.set_no_device();

  if (page == GalleryPage::Dark) {
    scene.theme.set_mode(ThemeMode::Dark);
    scene.theme.set_accent("#3B6EA5");
    scene.app_standalone.theme_mode = ThemeMode::Dark;
    scene.app_no_device.theme_mode = ThemeMode::Dark;
    scene.app_plugin.theme_mode = ThemeMode::Dark;
  } else {
    scene.theme.set_mode(ThemeMode::Light);
    scene.theme.set_accent("#C93B2B");
  }
  if (page == GalleryPage::Full) {
    open_accent_picker(scene.plugin_state.accent, scene.app_plugin.accent());
  }
  return true;
}

void draw_gallery(GalleryScene& scene, int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  if (!scene.fonts_loaded) {
    scene.fonts = load_tad_fonts(io, false);
    scene.fonts_loaded = true;
  }
  scene.theme.apply_to_context(&scene.fonts);
  const float density = io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
  ImGui::SetFontRasterizerDensity(density);

  const Theme& theme = scene.theme;
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const pmo::gui::Rect viewport{0.0f, 0.0f, float(width), float(height)};
  ImDrawList* bg = ImGui::GetBackgroundDrawList();
  fill_rect(bg, viewport, c.bg);

  const float margin = (scene.page == GalleryPage::Full ? 32.0f : 24.0f) * s;
  const float gap = (scene.page == GalleryPage::Full ? 24.0f : 24.0f) * s;
  const float panel_w = 280.0f * s;
  const float pad = 12.0f * s;
  const float top = 42.0f * s;
  const float content_w = panel_w - 2.0f * pad;

  {
    const std::string title = "T8 SETTINGS · PATCH SETTINGS & APP SETTINGS";
    const float sz = theme.font_size(FontSize::Label);
    bg->AddText(scene.fonts.ui_bold, sz, ImVec2(margin, 10.0f * s), to_u32(c.ink), title.c_str());
    const ImVec2 ts = scene.fonts.ui_bold->CalcTextSizeA(sz, FLT_MAX, 0.0f, title.c_str());
    pmo::gui::name_rect("gallery/title", {margin, 10.0f * s, margin + ts.x, 10.0f * s + ts.y});
    const std::string mode = std::string(theme.mode() == ThemeMode::Light ? "LIGHT" : "DARK");
    const std::string status = mode + " · " + theme.accent_hex() + " · " + std::to_string(theme.scale_percent()) + "%";
    const float sw = text_w(scene.fonts, theme.font_size(FontSize::Micro), status);
    const float sx = float(width) - margin - sw;
    bg->AddText(scene.fonts.mono, theme.font_size(FontSize::Micro), ImVec2(sx, 11.0f * s), to_u32(c.ink_muted),
                status.c_str());
    pmo::gui::name_rect("gallery/status",
                   {sx, 11.0f * s, sx + sw, 11.0f * s + theme.font_size(FontSize::Micro) * 1.35f});
  }

  if (scene.page == GalleryPage::Compact) {
    Slot patch_slot{margin, panel_w, pad, 0.0f, "patch_default"};
    const pmo::gui::Rect content{patch_slot.x + pad, top + pad, patch_slot.x + pad + content_w, float(height)};
    const PatchSettingsPanelResult pr = draw_patch_settings("gallery/patch_default", content, viewport,
                                                            scene.default_patch.settings,
                                                            scene.patch_default_state, theme, scene.fonts);
    patch_slot.content_h = pr.height;
    Slot app_slot{margin + panel_w + gap, panel_w, pad, 0.0f, "app_plugin"};
    const pmo::gui::Rect app_content{app_slot.x + pad, top + pad, app_slot.x + pad + content_w, float(height)};
    const AppSettingsPanelResult ar = draw_app_settings("gallery/app_plugin", app_content, viewport, HostMode::Plugin,
                                                        scene.app_plugin, &scene.fake_plugin, scene.plugin_state,
                                                        scene.theme, scene.fonts);
    app_slot.content_h = ar.height;
    float bottom = 0.0f;
    place_panel_slot(patch_slot, scene.theme, viewport, bg, top, bottom);
    place_panel_slot(app_slot, scene.theme, viewport, bg, top, bottom);
  } else if (scene.page == GalleryPage::Full) {
    Slot patch_slot{margin, panel_w, pad, 0.0f, "patch_low"};
    const pmo::gui::Rect content{patch_slot.x + pad, top + pad, patch_slot.x + pad + content_w, float(height)};
    const PatchSettingsPanelResult pr = draw_patch_settings("gallery/patch_low", content, viewport,
                                                            scene.low_patch.settings, scene.patch_low_state, theme,
                                                            scene.fonts);
    patch_slot.content_h = pr.height;

    Slot app1{margin + (panel_w + gap), panel_w, pad, 0.0f, "app_standalone"};
    const pmo::gui::Rect c1{app1.x + pad, top + pad, app1.x + pad + content_w, float(height)};
    const AppSettingsPanelResult r1 = draw_app_settings("gallery/app_standalone", c1, viewport, HostMode::Standalone,
                                                        scene.app_standalone, &scene.fake_standalone,
                                                        scene.standalone_state, scene.theme, scene.fonts);
    app1.content_h = r1.height;

    Slot app2{margin + 2.0f * (panel_w + gap), panel_w, pad, 0.0f, "app_no_device"};
    const pmo::gui::Rect c2{app2.x + pad, top + pad, app2.x + pad + content_w, float(height)};
    const AppSettingsPanelResult r2 = draw_app_settings("gallery/app_no_device", c2, viewport, HostMode::Standalone,
                                                        scene.app_no_device, &scene.fake_no_device,
                                                        scene.no_device_state, scene.theme, scene.fonts);
    app2.content_h = r2.height;

    Slot app3{margin + 3.0f * (panel_w + gap), panel_w, pad, 0.0f, "app_plugin"};
    const pmo::gui::Rect c3{app3.x + pad, top + pad, app3.x + pad + content_w, float(height)};
    const AppSettingsPanelResult r3 = draw_app_settings("gallery/app_plugin", c3, viewport, HostMode::Plugin,
                                                        scene.app_plugin, &scene.fake_plugin, scene.plugin_state,
                                                        scene.theme, scene.fonts);
    app3.content_h = r3.height;

    float bottom = 0.0f;
    place_panel_slot(patch_slot, scene.theme, viewport, bg, top, bottom);
    place_panel_slot(app1, scene.theme, viewport, bg, top, bottom);
    place_panel_slot(app2, scene.theme, viewport, bg, top, bottom);
    place_panel_slot(app3, scene.theme, viewport, bg, top, bottom);
  } else {
    Slot patch_slot{margin, panel_w, pad, 0.0f, "patch_high"};
    const pmo::gui::Rect content{patch_slot.x + pad, top + pad, patch_slot.x + pad + content_w, float(height)};
    const PatchSettingsPanelResult pr = draw_patch_settings("gallery/patch_high", content, viewport,
                                                            scene.high_patch.settings, scene.patch_high_state, theme,
                                                            scene.fonts);
    patch_slot.content_h = pr.height;
    Slot app_slot{margin + panel_w + gap, panel_w, pad, 0.0f, "app_plugin"};
    const pmo::gui::Rect app_content{app_slot.x + pad, top + pad, app_slot.x + pad + content_w, float(height)};
    const AppSettingsPanelResult ar = draw_app_settings("gallery/app_plugin", app_content, viewport, HostMode::Plugin,
                                                        scene.app_plugin, &scene.fake_plugin, scene.plugin_state,
                                                        scene.theme, scene.fonts);
    app_slot.content_h = ar.height;
    float bottom = 0.0f;
    place_panel_slot(patch_slot, scene.theme, viewport, bg, top, bottom);
    place_panel_slot(app_slot, scene.theme, viewport, bg, top, bottom);
  }
}

}
