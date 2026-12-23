# T1 foundation API and specimen contract

Headers live under `shell/ui/tad/` and are included as `<tad/...>`. The library is `pmo_tad`; it links `pmo_imgui`, `pmo_node_editor` and `pmo_build_flags`.

## tokens.h

- `Color` is RGBA8, parsed from `#RRGGBB` or `#RRGGBBAA`.
- `kTokens` is the complete token table: `meta`, `themes[Light|Dark].color` (44 colour tokens, with `cable_audio`, `cable_modulation`, `cable_selected`, `cable_feedback`, `cable_invalid`, `status_error`, `status_warning`, `status_ok` flat fields), `space`, `radius`, `stroke`, `shadow`, `layout`, `font`, `settings_rules`, `motion`, and `component`.
- `component` holds the CSS size literals moved to tokens by D13: `module_header_height=26`, `module_min_width=156`, `module_max_width=268`, `graphic_height=64`, `graphic_audio_out_height=42`, `graphic_inspector_height=68`, `knob_size=62`, `grid_minor=24`, `grid_major=96`. `font.size.info_title=15` holds the remaining CSS font literal.
- `parse_color(std::string_view)` accepts `#RRGGBB` and `#RRGGBBAA` and returns the parsed colour.

## theme.h

- `normalize_accent(std::string_view)`: trims whitespace, accepts an optional `#`, returns uppercase `#RRGGBB`; invalid input returns `#C93B2B`.
- `shift_brightness(Color, int delta)` shifts every RGB channel, clamped 0..255.
- `resolve_colors(ThemeMode, accent)`: starts from the mode's colour tokens, overrides `accent`, computes `accent_hover` with brightness -22 in light and +22 in dark, sets `destructive=link=slider_thumb=accent`, sets `cable.selected=accent` and `cable.invalid=status.error` (prototype `theme.js:22-29`).
- `Theme`: default light, accent `#C93B2B`, scale 100. `set_scale_percent` clamps to 75..200 and returns the clamped value. `scale()` is percent/100. `apply(ImGuiStyle&)`, `apply(ax::NodeEditor::Style&)` and `apply_to_context(const FontSet*)`; the latter sets `io.FontDefault` to the mono regular font when a complete set is supplied and writes `ImGui::GetStyle()`.
- The ImGui style maps: metrics from space/radius/stroke and motion (hover 100 ms to hover delays, inspector toggle 150 ms to NodeEditor scroll duration), colours from the resolved tokens (`Text=ink`, `TextDisabled=ink_muted`, `WindowBg=panel`, `ChildBg=bg`, `PopupBg=surface_elevated`, `Border=border`, `BorderShadow=shadow_offset`, frame/button/title/scrollbar/table/plot/check/mark/separator/drag/tab/nav colours from their named tokens). NodeEditor `Bg=bg_canvas`, `Grid=grid_line`, `NodeBg=panel`, `NodeBorder=border`, hover/selected borders from accent, links from cable tokens (all signal Cables alike), pins from ink/border, node padding from `module_padding`, borders from stroke, radii from radius, link strength from `stroke.cable`, `ScrollDuration=inspector_toggle_ms/1000`.
- `theme.font_size(FontSize)` returns the token size multiplied by `scale()`. `theme.motion_ms(Motion)` returns the token duration unchanged.
- `contrast_ratio(Color, Color)` is WCAG 2.x contrast; `readable_ink_on(Color, ThemeMode)` chooses ink or ink_inverted by greater contrast.

## font.h

- `FontRole`: `Ui`, `UiBold`, `Mono`, `MonoBold`.
- Embedded font bytes are generated at configure time from the four pinned files in `shell/ui/fonts/`. `tad_font_filename(role)` returns the token filename.
- `load_tad_fonts(ImGuiIO&, bool replace_existing=false)` adds the four IBM Plex fonts with `FontDataOwnedByAtlas=false`, names them by filename, covers Latin-1 plus U+2010..U+2027 and returns a complete `FontSet`. With `replace_existing=true` it calls `io.Fonts->Clear()` first so exactly four fonts remain, none of them ImGui's built-in default. It never sets the global style or `io.FontDefault` by itself.

## icons.h

