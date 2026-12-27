# Modules

## Accumulate

Type: `accumulate`

Group: Math

Integrates a signal over time with stop or wrap limits, or measures its rate of change.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `limit` | At the Limit | 0 .. 1 | Choice | 0 | Linear |
| `low` | Low | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |
| `high` | High | -100 .. 100 | Plain | 1 | 0 at the middle, 1 half way to the end |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Sum; 1 = Rate |
| `limit` (At the Limit) | 0 = Stop; 1 = Wrap |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `centroid` | Centroid | 0 .. 1 | Plain | 0.5 | Linear |
| `slope` | Slope | 0 .. 1 | Plain | 0.5 | Linear |
| `bumps` | Bumps | 0 .. 1 | Plain | 0 | Linear |
| `harmonics` | Harmonics | 1 .. 24 | Plain | 24 | Linear |
| `coarse` | Coarse | -48 .. 48 | Semitones | 0 | Linear |
| `fine` | Fine | -100 .. 100 | Plain | 0 | 0 at the middle, 20 half way to the end |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `cutoff` | Cutoff | 0 .. 135 | Semitones | 69 | Linear |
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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `coarse` | Coarse | -48 .. 127 | Semitones | 0 | Linear from -48 to 43.2, ends squeezed |
| `fine` | Fine | -100 .. 100 | Plain | 0 | 0 at the middle, 20 half way to the end |
| `shape` | Shape | 0 .. 1 | Plain | 0 | Linear |
| `pulse_width` | Pulse Width | 0 .. 1 | Plain | 0.5 | Linear |
| `fm_amount` | FM Amount | 0 .. 4 | Plain | 1 | Linear |
| `unison` | Unison | 0 .. 6 | Choice | 0 | Linear |
| `detune` | Detune | 0 .. 100 | Plain | 10 | 15 at the middle |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `gain` | Master | -60 .. 6 | Decibels | 0 | -12 at the middle |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `pitch` | Pitch | 0 .. 127 | Semitones | 69 | Linear |
| `breath` | Breath | 0 .. 1.2 | Plain | 0.8 | Linear |
| `breath_noise` | Breath Noise | 0 .. 1 | Plain | 0.02 | 0.25 at the middle |
| `tension` | Tension | 0 .. 1 | Plain | 0.5 | Linear |
| `taper` | Taper | 0 .. 0.5 | Plain | 0.35 | Linear |
| `brightness` | Brightness | 1 .. 100 | Plain | 10 | 14 at the middle |
| `level` | Level | 0 .. 2 | Plain | 1 | 0.5 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Reed; 1 = Jet; 2 = Lip |

## CC In

Type: `cc_in`

Group: MIDI

Turns any MIDI Control Change into a smoothed 0..1 signal.

### Inlets

None.

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `cc` | CC | 0 .. 127 | Plain | 1 | Linear |
| `channel` | Channel | 0 .. 16 | Choice | 0 | Linear |
| `resolution` | Resolution | 0 .. 1 | Choice | 0 | Linear |
| `smooth` | Smooth | 0 .. 1 | Seconds | 0.005 | 0.02 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `channel` (Channel) | 0 = All; 1 = 1; 2 = 2; 3 = 3; 4 = 4; 5 = 5; 6 = 6; 7 = 7; 8 = 8; 9 = 9; 10 = 10; 11 = 11; 12 = 12; 13 = 13; 14 = 14; 15 = 15; 16 = 16 |
| `resolution` (Resolution) | 0 = 7-bit; 1 = 14-bit |

## Chance

Type: `chance`

Group: Logic

Randomly routes each incoming gate to Pass or Other.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Pass |
| `other` | Other |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `chance` | Chance | 0 .. 1 | Plain | 0.5 | Linear |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 3 | Choice | 0 | Linear |
| `rate` | Rate | 0 .. 20 | Plain | 0.5 | 0.8 at the middle |
| `amount` | Amount | 0 .. 1 | Plain | 0.5 | 0.35 at the middle |
| `delay` | Delay | 0.0001 .. 0.008 | Seconds | 0.0035 | Logarithmic |
| `feedback` | Feedback | -1 .. 1 | Plain | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Chorus; 1 = Ensemble; 2 = Flanger; 3 = Vibrato |

## Clock

Type: `clock`

Group: Clock

