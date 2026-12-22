# PM Orchestra: design checklist for the prototype

This is everything still to design in the PM Orchestra prototype: what to change, what to add and which assets to export. It works on its own, without the code, and is meant to be given to the design chat together with the prototype (`pm_orchestra_tad_prototype_v9`).

**Keep:** the TAD v2.0 look, its tokens and fonts, and everything listed in section 1.
**Goal:** a prototype that looks and feels finished, with all 29 Modules, every screen and every state, so it can be rebuilt in Dear ImGui.

**Marks**
- **ENGINE**: design it, but the app cannot do it yet. It will be built.
- **planned**: a decided Parameter or Module that is not built yet. Its range may still change.
- **LATER**: design a place for it, but it comes after v1.

---

## 1. Already done in the prototype

Do not redesign these:

- Top bar, the three bays, the Inspector, light and dark mode, UI scale
- Module boxes in three densities, Cables with crossings, Feedback Cables, port highlighting while dragging
- Add Module menu with search, right-click menus, zoom, selecting several Modules, auto-arrange
- Cable Amount, undo and redo, copy and paste, status messages
- Knob, fader, tick slider, switcher, buttons, checkbox, accent picker, scrollbar
- The envelope editor, the three Control Bay layouts, and the preset search, filter, `INFO` and `CREATE`
- The 800 x 500 window size works, apart from the fixes in section 2

---

## 2. Decisions already made

| Topic | Decision |
|---|---|
| Large editors | **Double-click a Module** to open its editor, like stepping inside it. The editor fills the bay, not a separate window (section 5) |
| Patch Settings | A tab in the Inspector |
| `EXP` box | Shows the **Main** controls of section 8 (up to about six), plus the Module's **interactive graphic** if it has one |
| `CMP` box | Shows the same Main controls as small dials or lists, without the graphic |
| `MIN` box | Shows only the title and the ports |
| All other Parameters | Always in the Inspector's `PARAMETERS` tab |
| Graphics in Modules | Interactive graphics where they help, like the envelope editor (section 8 says which Modules). No decorative pictures |
| Visualizers | Scopes, spectrograms and level meters are **LATER**, but the box and Inspector layouts must leave room for them (section 3) |
| Control Bay | The app places the controls. Users choose the group and the widget, as in the prototype |
| `WOODEN`, `METALLIC`, `ETHEREAL`, `MUTED` | Removed for now. If they come back, they become an option in the Inspector |
| Envelope | Gets Delay and three separate curves, as in the prototype (**ENGINE**) |
| Master Volume | Becomes the Master control on Audio Out (**ENGINE**) |
| Output meters | Kept. The app already measures the levels (**ENGINE** to show them) |
| MIDI Out | A new **MIDI Out** Module. Design it now; it is built after v1 (**LATER**) |
| MIDI Out in Settings | Kept |

### How the plugin is used
The same app can be loaded in three ways. The Modules in the Patch decide what it does:

| The host gives it | The Patch uses | It works as |
|---|---|---|
| Audio | Audio In, then Audio Out | An effect |
| Notes | Note In, then Audio Out | A synthesizer |
| Notes | Note In, then MIDI Out | A MIDI tool or, later, a sequencer (**LATER**) |

The design needs no special mode for this. An empty state can suggest a starting Patch for each (section 7).

---

## 3. Things to change in the prototype

### How the app works
| # | In the prototype | In the app | Change |
|---|---|---|---|
| 1 | An `EXP` box shows the first three knobs | Section 2 | Show the Main controls and the graphic |
| 2 | Only a few Parameters have a port, such as Cutoff | **Every Parameter except a list** can take a Cable | Always show the ports of Main Parameters and of any Parameter with a Cable. Show all the others while a Cable is being dragged |
| 3 | A modulation Outlet cannot go into an audio Inlet | All Cables carry the same kind of signal, so any Outlet can go into any Inlet | Allow it. A circle means an **Inlet or Outlet**, a diamond means a **Parameter** |
| 4 | A second Cable into a port replaces the first | Several Cables into one port are added together | Keep both Cables |
| 5 | Control Slots start at `01` | They go from 0 to 63 | `00 / 63` |
| 6 | Accent color for selected, delete and error | One color with several meanings, and the user can change it | Give errors their own icon as well |
| 7 | Envelope times go to 99999 s | They go to 30 s | Use 30 s |
| 8 | Voice Mix has a Gain | Volume is set by Master on Audio Out | Remove it |
| 9 | Settings have Audio and MIDI for a stand-alone app | In a plugin, the host chooses audio and MIDI | Hide that part when the app runs as a plugin |

### Small faults
- [ ] Knobs inside boxes stop at 100, so the Filter's Cutoff knob always looks fully open
- [ ] Frequency and time controls need a curved scale, so that 100 Hz to 1 kHz gets as much room as 1 kHz to 10 kHz
- [ ] Pitch shows `60.00 HZ`, which is a note number. Note 60 is 262 Hz
- [ ] With the Inspector open, it covers part of the Control Bay, such as Timbre, Space and Master Volume
- [ ] `PROMOTE TO CONTROL` runs past the edge of the Inspector, and so does the folder button in Settings
- [ ] At 800 px wide, the fader labels touch the edge of their box and the envelope's `DLY` value is cut off

### Leave room for visualizers (LATER)
Design one **visual area** that a Module box and the Inspector can both hold, and show it with these placeholders:
- [ ] Level meter, mono and stereo
- [ ] Scope (a waveform)
- [ ] Spectrum or spectrogram

In `CMP`, a visual area is hidden.

---

## 4. The Inspector

### Tabs
| Bay | Tabs |
|---|---|
| Patch Bay | `PARAMETERS`, `PATCH`, `SETTINGS` |
| Control Bay | `PARAMETERS`, `PATCH`, `SETTINGS` |
| Preset Bay | `INFO`, `CREATE`, `SETTINGS` (as now) |

When a Module with an editor is selected, `PARAMETERS` also shows an `OPEN EDITOR` button, so the editor can be found without knowing about double-click.

---

## 5. Module editors (double-click)

Some Modules have more inside them than knobs can show. **Double-clicking** such a Module opens its editor, which signals that you are going inside the Module.

### How it works
- [ ] The editor **replaces the Patch Bay canvas** while it is open, like opening a sub-patch in Pure Data. It is not a separate window
- [ ] A bar at the top shows where you are, such as `PATCH / MODAL 1 / MODES`. Clicking `PATCH`, the close button or `Esc` goes back to the same place and zoom on the canvas
- [ ] The Inspector stays beside the editor and shows the Module's Parameters, so you can change them while editing
- [ ] Changes are heard at once and can be undone like any other change
- [ ] A Module with an editor shows a small mark in its header, and a tooltip says "Double-click to open the editor"
- [ ] The editor can also be opened from the Module's right-click menu and from `OPEN EDITOR` in the Inspector
- [ ] Double-clicking a Module without an editor does nothing new; it only selects it
- [ ] Design the editor frame at 1344 x 756 and at 800 x 500

### Which Modules have an editor
| Module | Editor | What it holds |
|---|---|---|
| Modal | `MODES` | The Mode Table editor, below |
| Wavetable | `TABLE` | The Wavetable picker, below |
| Compressor | `BANDS` | The table of the three bands and a picture of the gain curve |
| EQ | `CURVE` | A large EQ curve with four draggable handles |
| Additive | `HARMONICS` | A large view of the harmonic bars |

Future Modules with large editors, such as a multi-operator FM Module like the DX7, will use the same frame. Design it as a frame that any Module can fill.

