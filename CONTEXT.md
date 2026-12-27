# PM Orchestra

A modular synthesis environment. Physical-modeling, classic synthesis, filter and effect Modules are patched together freely in the Patch Bay, then played through a simplified Control Bay.

## Language

### Patching

**Engine**:
The single runtime that loads a Patch and runs its Modules for every Voice.
_Avoid_: runtime, host (the host is the DAW), engine for a single unit

**Module**:
A self-contained, patchable processing unit (a Karplus-Strong string, a modal Resonator, an oscillator, a filter, a reverb) with Inlets, Outlets and Parameters.
_Avoid_: node, object, block, device, engine

**Building Block**:
A Module that does one small function, made to be combined with others (Math, Slew, Edge). Functions share one only when they are alternatives for the same place in a Patch.
_Avoid_: utility, primitive, helper

**Patch**:
A complete graph of Modules and Cables, plus its Exposed Controls and Patch Settings. Presets and saved plugin state are both Patches.
_Avoid_: rack, scene, chain

**Patch Settings**:
The per-Patch performance choices: Polyphony, mono/legato/glide and note priority, internal sample rate, and block size.
_Avoid_: global settings, preferences

**Inlet** / **Outlet**:
The input and output ports of a Module. Any Outlet may connect to any Inlet; every Cable carries the same kind of signal.
_Avoid_: jack, socket, pin, port

**Cable**:
A connection from one Outlet to one Inlet.
_Avoid_: wire, link, edge

**Cable Amount**:
The gain a Cable applies to its signal on the way to an Inlet or Parameter (default 1).
_Avoid_: depth, attenuation

**Feedback Cable**:
A Cable that closes a loop. It delivers the previous block, so the loop costs one block of delay.
_Avoid_: loop cable

**Audio In** / **Audio Out**:
The Modules where host audio enters and leaves a Patch. Audio Out holds the Safety Limiter.
_Avoid_: output, master

**Parameter**:
A named, adjustable setting of a Module (frequency, damping, cutoff).
_Avoid_: knob, attribute

**Gate**:
A signal that is high above 0.5 for as long as something is held, such as a key.
_Avoid_: trigger (that is a Pulse), note-on

**Pulse**:
A Gate of 1 ms that marks one moment, such as a beat of Clock.
_Avoid_: trigger, tick, bang

**Rise** / **Fall**:
The sample at which a Gate goes high or low. Modules act on it to the sample.
_Avoid_: edge (alone), onset

**Bypass**:
A Module switched off by the user. It stays in the Patch, greyed out, and passes its signal on by the routes in `docs/module-interface.md`.
_Avoid_: mute, disable

**View Density**:
How much of a Module its box shows in the Patch Bay: Expanded, Compact or Minimal.
_Avoid_: size, collapse

**Model**:
A Choice Parameter that selects a Module's algorithm (for example the Analog Filter's Transistor, Diode or Sallen-Key).
_Avoid_: mode, type (a Mode is a resonant partial)

**Structural Choice**:
A Choice Parameter whose value decides how much state a Module allocates in prepare. Changing it prepares a fresh instance and swaps it in with a short equal-power crossfade; the audio thread never allocates.
_Avoid_: setup parameter, config choice

### Views and control

**Patch Bay**:
The editing view, in the style of plugdata/Pure Data, where Modules are placed and cabled.
_Avoid_: canvas, editor, graph view

**Inspector Handle**:
The small square with an arrow on the Inspector's edge that opens and closes the Inspector.
_Avoid_: toggle, arrow, tab

**Control Bay**:
The performance view, showing only the Exposed Controls as simple sliders.
_Avoid_: macro page, performance page

**Preset Bay**:
The library view, where a Patch is found, opened, described and saved.
_Avoid_: browser, library page, preset manager

**Preset**:
A Patch as it is listed in the Preset Bay, either a Factory Preset or a file in the Patch folder. Its category is its first tag.
_Avoid_: program, sound

**Factory Preset**:
A Patch that is built into the plugin and can never be changed or deleted; saving it asks for a file.
_Avoid_: stock preset, demo

**Laptop Keys**:
The computer's own keyboard played as notes, in the standalone only.
_Avoid_: musical typing, virtual keyboard

**Exposed Control**:
A Parameter the user has promoted from the Patch Bay to the Control Bay, like a Group Input in Blender's Geometry Nodes.
_Avoid_: macro, published parameter

**Control Slot**:
One of the fixed set of host-visible automation targets that an Exposed Control is assigned to.
_Avoid_: host parameter, macro

**Freeze**:
Locking a Patch so that Parameters which are not exposed become constants, trading editability for speed.
_Avoid_: bake, compile, lock

### Voices

**Voice**:
One independent sounding note of a Patch's per-Voice part.
_Avoid_: note instance

**Polyphony**:
The user-set maximum number of simultaneous Voices (1 = monosynth, up to 127 or more).
_Avoid_: voice count

**Note In**:
The Module that turns incoming notes, MPE, MIDI CC 1, 11 and 121, pitch bend and note expressions into per-Voice signals (pitch, gate, velocity, pressure, slide, release velocity, pitch bend, mod wheel, expression).

**Voice Mix**:
The Module marking the boundary between per-Voice processing (upstream) and once-per-Patch processing (downstream).

**Lane**:
The slot in which one Voice is computed inside a Module. Lanes are processed four at a time, as a **Lane Group**.
_Avoid_: channel, slot

**Max Tail**:
The longest a Voice may keep sounding after its note ends.

**Voice Guard**:
The built-in check at every Voice boundary that silences and resets a Voice producing NaN or infinity.

**Safety Limiter**:
The built-in peak limiter in Audio Out, on by default.
_Avoid_: brickwall, master limiter

### Physical modeling

**Exciter**:
A Module that injects energy into a Resonator: an impulse, noise burst, mallet, pluck or particles, or any audio signal. A bow or breath must react to the Resonator in the same sample, so it is built into the Resonator it drives, not a separate Exciter.
_Avoid_: source, trigger

**Resonator**:
A Module that rings when excited: a string or tube loop, or a modal bank.
_Avoid_: filter

**Body**:
A Resonator used as the final radiating stage of an instrument (guitar body, soundboard).

**Mode**:
One resonant partial of a modal Resonator: its frequency ratio, gain and decay.
_Avoid_: partial, harmonic

**Mode Table**:
A user-editable description of the Modes of a material or object (marimba bar, membrane, bell), either listed or generated from a named formula.
_Avoid_: model file, preset (a Mode Table is not a Patch)

**Fixed Mode**:
A Mode given in Hz that ignores the played pitch (a marimba's fixed resonance, a vowel formant).

**Contact**:
The point where a bow or a coupled Resonator acts on a Resonator, solved within one sample.

### Oscillators

**Wavetable**:
A set of single-cycle waveforms (Frames) read by the Wavetable Module, morphing from one Frame to the next.
_Avoid_: table (alone), patch

**Frame**:
One single-cycle waveform within a Wavetable.
_Avoid_: wave, cycle

**Operator**:
The sine Module with phase modulation, used for FM and phase distortion.

**Unison**:
Several detuned copies of one oscillator summed inside a single Module. Not the same as a Voice.
_Avoid_: voices, supersaw
