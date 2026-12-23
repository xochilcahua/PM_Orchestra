# Modules

## Additive

Type: `additive`

Group: Oscillators

24 harmonics plus 8 drawbars; Centroid, Slope, Bumps.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `pitch` | Pitch | |
| `fm` | FM | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `aux` | Aux |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `centroid` | Centroid | 0 .. 1 | Plain | 0.5 | Linear |
| `slope` | Slope | 0 .. 1 | Plain | 0.5 | Linear |
| `bumps` | Bumps | 0 .. 1 | Plain | 0 | Linear |
| `harmonics` | Harmonics | 1 .. 24 | Plain | 24 | Linear |
| `coarse` | Coarse | -48 .. 48 | Semitones | 0 | Linear |
| `fine` | Fine | -100 .. 100 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Integer; 1 = Organ |

## Analog Filter

Type: `analog_filter`

Group: Filters

Transistor ladder, Diode ladder or Sallen-Key models.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `cutoff` | Cutoff | 0 .. 127 | Semitones | 69 | Fine |
| `resonance` | Resonance | 0 .. 1 | Plain | 0 | Linear |
| `drive` | Drive | 0 .. 1 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Transistor; 1 = Diode; 2 = Sallen-Key |

## Analog Osc

Type: `analog_osc`

Group: Oscillators

Saw, triangle and pulse; sync; FM and PM; Unison 1-7.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `pitch` | Pitch | |
| `fm` | FM | |
| `pm` | PM | |
| `sync` | Sync | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `phase` | Phase |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `coarse` | Coarse | -48 .. 127 | Semitones | 0 | Linear |
| `fine` | Fine | -100 .. 100 | Plain | 0 | Linear |
| `shape` | Shape | 0 .. 1 | Plain | 0 | Linear |
| `pulse_width` | Pulse Width | 0 .. 1 | Plain | 0.5 | Linear |
| `fm_amount` | FM Amount | 0 .. 4 | Plain | 1 | Linear |
| `unison` | Unison | 0 .. 6 | Choice | 0 | Linear |
| `detune` | Detune | 0 .. 100 | Plain | 10 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `unison` (Unison) | 0 = 1; 1 = 2; 2 = 3; 3 = 4; 4 = 5; 5 = 6; 6 = 7 |

## Audio In

Type: `audio_in`

Group: Voices and I/O

Host audio in (stereo).

### Inlets

None.

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

None.

## Audio Out

Type: `audio_out`

Group: Voices and I/O

Host audio out (stereo); holds the Safety Limiter.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left` | Left | |
| `right` | Right | `left` |

### Outlets

None.

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `gain` | Master | -60 .. 6 | Decibels | 0 | Linear |

## Blown

Type: `blown`

Group: Physical modeling

Reed, flute (Jet) or brass (Lip) with a bore.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `pitch` | Pitch | 0 .. 127 | Semitones | 69 | Fine |
| `breath` | Breath | 0 .. 1.2 | Plain | 0.8 | Linear |
| `breath_noise` | Breath Noise | 0 .. 1 | Plain | 0.02 | Linear |
| `tension` | Tension | 0 .. 1 | Plain | 0.5 | Linear |
| `taper` | Taper | 0 .. 0.5 | Plain | 0.35 | Linear |
| `brightness` | Brightness | 1 .. 100 | Plain | 10 | Linear |
| `level` | Level | 0 .. 2 | Plain | 1 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Reed; 1 = Jet; 2 = Lip |

## Chorus

Type: `chorus`

Group: Effects

Chorus, Ensemble, Flanger, Vibrato.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left` | Left | |
| `right` | Right | `left` |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 3 | Choice | 0 | Linear |
| `rate` | Rate | 0 .. 20 | Plain | 0.5 | Fine |
| `amount` | Amount | 0 .. 1 | Plain | 0.5 | Linear |
| `delay` | Delay | 0.0001 .. 0.008 | Seconds | 0.0035 | Fine |
| `feedback` | Feedback | -1 .. 1 | Plain | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Chorus; 1 = Ensemble; 2 = Flanger; 3 = Vibrato |

