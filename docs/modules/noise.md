# Noise

One Module for every kind of noise. `Color` fades between white, pink, brown and violet in that order. `Density` above 0 turns the noise into single grains, up to a dense crackle. `Rate`, or Pulses at `Clock`, holds each value until the next, which gives pitched digital noise.

Each Voice has its own random numbers, drawn from the Patch's seed and the `Seed` Parameter, so a render repeats exactly.