### `MODES`: Mode Table editor (Modal)
A Modal Module rings like a bar, bell or glass. Its sound is a list of up to 64 Modes (partials), each with a frequency, a loudness and a decay time. It has two tables, A and B, and can blend them.
- [ ] Header with the table name and `TABLE A | TABLE B`, and below it the tabs `FORMULA | LIST | TABLES | FILE`
- [ ] **Formula**: `SERIES | BAR | MEMBRANE | RECT | CHLADNI`, each with its own fields, a preview of the Modes, and `CONVERT TO LIST`
  - All have Count. Series: Step, Power, B. Bar: Free or Clamped ends. Rect: Aspect, Power. Chladni: Power, B
- [ ] **List**: up to 64 rows with Ratio or Hz, Gain, T60 (decay time) and K, plus a delete button. Buttons `ADD MODE` and `ADD FIXED MODE`, and the position shape `SIN | COS | NONE`
- [ ] **Tables**: 14 factory tables: Marimba, Vibraphone, Agogo, Glass, Singing Bowl, Bell, Vowels A, E, I, O and U, Violin Body, Tambourine, Sleigh Bells
- [ ] **File**: import and export
- [ ] The message for an invalid value, and an empty Table B

### `TABLE`: Wavetable picker (Wavetable)
- [ ] Categories: All, Classic, Keys, Bass, Winds, Strings, Synth, Textures, Generated
- [ ] A list of 37 factory tables with the current one marked. Give them friendly names, such as `ELECTRIC PIANO`
- [ ] A preview of the waveform at the current Frame
- [ ] Import `.wav` or `.wt`, and the message for a broken or too large file (the limit is 40 MB)

## 6. Patch Settings (`PATCH` tab)
These belong to the Patch and are saved with it.

| Setting | Values | Widget |
|---|---|---|
| Polyphony | 1 to 128 | number |
| Mono | on, off | switcher `POLY | MONO` |
| Legato | on, off. Only matters in Mono | checkbox |
| Glide Time | 0 s and up (**ENGINE**) | tick slider |
| Note Priority | Last, Low, High. Only matters in Mono | switcher |
| Internal sample rate | Eco, Normal, High | switcher |
| Block Size | 1, 2, 4, 8, 16, 32, 64 | dropdown |
| Seed | whole number | number |
| Safety Limiter | on, off. On by default | checkbox |

Changing Polyphony, Block Size or the sample rate restarts the sound, so it needs a short warning.

---

## 7. Still to design

### Widgets
- [ ] **Centred knob and slider**, filled from the middle, for values that go both ways from 0, such as Pan
- [ ] **Open dropdown**, drawn by the app, not the browser. Division has 20 entries, so it must scroll
- [ ] **Number stepper**, for Unison (1 to 7), Strings (1 to 12) and Modes (1 to 64)
- [ ] **Typing a value** into a knob or slider: selected text and invalid text
- [ ] **Table** with editable cells, for the Mode Table and the Compressor
- [ ] **Section title** inside the Inspector, such as `BOW`
- [ ] **Dialog** with a title, text and two buttons
- [ ] **Color picker**, drawn by the app
- [ ] **Folder chooser** look. The app will open the system's own window, but the button and the path field need a design

### States
- [ ] **Disabled** knob, slider, switcher and dropdown, for a Parameter that has no effect right now, such as Length on a Mallet
- [ ] **Modulated**: a Cable is moving this Parameter
- [ ] **Exposed**: the Parameter is also in the Control Bay
- [ ] **Keyboard focus** for everything that can be used without a mouse
- [ ] **Clipped** output meter

### Screens
- [ ] **Patch Bay, empty**: a short hint, and three starting Patches: effect, synthesizer, MIDI tool
- [ ] **Patch Bay, large**: 40 to 60 Modules, zoomed out. Decide what disappears first
- [ ] **Patch Bay**: a Module with an error
- [ ] **Control Bay**: empty, with 1 control, and with all 64
- [ ] **Control Bay**: a list, such as Filter Response, as a switcher or dropdown
- [ ] **Control Bay**: changing the Slot, and the message when that Slot is taken
- [ ] **Preset Bay**: empty library, factory presets that cannot be deleted, very long names
- [ ] **Top bar**: unsaved changes, very long Patch name
- [ ] **Dialog**: loading another preset while there are unsaved changes
- [ ] **Settings**: "no device found"

### Messages
The status text in the top bar works for short messages. These need more room or a clear error look:
- [ ] A Patch file is invalid, with the reason
- [ ] All 64 Control Slots are in use
- [ ] That Control Slot is already taken
- [ ] A Voice was silenced because its sound became invalid
- [ ] The Safety Limiter is working (a small light, not a message)

---

## 8. Modules

29 Modules with 186 Parameters, 16 of them planned. The prototype has 17 of them, and most need changes. **Missing** means the prototype does not have it yet; the app does. Appendix A has the missing ones as code for the prototype.

### Start with these
Design these first, and the rest follow:

| Module | Why |
|---|---|
| VCA | The smallest: 1 Parameter |
| Filter | 5 Parameters, 4 Outlets and an interactive graphic |
| EQ | 10 Parameters and an editor |
| Modal | 12 Parameters and an editor |
| Compressor | The most: 21 Parameters |
| Mixer | 8 Inlets and four channel strips |

### How to read the tables
- **Widget** is a suggestion. Change it if another one feels better.
- **Main** controls show in the box (section 2). All Parameters show in the Inspector.
- **Graphic** is an interactive drawing for `EXP` and the Inspector. Modules without one need none.
- Show Hz with sensible digits, such as `82.4 HZ` and `1.25 KHZ`. Show times under one second in `MS`.

### Voices and I/O

#### 1. NOTE IN

Where notes enter the Patch. One value per Voice on each Outlet.

- **Inlets:** none
- **Outlets:** Pitch, Gate, Velocity, Pressure, Slide, Release Velocity
- **In the prototype:** has 4 of the 6 Outlets. Add Slide and Release Velocity. Voices and Glide are Patch Settings, not Parameters of this Module.
- **Design notes:** No Parameters. Six Outlets, so the box is tall and narrow.
- **Icon:** keyboard or note

#### 2. VOICE MIX

Adds all Voices together into stereo. Everything before it runs once per Voice, everything after it runs once.

- **Inlets:** Left, Right (copies Left when nothing is connected), Pan
- **Outlets:** Left, Right
- **In the prototype:** has one `IN`. Make it `LEFT` and `RIGHT`. Pan is only an Inlet. Remove Gain: use Master on Audio Out.
- **Design notes:** Mark it as the border between per-Voice and shared. A thicker header rule or a small `VOICES > MIX` tag is enough.
- **Icon:** many lines joining into two

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Max Tail | 0 s to 60 s | 20 s | s / ms | knob | yes |

#### 3. AUDIO IN

Audio from the host or the sound card.

- **Inlets:** none
- **Outlets:** Left, Right
- **In the prototype:** **missing.**
- **Design notes:** No Parameters.
- **Icon:** arrow into a box

#### 4. AUDIO OUT

The end of the Patch. Holds the Safety Limiter.

- **Inlets:** Left, Right (copies Left when nothing is connected)
- **Outlets:** none
- **In the prototype:** matches. The Limiter switch may stay here; it changes the Patch Setting.
- **Design notes:** Master is planned. Graphic: the stereo level meter, which the app can already measure. Limiter on and off is a Patch Setting.
- **Icon:** speaker or arrow out

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Master (planned) | -60 to 6 | 0 | dB | knob, centred | yes |

#### 5. MIDI OUT

**Planned, after v1.** Sends notes out of the plugin, so it can play other instruments or, later, work as a sequencer. The mirror of Note In.

- **Inlets:** Pitch, Gate, Velocity, Pressure, Slide, Release Velocity
- **Outlets:** none
- **In the prototype:** **missing.**
- **Design notes:** No Outlets. Its six Inlets match the Outlets of Note In.
- **Icon:** note leaving a box

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Channel (planned) | 1 to 16 | 1 | list | stepper | yes |
| Mode (planned) | MIDI, MPE | MIDI | list | switcher | yes |

### Modulation

#### 6. ENVELOPE

