# PM Orchestra: visual design brief

This file is for the agent (and the human) who will design the look and feel of PM Orchestra, the plugin and the standalone app. Read it whole before proposing anything. It says what the app is, what the screens must do, what the drawing engine can and cannot draw, and what to hand back so that the result plugs into the code with little rework.

The goal is a design that is **lightweight, stable for years, easy to code and maintain, and still pretty**. Think of a middle point between Pure Data (plain, fast, never breaks) and a modern synth (clear, calm, pleasant to look at for hours). No skeuomorphism that needs bitmaps of knobs, no effects the engine cannot draw.

You guide the human through the design: propose, show, ask, refine. The human decides. Every deliverable must be something the developers can use as is: tokens, fonts, icons and a working prototype, not only pictures.

---

## 1. What PM Orchestra is

PM Orchestra is a free, open-source (GPL-3.0-or-later) **modular synthesizer** plugin, built as CLAP, VST3, AUv2 and a standalone app, for macOS first, then Windows and Linux. It gathers proven physical-modeling, classic synthesis, filter and effect algorithms into one instrument, where **any Module can be cabled to any other**.

The user builds a **Patch**: a graph of **Modules** joined by **Cables**. A Patch can be a plucked string through a reverb, a struck metal bar, a blown flute, an FM bell, a wavetable pad, or any mix. A Patch is polyphonic: up to 128 **Voices**, each playing one note.

The priorities of the whole project, in order: (0) it works with no bugs, (1) sound quality, (2) low cost per added Voice, (3) low cost of one instance. For the UI this means: **the UI must never cost audio, never crash, and never need constant maintenance.**

### Words to use exactly

These terms come from the project's glossary (`CONTEXT.md` in the repo). Use them in the design, labels and notes:

