# Gallery

Playable Patches, one folder per Patch: `patch.json`, `notes.txt`, `description.txt`, and for Audio In Patches a mono `input.wav` under five seconds made by `gallery/make_input.py`. Each Patch has a name, author `PM Orchestra`, tags, one line of notes, and 4 to 8 grouped Exposed Controls.

The 44 Patches are the factory presets. The first tag is the category:

- **bass**: Growl Bass (`growl_bass`), Reese Current (`reese_current`), Rubber Bass (`rubber_bass`)
- **drones**: Bowed Bowl (`bowed_bowl`), Slow Machinery (`slow_machinery`), Wind Harp (`wind_harp`)
- **drums**: Deep Kick and Toms (`deep_toms`), Snare Drum Physics (`drum_kit`), Metal Works (`metal_works`), Shaker Roll (`shaker`)
- **effects**: Audio In FX Chain (`effects_on_audio_in`), Spiral Echo (`spiral_echo`), Sympathetic Strings (`sympathetic_strings`), Talking Pump (`talking_pump`)
- **generative**: Acid Line (`acid_line`), Clockwork (`clockwork`), Dice and Steps (`dice_and_steps`), Glass Rain (`glass_rain`), Groove Machine (`groove_machine`), Harmonic Fireflies (`harmonic_fireflies`)
- **keys**: Additive Organ (`additive_organ`), Auto-Wah Clav (`auto_wah_clav`), Dub Chord Echo (`dub_chord`), FM Electric Keys (`fm_keys`), Worn Tape Keys (`worn_tape_keys`)
- **leads**: Expressive Lead (`expressive_lead`), Robot Vowels (`robot_vowels`), Sync Razor (`sync_razor`)
- **mallets**: Struck Bell (`bell`), Buzzing Kalimba (`buzzing_kalimba`), Marimba Mallet (`mallet`), Ring Gongs (`ring_gongs`)
- **pads**: Gated Cathedral (`gated_cathedral`), Glacier (`glacier`), Subtractive Pad (`subtractive_pad`), Vowel Choir (`vowel_choir`), Morphing Wavetable (`wavetable`)
- **pluck**: Building Blocks (`building_blocks`), Plucked Wire (`plucked_wire`)
- **sequence**: Drawn Steps (`drawn_steps`)
- **strings**: Plucked Strings (`plucked`)
- **winds**: Brass Section (`brass`), Flute Wind (`flute`), Reed Wind (`reed`)

Together they use every built Module. `plucked_wire` plays String; `bowed_bowl` rubs a Modal bowl with Noise.

How the Patches are cabled:

- One Cable per Inlet. Where two signals meet there is a Mixer with a name that says what it adds, and `test_gallery` refuses a second Cable at one target.
- An ADSR goes to a VCA's Gain or a filter's Cutoff. Where it excites a physical model instead, as in `flute` and `reed`, it is the breath of the player.
- Step patterns are Wavetables with Quality at Raw, read by the Phase of a tempo-synced LFO: `acid_line`, `groove_machine`, `gated_cathedral`, `robot_vowels`, `talking_pump`. `harmonic_fireflies` and `glass_rain` pick a step at random with Sample & Hold.
- `dub_chord` and `spiral_echo` build their echo from a Feedback Cable.
- Modules stand on the 24 px grid from left to right, with room for the expanded boxes; effects may continue in a second row below.

Stored render hashes live in `gallery/hashes.txt`. Regenerate them with one command:

```
build/rel/tests/test_gallery --update-hashes
```

The evidence renders, analysis JSON and spectrograms are under `evidence/53/gallery/`; the loudness table is `evidence/53/gallery.md`, the repeated-note, chord, velocity and release checks are `evidence/53/behaviour.md`, and the limiter on/off comparison is `evidence/53/limiter.md`.

Levels: the Safety Limiter is on in every Patch, and the gain is set so that it has little to do. With the limiter off, 1, 4 and 8 notes at full velocity stay below 0 dBFS in the low, middle and high registers, and 16 notes from C2 to C7 stay below +3 dBFS. With it on, 16 notes stay at or below 0 dBFS. One C4 at velocity 0.8 is between -27.5 and -21 LUFS (drums: from -31). `test_gallery` checks all of this, and the older limits at velocity 100 and 120 too.
