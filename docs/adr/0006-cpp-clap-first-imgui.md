---
status: accepted
---

# C++20, CLAP-first plugin with clap-wrapper and Dear ImGui

We write the plugin in C++20 directly against the CLAP API, use clap-wrapper (MIT) to produce VST3/AU/standalone builds, and draw the UI with Dear ImGui plus imgui-node-editor (both MIT) for the Patch Bay. This is the leanest stack, Linux-first, and CLAP gives us per-voice (polyphonic) modulation and note expressions, which we need for full MPE support. C++ also lets us reuse most existing engines (Mutable Instruments, STK, DaisySP, Surge sst-*, Airwindows) almost unchanged.

## Considered options

- JUCE: complete and mature, but heavy, and CLAP only arrives natively with JUCE 9.
- DPF: lean and Linux-friendly, but a smaller ecosystem and a second abstraction layer over CLAP.
- Rust (nice-plug): would mean rewriting every reused engine.

## Consequences

We own the plumbing a framework would otherwise give us (parameters, state, GUI window hosting, threading). These are still open design questions.