Shapes a sound over time: Delay, Attack, Decay, Sustain, Release.

- **Inlets:** Gate, Velocity
- **Outlets:** Out
- **In the prototype:** matches the planned Envelope. Times go up to 30 s.
- **Design notes:** Graphic: the prototype's envelope editor, with draggable points and curves.
- **Icon:** adsr curve

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Delay (planned) | 0 s to 30 s | 0 s | s / ms | envelope editor | yes |
| Attack | 0 s to 30 s | 10 ms | s / ms | envelope editor | yes |
| Decay | 0 s to 30 s | 100 ms | s / ms | envelope editor | yes |
| Sustain | 0 to 1 | 0.5 | - | envelope editor | yes |
| Release | 0 s to 30 s | 200 ms | s / ms | envelope editor | yes |
| Attack Curve (planned) | -1 to 1 | 0 | - | tick slider, centred |  |
| Decay Curve (planned) | -1 to 1 | 0 | - | tick slider, centred |  |
| Release Curve (planned) | -1 to 1 | 0 | - | tick slider, centred |  |
| Velocity Amount | 0 to 1 | 1 | - | tick slider |  |

#### 7. LFO

Slow repeating movement for other Parameters.

- **Inlets:** Reset
- **Outlets:** Out, Phase
- **In the prototype:** rename Model to Shape and add Smooth Random, Sync, Division, and the Phase Outlet. The Inlet is Reset. Remove Depth: that is the Amount of the Cable.
- **Design notes:** Graphic: one cycle of the chosen Shape. With Sync on Tempo show Division, with Free show Rate.
- **Icon:** sine wave

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Shape | Sine, Triangle, Saw, Square, Sample and Hold, Smooth Random | Sine | list | dropdown | yes |
| Rate | 0.01 to 100 | 1 | Hz | knob | yes |
| Sync | Free, Tempo | Free | list | switcher | yes |
| Division | 1/32t, 1/32, 1/16t, 1/32., 1/16, 1/8t, 1/16., 1/8, 1/4t, 1/8., 1/4, 1/2t, 1/4., 1/2, 1t, 1/2., 1, 1., 2 bars, 4 bars | 1/4 | list | dropdown | yes |
| Phase Offset | 0 to 1 | 0 | cycle | tick slider |  |

### Oscillators

#### 8. ANALOG OSC

Classic synth oscillator.

- **Inlets:** Pitch, FM, PM, Sync, Reset
- **Outlets:** Out, Phase
- **In the prototype:** replace the Model list with the Shape knob, which moves smoothly from saw through triangle to square. Detune is the spread between Unison copies; Coarse and Fine tune the note.
- **Design notes:** Graphic: one cycle; Shape moves it from saw to triangle to square. Pulse Width changes the square.
- **Icon:** saw wave

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Coarse | -48 to 127 | 0 | semitones | knob, centred | yes |
| Fine | -100 to 100 | 0 | cents | tick slider, centred |  |
| Shape | 0 to 1 | 0 | - | knob | yes |
| Pulse Width | 0 to 1 | 0.5 | - | knob | yes |
| FM Amount | 0 to 4 | 1 | x | tick slider |  |
| Unison | 1 to 7 | 1 | list | stepper | yes |
| Detune | 0 to 100 | 10 | cents | tick slider |  |

#### 9. WAVETABLE

Plays and morphs through a table of waveforms.

- **Inlets:** Pitch, FM, PM, Phase, Reset
- **Outlets:** Out, Phase
- **In the prototype:** **missing.**
- **Design notes:** Graphic: the current Frame. Needs an `OPEN TABLE` button that shows the table's name and opens the Wavetable picker.
- **Icon:** stacked waves

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Frame | 0 to 511 | 0 | - | knob | yes |
| Warp Model | None, Bend, Squeeze, Quantize, Sync, Pulse Width | None | list | dropdown | yes |
| Warp Amount | 0 to 1 | 0 | - | knob | yes |
| Quality | Clean, Raw | Clean | list | switcher |  |
| Coarse | -48 to 127 | 0 | semitones | knob, centred | yes |
| Fine | -100 to 100 | 0 | cents | tick slider, centred |  |
| Unison | 1 to 7 | 1 | - | number |  |
| Detune | 0 to 100 | 0 | cents | tick slider |  |

#### 10. OPERATOR

Sine oscillator for FM sounds.

- **Inlets:** Pitch, FM, PM, Sync, Reset
- **Outlets:** Out, Phase
- **In the prototype:** **missing.**
- **Design notes:** Graphic: one cycle after Warp and Feedback.
- **Icon:** sine in a circle

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Ratio | 0.0625 to 32 | 1 | x | knob | yes |
| Fine | -100 to 100 | 0 | cents | tick slider, centred |  |
| Level | 0 to 1 | 1 | - | knob | yes |
| Feedback | 0 to 1 | 0 | - | knob | yes |
| Warp Model | Off, Bend, Squeeze, Quantize, Sync, Pulse Width | Off | list | dropdown | yes |
| Warp Amount | 0 to 1 | 0 | - | tick slider |  |
| Quality | 1x, 2x, 4x | 1x | list | switcher |  |

#### 11. ADDITIVE

Builds a sound from single harmonics.

- **Inlets:** Pitch, FM
- **Outlets:** Out, Aux
- **In the prototype:** **missing.**
- **Design notes:** Graphic: harmonic bars, 24 for Integer or 8 for Organ.
- **Icon:** bars

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Model | Integer, Organ | Integer | list | switcher | yes |
| Centroid | 0 to 1 | 0.5 | - | knob | yes |
| Slope | 0 to 1 | 0.5 | - | knob | yes |
| Bumps | 0 to 1 | 0 | - | knob | yes |
| Harmonics | 1 to 24 | 24 | - | number |  |
| Coarse | -48 to 48 | 0 | semitones | tick slider, centred |  |
| Fine | -100 to 100 | 0 | cents | tick slider, centred |  |

#### 12. NOISE

Noise from violet through white and pink to brown, plus random dust.

- **Inlets:** Clock
- **Outlets:** Out
- **In the prototype:** replace the Model list with the Color slider; dust is made with Density. The Inlet is Clock, not Gate. There is no Level.
- **Design notes:** Color is a continuous slider with named points: Violet, White, Pink, Brown.
- **Icon:** scattered dots

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Color | 0 to 3 | 1 | - | knob | yes |
| Density | 0 to 10000 | 0 | per second | knob | yes |
| Rate | 8.18 Hz to 12.5 kHz | 8.18 Hz | Hz | knob | yes |
| Seed | 0 to 16777215 | 0 | - | number |  |

### Physical modeling

#### 13. STRIKE

The hit that makes a String or Modal ring.

- **Inlets:** Gate, Velocity
- **Outlets:** Out
- **In the prototype:** replace Mallet, Noise and Attack with Velocity to Hardness, Length and Level. Hardness is in Hz.
- **Design notes:** Graphic: the pulse. Length does nothing for Mallet, so draw it as disabled there.
- **Icon:** mallet

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Model | Mallet, Pluck, Burst | Mallet | list | switcher | yes |
| Hardness | 50 Hz to 18 kHz | 440 Hz | Hz | knob | yes |
| Velocity to Hardness | 0 to 4 | 0 | octaves | tick slider |  |
| Length | 0.1 ms to 100 ms | 10 ms | s / ms | knob | yes |
| Level | 0 to 2 | 1 | - | knob | yes |

#### 14. PARTICLES

Shaker-like random collisions.

- **Inlets:** Shake
- **Outlets:** Out, Random
- **In the prototype:** **missing.**
- **Design notes:** Graphic: dots whose number follows Density.
- **Icon:** maraca or falling grains

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Density | 1 to 40000 | 1000 | per second | knob | yes |
| Decay | 10 ms to 10 s | 200 ms | s / ms | knob | yes |
| Grain | 0 to 1 | 0.5 | - | knob | yes |
| Grain Decay | 1 ms to 50 ms | 5 ms | s / ms | tick slider |  |
| Level | 0 to 2 | 1 | - | knob | yes |