## Compressor

Type: `compressor`

Group: Effects

Down and up, 1 or 3 bands, sidechain.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left` | Left | |
| `right` | Right | `left` |
| `sidechain` | Sidechain | |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |
| `envelope` | Envelope |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `bands` | Bands | 0 .. 1 | Choice | 0 | Linear |
| `low_upper_threshold` | Low Upper Threshold | -60 .. 12 | Decibels | -20 | Linear |
| `low_upper_ratio` | Low Upper Ratio | 1 .. 20 | Plain | 4 | Fine |
| `low_lower_threshold` | Low Lower Threshold | -60 .. 12 | Decibels | -40 | Linear |
| `low_lower_ratio` | Low Lower Ratio | 1 .. 20 | Plain | 1 | Fine |
| `low_gain` | Low Gain | -24 .. 24 | Decibels | 0 | Linear |
| `mid_upper_threshold` | Mid Upper Threshold | -60 .. 12 | Decibels | -20 | Linear |
| `mid_upper_ratio` | Mid Upper Ratio | 1 .. 20 | Plain | 4 | Fine |
| `mid_lower_threshold` | Mid Lower Threshold | -60 .. 12 | Decibels | -40 | Linear |
| `mid_lower_ratio` | Mid Lower Ratio | 1 .. 20 | Plain | 1 | Fine |
| `mid_gain` | Mid Gain | -24 .. 24 | Decibels | 0 | Linear |
| `high_upper_threshold` | High Upper Threshold | -60 .. 12 | Decibels | -20 | Linear |
| `high_upper_ratio` | High Upper Ratio | 1 .. 20 | Plain | 4 | Fine |
| `high_lower_threshold` | High Lower Threshold | -60 .. 12 | Decibels | -40 | Linear |
| `high_lower_ratio` | High Lower Ratio | 1 .. 20 | Plain | 1 | Fine |
| `high_gain` | High Gain | -24 .. 24 | Decibels | 0 | Linear |
| `attack` | Attack | 0.0005 .. 2 | Seconds | 0.01 | Fine |
| `release` | Release | 0.001 .. 5 | Seconds | 0.1 | Fine |
| `input_gain` | Input Gain | -24 .. 24 | Decibels | 0 | Linear |
| `output_gain` | Output Gain | -24 .. 24 | Decibels | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 1 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `bands` (Bands) | 0 = 1; 1 = 3 |

## Delay

Type: `delay`

Group: Effects

Stereo or ping-pong, tempo sync.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left` | Left | |
| `right` | Right | `left` |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `time` | Time | 0.001 .. 2 | Seconds | 0.25 | Fine |
| `sync` | Sync | 0 .. 1 | Choice | 0 | Linear |
| `division` | Division | 0 .. 19 | Choice | 7 | Linear |
| `feedback` | Feedback | 0 .. 1.1 | Plain | 0 | Linear |
| `low_cut` | Low Cut | -36 .. 144 | Semitones | -36 | Linear |
| `high_cut` | High Cut | -36 .. 144 | Semitones | 144 | Linear |
| `drive` | Drive | 0 .. 1 | Plain | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Stereo; 1 = Ping-pong |
| `sync` (Sync) | 0 = Free; 1 = Tempo |
| `division` (Division) | 0 = 1/32t; 1 = 1/32; 2 = 1/16t; 3 = 1/32.; 4 = 1/16; 5 = 1/8t; 6 = 1/16.; 7 = 1/8; 8 = 1/4t; 9 = 1/8.; 10 = 1/4; 11 = 1/2t; 12 = 1/4.; 13 = 1/2; 14 = 1t; 15 = 1/2.; 16 = 1; 17 = 1.; 18 = 2 bars; 19 = 4 bars |

