---
status: accepted
---

# Voice lifetime: silence ends a Voice, stealing reuses its Lane at once

**Amends ADR-0005, ADR-0009 and ADR-0010.**

- **A Voice ends** when its gate is low and the signal at every Voice boundary has stayed within a -90 dBFS peak-to-peak band for 50 ms. Delay-like Modules can ask for a longer wait. Voice Mix has a **Max Tail** Parameter (default 20 s) after which a released Voice is stopped, so drones end. A Resonator that rings after note-off therefore keeps its Voice exactly as long as it sounds.
- **Stealing and choke** reuse the Lane at once. A 2 ms correction, which continues the old Lane's last value and slope, is added at each boundary (amended 2026-12-25: the slope is followed only as far as the fade stays within 1 dB of the Voice's own recent peak, because a full 2 ms of a saw jump or a high sine reached 71 times that peak at 48 kHz and 142 times at 96 kHz), so no spare Lanes or delayed notes are needed. Voice allocation and stealing order come from `sst-voicemanager` (MIT).
- **The Engine owns the notes** (amended 2026-12-21). It keeps one list of every note that is down, held by the pedal or still sounding, and it decides mono, legato, note priority, the pedal and which note an off, choke or Note Expression addresses. `sst-voicemanager` runs in poly mode only and is vendored unmodified. Before this, mono and legato came from `sst-voicemanager`; two audits (#58) found lost and stuck notes there that upstream still has, and live mode switches (#37) need such a list anyway.
- **Which Modules run per Voice** (refines ADR-0009): those reached from Note In without passing a Voice Mix, plus any Module whose Cables lead only to per-Voice Modules or a Voice Mix. A source that also feeds once-per-Patch Modules, such as an LFO shared by a filter and the reverb, runs once and is broadcast.
- **Polyphony** (ADR-0005) is 1 to 128.
- **Keeping state across edits** (ADR-0010): a change of Polyphony, block size or sample rate rebuilds every Module instance and ends all Voices, because those settings size every buffer.