#### 15. STRING

A tuned string, struck, plucked or later bowed. Still being finished, so it is not in the main version yet.

- **Inlets:** In
- **Outlets:** Left, Right
- **In the prototype:** rename Excite to In and split Out into Left and Right. Damping is not a String Parameter: use Brightness.
- **Design notes:** Graphic: a string with a marker at Position. The largest box of the Patch Bay together with Modal and Compressor: use sections `STRING`, `CHARACTER`, `STRINGS`, `BOW`.
- **Icon:** vibrating string

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Pitch | 8.18 Hz to 12.5 kHz | 440 Hz | Hz | knob | yes |
| Decay | 10 ms to 60 s | 2 s | s / ms | knob | yes |
| Brightness | 1 to 100 | 8 | - | knob | yes |
| Position | 0.02 to 0.5 | 0.25 | - | knob | yes |
| Ends | Fixed, Open | Fixed | list | switcher |  |
| Dispersion | 0 to 1 | 0 | - | tick slider |  |
| Buzz | 0 to 1 | 0 | - | tick slider |  |
| Tension Glide | 0 to 1 | 0 | - | tick slider |  |
| Strings (planned) | 1 to 12 | 1 | list | stepper |  |
| Layout (planned) | Detune, Harmonics, Fifths and Octaves | Detune | list | switcher |  |
| Spread (planned) | to be set | to be set | cents | tick slider |  |
| Bridge Coupling (planned) | 0 to 1 | to be set | - | tick slider |  |
| Width (planned) | to be set | to be set | - | tick slider |  |
| Bow Speed (planned) | to be set | to be set | - | tick slider |  |
| Bow Force (planned) | to be set | to be set | - | tick slider |  |

#### 16. MODAL

A ringing body, such as a bar, bell, glass or drum.

- **Inlets:** In
- **Outlets:** Left, Right
- **In the prototype:** rename Excite to In and Bright to Tone, and split Out into Left and Right. Mode Table becomes the two table buttons.
- **Design notes:** Graphic: Modes as vertical lines (height is gain). Needs `TABLE A` and `TABLE B` buttons that show each table's name and open the Mode Table editor. B Ratio and Coupling do nothing without Table B, so draw them disabled then.
- **Icon:** bar with resonator

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Modes | 1 to 64 | 32 | list | stepper |  |
| Pitch | 8.18 Hz to 33.5 kHz | 440 Hz | Hz | knob | yes |
| Decay | 1 ms to 60 s | 1 s | s / ms | knob | yes |
| Damping | 0 to 3 | 0 | - | knob | yes |
| Tone | -1 to 1 | 0 | - | tick slider, centred |  |
| Stretch | -0.5 to 0.5 | 0 | - | tick slider, centred |  |
| Position | 0 to 1 | 0.015 | - | knob | yes |
| Width | 0 to 1 | 0 | - | tick slider |  |
| B Ratio | 0.25 to 4 | 1 | x | tick slider |  |
| Coupling | 0 to 10 | 0 | - | tick slider |  |
| Bow Speed (planned) | to be set | to be set | - | tick slider |  |
| Bow Force (planned) | to be set | to be set | - | tick slider |  |

#### 17. BLOWN

A blown pipe: reed, flute or brass.

- **Inlets:** In
- **Outlets:** Out
- **In the prototype:** **missing.**
- **Design notes:** Graphic: a pipe that changes with Model.
- **Icon:** pipe

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Model | Reed, Jet, Lip | Reed | list | switcher | yes |
| Pitch | 8.18 Hz to 12.5 kHz | 440 Hz | Hz | knob | yes |
| Breath | 0 to 1.2 | 0.8 | - | knob | yes |
| Breath Noise | 0 to 1 | 0.02 | - | tick slider |  |
| Tension | 0 to 1 | 0.5 | - | knob | yes |
| Taper | 0 to 0.5 | 0.35 | - | tick slider |  |
| Brightness | 1 to 100 | 10 | - | tick slider |  |
| Level | 0 to 2 | 1 | - | tick slider |  |

### Filters

#### 18. FILTER

Clean filter. Mono, with separate low, band and high Outlets.

- **Inlets:** In
- **Outlets:** Out, LP, BP, HP
- **In the prototype:** rename Model to Response and add the missing responses, Slope, Gain, and the Outlets Out and HP.
- **Design notes:** Graphic: the response curve; dragging its point sets Cutoff and Resonance. Gain only matters for Bell, Low Shelf and High Shelf, so draw it disabled for the others.
- **Icon:** low-pass curve

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Response | Low-pass, High-pass, Band-pass, Notch, Peak, All-pass, Bell, Low Shelf, High Shelf | Low-pass | list | dropdown | yes |
| Slope | 12 dB, 24 dB | 12 dB | list | switcher | yes |
| Cutoff | 8.18 Hz to 12.5 kHz | 440 Hz | Hz | knob | yes |
| Resonance | 0 to 1 | 0 | - | knob | yes |
| Gain | -12 to 12 | 0 | dB | tick slider, centred |  |

#### 19. ANALOG FILTER

Filter with the character of analog circuits. Mono.

- **Inlets:** In
- **Outlets:** Out
- **In the prototype:** matches. Only the name of the Diode option differs.
- **Design notes:** Graphic: a rounded low-pass curve. This is the Module with Transistor, Diode and Sallen-Key.
- **Icon:** ladder

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Model | Transistor, Diode, Sallen-Key | Transistor | list | switcher | yes |
| Cutoff | 8.18 Hz to 12.5 kHz | 440 Hz | Hz | knob | yes |
| Resonance | 0 to 1 | 0 | - | knob | yes |
| Drive | 0 to 1 | 0 | - | knob | yes |

#### 20. EQ

Four-band stereo tone control.

- **Inlets:** Left, Right (copies Left when nothing is connected)
- **Outlets:** Left, Right
- **In the prototype:** **missing.**
- **Design notes:** Graphic: the whole EQ curve with four draggable handles. Group as `LOW`, `BELL 1`, `BELL 2`, `HIGH`.
- **Icon:** eq curve with dots

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Low Freq | 8.18 Hz to 12.5 kHz | 100 Hz | Hz | tick slider |  |
| Low Gain | -12 to 12 | 0 | dB | knob, centred | yes |
| Bell 1 Freq | 8.18 Hz to 12.5 kHz | 309 Hz | Hz | tick slider |  |
| Bell 1 Gain | -12 to 12 | 0 | dB | knob, centred | yes |
| Bell 1 Q | 0.5 to 10 | 1 | - | tick slider |  |
| Bell 2 Freq | 8.18 Hz to 12.5 kHz | 2.99 kHz | Hz | tick slider |  |
| Bell 2 Gain | -12 to 12 | 0 | dB | knob, centred | yes |
| Bell 2 Q | 0.5 to 10 | 1 | - | tick slider |  |
| High Freq | 8.18 Hz to 12.5 kHz | 7.99 kHz | Hz | tick slider |  |
| High Gain | -12 to 12 | 0 | dB | knob, centred | yes |

### Effects

#### 21. DRIVE

Distortion, folding and crushing. Mono.

- **Inlets:** In
- **Outlets:** Out
- **In the prototype:** replace the four Models with the eight below. Replace Tone with Bias, Crush and Level.
- **Design notes:** Graphic: the shaping curve of the Model. Crush only matters for Bit Crush and Rate Crush, so draw it disabled for the others.
- **Icon:** bent s-curve

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Model | Soft, Hard, Asymmetric, West-coast Fold, Sine Fold, Rectifier, Bit Crush, Rate Crush | Soft | list | dropdown | yes |
| Drive | -30 to 30 | 0 | dB | knob, centred | yes |
| Bias | -1 to 1 | 0 | - | knob, centred | yes |
| Crush | 1 to 24 | 8 | bits or factor | tick slider |  |
| Level | 0 to 2 | 1 | - | knob | yes |