Generates clock pulses and step phase, free-running or tempo-synced with swing.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Pulse |
| `phase` | Phase |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `sync` | Sync | 0 .. 1 | Choice | 1 | Linear |
| `rate` | Rate | 0.01 .. 200 | Plain | 2 | Logarithmic |
| `division` | Division | 0 .. 19 | Choice | 7 | Linear |
| `swing` | Swing | 0 .. 0.75 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `sync` (Sync) | 0 = Free; 1 = Tempo |
| `division` (Division) | 0 = 1/32t; 1 = 1/32; 2 = 1/16t; 3 = 1/32.; 4 = 1/16; 5 = 1/8t; 6 = 1/16.; 7 = 1/8; 8 = 1/4t; 9 = 1/8.; 10 = 1/4; 11 = 1/2t; 12 = 1/4.; 13 = 1/2; 14 = 1t; 15 = 1/2.; 16 = 1; 17 = 1.; 18 = 2 bars; 19 = 4 bars |

## Comb

Type: `comb`

Group: Effects

Pitch-tuned short delay, comb filter, and allpass filter.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 1 | Linear |
| `pitch` | Pitch | 0 .. 127 | Semitones | 69 | Linear |
| `feedback` | Feedback | -0.995 .. 0.995 | Plain | 0.9 | 0 at the middle, 0.8 half way to the end |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Delay; 1 = Comb; 2 = Allpass |

## Compare

Type: `compare`

Group: Logic

Compares two signals with hysteresis or window; outputs gate and its inverse.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `a` | A | |
| `b` | B | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `not` | Not |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `value` | Value | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |
| `width` | Width | 0 .. 10 | Plain | 0 | 0.5 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Greater; 1 = Less; 2 = Inside |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `bands` | Bands | 0 .. 1 | Choice | 0 | Linear |
| `low_upper_threshold` | Low Upper Threshold | -60 .. 12 | Decibels | -20 | -34 at the middle |
| `low_upper_ratio` | Low Upper Ratio | 1 .. 20 | Plain | 4 | 3 at the middle |
| `low_lower_threshold` | Low Lower Threshold | -60 .. 12 | Decibels | -40 | Linear |
| `low_lower_ratio` | Low Lower Ratio | 1 .. 20 | Plain | 1 | 3 at the middle |
| `low_gain` | Low Gain | -24 .. 24 | Decibels | 0 | Linear |
| `mid_upper_threshold` | Mid Upper Threshold | -60 .. 12 | Decibels | -20 | -34 at the middle |
| `mid_upper_ratio` | Mid Upper Ratio | 1 .. 20 | Plain | 4 | 3 at the middle |
| `mid_lower_threshold` | Mid Lower Threshold | -60 .. 12 | Decibels | -40 | Linear |
| `mid_lower_ratio` | Mid Lower Ratio | 1 .. 20 | Plain | 1 | 3 at the middle |
| `mid_gain` | Mid Gain | -24 .. 24 | Decibels | 0 | Linear |
| `high_upper_threshold` | High Upper Threshold | -60 .. 12 | Decibels | -20 | -34 at the middle |
| `high_upper_ratio` | High Upper Ratio | 1 .. 20 | Plain | 4 | 3 at the middle |
| `high_lower_threshold` | High Lower Threshold | -60 .. 12 | Decibels | -40 | Linear |
| `high_lower_ratio` | High Lower Ratio | 1 .. 20 | Plain | 1 | 3 at the middle |
| `high_gain` | High Gain | -24 .. 24 | Decibels | 0 | Linear |
| `attack` | Attack | 0.0005 .. 2 | Seconds | 0.01 | Logarithmic |
| `release` | Release | 0.001 .. 5 | Seconds | 0.1 | Logarithmic |
| `input_gain` | Input Gain | -24 .. 24 | Decibels | 0 | Linear |
| `output_gain` | Output Gain | -24 .. 24 | Decibels | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 1 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `bands` (Bands) | 0 = 1; 1 = 3 |

## Convert

Type: `convert`

Group: Math

Converts between MIDI notes and Hz, dB and gain, or semitones and ratios.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 5 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Note to Hz; 1 = Hz to Note; 2 = dB to Gain; 3 = Gain to dB; 4 = Semitones to Ratio; 5 = Ratio to Semitones |

## Counter

Type: `counter`

Group: Clock

Counts pulses up and down within a length, wrapping or stopping at the ends.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `up` | Up | |
| `down` | Down | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Count |
| `wrap` | Wrap |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `length` | Length | 1 .. 128 | Plain | 8 | Linear |
| `step` | Step | -24 .. 24 | Plain | 1 | Linear |
| `limit` | At the End | 0 .. 1 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `limit` (At the End) | 0 = Wrap; 1 = Stop |

