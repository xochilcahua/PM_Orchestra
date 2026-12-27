---
status: accepted
---

# Modularity first: building-block Modules, combined only where nothing is lost

ADR-0002 allows a Module only if it makes a sound the existing set cannot. That rule keeps out the small parts from which people build their own: arithmetic, logic, timing, control shaping. Version 2 adds them.

**Amendment to ADR-0002.** Modularity comes first, a short Module list second. The aim is still the most sounds from the fewest Modules, but never by taking away a connection people could have patched themselves.

- A Module may be added as a **building block**: one small function that people need to build a Patch and cannot reach with the existing set.
- **When functions share a Module.** Only when they are alternatives for the same place in a Patch: same Inlets, same Outlets, one used at a time, chosen with `Model`. Multiply and divide pass.
- **When they must stay apart.** When one would feed the other. The step between them is a Cable, and people must be able to change it. Gate delay and Gate length fail, so they are two Modules.
- **Large instruments are Patches, not Modules.** An FM synth is several Operators cabled together. A ready-made one ships as a Patch that can be opened and changed.
- The exception is a loop that must be exact to the sample (ADR-0008), such as a string. It stays inside one Module, with Inlets and Outlets at every point where that is possible.
- A function that an existing Module already does well is not added again. The Module list says where to find it.
- Code is taken from our Modules first, then from sources whose licence allows it (ADR-0003). Shared parts move to `core/include/pmo/dsp/`, and the Module they came from must stay bit-identical.
- Two Modules that do the same job are still rejected.

## Considered options

One Module per function, as in Pure Data, was rejected: add, multiply and divide as three Modules lengthen the list and open no new Patch. Fewest Modules above all was rejected by the human on 2026-12-23: it hides connections.

## Consequences

- Patches built from blocks cost more than one Module that does the same work, because each block has its own overhead.
- A loop made with Cables is one block late (ADR-0008), so sample-exact loops stay inside one Module, such as Comb or String.
- Messages, lists, files and networking are not covered: Cables carry signals only (ADR-0007).
- Note Modules need notes to travel inside a Patch, which Cables cannot do today. That needs its own ADR first.