#### 22. CHORUS

Chorus, Ensemble, Flanger and Vibrato.

- **Inlets:** Left, Right (copies Left when nothing is connected)
- **Outlets:** Left, Right
- **In the prototype:** rename Depth to Amount and add Delay and Feedback.
- **Design notes:** No graphic needed.
- **Icon:** two offset waves

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Model | Chorus, Ensemble, Flanger, Vibrato | Chorus | list | dropdown | yes |
| Rate | 0 to 20 | 0.5 | Hz | knob | yes |
| Amount | 0 to 1 | 0.5 | - | knob | yes |
| Delay | 0.1 ms to 8 ms | 3.5 ms | s / ms | tick slider |  |
| Feedback | -1 to 1 | 0 | - | tick slider, centred |  |
| Mix | 0 to 1 | 0.5 | - | knob | yes |

#### 23. PHASER

Twelve-stage phaser.

- **Inlets:** Left, Right (copies Left when nothing is connected)
- **Outlets:** Left, Right
- **In the prototype:** **missing.**
- **Design notes:** No graphic needed.
- **Icon:** notches

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Center | 8.18 Hz to 12.5 kHz | 440 Hz | Hz | knob | yes |
| Feedback | -1 to 1 | 0 | - | knob, centred | yes |
| Blend | -1 to 1 | 0 | - | tick slider, centred |  |
| Rate | 0 to 20 | 0.5 | Hz | knob | yes |
| Sweep | 0 to 48 | 12 | semitones | tick slider |  |
| Stereo Phase | 0 to 1 | 0 | - | tick slider |  |
| Mix | 0 to 1 | 0.5 | - | knob | yes |

#### 24. FREQUENCY SHIFTER

Moves all frequencies up or down by the same number of Hz. Mono in, Up and Down out.

- **Inlets:** In
- **Outlets:** Up, Down
- **In the prototype:** **missing.**
- **Design notes:** Shift goes both ways from 0, so its control is centred.
- **Icon:** arrows up and down

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Shift | -5000 to 5000 | 0 | Hz | knob, centred | yes |
| Feedback | 0 to 0.95 | 0 | - | knob | yes |
| Mix | 0 to 1 | 1 | - | knob | yes |

#### 25. DELAY

Echoes, stereo or ping-pong.

- **Inlets:** Left, Right (copies Left when nothing is connected)
- **Outlets:** Left, Right
- **In the prototype:** add Sync, Division, Low Cut, High Cut and Drive. Time goes up to 2 s, Feedback up to 1.1.
- **Design notes:** Graphic: echo lines getting shorter. With Sync on Tempo show Division, with Free show Time.
- **Icon:** fading repeats

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Model | Stereo, Ping-pong | Stereo | list | switcher |  |
| Time | 1 ms to 2 s | 250 ms | s / ms | knob | yes |
| Sync | Free, Tempo | Free | list | switcher |  |
| Division | 1/32t, 1/32, 1/16t, 1/32., 1/16, 1/8t, 1/16., 1/8, 1/4t, 1/8., 1/4, 1/2t, 1/4., 1/2, 1t, 1/2., 1, 1., 2 bars, 4 bars | 1/8 | list | dropdown | yes |
| Feedback | 0 to 1.1 | 0 | - | knob | yes |
| Low Cut | 1.02 Hz to 33.5 kHz | 1.02 Hz | Hz | tick slider |  |
| High Cut | 1.02 Hz to 33.5 kHz | 33.5 kHz | Hz | tick slider |  |
| Drive | 0 to 1 | 0 | - | tick slider |  |
| Mix | 0 to 1 | 0.5 | - | knob | yes |

#### 26. REVERB

Rooms (Space) and huge spaces (Vast).

- **Inlets:** Left, Right (copies Left when nothing is connected)
- **Outlets:** Left, Right
- **In the prototype:** rename Wet / Dry to Mix and add Diffusion, Buildup, Damping, Modulation, Pre-delay and Width.
- **Design notes:** Graphic: a decay shape that follows Size and Decay.
- **Icon:** room

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Model | Space, Vast | Space | list | switcher | yes |
| Size | 0 to 1 | 0.5 | - | knob | yes |
| Decay | 100 ms to 60 s | 2 s | s / ms | knob | yes |
| Diffusion | 0 to 1 | 1 | - | tick slider |  |
| Buildup | 0 to 1 | 1 | - | tick slider |  |
| Damping | 0 to 1 | 0.2 | - | tick slider |  |
| Modulation | 0 to 1 | 0.5 | - | tick slider |  |
| Pre-delay | 0 s to 2 s | 0 s | s / ms | tick slider |  |
| Width | 0 to 1 | 1 | - | tick slider |  |
| Mix | 0 to 1 | 0.5 | - | knob | yes |

#### 27. COMPRESSOR

Evens out loudness, in one band or three.

- **Inlets:** Left, Right (copies Left when nothing is connected), Sidechain
- **Outlets:** Left, Right, Envelope
- **In the prototype:** **missing.**
- **Design notes:** With Bands on 1, only the Mid values are used: show just that row, without the word Mid. With 3, use a table: rows Low, Mid, High; columns Upper Threshold, Upper Ratio, Lower Threshold, Lower Ratio, Gain. Do not draw 15 separate knobs.
- **Icon:** squeezed wave

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Bands | 1, 3 | 1 | list | switcher | yes |
| Low Upper Threshold | -60 to 12 | -20 | dB | table cell |  |
| Low Upper Ratio | 1 to 20 | 4 | : 1 | table cell |  |
| Low Lower Threshold | -60 to 12 | -40 | dB | table cell |  |
| Low Lower Ratio | 1 to 20 | 1 | : 1 | table cell |  |
| Low Gain | -24 to 24 | 0 | dB | table cell |  |
| Mid Upper Threshold | -60 to 12 | -20 | dB | table cell |  |
| Mid Upper Ratio | 1 to 20 | 4 | : 1 | table cell |  |
| Mid Lower Threshold | -60 to 12 | -40 | dB | table cell |  |
| Mid Lower Ratio | 1 to 20 | 1 | : 1 | table cell |  |
| Mid Gain | -24 to 24 | 0 | dB | table cell |  |
| High Upper Threshold | -60 to 12 | -20 | dB | table cell |  |
| High Upper Ratio | 1 to 20 | 4 | : 1 | table cell |  |
| High Lower Threshold | -60 to 12 | -40 | dB | table cell |  |
| High Lower Ratio | 1 to 20 | 1 | : 1 | table cell |  |
| High Gain | -24 to 24 | 0 | dB | table cell |  |
| Attack | 0.5 ms to 2 s | 10 ms | s / ms | knob | yes |
| Release | 1 ms to 5 s | 100 ms | s / ms | knob | yes |
| Input Gain | -24 to 24 | 0 | dB | tick slider, centred |  |
| Output Gain | -24 to 24 | 0 | dB | knob, centred | yes |
| Mix | 0 to 1 | 1 | - | knob | yes |

### Utilities

#### 28. VCA

Turns a signal up and down, usually from an Envelope.

- **Inlets:** In
- **Outlets:** Out
- **In the prototype:** Gain goes from -1 to 1 and starts at 0. The CV Inlet is the port of Gain.
- **Design notes:** The smallest box. Gain goes both ways from 0.
- **Icon:** triangle amplifier

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Gain | -1 to 1 | 0 | - | knob, centred | yes |

#### 29. MIXER

Mixes four stereo pairs.

