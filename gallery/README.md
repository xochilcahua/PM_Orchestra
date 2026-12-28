# Gallery

Playable Patches, one folder per Patch: `patch.json`, `notes.txt`, `description.txt`, and for Audio In Patches a mono `input.wav` under five seconds made by `gallery/make_input.py`. Each Patch has a name, author `PM Orchestra`, tags, one line of notes, and 4 to 8 grouped Exposed Controls.

The 67 Patches are the factory presets. All were named by ear, without knowing what they were made for. Where a preset was reworked, the original stays beside it, until the best of each pair is chosen in version 2.

| Category | Name | Folder | Earlier name | Version |
|---|---|---|---|---|
| bass | Dark Throb Bass | `growl_bass` | Growl Bass | original |
| bass | Grit Acid Bass | `rubber_bass` | Rubber Bass | original |
| bass | Growl Buzz Bass | `reese_current` | Reese Current | original |
| bass | Muffled Sub Pulse | `deep_bass` |  | new |
| drones | Bright Wind Harp | `wind_harp` | Wind Harp | original |
| drones | Dark Wind Harp | `dark_wind_harp` | Wind Harp | reworked |
| drones | Glass Choir Drone | `bowed_bowl` | Bowed Bowl | original |
| drones | Slow Machine Drone | `slow_machinery` | Slow Machinery | original |
| drums | Bright Snare Roll | `drum_kit` | Snare Drum Physics | original |
| drums | Bright Steel Bells | `bright_steel_bells` | Metal Works | reworked |
| drums | Brushed Noise Loop | `brushed_noise_loop` | Shaker Roll | reworked |
| drums | Chatter Noise Gate | `shaker` | Shaker Roll | original |
| drums | Clang FM Chimes | `metal_works` | Metal Works | original |
| drums | Crisp Synth Kit | `percussion_kit` |  | new |
| drums | Deep Woody Snare | `deep_woody_snare` | Snare Drum Physics | reworked |
| drums | Hollow Wood Conga | `deep_toms` | Deep Kick and Toms | original |
| effects | Giant Dark Reverb | `effects_on_audio_in` | Audio In FX Chain | original |
| effects | Guitar Pedalboard | `fx_rack` |  | new |
| effects | Metallic Ring Mod | `spiral_echo` | Spiral Echo | original |
| effects | Mix Master Chain | `master_bus` |  | new |
| effects | String Resonator | `sympathetic_strings` | Sympathetic Strings | original |
| effects | Stutter Shift Echo | `freak_box` |  | new |
| effects | Talking Wah Filter | `talking_pump` | Talking Pump | original |
| generative | Acid Pulse Bass | `acid_line` | Acid Line | original |
| generative | Bouncy Seq Bass | `bouncy_seq_bass` | Clockwork | reworked |
| generative | Dry Bleep Marimba | `clockwork` | Clockwork | original |
| generative | Random Pluck Jam | `chance_garden` |  | new |
| generative | Rubbery Bounce Bass | `drawn_steps` | Drawn Steps | original |
| generative | Shimmer Bell Pluck | `harmonic_fireflies` | Harmonic Fireflies | original |
| generative | Snappy Clav Pluck | `dice_and_steps` | Dice and Steps | original |
| generative | Tight Beat Loop | `groove_machine` | Groove Machine | original |
| generative | Twinkle Chime Arp | `glass_rain` | Glass Rain | original |
| keys | Bright Bell Keys | `bright_bell_keys` | FM Electric Keys | reworked |
| keys | Hollow Organ Tone | `additive_organ` | Additive Organ | original |
| keys | Reedy Synth Organ | `fm_keys` | FM Electric Keys | original |
| keys | Soft Bell Keys | `tine_piano` |  | new |
| keys | Squelch Sub Bass | `dub_chord` | Dub Chord Echo | original |
| keys | Vintage Muted Keys | `worn_tape_keys` | Worn Tape Keys | original |
| keys | Warm Rotary Organ | `warm_rotary_organ` | Additive Organ | reworked |
| keys | Woody Pulse Arp | `auto_wah_clav` | Auto-Wah Clav | original |
| leads | Glide Hollow Lead | `expressive_lead` | Expressive Lead | original |
| leads | Glide Saw Lead | `sync_razor` | Sync Razor | original |
| leads | Vowel Talk Lead | `robot_vowels` | Robot Vowels | original |
| mallets | Clean Wood Marimba | `clean_wood_marimba` | Marimba Mallet | reworked |
| mallets | Crystal Bowl Chord | `ring_gongs` | Ring Gongs | original |
| mallets | Deep Tubular Bell | `bell` | Struck Bell | original |
| mallets | Glassy Soft Vibes | `glassy_soft_vibes` | Struck Bell | reworked |
| mallets | Playful Glass Arp | `buzzing_kalimba` | Buzzing Kalimba | original |
| mallets | Soft Wood Vibes | `soft_wood_vibes` | Buzzing Kalimba | reworked |
| mallets | Warm Sine Chime | `mallet` | Marimba Mallet | original |
| pads | Bright Chorus Pad | `gated_cathedral` | Gated Cathedral | original |
| pads | Dark Choir Drone | `vowel_choir` | Vowel Choir | original |
| pads | Deep Sweep Pad | `glacier` | Glacier | original |
| pads | Mellow Brass Swell | `subtractive_pad` | Subtractive Pad | original |
| pads | Shifting Table | `wavetable` | Morphing Wavetable | original |
| pads | Warm Analog Pad | `drawn_shapes` |  | new |
| strings | Dry Banjo Pluck | `building_blocks` | Building Blocks | original |
| strings | Muted Nylon Pluck | `plucked_wire` | Plucked Wire | original |
| strings | Muted Soft Pluck | `plucked` | Plucked Strings | original |
| strings | Warm Chorus Pluck | `warm_chorus_pluck` | Plucked Strings | reworked |
| strings | Warm Harp Pluck | `warm_harp_pluck` | Plucked Wire | reworked |
| winds | Airy Pan Flute | `flute` | Flute Wind | original |
| winds | Nasal Reed Lead | `brass` | Brass Section | original |
| winds | Pure Wood Flute | `pure_wood_flute` | Flute Wind | reworked |
| winds | Retro Brass Pad | `retro_brass_pad` | Brass Section | reworked |
| winds | Thin Bowed Reed | `reed` | Reed Wind | original |
| winds | Velvet Soft Horn | `velvet_soft_horn` | Reed Wind | reworked |