| Term | Meaning |
|---|---|
| **Patch** | The whole graph: Modules, Cables, Exposed Controls and Patch Settings. Presets and saved plugin state are both Patches. Saved as one JSON file. |
| **Module** | One box in the graph: an oscillator, filter, effect, physical model, etc. |
| **Inlet / Outlet** | A Module's input and output ports. Every Cable carries one mono signal (numbers, float). Stereo is a pair named `Left` and `Right`. |
| **Cable** | A connection from an Outlet to an Inlet or to a Parameter. |
| **Cable Amount** | A Cable into a Parameter is scaled by its Amount (default 1) and added to the Parameter's value. |
| **Feedback Cable** | A Cable that closes a loop. It is delayed by one block. It should look different from normal Cables. |
| **Parameter** | A value of a Module: continuous (with a unit and a range), or a **Choice** (a list, for example a filter's `Model`). Every Parameter except a Choice accepts Cables. |
| **Model** | The Choice that selects a Module's algorithm (never call it "Mode"). |
| **Mode** | A resonant partial of a Modal body (frequency, gain, decay). Only in the Mode Table editor. |
| **Patch Bay** | The graph editor view. |
| **Control Bay** | The performance view: only the Exposed Controls, as simple sliders. |
| **Exposed Control** | A Parameter the user promoted to the Control Bay, with a label. |
| **Control Slot** | One of 64 fixed host automation targets (0-63) an Exposed Control is assigned to. |
| **Voice / Polyphony** | One sounding note / the maximum number of Voices (1-128). |
| **Patch Settings** | Polyphony, mono/legato/glide and note priority, internal sample rate (eco / normal / high), block size, seed, Safety Limiter on or off. |

### The Modules of v1 (28)

The add-Module menu uses these groups. Each Module's box shows its Inlets, Outlets and Parameters.

| Group | Module | What it does |
|---|---|---|
| Voices and I/O | **Note In** | Turns notes into per-Voice signals: Pitch, Gate, Velocity, Pressure, Slide, Release Velocity. |
| | **Voice Mix** | Sums all Voices into one stereo signal; per-Voice Pan; Max Tail. |
| | **Audio In**, **Audio Out** | Host audio in and out (stereo). Audio Out holds the Safety Limiter. |
| Modulation | **Envelope** | ADSR with curve and velocity. |
| | **LFO** | Sine, triangle, saw, square, sample-and-hold, smooth random; Hz or tempo-synced. |
| Oscillators | **Analog Osc** | Saw, pulse, triangle and sine; sync; FM; Unison 1-7. |
| | **Wavetable** | Wavetables with Warp; factory tables and user `.wav` / `.wt` import. |
| | **Operator** | FM/PM sine with feedback and Warp. |
| | **Additive** | 24 harmonics plus 8 drawbars; Centroid, Slope, Bumps. |
| | **Noise** | White, pink, brown, violet, dust, clocked. |
| Physical modeling | **Strike** | Exciter: Mallet, Pluck or Burst. |
| | **Particles** | Shaker-like random collisions (maracas, cabasa, tambourine...). |
| | **String** | Tuned string, 1-12 strings, bow, dispersion, buzz. |
| | **Modal** | Resonating body from a **Mode Table** (bar, bell, membrane, glass, vowels...); bow; Position. |
| | **Blown** | Reed, flute (Jet) or brass (Lip) with a bore. |
| Filters | **Filter** | Clean state-variable filter, low/band/high-pass Outlets. |
| | **Analog Filter** | Transistor ladder, Diode ladder or Sallen-Key models. |
| | **EQ** | Low shelf, two bells, high shelf. |
| Effects | **Drive** | Saturation shapes, folding, bit and rate crush. |
| | **Chorus** | Chorus, Ensemble, Flanger, Vibrato. |
| | **Phaser** | 12-stage with feedback. |
| | **Frequency Shifter** | Shifts all frequencies up or down. |
| | **Delay** | Stereo or ping-pong, tempo sync. |
| | **Reverb** | Space or Vast. |
| | **Compressor** | Down and up, 1 or 3 bands, sidechain. |
| Utilities | **VCA** | Gain; also ring modulation and tremolo. |
| | **Mixer** | Four stereo channels with level and pan. |

Typical box sizes: a small Module (VCA) has 2 Inlets, 1 Outlet, 1 Parameter; a large one (Modal, String, Compressor) has 6-10 Inlets, 2-3 Outlets and 10-16 Parameters. Design for both, and for Patches of 5 to 60 Modules.

If you have the repository: per-Module Parameters, ranges and units are in `docs/modules/<module>.md` (14 so far) and in the GitHub issues of the newer Modules. Example Patch files: `scripts/demo/synth_patch.json`, `tests/engine/fixtures/real/*.json`. Current test UI screenshots: `evidence/14/*.png`, `evidence/41/*.png`. A demo with audio: run `python3 scripts/demo/make_demo.py <build>/` (see `scripts/demo/`).

---

## 2. Screens and what each must do

v1 has **two main views** and a few editors (decided in ADR-0004: deliberately plain views, no per-instrument custom panels).

1. **Patch Bay** (graph editor, built on imgui-node-editor)
   - Module boxes: title; Inlets on the left, Outlets on the right; Parameters inside the box as compact sliders or fields; Choices as dropdowns.
   - Cables: curves from Outlet to Inlet or to a Parameter. Show Cable Amount when a Cable goes to a Parameter, and let the user edit it. Feedback Cables look different (for example dashed or a different color).
   - Add-Module menu (grouped as in the table above), right-click context menus (expose a Parameter, delete, duplicate), selection, pan and zoom.
   - States: hovered port, dragging a new Cable, valid and invalid drop targets, selected Module, a Module that was rejected or is in error.
2. **Control Bay** (performance view)
   - Exposed Controls as simple sliders with the user's label and value with unit. Shows which Control Slot (0-63) each uses.
   - Must look good with 1 control and with 64. Reorder, rename, remove.
3. **Patch Settings** panel: the settings listed in the glossary.
4. **Mode Table editor** (for Modal): a table of Modes (ratio or Hz, gain, decay T60), a formula picker (series, bar, membrane, rectangle, chladni), shipped tables (Marimba, Vibraphone, Glass, Bell, Vowels...), load and save.
5. **Wavetable picker**: factory tables, import of `.wav` and `.wt`.
6. **File**: open and save a Patch JSON file; a clear error message when a file is invalid (the old Patch stays).
7. **Standalone only**: audio and MIDI device settings.
8. **Messages**: errors, warnings, a small CPU indicator if you think it helps.

Navigation between views, the top bar and the window layout are yours to propose. The plugin window is resizable; design from about **800 × 500** up to a full 4K screen.

---

## 3. What the engine can draw (hard limits)

The UI runs on **Dear ImGui 1.92** (immediate mode) with **imgui-node-editor 0.9.4** for the Patch Bay, on **OpenGL 3.2** through pugl, inside the host's window. The app redraws at most every 16 ms and should redraw only when something changes. These are the rules that keep it light and stable:

**You can use**
- Filled and outlined rectangles with rounded corners (per-corner rounding), lines, polylines, circles, arcs, regular polygons, convex polygons, cubic and quadratic Bézier curves (Cables), all anti-aliased.
- Flat colors with alpha. **Gradients only as vertex colors**: a rectangle with a different color at each corner (linear gradients). Nothing else.
- Text from **TTF/OTF fonts** loaded at startup (ImGui 1.92 renders any size crisply). At most **two font families** (for example one sans and one mono), a few weights.
- Small **images from one PNG atlas** (icons, a logo), at 1x and 2x.
- Rectangular clipping, scrolling, simple short animations (a value easing over ~100-200 ms, a hover fade). Every animation must stop by itself.

**You cannot use**
- Blur, glow, real drop shadows, glass or frosted effects, noise textures, inner shadows. A "shadow" can only be one or two translucent offset rectangles.
- Custom shaders, masks, non-rectangular clipping, 3D, video, Lottie, SVG at runtime (SVG is fine as a *source* that you then export to the PNG atlas or to an icon font).
- Photorealistic knobs, bitmap skins, background images that cover the window, per-Module custom panels, oscilloscopes and spectrum visualizers (out of scope for v1; ADR-0002, ADR-0004).
- Anything that animates continuously when the user does nothing.

**Budgets**
- Idle CPU of the UI: near zero. Drawing a 60-Module Patch: under 2 ms per frame on an Apple M1.
- One font atlas, one icon atlas. No web fonts, no runtime downloads.
- Fonts and icons must be under a licence compatible with GPL-3.0-or-later and redistributable: SIL OFL, MIT, Apache-2.0, CC0 or CC-BY. Write the licence next to each file.

**Knobs or sliders?** The v1 decision is sliders (ADR-0004). A simple flat knob (a circle and an arc) is cheap to draw; you may propose it for boxes where space is tight, with the reason, but sliders stay the default.

---

## 4. Design rules

- **Tokens, not one-off values.** Every color, size, radius, spacing and font size is a named token. The code reads the tokens file; changing the look later means editing one file.
- **A 4 px grid** in logical pixels at 100 % scale. The app scales 75-200 % and on HiDPI screens; never rely on 1-px details that vanish when scaled.
- **Dark theme first.** A light theme is optional and must come from the same tokens with different values.
- **Readable:** body text contrast at least 4.5:1, small labels at least 3:1. Never carry meaning by color alone; Cable and port kinds also differ in shape or pattern. Check colorblind safety.
- **Calm by default, clear when it matters:** the graph is dense, so the chrome stays quiet and the signal path, selection and errors stand out.
- **Everything is keyboard and mouse friendly:** visible focus, double-click to reset a Parameter, a way to type exact values, fine drag with a modifier key.
- **Same look in plugin and standalone.** The standalone only adds the device settings.

---

## 5. What to hand back (the handoff package)

Put everything in `design/handoff/` (create it). The developers turn it into code directly.

```
design/handoff/
  tokens.json          colors, spacing, radii, stroke widths, font sizes, durations
  imgui_style.md       how each token maps to ImGuiStyle fields and ImGuiCol_ colors,
                       and to imgui-node-editor's style (ax::NodeEditor::Style)
  widgets.md           each widget: sizes, states (normal, hover, active, disabled,
                       error), and how it is drawn with the primitives of section 3
  screens/             one PNG per screen at 1x and 2x, plus the source file (Figma
                       export or SVG)
  fonts/               the TTF/OTF files and their licences
  icons/               SVG sources, the exported PNG atlas at 1x and 2x (or an icon
                       font) and a JSON map of name to atlas rectangle
  prototype/           the runnable prototype (below)
  NOTES.md             decisions, reasons, open questions
```

**`tokens.json`** shape (extend as needed, keep the names stable):

```json
{
  "color": { "bg": "#15171c", "panel": "#1d2027", "text": "#e6e8ee", "accent": "#7fb2ff",
             "cable": { "audio": "#...", "modulation": "#...", "feedback": "#..." } },
  "space": { "xs": 4, "s": 8, "m": 12, "l": 16, "xl": 24 },
  "radius": { "box": 6, "control": 4, "port": 5 },
  "stroke": { "cable": 2.0, "border": 1.0 },
  "font": { "family": { "ui": "Inter-Regular.ttf", "mono": "JetBrainsMono-Regular.ttf" },
            "size": { "label": 12, "body": 14, "title": 16 } },
  "motion": { "hover_ms": 120, "value_ms": 150 }
}
```

**The prototype is the most useful deliverable.** Build it with **[Dear ImGui Bundle](https://github.com/pthom/imgui_bundle)** (`pip install imgui-bundle`), which wraps the same Dear ImGui and the same imgui-node-editor in Python. Anything it can draw, the plugin can draw, and the code translates almost line for line to C++. Rules:
- Draw only with ImGui widgets, `ImDrawList` primitives and imgui-node-editor. No other drawing libraries, no OpenGL calls, no shaders.
- Read all values from `tokens.json`; no hard-coded colors or sizes.
- Load fonts and icons from `fonts/` and `icons/`.
- Organise the code like the plugin: `theme.py` (apply tokens to the ImGui and node-editor styles), `widgets.py` (slider, Choice, port, Module box, Cable, buttons), `patchbay.py`, `controlbay.py`, `mode_table.py`, `wavetable_picker.py`, `settings.py`, `main.py`.
- Use fake data, but in the real Patch format: load a Patch JSON (see `scripts/demo/synth_patch.json`) and draw its Modules and Cables. Module Inlets, Outlets and Parameters can come from a small `modules.json` you write by hand for the Modules you show.
- `python prototype/main.py` opens a window with every screen reachable.

---

## 6. How to work with the human

1. **Discovery.** Ask what they like and dislike: synths, DAWs and apps they find beautiful, plainness versus character, colors, density. Collect references (screenshots, links) into `design/references/` with a line on what each is for.
2. **Direction.** Propose two or three short directions (name, palette, type, one Patch Bay mockup each) and let the human pick or mix.
3. **Tokens and widgets.** Fix the tokens and the widget set first; get them approved.
4. **Screens.** Design every screen of section 2 with the chosen tokens. Show the Patch Bay with a small (5 Modules) and a large (40 Modules) Patch.
5. **Prototype.** Build the imgui-bundle prototype; the human clicks through it. This is where "pretty in a picture" meets "works on screen": fix what doesn't.
6. **Handoff.** Fill `design/handoff/`, write `NOTES.md`, and tell the human it is ready for the developers.

Before proposing something the engine may not draw, check section 3. If unsure, prototype it in imgui-bundle first; if it draws there at a low cost, it is allowed.

## 7. Questions to send to the developers

Some things need the engine side. Ask the human to pass these on instead of guessing:
- Exact Parameter lists, ranges and units of a Module not yet documented.
- Anything that needs live data from the audio thread (meters, Voice count, CPU), because it must cross threads safely.
- Any wish beyond section 3 (a new primitive, an effect, a visualizer): it is decided as a project decision, and may land after v1.
