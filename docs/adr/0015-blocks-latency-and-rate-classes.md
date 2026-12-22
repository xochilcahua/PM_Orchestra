---
status: accepted
---

# Fixed blocks with one block of latency; internal rate chosen by class

**Amends ADR-0005 and ADR-0008.**

The Engine collects host input and events until one block is complete, renders it, and plays it while it collects the next one. This adds a constant latency of one block, 16 samples (0.33 ms at 48 kHz) by default, which is reported to the host. Output is then bit-identical whatever buffer sizes the host uses, which was confirmed in a prototype. Blocks are never split at events, because splitting would change the delay of Feedback Cables and with it the pitch of loops.

- **Block size** (ADR-0008) is limited to powers of two: 1, 2, 4, 8, 16, 32 or 64.
- **Internal sample rate** (ADR-0005) is a class, eco, normal or high, giving the host rate times a power of two inside 22-24, 44-48 or 88-96 kHz. At the usual 44.1 or 48 kHz, normal needs no conversion. Other cases are chains of 2:1 half-band stages, which add a few samples of reported latency.
- **No v1 Module adds look-ahead latency.**

## Considered options

Rendering ahead with no latency, as Surge does, was rejected: events in the next host buffer would arrive too late. A fully independent fixed internal rate was rejected because it needs an arbitrary-ratio resampler and adds latency even in the default case.
