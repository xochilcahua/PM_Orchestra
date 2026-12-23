# Gallery

Playable Patches, one folder per Patch: `patch.json`, `notes.txt`, `description.txt`, and for Audio In Patches a mono `input.wav` under five seconds made by `gallery/make_input.py`. Each Patch has a name, author `PM Orchestra`, tags, one line of notes, and 4 to 8 grouped Exposed Controls.

Covered categories: physical modeling (Modal plucked string, mallet and bell; Particles shaker; Blown reed, flute and brass; Modal plus Particles drum kit), subtractive analog pad, an expressive analog lead using Mod Wheel, Expression and Pitch Bend, wavetable, FM keys, additive organ, and effects on Audio In.

Bowed is out because it needs String; String is parked outside the build in `parked/string/`. No Patch uses String. The String plucked Patch is out for the same reason; `plucked` here uses Modal with Strike.

Stored render hashes live in `gallery/hashes.txt`. Regenerate them with one command:

```
build/oc/tests/test_gallery --update-hashes
```

The evidence renders, analysis JSON and spectrograms are under `evidence/53/gallery/`; the loudness table is `evidence/53/gallery.md`, the repeated-note, chord, velocity and release checks are `evidence/53/behaviour.md`, and the limiter on/off comparison is `evidence/53/limiter.md`.

Sustained Patches sit at -22.00 dBFS RMS while playing; struck Patches are lower where needed. `test_gallery` checks that a four-note chord at velocity 100 peaks at or below -1 dBFS, at velocity 120 at or below +1 dBFS, and a single velocity-120 note below -1 dBFS, all with the Safety Limiter off.
