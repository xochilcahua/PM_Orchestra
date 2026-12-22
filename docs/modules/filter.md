# Filter

Resonance 0 to 1 maps exponentially to Q from 0.7071 to 12.

Slope 24 dB cascades two identical sections. For Low-pass, High-pass, Band-pass, Notch, Peak and All-pass each section uses the square root of Q, so the cascade peak at Cutoff equals the 12 dB peak. For Bell and the shelves each section uses half the Gain in dB and Q unchanged, so total peak Gain is unchanged.

The LP, BP and HP Outlets follow the Slope cascade with the plain Q mapping, independent of Response and Gain. Response and Slope are Choices: the SIMD form reads them from lane 0 of the Lane Group.

Coefficients are computed per sample while any of Cutoff, Resonance or Gain is not steady, and once per block while all are steady. A Lane reset clears only that Lane's filter state; the Response and Slope cache belongs to the whole Lane Group and is not invalidated.
