# Gallery listening checks by numbers

Each Patch was rendered for repeated notes (three C4 notes two seconds apart, velocity 0.75), an isolated velocity sweep (C4 at velocity 20/64/120 of 127), a four-note chord (C3-G3-C4-E4, velocity 0.75 here; velocity 100 and 120 are checked by `test_gallery`) and release (one C4 at velocity 0.8, note-off at 1 s, rendered 4 s). The base render's pressure value is applied to the test notes where the Patch uses Pressure. Machine-readable results are in `evidence/53/behaviour.json`; CPU, limiter comparisons and loudness are in `evidence/53/gallery.md`.

| Patch | Repeated RMS spread (dB) | Velocity 20/64/120 RMS (dBFS) | Velocity monotonic | Velocity max peak (dBFS) | Chord peak, vel 75 (dBFS) | Release tail (dBFS) | Release click ratio | Whole-file DC (dBFS) | Tuning (cents) |
|---|---|---|---|---|---|---|---|---|---|
| additive_organ | 0.69 | -23.43/-22.66/-22.48 | yes | -12.03 | -4.27 | -125.1 | 0.999 | -128.8 | +0.28 |
| bell | 0.00 | -38.82/-29.65/-23.87 | yes | -11.11 | -2.92 | -600.0 | 1.027 | -93.8 | -0.00 |
| brass | 0.24 | -28.90/-24.75/-21.13 | yes | -10.00 | -3.04 | -113.1 | 0.846 | -84.9 | -4.11 |
| drum_kit | 0.00 | -56.74/-49.52/-44.72 | yes | -12.62 | -2.71 | -404.0 | 1.068 | -109.6 | n/a (noise) |
| effects_on_audio_in | n/a | n/a | n/a | n/a | n/a | n/a | n/a | -66.3 | +3.09 (input 220 Hz) |
| expressive_lead | 0.51 | -23.62/-21.34/-19.11 | yes | -10.43 | -2.73 | -100.7 | 0.984 | -104.1 | 0.00 dry |
| flute | 0.18 | -28.79/-24.85/-21.74 | yes | -18.10 | -8.22 | -113.4 | 0.721 | -78.0 | -2.62 |
| fm_keys | 1.06 | -25.04/-22.77/-20.53 | yes | -12.74 | -3.19 | -103.6 | 1.000 | -54.9 | +0.16 |
| mallet | 0.00 | -40.96/-30.23/-23.37 | yes | -12.51 | -3.16 | -600.0 | 0.975 | -94.4 | -0.00 |
| plucked | 0.05 | -38.21/-29.52/-24.30 | yes | -12.74 | -2.76 | -78.1 | 0.980 | -155.5 | +0.09 |
| reed | 0.12 | -30.76/-26.21/-23.45 | yes | -15.86 | -6.54 | -113.2 | 0.984 | -98.8 | -2.04 |
| shaker | 0.00 | -24.71/-23.29/-22.58 | yes | -8.40 | -2.07 | -264.2 | 0.983 | -122.3 | n/a (noise) |
| subtractive_pad | 1.71 | -24.70/-22.43/-20.19 | yes | -10.42 | -4.14 | -82.1 | 1.053 | -107.2 | n/a (detuned) |
| wavetable | 0.49 | -25.12/-22.84/-20.61 | yes | -12.20 | -4.12 | -95.3 | 0.997 | -116.1 | -0.98 |

`Release tail` is RMS over the last 0.25 s of the 4 s release render; `Release click ratio` is the maximum sample step in the 10 ms after note-off divided by the step in the 10 ms before it. All Patches are finite and denormal-free (0 counts), have no Voice Guard events, and have no release clicks (ratio at most 1.21, highest brass). DC is checked over the whole base render; the highest is fm_keys at -54.9 dBFS.

## Findings

- **Chord limits now pass:** the new `test_gallery` check renders 4-note chords at velocity 100 and 120 with the Safety Limiter off. Every velocity-100 chord is at or below -1 dBFS and every velocity-120 chord is at or below +1 dBFS; every single velocity-120 note is below -1 dBFS.
- **Struck Patches are quieter than sustained ones by the new rule:** sustained tonal Patches sit at -22.0 dBFS RMS while bell, mallet and plucked sit near -30 dBFS and drum_kit at -26.7 dBFS to keep their four-note chord peaks under the limit. Shaker Roll sits at -22.0 dBFS.
- **Plucked release rings without damping:** the note-off tail at 3.75-4.0 s is still -78.1 dBFS after the level change (no click or stuck voice; the Voice ends at Max Tail 4 s). The other decaying Patches' tails fall below -95 dBFS or to exact silence.
- **Minor repeated-note level variation from modulation:** subtractive_pad varies 1.71 dB and fm_keys 1.06 dB between repeated notes in different Chorus/Reverb states; all others are within 0.69 dB. No clicks, dropped notes or doubled notes appear.
- Velocity is monotonic in RMS and peak for all note Patches. Blown patches route Velocity to Level (base 0.4, amount 0.8) so their 20/64/120 RMS spans are flute 7.05 dB, brass 7.77 dB and reed 7.31 dB.
- The expressive Patch was checked separately in `evidence/53/expressive.md`.
