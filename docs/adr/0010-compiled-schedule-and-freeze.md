---
status: accepted
---

# Compiled schedule always, Freeze on demand, no JIT

Every edit rebuilds a flat, ordered Compiled Schedule off the audio thread: unconnected Modules are dropped and buffers are pre-allocated. It is swapped in at a block boundary, and unchanged Modules keep their state, so sound continues while editing. Later (v1.x), Freeze turns non-exposed Parameters into constants so that smoothing and modulation paths can be skipped. Whole-Patch code generation/JIT (as in Max gen~ or the Faust LLVM JIT) was rejected: embedding a compiler costs more complexity than it saves at our block sizes.

_Amended by ADR-0016: a change of Polyphony, block size or sample rate rebuilds every instance._
