# Quantizer

Snaps incoming note numbers at In to the nearest note in the chosen Scale and Root, then adds Transpose. With Trigger uncabled it resists jitter by waiting until In moves more than 0.1 semitones closer to another scale note; with Trigger cabled it updates only on each pulse. Change pulses whenever Out moves to a new note.

Map Random's Out through Range to notes 48 to 72, cable it into Quantizer with Minor Pentatonic, and send Quantizer's Out to an Oscillator's Pitch Inlet (or Coarse knob set to 0 first) for musical lines.