## Crossfade

Type: `crossfade`

Group: Voices and I/O

Crossfades between two stereo signals; equal power or linear.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `left_a` | Left A | |
| `right_a` | Right A | `left_a` |
| `left_b` | Left B | |
| `right_b` | Right B | `left_b` |

### Outlets

| Id | Label |
| --- | --- |
| `left` | Left |
| `right` | Right |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |
| `model` | Curve | 0 .. 1 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Curve) | 0 = Equal Power; 1 = Linear |

## Curve

Type: `curve`

Group: Math

Bends a signal through a user-drawn curve of 2 to 16 points.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Shape | 0 .. 2 | Choice | 0 | Linear |
| `outside` | Outside | 0 .. 2 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Shape) | 0 = Linear; 1 = Smooth; 2 = Step |
| `outside` (Outside) | 0 = Hold; 1 = Line; 2 = Wrap |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `time` | Time | 0.001 .. 2 | Seconds | 0.25 | 0.12 at the middle |
| `sync` | Sync | 0 .. 1 | Choice | 0 | Linear |
| `division` | Division | 0 .. 19 | Choice | 7 | Linear |
| `feedback` | Feedback | 0 .. 1.1 | Plain | 0 | Linear |
| `low_cut` | Low Cut | -36 .. 144 | Semitones | -36 | Linear from 16 to 136, ends squeezed |
| `high_cut` | High Cut | -36 .. 144 | Semitones | 144 | Linear from 16 to 136, ends squeezed |
| `drive` | Drive | 0 .. 1 | Plain | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Stereo; 1 = Ping-pong |
| `sync` (Sync) | 0 = Free; 1 = Tempo |
| `division` (Division) | 0 = 1/32t; 1 = 1/32; 2 = 1/16t; 3 = 1/32.; 4 = 1/16; 5 = 1/8t; 6 = 1/16.; 7 = 1/8; 8 = 1/4t; 9 = 1/8.; 10 = 1/4; 11 = 1/2t; 12 = 1/4.; 13 = 1/2; 14 = 1t; 15 = 1/2.; 16 = 1; 17 = 1.; 18 = 2 bars; 19 = 4 bars |

## Divider

Type: `divider`

Group: Clock

Divides or multiplies an incoming clock by a whole number.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `clock` | Clock | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `amount` | By | 1 .. 64 | Plain | 2 | Linear |
| `offset` | Offset | 0 .. 63 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Divide; 1 = Multiply |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 7 | Choice | 0 | Linear |
| `drive` | Drive | -30 .. 30 | Decibels | 0 | Linear |
| `bias` | Bias | -1 .. 1 | Plain | 0 | Linear |
| `crush` | Crush | 1 .. 24 | Plain | 8 | Logarithmic |
| `level` | Level | 0 .. 2 | Plain | 1 | 0.5 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Soft; 1 = Hard; 2 = Asymmetric; 3 = West-coast Fold; 4 = Sine Fold; 5 = Rectifier; 6 = Bit Crush; 7 = Rate Crush |

## Edge

Type: `edge`

Group: Logic

Emits 1 ms pulses on rising edge, falling edge, or value change.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `rise` | Rise |
| `fall` | Fall |
| `change` | Change |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `threshold` | Threshold | -100 .. 100 | Plain | 0.5 | 0 at the middle, 1 half way to the end |
| `amount` | Change By | 0 .. 10 | Plain | 0.01 | 0.5 at the middle |

## ADSR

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `delay` | Delay | 0 .. 30 | Seconds | 0 | 0.3 at the middle |
| `attack` | Attack | 0 .. 30 | Seconds | 0.01 | 0.3 at the middle |
| `decay` | Decay | 0 .. 30 | Seconds | 0.1 | 0.3 at the middle |
| `sustain` | Sustain | 0 .. 1 | Plain | 0.5 | Linear |
| `release` | Release | 0 .. 30 | Seconds | 0.2 | 0.3 at the middle |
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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `low_freq` | Low Freq | 0 .. 135 | Semitones | 43.35 | Linear |
| `low_gain` | Low Gain | -12 .. 12 | Decibels | 0 | Linear |
| `bell1_freq` | Bell 1 Freq | 0 .. 135 | Semitones | 62.9 | Linear |
| `bell1_gain` | Bell 1 Gain | -12 .. 12 | Decibels | 0 | Linear |
| `bell1_q` | Bell 1 Q | 0.5 .. 10 | Plain | 1 | 1.8 at the middle |
| `bell2_freq` | Bell 2 Freq | 0 .. 135 | Semitones | 102.2 | Linear |
| `bell2_gain` | Bell 2 Gain | -12 .. 12 | Decibels | 0 | Linear |
| `bell2_q` | Bell 2 Q | 0.5 .. 10 | Plain | 1 | 1.8 at the middle |
| `high_freq` | High Freq | 0 .. 135 | Semitones | 119.2 | Linear |
| `high_gain` | High Gain | -12 .. 12 | Decibels | 0 | Linear |

