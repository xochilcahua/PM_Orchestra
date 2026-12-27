# Statistics

Tracks the Average, Lowest or Highest value of In over the last Window seconds (1 ms to 1 s). Changing Window updates the reading right away.

Send a fast Noise or audio signal through Function set to Absolute first (a raw audio signal averages near 0), then into In with Average and a Window near 0.05 s, and cable Out to a Filter's Cutoff to follow the signal's level as a smooth control curve.
