# Gate Delay

Delays every gate arriving at In by Time seconds while keeping its original length and edge order (up to 256 pending edges per Voice). Setting Time to 0 passes the gate straight through in the same frame.

Patch Rhythm's Hit into both a dry Strike Gate and a Gate Delay set to 0.12 s feeding a second Strike Gate at lower level for a crisp slapback flam.

A gate that comes from the note itself is always heard, however short the note. A gate made by a Clock, LFO or Random is not waited for: when the note has ended and its sound has died away, the Voice ends, also if a delayed gate was still to come.