## Expression

Type: `expression`

Group: Math

Compiles and evaluates a typed math formula per sample on four Inlets and two Parameters.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `a` | A | |
| `b` | B | |
| `c` | C | |
| `d` | D | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `x` | X | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |
| `y` | Y | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `response` | Response | 0 .. 8 | Choice | 0 | Linear |
| `slope` | Slope | 0 .. 1 | Choice | 0 | Linear |
| `cutoff` | Cutoff | 0 .. 135 | Semitones | 69 | Linear |
| `resonance` | Resonance | 0 .. 1 | Plain | 0 | Linear |
| `gain` | Gain | -12 .. 12 | Decibels | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `response` (Response) | 0 = Low-pass; 1 = High-pass; 2 = Band-pass; 3 = Notch; 4 = Peak; 5 = All-pass; 6 = Bell; 7 = Low Shelf; 8 = High Shelf |
| `slope` (Slope) | 0 = 12 dB; 1 = 24 dB |

## Follower

Type: `follower`

Group: Modulation

Envelope follower with Peak and RMS detection, attack, release, and gain.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `attack` | Attack | 0.0001 .. 1 | Seconds | 0.005 | Logarithmic |
| `release` | Release | 0.001 .. 5 | Seconds | 0.1 | Logarithmic |
| `gain` | Gain | 0 .. 10 | Plain | 1 | 1 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Peak; 1 = RMS |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `shift` | Shift | -5000 .. 5000 | Plain | 0 | 0 at the middle, 60 half way to the end |
| `feedback` | Feedback | 0 .. 0.95 | Plain | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 1 | Linear |

## Function

Type: `function`

Group: Math

Applies a mathematical function to a signal.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 9 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Absolute; 1 = Square Root; 2 = Exponential; 3 = Logarithm; 4 = Sine; 5 = Cosine; 6 = Arctangent; 7 = Tanh; 8 = Round; 9 = Sign |

## Gate Delay

Type: `gate_delay`

Group: Clock

Delays incoming gates while preserving each gate's duration and edge order.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `time` | Time | 0 .. 2 | Seconds | 0.1 | 0.2 at the middle |

## Gate Length

Type: `gate_length`

Group: Clock

Shapes gate duration to a fixed, extended, or limited length and pulses at the end.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `end` | End |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `length` | Length | 0.001 .. 10 | Seconds | 0.1 | Logarithmic |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Fixed; 1 = Extend; 2 = Limit |

## Hold

Type: `hold`

Group: Modulation

Sample and hold or track and hold, clocked by a trigger.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |
| `trigger` | Trigger | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Sample; 1 = Track |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `shape` | Shape | 0 .. 5 | Choice | 0 | Linear |
| `rate` | Rate | 0.01 .. 100 | Plain | 1 | Logarithmic |
| `sync` | Sync | 0 .. 1 | Choice | 0 | Linear |
| `division` | Division | 0 .. 19 | Choice | 10 | Linear |
| `phase_offset` | Phase Offset | 0 .. 1 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `shape` (Shape) | 0 = Sine; 1 = Triangle; 2 = Saw; 3 = Square; 4 = Sample and Hold; 5 = Smooth Random |
| `sync` (Sync) | 0 = Free; 1 = Tempo |
| `division` (Division) | 0 = 1/32t; 1 = 1/32; 2 = 1/16t; 3 = 1/32.; 4 = 1/16; 5 = 1/8t; 6 = 1/16.; 7 = 1/8; 8 = 1/4t; 9 = 1/8.; 10 = 1/4; 11 = 1/2t; 12 = 1/4.; 13 = 1/2; 14 = 1t; 15 = 1/2.; 16 = 1; 17 = 1.; 18 = 2 bars; 19 = 4 bars |

## Logic

Type: `logic`

Group: Logic

Boolean logic, toggle flip-flop, and set-reset latch on two gate signals.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `a` | A | |
| `b` | B | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `not` | Not |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 4 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = And; 1 = Or; 2 = Exclusive Or; 3 = Toggle; 4 = Latch |

