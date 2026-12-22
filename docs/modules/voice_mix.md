# Voice Mix

The boundary between per-Voice processing and once-per-Patch processing. Inlets are `left` (Left), `right` (Right, copies Left when uncabled) and `pan` (Pan). Outlets are `left` (Left) and `right` (Right). One Parameter, `max_tail` (Max Tail), is in Seconds from 0 to 60, default 20.

With Note In in the Patch, the Engine emits a Boundary operation instead of running the Module: it applies the equal-power pan law in `pmo/dsp/pan.h` to each active Lane's Pan, multiplies Left and Right by those gains, and adds the active Lanes in ascending Lane order into the four equal lanes of the once-per-Patch Outlets. A once-per-Patch signal entering an Inlet is broadcast from its lane 0. The Voice lifetime rule sees the pre-Pan Left and Right signals, so panning does not move the silence threshold. `max_tail` is read in the same block; the largest value among Voice Mix nodes ends a released Voice after note-off plus Max Tail using the click correction.

With no Note In the whole Patch runs once, and the Module process is the same per-Lane pan and multiply for Left and Right. The standalone Module is scalar; it has no state and its Lane reset is empty. Its CPU cost is one pan law and two multiplies per frame.