## Drive

Type: `drive`

Group: Effects

Saturation shapes, folding, bit and rate crush.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 7 | Choice | 0 | Linear |
| `drive` | Drive | -30 .. 30 | Decibels | 0 | Linear |
| `bias` | Bias | -1 .. 1 | Plain | 0 | Linear |
| `crush` | Crush | 1 .. 24 | Plain | 8 | Fine |
| `level` | Level | 0 .. 2 | Plain | 1 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Soft; 1 = Hard; 2 = Asymmetric; 3 = West-coast Fold; 4 = Sine Fold; 5 = Rectifier; 6 = Bit Crush; 7 = Rate Crush |

## Envelope

Type: `envelope`

Group: Modulation

ADSR with curve and velocity.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `gate` | Gate | |
| `velocity` | Velocity | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `delay` | Delay | 0 .. 30 | Seconds | 0 | Fine |
| `attack` | Attack | 0 .. 30 | Seconds | 0.01 | Fine |
| `decay` | Decay | 0 .. 30 | Seconds | 0.1 | Fine |
| `sustain` | Sustain | 0 .. 1 | Plain | 0.5 | Linear |
| `release` | Release | 0 .. 30 | Seconds | 0.2 | Fine |
| `attack_curve` | Attack Curve | -1 .. 1 | Plain | 0 | Linear |
| `decay_curve` | Decay Curve | -1 .. 1 | Plain | 0 | Linear |
| `release_curve` | Release Curve | -1 .. 1 | Plain | 0 | Linear |
| `velocity_amount` | Velocity Amount | 0 .. 1 | Plain | 1 | Linear |

## EQ

Type: `eq`

Group: Filters

