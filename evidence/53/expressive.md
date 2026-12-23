# Expressive lead controller checks

Single C4 note, 48 kHz; the controller values below were applied with raw MIDI lines in the note script while the note sounded. Measurements use the dry path (Chorus and Reverb wet mix 0) so pitch and harmonic balance are readable; the Patch itself has both effects downstream of Voice Mix.

| Controller | Setting | f0 (Hz) | Centroid (Hz) | Centroid / f0 | RMS (dBFS) |
|---|---|---|---|---|---|
| Rest (Mod Wheel 0, Expression 127, Bend centre) | 261.6256 | 327.8 | 1.253 | -16.14 |
| Mod Wheel 64 | 261.6264 | 358.5 | 1.370 | -16.45 |
| Mod Wheel 100 | n/a (vibrato sidebands) | 373.7 | n/a | -16.60 |
| Mod Wheel 127 | n/a (vibrato sidebands) | 384.9 | n/a | -16.70 |
| Expression 96 | 261.6256 | 327.8 | 1.253 | -18.57 |
| Expression 64 | 261.6256 | 327.8 | 1.253 | -22.09 |
| Expression 32 | 261.6256 | 327.8 | 1.253 | -28.11 |
| Pitch Bend -1 semitone (0.5 down) | 246.9417 | 278.9 | 1.129 | -15.53 |
| Pitch Bend centre | 261.6256 | 327.8 | 1.253 | -16.14 |
| Pitch Bend +1 semitone (0.5 up) | 277.1827 | 386.7 | 1.395 | -16.52 |
| Pitch Bend +2 semitones (full up) | 293.1352 | 444.6 | 1.517 | -16.80 |

- Mod Wheel adds LFO vibrato through a VCA into the oscillator pitch and opens the filter by up to 8 semitones; centroid rises with the wheel and the pitch becomes modulated enough that `pmo-analyze` reports no steady f0.
- Expression scales a second VCA after the envelope; RMS drops 6.0 dB at 64, 12.0 dB at 32 with unchanged pitch and spectrum.
- Pitch Bend changes Pitch through Note In's default bend-to-pitch and the Pitch Bend Outlet additionally drives Filter Cutoff by up to 12 semitones. At +1 semitone the normalized centroid rises 11.4 % above centre, and at -1 semitone it falls 9.9 %, proving the non-pitch target moves.
- The wet Patch's f0 is null because the stereo Ensemble Chorus modulates pitch by more than 5 cents; the dry f0 is 261.6256 Hz (0.00 cents from C4).