## Math

Type: `math`

Group: Math

Arithmetic on two signals: subtract, multiply, divide, min, max, power, remainder.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `a` | A | |
| `b` | B | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 6 | Choice | 1 | Linear |
| `value` | Value | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Subtract; 1 = Multiply; 2 = Divide; 3 = Minimum; 4 = Maximum; 5 = Power; 6 = Remainder |

## Meter

Type: `meter`

Group: Looking

Passes a signal through unchanged and displays its level and value.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `voice` | Show | 0 .. 5 | Choice | 0 | Linear |
| `scale` | Scale | 0 .. 1 | Choice | 0 | Linear |
| `hold` | Peak Hold | 0 .. 10 | Seconds | 1 | 0.5 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `voice` (Show) | 0 = Newest; 1 = Sum; 2 = Voice 1; 3 = Voice 2; 4 = Voice 3; 5 = Voice 4 |
| `scale` (Scale) | 0 = dB; 1 = Plain |

## Mid/Side

Type: `mid_side`

Group: Voices and I/O

Converts between Left/Right and Mid/Side with adjustable width.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `a` | Left / Mid | |
| `b` | Right / Side | |

### Outlets

| Id | Label |
| --- | --- |
| `out_a` | Mid / Left |
| `out_b` | Side / Right |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `width` | Width | 0 .. 2 | Plain | 1 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = To Mid/Side; 1 = To Left/Right |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `level1` | Level 1 | -60 .. 6 | Decibels | 0 | -12 at the middle |
| `level2` | Level 2 | -60 .. 6 | Decibels | 0 | -12 at the middle |
| `level3` | Level 3 | -60 .. 6 | Decibels | 0 | -12 at the middle |
| `level4` | Level 4 | -60 .. 6 | Decibels | 0 | -12 at the middle |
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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `modes` | Modes | 0 .. 63 | Choice | 31 | Linear |
| `pitch` | Pitch | 0 .. 144 | Semitones | 69 | Linear from 0 to 120, ends squeezed |
| `decay` | Decay | 0.001 .. 60 | Seconds | 1 | 1 at the middle |
| `damping` | Damping | 0 .. 3 | Plain | 0 | 0.8 at the middle |
| `tone` | Tone | -1 .. 1 | Plain | 0 | Linear |
| `stretch` | Stretch | -0.5 .. 0.5 | Plain | 0 | 0 at the middle, 0.05 half way to the end |
| `position` | Position | 0 .. 1 | Plain | 0.015 | 0.2 at the middle |
| `width` | Width | 0 .. 1 | Plain | 0 | 0.75 at the middle |
| `b_ratio` | B Ratio | 0.25 .. 4 | Plain | 1 | Logarithmic |
| `coupling` | Coupling | 0 .. 10 | Plain | 0 | 2 at the middle |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `color` | Color | 0 .. 3 | Plain | 1 | Linear |
| `density` | Density | 0 .. 10000 | Plain | 0 | 100 at the middle |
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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `bend_to_pitch` | Bend to Pitch | 0 .. 1 | Choice | 1 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `bend_to_pitch` (Bend to Pitch) | 0 = Off; 1 = On |

## One Pole

Type: `one_pole`

Group: Filters

6 dB/oct one-pole low-pass, high-pass, or 5 Hz DC blocker.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `cutoff` | Cutoff | 0 .. 135 | Semitones | 100 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Low-Pass; 1 = High-Pass; 2 = DC Blocker |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `ratio` | Ratio | 0.0625 .. 32 | Plain | 1 | Logarithmic |
| `fine` | Fine | -100 .. 100 | Plain | 0 | 0 at the middle, 20 half way to the end |
| `level` | Level | 0 .. 1 | Plain | 1 | 0.35 at the middle |
| `feedback` | Feedback | 0 .. 1 | Plain | 0 | Linear |
| `warp_model` | Warp Model | 0 .. 5 | Choice | 0 | Linear |
| `warp_amount` | Warp Amount | 0 .. 1 | Plain | 0 | 0.3 at the middle |
| `quality` | Quality | 0 .. 2 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `warp_model` (Warp Model) | 0 = Off; 1 = Bend; 2 = Squeeze; 3 = Quantize; 4 = Sync; 5 = Pulse Width |
| `quality` (Quality) | 0 = 1x; 1 = 2x; 2 = 4x |

## Pan

Type: `pan`

Group: Voices and I/O