Low shelf, two bells, high shelf.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left` | Left | |
| `right` | Right | `left` |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `low_freq` | Low Freq | 0 .. 127 | Semitones | 43.35 | Fine |
| `low_gain` | Low Gain | -12 .. 12 | Decibels | 0 | Linear |
| `bell1_freq` | Bell 1 Freq | 0 .. 127 | Semitones | 62.9 | Fine |
| `bell1_gain` | Bell 1 Gain | -12 .. 12 | Decibels | 0 | Linear |
| `bell1_q` | Bell 1 Q | 0.5 .. 10 | Plain | 1 | Fine |
| `bell2_freq` | Bell 2 Freq | 0 .. 127 | Semitones | 102.2 | Fine |
| `bell2_gain` | Bell 2 Gain | -12 .. 12 | Decibels | 0 | Linear |
| `bell2_q` | Bell 2 Q | 0.5 .. 10 | Plain | 1 | Fine |
| `high_freq` | High Freq | 0 .. 127 | Semitones | 119.2 | Fine |
| `high_gain` | High Gain | -12 .. 12 | Decibels | 0 | Linear |

## Filter

Type: `filter`

Group: Filters

Clean state-variable filter, low/band/high-pass Outlets.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `lp` | LP |
| `bp` | BP |
| `hp` | HP |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `response` | Response | 0 .. 8 | Choice | 0 | Linear |
| `slope` | Slope | 0 .. 1 | Choice | 0 | Linear |
| `cutoff` | Cutoff | 0 .. 127 | Semitones | 69 | Fine |
| `resonance` | Resonance | 0 .. 1 | Plain | 0 | Linear |
| `gain` | Gain | -12 .. 12 | Decibels | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `response` (Response) | 0 = Low-pass; 1 = High-pass; 2 = Band-pass; 3 = Notch; 4 = Peak; 5 = All-pass; 6 = Bell; 7 = Low Shelf; 8 = High Shelf |
| `slope` (Slope) | 0 = 12 dB; 1 = 24 dB |

## Frequency Shifter

Type: `freq_shifter`

Group: Effects

Shifts all frequencies up or down.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `up` | Up |
| `down` | Down |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `shift` | Shift | -5000 .. 5000 | Plain | 0 | Fine |
| `feedback` | Feedback | 0 .. 0.95 | Plain | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 1 | Linear |

## LFO

Type: `lfo`

Group: Modulation

Sine, triangle, saw, square, sample-and-hold, smooth random; Hz or tempo-synced.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `phase` | Phase |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `shape` | Shape | 0 .. 5 | Choice | 0 | Linear |
| `rate` | Rate | 0.01 .. 100 | Plain | 1 | Fine |
| `sync` | Sync | 0 .. 1 | Choice | 0 | Linear |
| `division` | Division | 0 .. 19 | Choice | 10 | Linear |
| `phase_offset` | Phase Offset | 0 .. 1 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `shape` (Shape) | 0 = Sine; 1 = Triangle; 2 = Saw; 3 = Square; 4 = Sample and Hold; 5 = Smooth Random |
| `sync` (Sync) | 0 = Free; 1 = Tempo |
| `division` (Division) | 0 = 1/32t; 1 = 1/32; 2 = 1/16t; 3 = 1/32.; 4 = 1/16; 5 = 1/8t; 6 = 1/16.; 7 = 1/8; 8 = 1/4t; 9 = 1/8.; 10 = 1/4; 11 = 1/2t; 12 = 1/4.; 13 = 1/2; 14 = 1t; 15 = 1/2.; 16 = 1; 17 = 1.; 18 = 2 bars; 19 = 4 bars |

## Mixer

Type: `mixer`

Group: Utilities

Four stereo channels with level and pan.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in1_l` | In 1 L | |
| `in1_r` | In 1 R | `in1_l` |
| `in2_l` | In 2 L | |
| `in2_r` | In 2 R | `in2_l` |
| `in3_l` | In 3 L | |
| `in3_r` | In 3 R | `in3_l` |
| `in4_l` | In 4 L | |
| `in4_r` | In 4 R | `in4_l` |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `level1` | Level 1 | -60 .. 6 | Decibels | 0 | Linear |
| `level2` | Level 2 | -60 .. 6 | Decibels | 0 | Linear |
| `level3` | Level 3 | -60 .. 6 | Decibels | 0 | Linear |
| `level4` | Level 4 | -60 .. 6 | Decibels | 0 | Linear |
| `pan1` | Pan 1 | -1 .. 1 | Plain | 0 | Linear |
| `pan2` | Pan 2 | -1 .. 1 | Plain | 0 | Linear |
| `pan3` | Pan 3 | -1 .. 1 | Plain | 0 | Linear |
| `pan4` | Pan 4 | -1 .. 1 | Plain | 0 | Linear |
| `offset` | Offset | -1 .. 1 | Plain | 0 | Linear |

## Modal

Type: `modal`

Group: Physical modeling

Resonating body from Mode Tables (bar, bell, membrane, glass, vowels...); Table A/B coupling.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `modes` | Modes | 0 .. 63 | Choice | 31 | Linear |
| `pitch` | Pitch | 0 .. 144 | Semitones | 69 | Fine |
| `decay` | Decay | 0.001 .. 60 | Seconds | 1 | Fine |
| `damping` | Damping | 0 .. 3 | Plain | 0 | Linear |
| `tone` | Tone | -1 .. 1 | Plain | 0 | Linear |
| `stretch` | Stretch | -0.5 .. 0.5 | Plain | 0 | Linear |
| `position` | Position | 0 .. 1 | Plain | 0.015 | Linear |
| `width` | Width | 0 .. 1 | Plain | 0 | Linear |
| `b_ratio` | B Ratio | 0.25 .. 4 | Plain | 1 | Fine |
| `coupling` | Coupling | 0 .. 10 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `modes` (Modes) | 0 = 1; 1 = 2; 2 = 3; 3 = 4; 4 = 5; 5 = 6; 6 = 7; 7 = 8; 8 = 9; 9 = 10; 10 = 11; 11 = 12; 12 = 13; 13 = 14; 14 = 15; 15 = 16; 16 = 17; 17 = 18; 18 = 19; 19 = 20; 20 = 21; 21 = 22; 22 = 23; 23 = 24; 24 = 25; 25 = 26; 26 = 27; 27 = 28; 28 = 29; 29 = 30; 30 = 31; 31 = 32; 32 = 33; 33 = 34; 34 = 35; 35 = 36; 36 = 37; 37 = 38; 38 = 39; 39 = 40; 40 = 41; 41 = 42; 42 = 43; 43 = 44; 44 = 45; 45 = 46; 46 = 47; 47 = 48; 48 = 49; 49 = 50; 50 = 51; 51 = 52; 52 = 53; 53 = 54; 54 = 55; 55 = 56; 56 = 57; 57 = 58; 58 = 59; 59 = 60; 60 = 61; 61 = 62; 62 = 63; 63 = 64 |

