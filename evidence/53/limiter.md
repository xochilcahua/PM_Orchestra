# Velocity-120 chord: Safety Limiter on and off

Four-note chord C3-G3-C4-E4 at velocity 120, 4 s, with the Patch's base Pressure value. The only difference between the two renders is `settings.safety_limiter`.

| Patch | Peak, limiter off (dBFS) | Peak, limiter on (dBFS) | Peak reduction (dB) | RMS reduction (dB) |
|---|---|---|---|---|
| additive_organ | -3.78 | -4.78 | 1.00 | 0.17 |
| bell | -0.69 | -2.60 | 1.90 | 0.34 |
| brass | -2.41 | -3.75 | 1.34 | 0.22 |
| drum_kit | -0.91 | -2.73 | 1.82 | 0.76 |
| expressive_lead | -1.81 | -3.33 | 1.51 | 0.35 |
| flute | -6.93 | -7.43 | 0.50 | 0.18 |
| fm_keys | -2.27 | -3.65 | 1.38 | 0.25 |
| mallet | -0.56 | -2.52 | 1.95 | 0.34 |
| plucked | -0.81 | -2.67 | 1.86 | 0.29 |
| reed | -5.75 | -6.41 | 0.65 | 0.16 |
| shaker | -1.38 | -3.04 | 1.66 | 0.17 |
| subtractive_pad | -3.23 | -4.35 | 1.13 | 0.27 |
| wavetable | -3.21 | -4.34 | 1.13 | 0.24 |

Worst gain reduction: **1.95 dB peak** on mallet (rms 0.34 dB); worst RMS reduction is **0.76 dB** on drum_kit. All limiter-on velocity-120 chord peaks are at or below -2.52 dBFS. Audio In has no notes, so no chord render.