Places a mono signal in the stereo field; equal power or linear.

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `pan` | Pan | -1 .. 1 | Plain | 0 | Linear |
| `model` | Law | 0 .. 1 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Law) | 0 = Equal Power; 1 = Linear |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `density` | Density | 1 .. 40000 | Plain | 1000 | 300 at the middle |
| `decay` | Decay | 0.01 .. 10 | Seconds | 0.2 | Logarithmic |
| `grain` | Grain | 0 .. 1 | Plain | 0.5 | Linear |
| `grain_decay` | Grain Decay | 0.001 .. 0.05 | Seconds | 0.005 | Logarithmic |
| `level` | Level | 0 .. 2 | Plain | 1 | 0.5 at the middle |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `center` | Center | 0 .. 127 | Semitones | 69 | Linear |
| `feedback` | Feedback | -1 .. 1 | Plain | 0 | Linear |
| `blend` | Blend | -1 .. 1 | Plain | 0 | Linear |
| `rate` | Rate | 0 .. 20 | Plain | 0.5 | 0.8 at the middle |
| `sweep` | Sweep | 0 .. 48 | Semitones | 12 | Linear |
| `stereo_phase` | Stereo Phase | 0 .. 1 | Plain | 0 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |

## Quantizer

Type: `quantizer`

Group: Modulation

Quantizes note numbers to a musical scale with hysteresis or trigger.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |
| `trigger` | Trigger | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |
| `change` | Change |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `scale` | Scale | 0 .. 11 | Choice | 1 | Linear |
| `root` | Root | 0 .. 11 | Choice | 0 | Linear |
| `transpose` | Transpose | -48 .. 48 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `scale` (Scale) | 0 = Chromatic; 1 = Major; 2 = Minor; 3 = Harmonic Minor; 4 = Dorian; 5 = Phrygian; 6 = Lydian; 7 = Mixolydian; 8 = Major Pentatonic; 9 = Minor Pentatonic; 10 = Blues; 11 = Whole Tone |
| `root` (Root) | 0 = C; 1 = C#; 2 = D; 3 = D#; 4 = E; 5 = F; 6 = F#; 7 = G; 8 = G#; 9 = A; 10 = A#; 11 = B |

## Random

Type: `random`

Group: Modulation

Stepped, smooth, walk, or repeating pattern random modulation.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `clock` | Clock | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 3 | Choice | 0 | Linear |
| `rate` | Rate | 0.01 .. 200 | Plain | 2 | Logarithmic |
| `amount` | Amount | 0 .. 1 | Plain | 1 | Linear |
| `length` | Length | 1 .. 32 | Plain | 8 | Linear |
| `change` | Change | 0 .. 1 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Stepped; 1 = Smooth; 2 = Walk; 3 = Pattern |

## Range

Type: `range`

Group: Math

Remaps an input range to an output range with pass, clip, wrap, or fold.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Outside | 0 .. 3 | Choice | 1 | Linear |
| `in_low` | In Low | -100 .. 100 | Plain | -1 | 0 at the middle, 1 half way to the end |
| `in_high` | In High | -100 .. 100 | Plain | 1 | 0 at the middle, 1 half way to the end |
| `out_low` | Out Low | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |
| `out_high` | Out High | -100 .. 100 | Plain | 1 | 0 at the middle, 1 half way to the end |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Outside) | 0 = Pass; 1 = Clip; 2 = Wrap; 3 = Fold |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `size` | Size | 0 .. 1 | Plain | 0.5 | Linear |
| `decay` | Decay | 0.1 .. 60 | Seconds | 2 | Logarithmic |
| `diffusion` | Diffusion | 0 .. 1 | Plain | 1 | Linear |
| `buildup` | Buildup | 0 .. 1 | Plain | 1 | Linear |
| `damping` | Damping | 0 .. 1 | Plain | 0.2 | Linear |
| `modulation` | Modulation | 0 .. 1 | Plain | 0.5 | Linear |
| `predelay` | Pre-delay | 0 .. 2 | Seconds | 0 | 0.05 at the middle |
| `width` | Width | 0 .. 1 | Plain | 1 | Linear |
| `mix` | Mix | 0 .. 1 | Plain | 0.5 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Space; 1 = Vast |

## Rhythm

Type: `rhythm`

Group: Clock

Euclidean rhythm generator emitting hit and rest pulses with step position.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `clock` | Clock | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Hit |
| `rest` | Rest |
| `phase` | Position |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `steps` | Steps | 1 .. 32 | Plain | 16 | Linear |
| `hits` | Hits | 0 .. 32 | Plain | 5 | Linear |
| `rotate` | Rotate | 0 .. 31 | Plain | 0 | Linear |

