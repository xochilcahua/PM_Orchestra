---
status: accepted
---

# Built-in safety: Voice Guard, Safety Limiter, non-finite scrub

Resonant physical models blow up, and the community reports spikes from exactly the engines we borrow. Three safety stages are part of the Engine, not Modules the user must remember to add:

1. **Voice Guard**, at every Voice boundary: a Voice that produces NaN or infinity is silenced and its Lane reset. Test builds report it.
2. **Non-finite scrub** on Feedback Cables: non-finite values become zero as the block is handed on.
3. **Safety Limiter**, in Audio Out, on by default: a zero-latency peak limiter followed by a hard clamp, checking for non-finite values first. It is based on stmlib's limiter with `SoftClip`; stmlib's `SoftLimit` is not a limiter (it grows past ±3).

The Safety Limiter can be turned off per Patch, but never by default.