- `IconAtlas::instance()` holds every icon in `build/prototype/app/icons.js`: 29 `Modules`, 9 `Filter`, 6 `Lfo`, 19 `Ui`.
- The atlas is alpha-only, 64 cells wide; cell 16 px at density 1 and 32 px at density 2. `alpha(1)`, `alpha(2)`, `atlas_width/height(density)`, `cell_size(density)`, `entry_rect(entry, density)` and `entries()` expose it.
- `draw(draw_list, category, name, pos, size, color, density_hint)` picks the 1x atlas when `density_hint < 1.5` and the 2x atlas otherwise, and returns false for an unknown icon.

## glyph.h

- `Glyph` has `view_box[4]`, `stroke_width`, SVG-like path strings (M/L/C/Q/Z) and accent points.
- `glyph_names()` lists the 13 glyphs from `build/prototype/app/modules.js` (`default_glyph`, `marimba`, `tree`, `glass_bowl`, `brass`, `koto`, `acid`, `bell`, `organ`, `flute`, `pad`, `fx_chain`, `midi_seq`). `glyph(name)` and `default_glyph()` return their data.
- `draw_glyph(draw_list, glyph, x0, y0, x1, y1, ink, accent, stroke_px=0)` preserves aspect ratio, draws paths with `ink` at `stroke_px` logical pixels (default `kTokens.stroke.glyph_default`), and draws accent points filled with `accent`.

## Specimen (tests/ui/T1/specimen.*)

The specimen is drawn with ImDrawList primitives on the background list at logical sizes multiplied by `theme.scale()`.

- Top bar: `specimen/topbar` = `(0, 0, W, 44*scale)`, fill `panel`, bottom `border` edge, header shadow `(0, 45*scale, W, 3*scale)` in `shadow_offset`.
- Brand badge: `specimen/brand` = `(16*scale, 10*scale, 112*scale, 24*scale)` relative to topbar, fill `badge_bg`; `SPECIMEN` title and status line share the top bar.
- Content origin `(16*scale, 56*scale)`: left column 300*scale wide, gap 12*scale, right column 312*scale wide.
- Left: 44 colour swatches in a 4 x 11 grid, cell 72*scale x 16*scale, gap 4*scale x 2*scale, swatch 16*scale x 12*scale; each named `specimen/swatch/<token>`. Four font samples are named `specimen/font/ui`, `specimen/font/ui_bold`, `specimen/font/mono`, `specimen/font/mono_bold`.
- Right: 63 icons in a 12 x 6 grid, cell 24*scale, gap 2*scale, icon 16*scale, named `specimen/icon/<category>/<name>`. Below: four buttons named `specimen/button/{primary,secondary,accent,disabled}` (72*scale x 20*scale), five status swatches named `specimen/status/{error,warning,ok,feedback,modulation}` (58*scale x 16*scale), and 13 glyphs named `specimen/glyph/<name>` (20*scale x 24*scale).
- Colour sample point for every swatch is its centre pixel. All opaque swatches equal their resolved token colour exactly; `shadow_offset` equals its alpha composite over `bg`.
- Goldens: light at 800x500 and 1344x756, 1x and 2x framebuffer, plus one dark 800x500 1x sample (owner decision: light is the main theme; dark needs its colours loaded and one sample screenshot), in `tests/ui/T1/golden/`. Scale evidence at 75/100/150/200 and a custom accent are written under `evidence/T1/`.

## Future build registration

`shell/ui/tad/CMakeLists.txt` globs `*.cpp` into `pmo_tad`; `shell/ui/CMakeLists.txt` auto-registers future UI libraries from `chrome`, `inspector`, `settings`, `graphics`, `editors` and `library`; `tests/CMakeLists.txt` auto-registers `tests/ui/<ticket>/*.cpp` for every later UI ticket. Later tickets add their files without editing shared build files.

## Contrast report

Generated by `tad_theme` into `PMO_EVIDENCE_DIR/contrast.md`. Body pairs are checked at >= 4.5:1 and small-label pairs at >= 3:1. The 12 prototype accent swatches are reported with both candidate ink colours and the chosen `readable_ink_on` ratio. Default light and dark ratios for primary text and labels must pass their thresholds.