## Route

Type: `route`

Group: Logic

Routes one input to eight outputs. Step is for control signals; use Blend for sound.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out1` | 1 |
| `out2` | 2 |
| `out3` | 3 |
| `out4` | 4 |
| `out5` | 5 |
| `out6` | 6 |
| `out7` | 7 |
| `out8` | 8 |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `select` | Route | 1 .. 8 | Plain | 1 | Linear |
| `model` | Between | 0 .. 1 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Between) | 0 = Step; 1 = Blend |

## Scope

Type: `scope`

Group: Looking

Passes a signal through unchanged and draws it over time.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `voice` | Show | 0 .. 5 | Choice | 0 | Linear |
| `time` | Time | 0.001 .. 1 | Seconds | 0.02 | Logarithmic |
| `trigger` | Trigger | 0 .. 3 | Choice | 3 | Linear |
| `level` | Level | -10 .. 10 | Plain | 0 | 0 at the middle, 0.5 half way to the end |
| `scale` | Scale | 0.01 .. 100 | Plain | 1 | Logarithmic |
| `hold` | Hold | 0 .. 1 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `voice` (Show) | 0 = Newest; 1 = Sum; 2 = Voice 1; 3 = Voice 2; 4 = Voice 3; 5 = Voice 4 |
| `trigger` (Trigger) | 0 = Free; 1 = Rise; 2 = Fall; 3 = Auto |
| `hold` (Hold) | 0 = Off; 1 = On |

## Segments

Type: `segments`

Group: Modulation

Multi-stage envelope with 2 to 8 points of time, level and shape.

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Mode | 0 .. 2 | Choice | 1 | Linear |
| `rate` | Rate | 0.1 .. 10 | Plain | 1 | Logarithmic |
| `velocity_amount` | Velocity | 0 .. 1 | Plain | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Mode) | 0 = One-Shot; 1 = Sustain; 2 = Loop |

## Select

Type: `select`

Group: Logic

Picks or blends among eight inputs. Step is for control signals; use Blend for sound.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in1` | 1 | |
| `in2` | 2 | |
| `in3` | 3 | |
| `in4` | 4 | |
| `in5` | 5 | |
| `in6` | 6 | |
| `in7` | 7 | |
| `in8` | 8 | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `select` | Select | 1 .. 8 | Plain | 1 | Linear |
| `model` | Between | 0 .. 1 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Between) | 0 = Step; 1 = Blend |

## Sequencer

Type: `sequencer`

Group: Clock

16-step value and Gate sequencer with per-step length and direction.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `clock` | Clock | |
| `reset` | Reset | |

### Outlets

| Id | Label |
| --- | --- |
| `value` | Value |
| `gate` | Gate |
| `pulse` | Pulse |
| `phase` | Position |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Direction | 0 .. 3 | Choice | 0 | Linear |
| `steps` | Steps | 1 .. 16 | Plain | 8 | Linear |
| `gate_length` | Gate Length | 0 .. 1 | Plain | 0.5 | Linear |
| `offset` | Offset | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Direction) | 0 = Forward; 1 = Reverse; 2 = Ping-Pong; 3 = Random |

## Slew

Type: `slew`

Group: Modulation

Limits rate of change with independent rise and fall times; linear or smooth.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 1 | Choice | 0 | Linear |
| `rise` | Rise | 0 .. 10 | Seconds | 0.1 | 0.3 at the middle |
| `fall` | Fall | 0 .. 10 | Seconds | 0.1 | 0.3 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Linear; 1 = Smooth |

## Statistics

Type: `statistics`

Group: Math

Computes the moving average, minimum, or maximum over a window.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `window` | Window | 0.001 .. 1 | Seconds | 0.1 | Logarithmic |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Average; 1 = Lowest; 2 = Highest |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Model | 0 .. 2 | Choice | 0 | Linear |
| `hardness` | Hardness | 31.349958 .. 133.2522 | Semitones | 69 | Linear |
| `velocity_to_hardness` | Velocity to Hardness | 0 .. 4 | Plain | 0 | Linear |
| `length` | Length | 0.0001 .. 0.1 | Seconds | 0.01 | 0.005 at the middle |
| `level` | Level | 0 .. 2 | Plain | 1 | 0.5 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Model) | 0 = Mallet; 1 = Pluck; 2 = Burst |

## String

Type: `string`

Group: Physical modeling