## Noise

Type: `noise`

Group: Oscillators

White, pink, brown, violet, dust, clocked.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `clock` | Clock | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `color` | Color | 0 .. 3 | Plain | 1 | Linear |
| `density` | Density | 0 .. 10000 | Plain | 0 | Linear |
| `rate` | Rate | 0 .. 127 | Semitones | 0 | Linear |
| `seed` | Seed | 0 .. 16777215 | Plain | 0 | Linear |

## Note In

Type: `note_in`

Group: Voices and I/O

Turns notes into per-Voice signals: Pitch, Gate, Velocity, Pressure, Slide, Release Velocity, Pitch Bend, Mod Wheel, Expression.

### Inlets

None.

### Outlets

| Id | Label |
| --- | --- |
| `pitch` | Pitch |
| `gate` | Gate |
| `velocity` | Velocity |
| `pressure` | Pressure |
| `slide` | Slide |
| `release_velocity` | Release Velocity |
| `pitch_bend` | Pitch Bend |
| `mod_wheel` | Mod Wheel |
| `expression` | Expression |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `bend_to_pitch` | Bend to Pitch | 0 .. 1 | Choice | 1 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `bend_to_pitch` (Bend to Pitch) | 0 = Off; 1 = On |

## Operator

Type: `operator`

Group: Oscillators

FM/PM sine with feedback and Warp.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `pitch` | Pitch | |
| `fm` | FM | |
| `pm` | PM | |
| `sync` | Sync | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `phase` | Phase |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `ratio` | Ratio | 0.0625 .. 32 | Plain | 1 | Fine |
| `fine` | Fine | -100 .. 100 | Plain | 0 | Linear |
| `level` | Level | 0 .. 1 | Plain | 1 | Linear |
| `feedback` | Feedback | 0 .. 1 | Plain | 0 | Linear |
| `warp_model` | Warp Model | 0 .. 5 | Choice | 0 | Linear |
| `warp_amount` | Warp Amount | 0 .. 1 | Plain | 0 | Linear |
| `quality` | Quality | 0 .. 2 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `warp_model` (Warp Model) | 0 = Off; 1 = Bend; 2 = Squeeze; 3 = Quantize; 4 = Sync; 5 = Pulse Width |
| `quality` (Quality) | 0 = 1x; 1 = 2x; 2 = 4x |

## Particles

Type: `particles`

Group: Physical modeling

Shaker-like random collisions (maracas, cabasa, tambourine...).

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `shake` | Shake | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `random` | Random |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `density` | Density | 1 .. 40000 | Plain | 1000 | Fine |
| `decay` | Decay | 0.01 .. 10 | Seconds | 0.2 | Fine |
| `grain` | Grain | 0 .. 1 | Plain | 0.5 | Linear |
| `grain_decay` | Grain Decay | 0.001 .. 0.05 | Seconds | 0.005 | Fine |
| `level` | Level | 0 .. 2 | Plain | 1 | Linear |