- **Inlets:** In 1 L, In 1 R (copies In 1 L when nothing is connected), In 2 L, In 2 R (copies In 2 L when nothing is connected), In 3 L, In 3 R (copies In 3 L when nothing is connected), In 4 L, In 4 R (copies In 4 L when nothing is connected)
- **Outlets:** Left, Right
- **In the prototype:** **missing.** The `MIX` Module there does not exist in the app: replace it with this one.
- **Design notes:** Four channel strips, each with Level (fader) and Pan (knob). Level at its minimum is off.
- **Icon:** faders

| Parameter | Range | Default | Unit | Widget | Main |
|---|---|---|---|---|---|
| Level 1 | -60 to 6 | 0 | dB | fader | yes |
| Level 2 | -60 to 6 | 0 | dB | fader | yes |
| Level 3 | -60 to 6 | 0 | dB | fader | yes |
| Level 4 | -60 to 6 | 0 | dB | fader | yes |
| Pan 1 | -1 to 1 | 0 | - | knob, centred |  |
| Pan 2 | -1 to 1 | 0 | - | knob, centred |  |
| Pan 3 | -1 to 1 | 0 | - | knob, centred |  |
| Pan 4 | -1 to 1 | 0 | - | knob, centred |  |
| Offset | -1 to 1 | 0 | - | tick slider, centred |  |

---

## 9. Assets to export

### Icons
SVG on a 16 x 16 grid, 1.5 px line, no fill, one color. The app colors them.

- [ ] **29 Module icons**, listed in section 8
- [ ] **8 Filter responses**, for the Response list. Low-pass uses the Filter icon: high-pass, band-pass, notch, peak, all-pass, bell, low shelf, high shelf
- [ ] **5 LFO shapes**. Sine uses the LFO icon: triangle, saw, square, sample and hold, smooth random
- [ ] **Interface**: add, close, delete, duplicate, search, edit, import, export, save, undo, redo, reset, lock, expose, warning, error, info, check, arrows (up, down, left, right), fit to window, keyboard, audio, MIDI. The folder, filter and density icons already exist inside the prototype's code; export them too

### Other artwork
- [ ] Logo: the `PM ORCHESTRA` badge as SVG, light and dark
- [ ] App icon as SVG and as a 1024 x 1024 PNG, still readable at 16 px
- [ ] A default Glyph for Patches that have none
- [ ] Glyphs for the factory Patches. Three exist: marimba, tree and glass bowl. v1 needs at least 12 Patches; the list is not final

### Fonts
Done. The app needs four files: IBM Plex Sans Regular and SemiBold, and IBM Plex Mono Regular and SemiBold.

---

## 10. Keep it easy to rebuild in Dear ImGui

The prototype already avoids blur, gradients and running animations. Also:

- **Browser parts:** the dropdowns, the color window and the folder prompt come from the browser. Draw your own.
- **Letter spacing:** Dear ImGui has no simple setting for it. Check that the look still works without it.
- **Font sizes:** as few as possible, in whole pixels. `8.5px` will look different.
- **No new libraries:** keep plain HTML, CSS and JavaScript, so the code stays easy to read.

---

## 11. What to hand back

- The finished prototype folder
- `tokens.json`, if anything changed
- The icons and Glyphs as SVG, the logo and the app icon
- A short list of anything you changed from this checklist, and why

---

## Appendix A: the missing Modules as code

Save this as `app/missing-modules.js` in the prototype and add `<script src="./app/missing-modules.js"></script>` to `index.html`, right after `samplePatches.js`. The Modules then appear in the Add Module menu. They use the prototype's own format, and their values match section 8.

