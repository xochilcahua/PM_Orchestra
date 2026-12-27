# Segments

Multi-stage envelope with 2 to 8 drawn points, each with its own time, level and curve shape. On Gate Rise, segment 1 starts from the higher of the current level and point 0's velocity-scaled level, so a non-zero first point plays its decay from that level and retriggering above it stays click-free. Mode chooses One-Shot (plays to the end), Sustain (holds while Gate is high) or Loop (cycles between the loop points while Gate is high); Rate scales the speed and Velocity scales the height.

Cable Note In's Gate and Velocity into Segments in Loop mode, then send Out to a Filter's Cutoff knob for rhythmic movement while a key is held.