## Phaser

Type: `phaser`

Group: Effects

12-stage with feedback.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left` | Left | |
| `right` | Right | `left` |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `center` | Center | 0 .. 127 | Semitones | 69 | Linear |
| `feedback` | Feedback | -1 .. 1 | Plain | 0 | Linear |
| `blend` | Blend | -1 .. 1 | Plain | 0 | Linear |
| `rate` | Rate | 0 .. 20 | Plain | 0.5 | Fine |
| `sweep` | Sweep | 0 .. 48 | Semitones | 12 | Linear |
| `stereo_phase` | Stereo Phase | 0 .. 1 | Plain | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |

## Reverb

Type: `reverb`

Group: Effects

Space or Vast.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left` | Left | |
| `right` | Right | `left` |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `size` | Size | 0 .. 1 | Plain | 0.5 | Linear |
| `decay` | Decay | 0.1 .. 60 | Seconds | 2 | Fine |
| `diffusion` | Diffusion | 0 .. 1 | Plain | 1 | Linear |
| `buildup` | Buildup | 0 .. 1 | Plain | 1 | Linear |
| `damping` | Damping | 0 .. 1 | Plain | 0.2 | Linear |
| `modulation` | Modulation | 0 .. 1 | Plain | 0.5 | Linear |
| `predelay` | Pre-delay | 0 .. 2 | Seconds | 0 | Fine |
| `width` | Width | 0 .. 1 | Plain | 1 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Space; 1 = Vast |

## Strike

Type: `strike`

Group: Physical modeling

Exciter: Mallet, Pluck or Burst.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `gate` | Gate | |
| `velocity` | Velocity | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `hardness` | Hardness | 31.349958 .. 133.2522 | Semitones | 69 | Fine |
| `velocity_to_hardness` | Velocity to Hardness | 0 .. 4 | Plain | 0 | Linear |
| `length` | Length | 0.0001 .. 0.1 | Seconds | 0.01 | Fine |
| `level` | Level | 0 .. 2 | Plain | 1 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Mallet; 1 = Pluck; 2 = Burst |

## VCA

Type: `vca`

Group: Utilities

Gain; also ring modulation and tremolo.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `gain` | Gain | -1 .. 1 | Plain | 0 | Linear |

## Voice Mix

Type: `voice_mix`

Group: Voices and I/O

Sums all Voices into one stereo signal; per-Voice Pan; Max Tail.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left` | Left | |
| `right` | Right | `left` |
| `pan` | Pan | |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `max_tail` | Max Tail | 0 .. 60 | Seconds | 20 | Linear |

## Wavetable

Type: `wavetable`

Group: Oscillators

Wavetables with Warp; factory tables and user .wav / .wt import.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `pitch` | Pitch | |
| `fm` | FM | |
| `pm` | PM | |
| `phase` | Phase | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `phase` | Phase |

### Parameters

| Id | Label | Range | Unit | Default | Taper |
| --- | --- | --- | --- | --- | --- |
| `frame` | Frame | 0 .. 511 | Plain | 0 | Linear |
| `warp_model` | Warp Model | 0 .. 5 | Choice | 0 | Linear |
| `warp_amount` | Warp Amount | 0 .. 1 | Plain | 0 | Linear |
| `quality` | Quality | 0 .. 1 | Choice | 0 | Linear |
| `coarse` | Coarse | -48 .. 127 | Semitones | 0 | Linear |
| `fine` | Fine | -1 .. 1 | Semitones | 0 | Linear |
| `unison` | Unison | 1 .. 7 | Plain | 1 | Linear |
| `detune` | Detune | 0 .. 100 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `warp_model` (Warp Model) | 0 = None; 1 = Bend; 2 = Squeeze; 3 = Quantize; 4 = Sync; 5 = Pulse Width |
| `quality` (Quality) | 0 = Clean; 1 = Raw |

