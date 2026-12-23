# Test host equals render and Patch state reloads

`pmo-testhost` loaded every gallery Patch as plugin state through the built CLAP bundle, rendered the stored note script (and stored input WAV for `effects_on_audio_in`) at 48 kHz, 4 s, tempo 120, host buffer 17, saved its state back and reloaded it, then rendered to WAV. Every host WAV SHA-256 equals the stored render hash from `gallery/hashes.txt` (and `test_gallery` separately checks host output against `pmo-render` byte for byte and canonical state against the Patch JSON). Hashes and byte checks are in `evidence/53/testhost.json`; the first `test_gallery` log rows are in `evidence/53/gallery-state.json`.

| Patch | Host/render SHA-256 | State reload byte-identical to Patch JSON |
|---|---|---|
| additive_organ | 7cfe3107111a3f32c3451df45cfc76610829a1d367757ee4ec6f02f11f4b3001 | yes |
| bell | 8467000eea037af196bd8b2f05ec4773372f1abfffae5f4566b6e6ed6df7ba22 | yes |
| brass | ca7f80a9199211523ed2b8fef1bf1ee3676c054be6f8051612a9c7a441eec7b1 | yes |
| drum_kit | 4c048f5c0a6707a72d0128dc2cb80df7649a1647b8cce442010ff37872e6a1a3 | yes |
| effects_on_audio_in | d8b060863ceea955c82d4cf41ece9b86a7fb268c795ac8529745dc59f20caa81 | yes |
| expressive_lead | f64cca5eee60c0f3e4d346327864a8b00c5f6ac204068bfcd6b4a879af0c81d2 | yes |
| flute | 9d697e63450772eb73575ce893ba9d8569a12ce3dfdc5859bd1bfa9216aea4f2 | yes |
| fm_keys | 7a426fe8585e6a78568c5a46b3dfddbfc5f1412bebfd05183c7ec34b118a46f0 | yes |
| mallet | ecf7cdc90f0aba28b997036310dafc080dedbe3d2f259ff5ff246659f52108ca | yes |
| plucked | f581e03dea3bece1b65b91440c7684afb54ad433b31e143928a2bbc30b61b1a4 | yes |
| reed | 73acc23e148120bdacc88e7b4e0efd171efaf32933784808cc1aaf0108667993 | yes |
| shaker | 6d0b65ca30a6bcb24679e5bf6b10b489e05ad4b824699a4947fcf60efad5040e | yes |
| subtractive_pad | a1cf1c15876e34fa524292d07072d4637d026bc045f444174685f0c5301c89d4 | yes |
| wavetable | e14c836858f9724124da70d1d85f7b9e7944f398ab2d8bd295489180db663b67 | yes |