Together they use every built Module. `clockwork`, `chance_garden`, `drawn_shapes`, `building_blocks`, `dice_and_steps` and `drawn_steps` show the Building Blocks; `percussion_kit` plays another drum on each key.

How the Patches are cabled:

- One Cable per Inlet. Where two signals meet there is a Mixer with a name that says what it adds, and `test_gallery` refuses a second Cable at one target.
- An ADSR goes to a VCA's Gain or a filter's Cutoff. Where it excites a physical model instead, as in `flute` and `reed`, it is the breath of the player.
- Step patterns are Wavetables with Quality at Raw, read by the Phase of a tempo-synced LFO: `acid_line`, `robot_vowels`. `harmonic_fireflies` and `glass_rain` pick a step at random with Sample & Hold.
- Max Tail of Voice Mix is 30 s, so that a long Release is heard to its end. Ten originals whose sound this would change keep a shorter one.
- The Control Bay draws the first Envelope and the first two LFOs, so none of their Parameters is an Exposed Control as well.
- `make_input.py` makes the guitar and drums that every Audio In Patch is tested with.
- Modules stand on the 24 px grid from left to right, with room for the expanded boxes; effects may continue in a second row below.

Stored render hashes live in `gallery/hashes.txt`. Regenerate them with one command:

```
build/rel/tests/test_gallery --update-hashes
```

The evidence renders, analysis JSON and spectrograms are under `evidence/53/gallery/`; the loudness table is `evidence/53/gallery.md`, the repeated-note, chord, velocity and release checks are `evidence/53/behaviour.md`, and the limiter on/off comparison is `evidence/53/limiter.md`.

Levels: the Safety Limiter is on in every Patch, and the gain is set so that it has little to do. With the limiter off, 1, 4 and 8 notes at full velocity stay below 0 dBFS in the low, middle and high registers, and 16 notes from C2 to C7 stay below +3 dBFS. With it on, 16 notes stay at or below 0 dBFS. One C4 at velocity 0.8 is between -27.5 and -21 LUFS (drums: from -31). `test_gallery` checks all of this, and the older limits at velocity 100 and 120 too.
