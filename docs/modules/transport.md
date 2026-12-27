# Transport

Reads the host's playback state into four Outlets: Tempo in beats per minute, song position in Beat, position within the current beat at Beat Phase (0 to below 1), and Playing (1 while running, 0 when stopped). It has no Inlets or Parameters and gives the same values in every Voice.

Cable Beat Phase into Range (0 to 1 mapped to 50 to 90) and on to a Filter's Cutoff for a beat-synced sweep, or use Playing to open a VCA only while the host runs.