Resonator: scalar string with loss, Dispersion, Buzz, Bow, Contact Position and Tension Glide.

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `pitch` | Pitch | 0 .. 127 | Semitones | 69 | Linear |
| `decay` | Decay | 0.01 .. 60 | Seconds | 2 | 2 at the middle |
| `brightness` | Brightness | 1 .. 100 | Plain | 8 | Logarithmic |
| `position` | Position | 0.02 .. 0.5 | Plain | 0.25 | Linear |
| `ends` | Ends | 0 .. 1 | Choice | 0 | Linear |
| `dispersion` | Dispersion | 0 .. 1 | Plain | 0 | Linear |
| `tension_glide` | Tension Glide | 0 .. 1 | Plain | 0 | Linear |
| `buzz` | Buzz | 0 .. 1 | Plain | 0 | 0.25 at the middle |
| `bow_speed` | Bow Speed | -1 .. 1 | Plain | 0 | 0 at the middle, 0.25 half way to the end |
| `bow_force` | Bow Force | 0 .. 1 | Plain | 0 | 0.25 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `ends` (Ends) | 0 = Fixed; 1 = Open |

## Table

Type: `table`

Group: Modulation

Records and plays back up to 10 s of audio or control signal (2 MB per Voice at 48 kHz).

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `in` | In | |
| `write` | Write | |
| `position` | Position | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Out |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `model` | Record | 0 .. 1 | Choice | 0 | Linear |
| `length` | Length | 0.01 .. 10 | Seconds | 1 | Logarithmic |
| `position_offset` | Position | 0 .. 1 | Plain | 0 | Linear |
| `read` | Read | 0 .. 1 | Choice | 0 | Linear |

### Choices

| Parameter | Options |
| --- | --- |
| `model` (Record) | 0 = Loop; 1 = One Shot |
| `read` (Read) | 0 = Smooth; 1 = Step |

## Timer

Type: `timer`

Group: Clock

Measures time and rate between triggers, plus elapsed time since Start.

### Inlets

| Id | Label | Copies |
| --- | --- | --- |
| `start` | Start | |
| `stop` | Stop | |

### Outlets

| Id | Label |
| --- | --- |
| `out` | Time |
| `rate` | Rate |
| `running` | Elapsed |

### Parameters

None.

## Transport

Type: `transport`

Group: Clock

Outputs host tempo, beat position, beat phase, and play state.

### Inlets

None.

### Outlets

| Id | Label |
| --- | --- |
| `tempo` | Tempo |
| `beat` | Beat |
| `phase` | Beat Phase |
| `playing` | Playing |

### Parameters

None.

## Values

Type: `values`

Group: Modulation

Outputs four constant or modulated control values.

### Inlets

None.

### Outlets

| Id | Label |
| --- | --- |
| `out1` | 1 |
| `out2` | 2 |
| `out3` | 3 |
| `out4` | 4 |

### Parameters

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `value1` | Value 1 | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |
| `value2` | Value 2 | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |
| `value3` | Value 3 | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |
| `value4` | Value 4 | -100 .. 100 | Plain | 0 | 0 at the middle, 1 half way to the end |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `gain` | Gain | -1 .. 1 | Plain | 0 | 0 at the middle, 0.3 half way to the end |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `max_tail` | Max Tail | 0 .. 60 | Seconds | 20 | 8 at the middle |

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

| Id | Label | Range | Unit | Default | Knob |
| --- | --- | --- | --- | --- | --- |
| `frame` | Frame | 0 .. 511 | Plain | 0 | 16 at the middle |
| `warp_model` | Warp Model | 0 .. 5 | Choice | 0 | Linear |
| `warp_amount` | Warp Amount | 0 .. 1 | Plain | 0 | Linear |
| `quality` | Quality | 0 .. 1 | Choice | 0 | Linear |
| `coarse` | Coarse | -48 .. 127 | Semitones | 0 | Linear from -48 to 43.2, ends squeezed |
| `fine` | Fine | -1 .. 1 | Semitones | 0 | 0 at the middle, 0.2 half way to the end |
| `unison` | Unison | 1 .. 7 | Plain | 1 | Linear |
| `detune` | Detune | 0 .. 100 | Plain | 0 | 15 at the middle |

### Choices

| Parameter | Options |
| --- | --- |
| `warp_model` (Warp Model) | 0 = None; 1 = Bend; 2 = Squeeze; 3 = Quantize; 4 = Sync; 5 = Pulse Width |
| `quality` (Quality) | 0 = Clean; 1 = Raw |

