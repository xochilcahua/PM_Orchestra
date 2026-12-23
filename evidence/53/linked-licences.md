# Linked licence list

Every third-party component compiled or linked into the built plugin binaries (macOS CLAP, VST3, AUv2 and standalone; Linux CLAP, VST3 and standalone) is listed below from the build files and checked against `THIRD_PARTY.md`. `scripts/third-party-audit` passes on this tree (`evidence/53/third-party-audit.txt`). All listed licences are compatible with GPL-3.0-or-later for this use. System frameworks (Cocoa, OpenGL, CoreVideo, Foundation, AudioToolbox, CoreMIDI, AVFoundation, QuartzCore, CoreAudio, AppKit) and the C++ runtime are OS libraries, not third-party project code.

## Linked libraries and data

| Component | Licence | Used by | Build evidence | `THIRD_PARTY.md` |
|---|---|---|---|---|
| CLAP headers | MIT | all formats | `shell/CMakeLists.txt` FetchContent `clap` pinned `195b42a004144fab0b3cf95e9c067187d15365b7` | CLAP headers row, pinned commit |
| clap-wrapper | MIT | CLAP entry, VST3, AUv2, standalone | `shell/CMakeLists.txt` FetchContent `clap_wrapper` pinned `c3a2531a5e66572b4246fc64271e2103d0de37bb` | clap-wrapper row, pinned commit |
| VST3 SDK | MIT (3.8) | VST3 (`libbase-sdk-vst3.a`) | `shell/CMakeLists.txt` FetchContent `vst3sdk` pinned `9fad9770f2ae8542ab1a548a68c1ad1ac690abe0` | VST3 SDK row, pinned commit |
| AudioUnitSDK | Apache-2.0 | AUv2 (`libbase-sdk-auv2.a`) | `shell/CMakeLists.txt` calls clap-wrapper `guarantee_auv2sdk`; `base_sdks.cmake` pin checked for `AudioUnitSDK-1.1.0` | AudioUnitSDK row |
| fmt | MIT | clap-wrapper (`wrapasvst3.cpp`, logging) | clap-wrapper `libs/fmt`, include path in shared detail | fmt row |
| PreSonus plugin extensions | public domain | VST3 wrapper (`wrapasvst3.h` includes `presonus-plugin-extensions/ipslgainreduction.h`) | clap-wrapper `libs/psl` | PreSonus plugin extensions row |
| RtAudio | MIT-like | Linux standalone when PipeWire and JACK headers are absent (CI package set omits both) | clap-wrapper `guarantee_rtaudio` in `wrap_standalone.cmake` | RtAudio row |
| Dear ImGui | MIT | GUI in all plugin formats and standalone (`libpmo_imgui.a`, `libpmo_imgui_opengl3.a`) | `shell/gui_harness/CMakeLists.txt`, `third_party/imgui` | Dear ImGui row |
| imgui-node-editor | MIT | Patch Bay GUI (`libpmo_node_editor.a`) | `shell/gui_harness/CMakeLists.txt`, `third_party/imgui-node-editor` | imgui-node-editor row |
| pugl | ISC | plugin window and OpenGL context (`libpmo_pugl.a`) | `shell/gui/CMakeLists.txt`, `third_party/pugl` | pugl row |
| stb_image, stb_image_write | MIT or public domain | GUI harness and analysis (`libpmo_stb_image_write.a`, `third_party/stb_image` include) | `shell/gui_harness/CMakeLists.txt`, `tools/analyze/CMakeLists.txt`; listed in every plugin link | stb_image_write, stb_image row |
| IBM Plex Sans and IBM Plex Mono | SIL Open Font License 1.1 | embedded UI fonts (`libpmo_tad.a` generated `tad_fonts_data.cpp`) | `shell/ui/tad/CMakeLists.txt` embeds `shell/ui/fonts/IBMPlex*.ttf`; `OFL.txt` beside them | IBM Plex Sans and IBM Plex Mono row |
| SIMDe | MIT | core SIMD fallback on non-x86 (`libpmo_core.a`) | root `CMakeLists.txt`, `third_party/simde` | SIMDe row |
| nlohmann/json | MIT | Patch JSON and Module data (`libpmo_core.a`) | root `CMakeLists.txt`, `third_party/nlohmann_json` | nlohmann/json row |
| ReaderWriterQueue | Simplified BSD (zlib part in `atomicops.h`) | Engine queues (`libpmo_core.a`) | root `CMakeLists.txt`, `third_party/readerwriterqueue` | ReaderWriterQueue row |
| sst-voicemanager | MIT | Voice allocation (`libpmo_core.a`) | root `CMakeLists.txt`, `third_party/sst-voicemanager` | sst-voicemanager row |
| sst-cpputils | MIT | headers used by sst-voicemanager (`libpmo_core.a`) | root `CMakeLists.txt`, `third_party/sst-cpputils` | sst-cpputils row |
| sst-basic-blocks | GPL-3.0-or-later (HilbertTransform also MIT) | PinkNoise vendored header in Noise; ported Hilbert/quadrature code in Frequency Shifter | `third_party/sst-basic-blocks`; `modules/noise/noise.h`, `modules/freq_shifter/freq_shifter.h` | sst-basic-blocks row |
| pocketfft | BSD-3-Clause | Wavetable Mip Level builder and analysis in plugin's linked tools | `modules/CMakeLists.txt` include path for Wavetable; `tools/analyze/CMakeLists.txt` | pocketfft row |
| AKWF-FREE waveforms | CC0-1.0 | factory Wavetable data compiled into Wavetable module | `third_party/akwf`, generated `wavetable_factory.cpp` built into `pmo_modules_wavetable` | Adventure Kid Waveforms row |
| eurorack (Plaits, Elements, Rings) | MIT | ported code in Noise, Analog Osc, Operator, Additive, Wavetable, Chorus, Strike, Modal | module headers carry upstream notices | eurorack row |
| vital | GPL-3.0-or-later | ported code in Analog Filter, Compressor, Delay, Drive, Operator, Phaser, Wavetable | module headers carry Vital notices | vital row |
| DaisySP | MIT | ported code in Analog Filter, Chorus | `DAISYSP_LICENSE` beside those modules | DaisySP row |
| sst-filters | GPL-3.0-or-later (CytomicSVF also MIT) | core SVF and half-band filter, Analog Filter K35 | `core/include/pmo/dsp/svf.h`, `halfband.h`, `modules/analog_filter/analog_filter.h` | sst-filters row |
| sst-effects | GPL-3.0-or-later | Frequency Shifter and Reverb Space | `modules/freq_shifter/`, `modules/reverb/` | sst-effects row |
| sst-waveshapers | GPL-3.0-or-later | Drive waveshaper antiderivatives and headers | `modules/drive/drive.h` | sst-waveshapers row |
| stmlib | MIT | safety limiter core; PolyBLEP in Analog Osc | `core/include/pmo/dsp/safety_limiter.h`, `modules/analog_osc/analog_osc.h` | stmlib row |
| STK | MIT-style | mode-table data in core; ported code in Strike, Particles, Blown | `core/modetable/tables/STK_LICENSE`, `modules/blown/STK_LICENSE.txt`, `modules/particles/STK_LICENSE` | STK row |
| airwindows | MIT | Reverb Vast (Galactic3 port) | `modules/reverb/AIRWINDOWS_LICENSE` | airwindows row |
| Faust libraries | LGPL-2.1-or-later with `physmodels.lib` exception | vowel mode-table data in core (`vowel_*.json`); no Faust code | `core/modetable/tables/`, ADR-0012 | Faust libraries row |

## Build-only and reference-only entries

- doctest (MIT) is linked only into test executables, not the plugin binaries; it is in `THIRD_PARTY.md`.
- RtMidi (MIT-like) is an optional clap-wrapper standalone backend; it is not linked on macOS and the Linux CI configuration uses the ALSA sequencer backend without RtMidi. It is in `THIRD_PARTY.md`.
- Surge, VCV Fundamental, Odin 2, SDT and ripplerx are reference-only in `THIRD_PARTY.md`; no code from them is compiled or linked.
- All 37 `THIRD_PARTY.md` entries are audited by `scripts/third-party-audit`; no missing row was found.
