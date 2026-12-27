# Filter

Resonance 0 to 1 maps exponentially to Q from 0.7071 to 12.

Slope 24 dB cascades two identical sections. For Low-pass, High-pass, Band-pass, Notch, Peak and All-pass each section uses the square root of Q, so the cascade peak at Cutoff equals the 12 dB peak. For Bell and the shelves each section uses half the Gain in dB and Q unchanged, so total peak Gain is unchanged.

The LP, BP and HP Outlets follow the Slope cascade with the plain Q mapping, independent of Response and Gain. Response and Slope are Choices: the SIMD form reads them from lane 0 of the Lane Group.

Coefficients are computed per sample while any of Cutoff, Resonance or Gain is not steady, and once per block while all are steady. A Lane reset clears only that Lane's filter state; the Response and Slope cache belongs to the whole Lane Group and is not invalidated.

Cutoff runs to note 135 (19.9 kHz). At full Resonance with full-band noise, a still or slowly moving Cutoff up to 135 is at most 3.5 dB louder than up to 127: at a fixed Q the band is wider higher up (2 dB over 8 semitones), and one noise run scatters by about 1.5 dB. When Cutoff moves at audio rate the peak rises steadily with the top of the movement, from 103 to 135, and is up to 4 dB higher at 135 than at 127. The filter stays stable: ringing dies within half a second when the input stops, at every Response, Slope and rate.