```js
Object.assign(window.PMO.data.MODULE_DEFS, {
"AudioIn": {"type":"AudioIn","title":"AUDIO IN","group":"Voices & I/O","inlets":[],"outlets":[{"id":"left","label":"LEFT","kind":"audio"},{"id":"right","label":"RIGHT","kind":"audio"}],"params":[]},
"MidiOut": {"type":"MidiOut","title":"MIDI OUT","group":"Voices & I/O","inlets":[{"id":"pitch","label":"PITCH","kind":"audio"},{"id":"gate","label":"GATE","kind":"audio"},{"id":"velocity","label":"VELOCITY","kind":"audio"},{"id":"pressure","label":"PRESSURE","kind":"audio"},{"id":"slide","label":"SLIDE","kind":"audio"},{"id":"release_velocity","label":"RELEASE VELOCITY","kind":"audio"}],"outlets":[],"params":[{"id":"channel","label":"CHANNEL","type":"choice","choices":["1","2","3","4","5","6","7","8","9","10","11","12","13","14","15","16"],"defaultVal":"1","compactShow":true},{"id":"mode","label":"MODE","type":"choice","choices":["MIDI","MPE"],"defaultVal":"MIDI","compactShow":true}]},
"Wavetable": {"type":"Wavetable","title":"WAVETABLE","group":"Oscillators","inlets":[{"id":"pitch","label":"PITCH","kind":"audio"},{"id":"fm","label":"FM","kind":"audio"},{"id":"pm","label":"PM","kind":"audio"},{"id":"phase","label":"PHASE","kind":"audio"},{"id":"reset","label":"RESET","kind":"audio"},{"id":"frame","label":"FRAME","kind":"mod"},{"id":"warp_amount","label":"WARP AMOUNT","kind":"mod"},{"id":"coarse","label":"COARSE","kind":"mod"}],"outlets":[{"id":"out","label":"OUT","kind":"audio"},{"id":"phase","label":"PHASE","kind":"audio"}],"params":[{"id":"frame","label":"FRAME","type":"float","min":0.0,"max":511.0,"defaultVal":0.0,"unit":"","compactShow":true},{"id":"warp_model","label":"WARP MODEL","type":"choice","choices":["NONE","BEND","SQUEEZE","QUANTIZE","SYNC","PULSE WIDTH"],"defaultVal":"NONE","compactShow":true},{"id":"warp_amount","label":"WARP AMOUNT","type":"float","min":0.0,"max":1.0,"defaultVal":0.0,"unit":"","compactShow":true},{"id":"coarse","label":"COARSE","type":"float","min":-48.0,"max":127.0,"defaultVal":0.0,"unit":"ST","compactShow":true},{"id":"quality","label":"QUALITY","type":"choice","choices":["CLEAN","RAW"],"defaultVal":"CLEAN"},{"id":"fine","label":"FINE","type":"float","min":-100.0,"max":100.0,"defaultVal":0.0,"unit":"CT"},{"id":"unison","label":"UNISON","type":"int","min":1.0,"max":7.0,"defaultVal":1.0,"unit":""},{"id":"detune","label":"DETUNE","type":"float","min":0.0,"max":100.0,"defaultVal":0.0,"unit":"CT"}]},
"Operator": {"type":"Operator","title":"OPERATOR","group":"Oscillators","inlets":[{"id":"pitch","label":"PITCH","kind":"audio"},{"id":"fm","label":"FM","kind":"audio"},{"id":"pm","label":"PM","kind":"audio"},{"id":"sync","label":"SYNC","kind":"audio"},{"id":"reset","label":"RESET","kind":"audio"},{"id":"ratio","label":"RATIO","kind":"mod"},{"id":"level","label":"LEVEL","kind":"mod"},{"id":"feedback","label":"FEEDBACK","kind":"mod"}],"outlets":[{"id":"out","label":"OUT","kind":"audio"},{"id":"phase","label":"PHASE","kind":"audio"}],"params":[{"id":"ratio","label":"RATIO","type":"float","min":0.0625,"max":32.0,"defaultVal":1.0,"unit":"X","compactShow":true},{"id":"level","label":"LEVEL","type":"float","min":0.0,"max":1.0,"defaultVal":1.0,"unit":"","compactShow":true},{"id":"feedback","label":"FEEDBACK","type":"float","min":0.0,"max":1.0,"defaultVal":0.0,"unit":"","compactShow":true},{"id":"warp_model","label":"WARP MODEL","type":"choice","choices":["OFF","BEND","SQUEEZE","QUANTIZE","SYNC","PULSE WIDTH"],"defaultVal":"OFF","compactShow":true},{"id":"fine","label":"FINE","type":"float","min":-100.0,"max":100.0,"defaultVal":0.0,"unit":"CT"},{"id":"warp_amount","label":"WARP AMOUNT","type":"float","min":0.0,"max":1.0,"defaultVal":0.0,"unit":""},{"id":"quality","label":"QUALITY","type":"choice","choices":["1X","2X","4X"],"defaultVal":"1X"}]},
"Additive": {"type":"Additive","title":"ADDITIVE","group":"Oscillators","inlets":[{"id":"pitch","label":"PITCH","kind":"audio"},{"id":"fm","label":"FM","kind":"audio"},{"id":"centroid","label":"CENTROID","kind":"mod"},{"id":"slope","label":"SLOPE","kind":"mod"},{"id":"bumps","label":"BUMPS","kind":"mod"}],"outlets":[{"id":"out","label":"OUT","kind":"audio"},{"id":"aux","label":"AUX","kind":"audio"}],"params":[{"id":"model","label":"MODEL","type":"choice","choices":["INTEGER","ORGAN"],"defaultVal":"INTEGER","compactShow":true},{"id":"centroid","label":"CENTROID","type":"float","min":0.0,"max":1.0,"defaultVal":0.5,"unit":"","compactShow":true},{"id":"slope","label":"SLOPE","type":"float","min":0.0,"max":1.0,"defaultVal":0.5,"unit":"","compactShow":true},{"id":"bumps","label":"BUMPS","type":"float","min":0.0,"max":1.0,"defaultVal":0.0,"unit":"","compactShow":true},{"id":"harmonics","label":"HARMONICS","type":"int","min":1.0,"max":24.0,"defaultVal":24.0,"unit":""},{"id":"coarse","label":"COARSE","type":"float","min":-48.0,"max":48.0,"defaultVal":0.0,"unit":"ST"},{"id":"fine","label":"FINE","type":"float","min":-100.0,"max":100.0,"defaultVal":0.0,"unit":"CT"}]},
"Particles": {"type":"Particles","title":"PARTICLES","group":"Physical Modeling","inlets":[{"id":"shake","label":"SHAKE","kind":"audio"},{"id":"density","label":"DENSITY","kind":"mod"},{"id":"decay","label":"DECAY","kind":"mod"},{"id":"grain","label":"GRAIN","kind":"mod"},{"id":"level","label":"LEVEL","kind":"mod"}],"outlets":[{"id":"out","label":"OUT","kind":"audio"},{"id":"random","label":"RANDOM","kind":"audio"}],"params":[{"id":"density","label":"DENSITY","type":"float","min":1.0,"max":40000.0,"defaultVal":1000.0,"unit":"/S","compactShow":true},{"id":"decay","label":"DECAY","type":"float","min":0.01,"max":10.0,"defaultVal":0.2,"unit":"S","compactShow":true},{"id":"grain","label":"GRAIN","type":"float","min":0.0,"max":1.0,"defaultVal":0.5,"unit":"","compactShow":true},{"id":"level","label":"LEVEL","type":"float","min":0.0,"max":2.0,"defaultVal":1.0,"unit":"","compactShow":true},{"id":"grain_decay","label":"GRAIN DECAY","type":"float","min":0.001,"max":0.05,"defaultVal":0.005,"unit":"S"}]},
"Blown": {"type":"Blown","title":"BLOWN","group":"Physical Modeling","inlets":[{"id":"in","label":"IN","kind":"audio"},{"id":"pitch","label":"PITCH","kind":"mod"},{"id":"breath","label":"BREATH","kind":"mod"},{"id":"tension","label":"TENSION","kind":"mod"}],"outlets":[{"id":"out","label":"OUT","kind":"audio"}],"params":[{"id":"model","label":"MODEL","type":"choice","choices":["REED","JET","LIP"],"defaultVal":"REED","compactShow":true},{"id":"pitch","label":"PITCH","type":"float","min":8.18,"max":12543.85,"defaultVal":440.0,"unit":"HZ","compactShow":true},{"id":"breath","label":"BREATH","type":"float","min":0.0,"max":1.2,"defaultVal":0.8,"unit":"","compactShow":true},{"id":"tension","label":"TENSION","type":"float","min":0.0,"max":1.0,"defaultVal":0.5,"unit":"","compactShow":true},{"id":"breath_noise","label":"BREATH NOISE","type":"float","min":0.0,"max":1.0,"defaultVal":0.02,"unit":""},{"id":"taper","label":"TAPER","type":"float","min":0.0,"max":0.5,"defaultVal":0.35,"unit":""},{"id":"brightness","label":"BRIGHTNESS","type":"float","min":1.0,"max":100.0,"defaultVal":10.0,"unit":""},{"id":"level","label":"LEVEL","type":"float","min":0.0,"max":2.0,"defaultVal":1.0,"unit":""}]},
"EQ": {"type":"EQ","title":"EQ","group":"Filters","inlets":[{"id":"left","label":"LEFT","kind":"audio"},{"id":"right","label":"RIGHT","kind":"audio"},{"id":"low_gain","label":"LOW GAIN","kind":"mod"},{"id":"bell1_gain","label":"BELL 1 GAIN","kind":"mod"},{"id":"bell2_gain","label":"BELL 2 GAIN","kind":"mod"},{"id":"high_gain","label":"HIGH GAIN","kind":"mod"}],"outlets":[{"id":"left","label":"LEFT","kind":"audio"},{"id":"right","label":"RIGHT","kind":"audio"}],"params":[{"id":"low_gain","label":"LOW GAIN","type":"float","min":-12.0,"max":12.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"bell1_gain","label":"BELL 1 GAIN","type":"float","min":-12.0,"max":12.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"bell2_gain","label":"BELL 2 GAIN","type":"float","min":-12.0,"max":12.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"high_gain","label":"HIGH GAIN","type":"float","min":-12.0,"max":12.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"low_freq","label":"LOW FREQ","type":"float","min":8.18,"max":12543.85,"defaultVal":100.0,"unit":"HZ"},{"id":"bell1_freq","label":"BELL 1 FREQ","type":"float","min":8.18,"max":12543.85,"defaultVal":309.34,"unit":"HZ"},{"id":"bell1_q","label":"BELL 1 Q","type":"float","min":0.5,"max":10.0,"defaultVal":1.0,"unit":""},{"id":"bell2_freq","label":"BELL 2 FREQ","type":"float","min":8.18,"max":12543.85,"defaultVal":2994.35,"unit":"HZ"},{"id":"bell2_q","label":"BELL 2 Q","type":"float","min":0.5,"max":10.0,"defaultVal":1.0,"unit":""},{"id":"high_freq","label":"HIGH FREQ","type":"float","min":8.18,"max":12543.85,"defaultVal":7993.95,"unit":"HZ"}]},
"Phaser": {"type":"Phaser","title":"PHASER","group":"Effects","inlets":[{"id":"left","label":"LEFT","kind":"audio"},{"id":"right","label":"RIGHT","kind":"audio"},{"id":"center","label":"CENTER","kind":"mod"},{"id":"feedback","label":"FEEDBACK","kind":"mod"},{"id":"rate","label":"RATE","kind":"mod"},{"id":"mix","label":"MIX","kind":"mod"}],"outlets":[{"id":"left","label":"LEFT","kind":"audio"},{"id":"right","label":"RIGHT","kind":"audio"}],"params":[{"id":"center","label":"CENTER","type":"float","min":8.18,"max":12543.85,"defaultVal":440.0,"unit":"HZ","compactShow":true},{"id":"feedback","label":"FEEDBACK","type":"float","min":-1.0,"max":1.0,"defaultVal":0.0,"unit":"","compactShow":true},{"id":"rate","label":"RATE","type":"float","min":0.0,"max":20.0,"defaultVal":0.5,"unit":"HZ","compactShow":true},{"id":"mix","label":"MIX","type":"float","min":0.0,"max":1.0,"defaultVal":0.5,"unit":"","compactShow":true},{"id":"blend","label":"BLEND","type":"float","min":-1.0,"max":1.0,"defaultVal":0.0,"unit":""},{"id":"sweep","label":"SWEEP","type":"float","min":0.0,"max":48.0,"defaultVal":12.0,"unit":"ST"},{"id":"stereo_phase","label":"STEREO PHASE","type":"float","min":0.0,"max":1.0,"defaultVal":0.0,"unit":""}]},
"FreqShifter": {"type":"FreqShifter","title":"FREQUENCY SHIFTER","group":"Effects","inlets":[{"id":"in","label":"IN","kind":"audio"},{"id":"shift","label":"SHIFT","kind":"mod"},{"id":"feedback","label":"FEEDBACK","kind":"mod"},{"id":"mix","label":"MIX","kind":"mod"}],"outlets":[{"id":"up","label":"UP","kind":"audio"},{"id":"down","label":"DOWN","kind":"audio"}],"params":[{"id":"shift","label":"SHIFT","type":"float","min":-5000.0,"max":5000.0,"defaultVal":0.0,"unit":"HZ","compactShow":true},{"id":"feedback","label":"FEEDBACK","type":"float","min":0.0,"max":0.95,"defaultVal":0.0,"unit":"","compactShow":true},{"id":"mix","label":"MIX","type":"float","min":0.0,"max":1.0,"defaultVal":1.0,"unit":"","compactShow":true}]},
"Compressor": {"type":"Compressor","title":"COMPRESSOR","group":"Effects","inlets":[{"id":"left","label":"LEFT","kind":"audio"},{"id":"right","label":"RIGHT","kind":"audio"},{"id":"sidechain","label":"SIDECHAIN","kind":"audio"},{"id":"attack","label":"ATTACK","kind":"mod"},{"id":"release","label":"RELEASE","kind":"mod"},{"id":"output_gain","label":"OUTPUT GAIN","kind":"mod"},{"id":"mix","label":"MIX","kind":"mod"}],"outlets":[{"id":"left","label":"LEFT","kind":"audio"},{"id":"right","label":"RIGHT","kind":"audio"},{"id":"envelope","label":"ENVELOPE","kind":"audio"}],"params":[{"id":"bands","label":"BANDS","type":"choice","choices":["1","3"],"defaultVal":"1","compactShow":true},{"id":"attack","label":"ATTACK","type":"float","min":0.0005,"max":2.0,"defaultVal":0.01,"unit":"S","compactShow":true},{"id":"release","label":"RELEASE","type":"float","min":0.001,"max":5.0,"defaultVal":0.1,"unit":"S","compactShow":true},{"id":"output_gain","label":"OUTPUT GAIN","type":"float","min":-24.0,"max":24.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"mix","label":"MIX","type":"float","min":0.0,"max":1.0,"defaultVal":1.0,"unit":"","compactShow":true},{"id":"low_upper_threshold","label":"LOW UPPER THRESHOLD","type":"float","min":-60.0,"max":12.0,"defaultVal":-20.0,"unit":"DB"},{"id":"low_upper_ratio","label":"LOW UPPER RATIO","type":"float","min":1.0,"max":20.0,"defaultVal":4.0,"unit":":1"},{"id":"low_lower_threshold","label":"LOW LOWER THRESHOLD","type":"float","min":-60.0,"max":12.0,"defaultVal":-40.0,"unit":"DB"},{"id":"low_lower_ratio","label":"LOW LOWER RATIO","type":"float","min":1.0,"max":20.0,"defaultVal":1.0,"unit":":1"},{"id":"low_gain","label":"LOW GAIN","type":"float","min":-24.0,"max":24.0,"defaultVal":0.0,"unit":"DB"},{"id":"mid_upper_threshold","label":"MID UPPER THRESHOLD","type":"float","min":-60.0,"max":12.0,"defaultVal":-20.0,"unit":"DB"},{"id":"mid_upper_ratio","label":"MID UPPER RATIO","type":"float","min":1.0,"max":20.0,"defaultVal":4.0,"unit":":1"},{"id":"mid_lower_threshold","label":"MID LOWER THRESHOLD","type":"float","min":-60.0,"max":12.0,"defaultVal":-40.0,"unit":"DB"},{"id":"mid_lower_ratio","label":"MID LOWER RATIO","type":"float","min":1.0,"max":20.0,"defaultVal":1.0,"unit":":1"},{"id":"mid_gain","label":"MID GAIN","type":"float","min":-24.0,"max":24.0,"defaultVal":0.0,"unit":"DB"},{"id":"high_upper_threshold","label":"HIGH UPPER THRESHOLD","type":"float","min":-60.0,"max":12.0,"defaultVal":-20.0,"unit":"DB"},{"id":"high_upper_ratio","label":"HIGH UPPER RATIO","type":"float","min":1.0,"max":20.0,"defaultVal":4.0,"unit":":1"},{"id":"high_lower_threshold","label":"HIGH LOWER THRESHOLD","type":"float","min":-60.0,"max":12.0,"defaultVal":-40.0,"unit":"DB"},{"id":"high_lower_ratio","label":"HIGH LOWER RATIO","type":"float","min":1.0,"max":20.0,"defaultVal":1.0,"unit":":1"},{"id":"high_gain","label":"HIGH GAIN","type":"float","min":-24.0,"max":24.0,"defaultVal":0.0,"unit":"DB"},{"id":"input_gain","label":"INPUT GAIN","type":"float","min":-24.0,"max":24.0,"defaultVal":0.0,"unit":"DB"}]},
"Mixer": {"type":"Mixer","title":"MIXER","group":"Utilities","inlets":[{"id":"in1_l","label":"IN 1 L","kind":"audio"},{"id":"in1_r","label":"IN 1 R","kind":"audio"},{"id":"in2_l","label":"IN 2 L","kind":"audio"},{"id":"in2_r","label":"IN 2 R","kind":"audio"},{"id":"in3_l","label":"IN 3 L","kind":"audio"},{"id":"in3_r","label":"IN 3 R","kind":"audio"},{"id":"in4_l","label":"IN 4 L","kind":"audio"},{"id":"in4_r","label":"IN 4 R","kind":"audio"},{"id":"level1","label":"LEVEL 1","kind":"mod"},{"id":"level2","label":"LEVEL 2","kind":"mod"},{"id":"level3","label":"LEVEL 3","kind":"mod"},{"id":"level4","label":"LEVEL 4","kind":"mod"}],"outlets":[{"id":"left","label":"LEFT","kind":"audio"},{"id":"right","label":"RIGHT","kind":"audio"}],"params":[{"id":"level1","label":"LEVEL 1","type":"float","min":-60.0,"max":6.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"level2","label":"LEVEL 2","type":"float","min":-60.0,"max":6.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"level3","label":"LEVEL 3","type":"float","min":-60.0,"max":6.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"level4","label":"LEVEL 4","type":"float","min":-60.0,"max":6.0,"defaultVal":0.0,"unit":"DB","compactShow":true},{"id":"pan1","label":"PAN 1","type":"float","min":-1.0,"max":1.0,"defaultVal":0.0,"unit":""},{"id":"pan2","label":"PAN 2","type":"float","min":-1.0,"max":1.0,"defaultVal":0.0,"unit":""},{"id":"pan3","label":"PAN 3","type":"float","min":-1.0,"max":1.0,"defaultVal":0.0,"unit":""},{"id":"pan4","label":"PAN 4","type":"float","min":-1.0,"max":1.0,"defaultVal":0.0,"unit":""},{"id":"offset","label":"OFFSET","type":"float","min":-1.0,"max":1.0,"defaultVal":0.0,"unit":""}]}
});
```
