# LFO

A slow oscillator from -1 to 1 with six shapes: Sine, Triangle, Saw, Square, Sample and Hold, Smooth Random. `Phase` gives its position from 0 to 1, a phasor for Function, Table or Wavetable. A Rise at `Reset` starts it again at Phase Offset.

With Sync on Tempo and the host playing, the phase is computed from the host's beat instead of counted, so it stays on the grid after a jump in the song. A Reset leaves the grid until the host starts again. While the host is stopped it runs on at the last tempo.
