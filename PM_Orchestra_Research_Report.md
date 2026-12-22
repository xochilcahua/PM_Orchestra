# Physical Modeling Orchestra — Research Report

*Survey of physical-modeling (PM) synthesis: theory, papers, open-source code, commercial and hardware instruments, plus the conventional synth/FX layer. It is meant as input to a design grilling session.*

Date: 2026-12-12
Status: research only. No design decisions have been made yet; section 10 lists the questions that need answers.

---

## 0. Executive summary

1. **About five primitives cover almost the whole field.** Nearly every PM synth on the market, open or closed, is built from the same few parts:
   - a **fractional delay-line loop** with a loop filter (waveguide / Karplus-Strong);
   - a **bank of 2-pole resonators** (modal synthesis);
   - a small set of **exciters** (impulse, noise, mallet, pluck, bow, breath, particles, audio/sample);
   - a few **memoryless nonlinear junctions** (reed, bow friction, jet, lip, hammer, clipper);
   - a **body/radiator stage** (more modes, a biquad EQ, or a convolution/IR).

   They are wired in the McIntyre–Schumacher–Woodhouse "exciter ↔ resonator" loop. Chromaphone, Collision, Corpus, Tension, Objekt, Pigments' Modal engine, Kaivo, Rings, Elements, Plaits' PM engines, the STK instruments, Faust's `physmodels.lib`, RipplerX, Resonarium, Korg STR-1 and the Surge String oscillator are all combinations of these parts.
2. **Leanness comes from treating models as data rather than code.** A "marimba", "glockenspiel", "tom" or "bell" is a mode table plus an exciter preset feeding the same resonator kernel. A "guitar", "harp", "koto" or "sitar" is the same string loop with different damping, dispersion, pluck position and bridge nonlinearity. Each new instrument then costs a table and a preset, not a class.
3. **What is out of reach, or not worth the effort:**
   - Pianoteq-grade pianos and SWAM- or Yamaha-VL-grade expressive winds and strings. Their quality comes from years of measurement and voicing, not from a different algorithm.
   - 2D/3D waveguide meshes, run-time FEM, 3D room FDTD, and neural or differentiable models. These are research tools, too expensive, or both.
   - The big mass-spring and FDTD worlds (Anukari, NESS) are possible, but they cost a lot of CPU for a niche.
4. **Licensing decides which code you can reuse, so settle it first.**
   - **Closed-source or commercial plugin:** use the permissive code. That is Mutable Instruments (STM32 code, MIT), STK (MIT-style), DaisySP (MIT; its LGPL parts were split into a separate repo), Soundpipe (MIT), Faust libraries (LGPL with an explicit exception for generated code), Airwindows (MIT), CloudSeed (MIT), Signalsmith DSP (MIT), and the VST3 SDK (MIT since 3.8).
   - **GPL3 plugin:** you can also take code from Surge XT, RipplerX, Sapphire, SDT and Vital.
5. **Two lean implementation routes:**
   - **(a) Faust-first:** write instruments and FX in Faust and compile them to C++ inside a thin plugin shell. This gives the least hand-written DSP code.
   - **(b) A small hand-written C++ kernel** of ports from Mutable/STK/DaisySP, with Faust (or Airwindows/CloudSeed) for the FX.

   A hybrid is probably the sweet spot: C++ for the run-time-flexible voice core, Faust for static-topology filters and FX. Expect roughly 4–7k lines of DSP for a broad v1. **The UI, preset system and modulation system will likely be bigger than the DSP.**

---

## 1. Scope and method

- **Sources covered:**
  - Foundational and survey literature: JOS's *PASP*; Välimäki et al. 2006; Bilbao's NESS papers; the 2026 "Four Decades of Digital Waveguides" review.
  - Specific technique papers.
  - Open-source libraries and plugins.
  - Commercial software, hardware instruments, plugin frameworks, and conventional DSP sources.
- **Measured code size:** I cloned the main permissive repositories and counted non-blank, non-`//` lines. This gives real effort anchors (see appendix A). STK counts include large Doxygen comment blocks, so its actual code is smaller than shown.
- **Not tested:** CPU or sound quality, by ear or by benchmark. Quality judgments come from reviews, papers and the projects' own claims.
- **"Exhaustive" means exhaustive at the level of techniques and families.** Every one-off academic prototype is not listed individually. The field is well summarized by about 30 key papers and about 25 key code bases, and the rest are variations on them.

---

## 2. Technique families: what exists and what each is good for

| # | Technique | Models well | CPU | Code effort | Quality ceiling (practical) | Verdict |
|---|---|---|---|---|---|---|
| 1 | **Karplus-Strong / Extended KS** (1983) | Plucked strings, harp, koto, bass, "drum" variant | Very low | Very low (~50–250 LOC) | Good for plucks; synthetic for sustain | **Core** |
| 2 | **Digital waveguides (1D)** + scattering junctions + nonlinear excitation | Strings (pluck/strike/bow), bores (clarinet, flute, brass, sax), vocal tract, comb-type resonators, reverbs | Low | Low–medium | Very expressive; realism takes heavy tuning | **Core** |
| 3 | **Commuted synthesis** (body/soundboard IR folded into the excitation) | Guitar, violin, piano at high quality and low cost | Low (plus table memory) | Low code, needs IR assets | High for plucked/struck LTI cases | **Tier A** |
| 4 | **Modal synthesis** (bank of damped 2-pole resonators, mode tables) | Bars, marimba/vibes/glock, plates, membranes, bells, bowls, tubes, bodies, impacts, Foley | Low–medium (scales with modes) | Low (~150–500 LOC) | Excellent for percussion and objects; weak for bowing/nonlinear coupling | **Core** |
| 5 | **Banded waveguides** (Essl & Cook 1999) | Bowed bars, glass harmonica, Tibetan bowls, tabla | Low–medium | Medium (~400 LOC in STK) | Good; niche | Tier A/B |
| 6 | **PhISEM / stochastic particles** (Cook 1997) | Maracas, shakers, cabasa, guiro, rain, drips, footsteps | Very low | Low | Convincing for its domain | **Core** |
| 7 | **Kelly-Lochbaum tube / formant / FOF** | Voice, vowels, talking instruments (Pink Trombone) | Low | Low–medium | Characterful, not realistic singing | Tier A |
| 8 | **Mass-spring / mass-interaction** (CORDIS-ANIMA, pmpd, Faust `mi.lib`, Sapphire Elastika, Anukari) | Arbitrary invented structures, chaotic textures, spring reverbs | Medium–very high | Medium | Unique textures; hard to tune pitched instruments | Tier B |
| 9 | **Scanned synthesis** (Verplank/Mathews/Shaw 1999) | Slowly moving mass-spring network used as a wavetable | Low | Low | Pad and timbre animation | Tier B (cheap curiosity) |
| 10 | **2D/3D waveguide mesh** (Van Duyne & Smith 1993) | Membranes, plates, rooms | High | Medium | Dispersion error; usually no better than modal | **Skip** |
| 11 | **FDTD / finite difference** (Bilbao, NESS; dynamic grid, Willemsen) | Nonlinear strings, plates, gongs, collisions, brass, trombone slides, rooms | High–extreme | High (stability analysis) | Highest physical fidelity | Tier B for a 1D string only; otherwise skip |
| 12 | **Wave digital filters / port-Hamiltonian** | Analog circuits, hammers, guaranteed-passive nonlinear parts | Medium | Medium–high | Excellent for circuits | Optional (VA filters/drive only) |
| 13 | **FEM → modes, offline** (Modalys, mesh2faust) | Real geometry turned into a mode table | None at run time | Offline tool | As good as the mesh | Use offline only to generate tables |
| 14 | **Neural / differentiable PM** (DDSP, DMSP NeurIPS 2024, SAV-stable modal 2026) | Learned nonlinear strings, parameter estimation | High | High | Research | **Skip** (possibly offline fitting later) |

Notes per family:

- **KS / EKS.** Karplus and Strong found the plucked-string effect while experimenting with wavetables on an 8-bit microcomputer. JOS then recognized the filtered delay loop as the transfer function of an idealized string, and the extensions (tuning, brightness, dynamics) came via David Jaffe. The early patents have now expired.
- **Waveguides.** DWGs began in 1985–86 as a stable "construction kit" for lossless reverberators and were extended to strings and clarinet-type tubes, with nonlinear junctions to excite them. One primitive (a delay line with a fractional read) therefore serves strings, winds, combs, chorus, flanger, delay *and* reverb. That is the single biggest lever for a lean code base.
- **Commuted synthesis.** Because string and body are close to linear and time-invariant, their order can be swapped. The body's impulse response is convolved into a single excitation table, which replaces a filter of thousands of poles. Smith and Van Duyne extended this to the piano by replacing the nonlinear hammer with a commutable linear filter.
- **Modal and banded.** Banded waveguides exist because modal synthesis is efficient and realistic but drops the dynamics needed for bowing, while plain DWGs only suit 1D string-like systems. They cover bowed bars, tabla, glasses and bowls.
- **PhISEM.** Cook's insight was that particle collisions behave like decaying noise bursts. So exponentially decaying noise plus one or more 2-pole filters for the gourd resonances replaces an expensive particle simulation.
- **Mesh vs modal.** Gary Scavone's McGill course notes that 2D waveguide drums cost a lot of CPU and are often not significantly better than efficient modal synthesis. That is the main reason meshes are marked *Skip*.
- **FDTD.** The NESS papers state that PM is a very costly undertaking and that most practical techniques rely on simplifying assumptions (waveguides, modal). Willemsen's "dynamic grid" makes FDTD parameters smoothly time-varying (for example a trombone slide) and won a DAFx best-paper award; there is a real-time stiff-string implementation. This is the only FDTD item worth considering, as a late "luxury" string.

---

## 3. Condensed reading list (the papers that matter)

**Surveys (read these first)**

1. J.O. Smith III, *Physical Audio Signal Processing* (online book, CCRMA). The canonical reference for waveguides, commuted synthesis, piano, bowed strings and winds.
2. Välimäki, Pakarinen, Erkut, Karjalainen, "Discrete-time modelling of musical instruments," *Rep. Prog. Phys.* 69 (2006), 78 pp. Covers DWG, WDF, FDTD, K/W hybrids, nonlinear and time-varying cases.
3. Tablas de Paula, Smith, Välimäki, Reiss, "Four Decades of Digital Waveguides" (arXiv 2604.12878, April 2026). Reviews history, theory and modern use including machine learning, with **open-source browser demos**.
4. Bilbao et al., "Physical modeling, algorithms and sound synthesis: The NESS project," *CMJ* 43(2–3), 2019/2020. The FDTD state of the art.
5. J.O. Smith, "Virtual Acoustic Musical Instruments: Review and Update" (2010). Emphasizes playability and quality in real time at reasonable cost, which is exactly this project's criterion.
6. Bilbao, *Numerical Sound Synthesis* (Wiley 2009). FDTD textbook.
7. P. Cook, *Real Sound Synthesis for Interactive Applications* (2002). Practical modal, PhISEM and waveguide recipes, and the STK philosophy.

**Strings**

- Karplus & Strong, "Digital Synthesis of Plucked-String and Drum Timbres," *CMJ* 7(2), 1983.
- Jaffe & Smith, "Extensions of the Karplus-Strong Plucked-String Algorithm," *CMJ* 7(2), 1983.
- Karjalainen, Välimäki, Tolonen, "Plucked-string models: from KS to digital waveguides and beyond," *CMJ* 1998.
- Smith, "Efficient synthesis of stringed musical instruments" (commuted synthesis), ICMC 1993.
- Smith & Van Duyne, "Commuted piano synthesis"; Van Duyne & Smith, "Developments for the commuted piano," ICMC 1995.
- Bank, "Physically informed signal processing methods for piano sound synthesis: a research overview," *EURASIP JASP* 2003.
- McIntyre, Schumacher, Woodhouse, "On the oscillations of musical instruments," *JASA* 1983. The exciter–resonator paradigm.
- Rauhala & Välimäki, dispersion filter design for stiff strings. Tolonen, Välimäki, Karjalainen, tension-modulation pitch glide.
- Willemsen, Bilbao, Ducceschi, Serafin, "The Dynamic Grid," *JAES* 70(9), 2022; Willemsen & Serafin, real-time dynamic stiff string, DAFx 2022.

**Winds and voice**

- Smith, "Efficient simulation of the reed-bore and bow-string mechanisms," ICMC 1986.
- Cook, "TBone/HosePipe" brass and the STK Brass/Clarinet/Flute/Saxofony models; Scavone, register and tone-hole modelling.
- Kelly & Lochbaum vocal tract (1962); Pink Trombone (N. Thapen, MIT, 2017); FOF (Rodet).

**Percussion and objects**

- Adrien, "The missing link: modal synthesis" (1991); van den Doel & Pai, "Modal synthesis for vibrating objects."
- Essl & Cook, "Banded waveguides," ICMC 1999; Essl et al., *CMJ* 2004 companion articles.
- Cook, PhISEM (ICMC 1997; *CMJ* 1997).
- Rocchesso, Avanzini et al., *The Sounding Object* (2003), and Baldan, Delle Monache, Rocchesso, "The Sound Design Toolkit," *SoftwareX* 2017. Impact (Hunt-Crossley), friction, rolling, Foley.
- Michon et al., "Mesh2Faust," ICMC 2017 (mesh to modal model).

**Frameworks and other**

- Cadoz, Luciani, Florens, "CORDIS-ANIMA," *CMJ* 1993 (mass-interaction).
- Van Duyne & Smith, "The 2-D digital waveguide mesh," 1993.
- Verplank, Mathews, Shaw, scanned synthesis (1999–2000); Csound `scanu`/`scans`.
- Michon, Smith, Chafe, Wang, Wright, "The Faust Physical Modeling Library: a modular playground for the digital luthier," IFC 2018.
- Castagné & Cadoz, "10 criteria for evaluating physical modelling schemes," DAFx 2003.

**Recent and neural (for awareness, not implementation)**

- Lee et al., "Differentiable Modal Synthesis for Physical Modeling of Planar String Sound and Motion Simulation" (DMSP), NeurIPS 2024.
- Zheleznov, "Stable Differentiable Modal Synthesis for Learning Nonlinear Dynamics" (arXiv 2601.10453, 2026).
- Parker et al. (2022), RNN-based PM; Hayes et al. (2024), DDSP review.

---

## 4. Open-source projects (reuse candidates)

LOC is measured from fresh clones (non-blank, non-`//` lines) unless marked ≈.

| Project | License | What's in it (PM-relevant) | Measured size | Reuse value |
|---|---|---|---|---|
| **Mutable Instruments eurorack** (Rings, Elements, Plaits, Clouds) | **MIT** (STM32 code); AVR code is GPL3 | **Rings:** 64-mode SVF modal resonator, sympathetic strings, dispersive KS string, FM voice, string+reverb. **Elements:** exciter with 7 models (granular sample, sample, mallet, plectrum, particles, flow, noise), 64-mode resonator, string, tube, reverb. **Plaits:** 24 engines including modal (24 modes, SIMD-batched), inharmonic string, particle noise, analog/synthetic BD/SD/HH, speech (LPC/SAM), VA, FM, 6-op, wavetable, wave-terrain, chords, chiptune, string machine | Rings resonator 129, string 255; Elements exciter 317, resonator 202, string 258, tube 79; Plaits PM modal_voice 83, resonator 174, string 177; drums 132–190 each; **all Plaits DSP ≈11k** | ★★★★★ Best "greatest hits" reference: compact, battle-tested, permissive. Plaits is effectively the template for a lean multi-engine voice |
| **STK** (Cook & Scavone) | MIT-style | Plucked, StifKarp, Mandolin, Sitar, Guitar, Twang, Bowed, Clarinet, Flute, Brass, Saxofony, BlowBotl, BlowHole, Recorder, Whistle, ModalBar, BandedWG, Shakers (PhISEM), Mesh2D, VoicForm, Resonate, FM keys (Rhodey, Wurley, TubeBell…) | Each instrument ≈160–400 (with doc comments); Shakers 935 incl. presets; whole STK ≈37k | ★★★★★ Reference for every classic wind and bowed model |
| **Faust libraries** (`physmodels.lib`, `mi.lib`, `fds.lib`, `pinktrombone.lib`, `reverbs.lib`, `vaeffects.lib`, `filters.lib`, `oscillators.lib`, `noises.lib`, `wdmodels.lib`, `aanl.lib`) | LGPL-2.1 **with an exception**: generated code may be under any license. Some functions are STK-4.3/MIT | **pm:** ks, strings, bows, reeds, jets, brass lips, tubes, bridges, guitar/violin bodies, marimba, djembe, 5 bell models (mesh2faust), formant/FOF voice. **mi:** mass-interaction. **fds:** finite-difference schemes. Pink Trombone port. **Reverbs:** zita_rev1, dattorro, jpverb, greyhole, fdnrev0, freeverb, satrev, spring, **valhallaSupermassive**, **vital_rev**. **VA filters:** moog ladder variants, diode ladder, Korg35, Oberheim, Sallen-Key, wah/crybaby | physmodels 5.7k lines, filters 7.4k, reverbs 1.8k, vaeffects 3.1k (library source lines) | ★★★★★ The "least code" route: a whole orchestra plus FX already exists as composable functions |
| **DaisySP** (Electrosmith) | **MIT** (LGPL modules moved to DaisySP-LGPL) | KarplusString, ModalVoice, StringVoice, Resonator (Plaits-derived), Drip (PhISEM), Particle, analog/synth drums, SVF, ladder, Soap, chorus, flanger, phaser, overdrive, wavefolder, decimator, pitch shifter, granular player, oscillators (VA, FM2, formant, VOSIM, Z-osc, harmonic) | PM folder 1,129; whole library ≈8.7k | ★★★★ Mutable ideas repackaged as a simple C++ API |
| **Soundpipe** (P. Batchelor) | MIT (many modules derived from Csound; check provenance per module) | pluck, streson, mode (modal filter), bar, drip, fof, jcrev, zitarev, revsc, moogladder, diode, wpkorg35, tbvcf, padsynth, conv, paulstretch… | ≈130 modules | ★★★ C, compact, good for filters and reverbs |
| **RipplerX** (tiagolr) | **GPL3** | Chromaphone/Collision-style: 2 resonators (up to 64 partials each, serial/parallel coupling), waveguide, mallet and noise exciters, 12 models (string, beam, squared, membrane, plate, drumhead, marimba, open/closed tube, marimba2, bell, djembe). Became the commercial **reFX Rippler** (2026) | **Entire DSP ≈1,516** | ★★★★ (if GPL is OK) Proof that a Chromaphone-class engine is about 1.5k LOC |
| **Resonarium** (Soule DSP / G. Soule, Stanford) | Open source (check license) | MPE; 4 waveguide blocks × 8 resonators; coupled string waveguides with modal and KS behaviour; loop-filter and dispersion design documented in a long manual | n/a | ★★★ Design notes (dispersion, loop filters) are valuable |
| **Surge XT** | **GPL3** | String oscillator (two filtered waveguides, multiple exciters), Twist (Plaits port), huge filter bank (incl. OB-Xd, Odin 2 K35/diode, Cutoff/Resonance Warp, Tri-pole), ~30 effect types, 56 Airwindows effects | Large | ★★★★ (if GPL) The `sst-*` libraries are modular |
| **Sapphire** (Don Cross, VCV) | GPL3 | Elastika (mass-spring mesh), Tube Unit (waveguide tube) | Elastika engine+mesh 338; Tube Unit 248 | ★★★ Compact mass-spring reference |
| **SDT – Sound Design Toolkit** | GPLv3 (repo) | C library: modal resonators, impact/friction interactors, rolling, crumpling, bubbles/liquids, gases, motors | Resonators + interactors ≈1.4k | ★★ Only if Foley/procedural audio is in scope |
| **Pink Trombone** (N. Thapen) | Original MIT (some forks GPL3); Faust port in `pinktrombone.lib` | 44-section KL vocal tract + glottis | Faust port ≈295 lines | ★★★ Cheap "voice" instrument |
| **Csound** | LGPL | pluck, repluck, wgpluck, wgbow, wgbowedbar, wgbrass, wgclar, wgflute, wguide1/2, streson, barmodel, prepiano, mode, PhISEM set (cabasa, sekere, guiro, bamboo, sleighbells…), STK opcodes, scanned synthesis | — | ★★ Reference only (LGPL) |
| **SuperCollider sc3-plugins** | GPL | DWGPlucked, DWGBowed (+ soundboard), MembraneCircle/Hexagon (mesh), StkInst | — | ★ Reference only |
| **Pd pmpd / Max PeRColate** | various | Mass-spring (pmpd), STK port (PeRColate) | — | ★ Reference only |
| **LMMS** (Vibed, STK Mallets) | GPL | KS-string instrument; STK ModalBar/BandedWG/TubeBell | — | ★ Reference |
| **Modalys** (IRCAM) | Free download, closed source | Modal objects + connections + FEM-from-mesh; Max/Lua/Lisp | — | Offline mode-table generator / inspiration |

---

## 5. Commercial and hardware products: what each actually is

Each product is broken down into the primitives from §0. "Reach" shows how much of it a lean engine can cover:

- **S** = core primitives
- **A** = Tier-A additions
- **C** = not realistically reachable

| Product | Vendor / year | Under the hood (as documented or reviewed) | Reach |
|---|---|---|---|
| **Chromaphone 3** | AAS | Mallet + noise exciters → **two coupled resonators** (beam, marimba, drumhead, membrane, plate, open/closed tube, string; manual mode with 4 partials in v2) → FX; v3 doubles to two layers | **S** |
| **Collision + Corpus** | Ableton (co-developed with AAS, based on Chromaphone) | Mallet/noise → 2 resonators (beam, marimba, string, membrane, plate, pipe, tube), serial/parallel. Corpus = the resonator section as an audio effect | **S** |
| **Tension** | Ableton/AAS | Excitator (bow/hammer/plectrum) → string → vibrato → damper → termination → pickup → body → filter | **S + A** |
| **Electric** | Ableton/AAS | Mallet → fork (tine/reed) → pickup → damper (Rhodes/Wurli family) | **A** |
| **String Studio VS-3, Strum GS-2, Lounge Lizard EP-5, Objeq, Multiphonics CV-3, Tassman** | AAS | String-component modelling, guitar with strum engine, EP, resonator-as-filter, modular PM | S/A (Strum also needs voicing/strum logic) |
| **Sculpture** | Apple Logic | A "string" excited, disturbed or damped by up to 3 positioned objects (pluck, bow, blow, strike…), body EQ, filters, rich modulation | **A** (positionable objects = multi-point interaction on a string loop) |
| **Objekt** | Reason Studios (2023) | Exciter → **modal section (tuned bandpass bank)** + **2 "Object" sections of 8 tuned feedback delays each** → 5-slot FX; external audio input as exciter | **S** |
| **Pigments 6 Modal engine** | Arturia (Jan 2025) | Collision exciter + Friction exciter (random impulses, sampled noise, granular, audio input) → Beam / String / Partials resonator | **S** |
| **Kaivo** | Madrona Labs | **Granular exciter** → resonator (body/string) → chorus/limiter | **S** + granular |
| **Resonarium** | Soule DSP (free/open, 2025) | 4 waveguide blocks × 8 generators, MPE | **S/A** |
| **Rippler** | reFX (2026, from RipplerX) | Two-layer modal synth with Chromaphone-like DNA | **S** |
| **SWAM** (solo strings/winds/brass, String Sections, PolySWAM 2026, Percussion Designer Dec 2026) | Audio Modeling | Proprietary waveguide-derived engines (SWAM-S); deeply tuned behavioural models. The new Percussion Designer = exciter + 4 modal filters + resonator network | Percussion: **S**. Solo instruments: **C** (approximate at A) |
| **Pianoteq 9 / Organteq 2 / Airteq** | Modartt | Proprietary physically modelled piano (new soundboard model in v9), pipe organ, and "air through virtual pipes" sound-design instrument | **C** (an Airteq-like pipe instrument is approachable at A) |
| **Anukari 1.0** (June 2026) | Anukari LLC | 3D mass-spring world at audio rate **on the GPU**, 16 parallel worlds for polyphony; mallets, plectrums, stick-slip bows, resonators that couple with masses | **B** (a small 2D/CPU "lite" version only) |
| **EaganMatrix** (Continuum, Osmose) | Haken / Expressive E | Matrix of formula-driven patch points; biquad banks for **modal** models; delays for **waveguides and FDNs**; "Kinetic" physical model bank | S primitives + modulation matrix |
| **Yamaha VL1 / VL70-m** (1994) | Yamaha (Stanford waveguide license) | First commercial PM synth: waveguide winds/strings with breath control | A (sound), C (exact realism) |
| **Korg Prophecy / Z1 (MOSS)** | Korg 1995/97 | Multi-oscillator system: physical models (reed, brass, plucked/bowed string) + analog modelling; Z1 = first multitimbral PM synth | A |
| **Korg OASYS/Kronos STR-1** | Korg 2006– | Plucked-string model **excited by PCM or oscillators** (excitation detuning gives inharmonic effects) | **S** |
| **Arturia MicroFreak / MiniFreak** | Arturia | Karplus-Strong engine + 7 Plaits engines (incl. Modal) + Noise Engineering engines | **S** (Plaits is MIT) |
| **Surge XT String / Twist** | Surge team (GPL3) | Dual waveguide KS with exciters / Plaits port | **S** |
| **Modalys** | IRCAM | Modal objects, connections, 3D FEM → modes | Offline tables |
| **NESS** | Edinburgh | Large-scale FDTD on GPU (brass, gongs, guitars, rooms) | Skip |

Trends in 2025–2026 releases: **modal/percussion PM is the active market** (Pigments 6 Modal, reFX Rippler, SWAM Percussion Designer, Objekt). Free/open PM synths have appeared too (RipplerX, Resonarium), and mass-spring is going mainstream via GPU (Anukari).

---

## 6. Coverage analysis: which primitives buy which "hits"

| Primitive (lean C++ estimate) | Unlocks |
|---|---|
| **P1 Fractional delay loop** (delay + Lagrange/allpass/Thiran read + one-pole/biquad loop filter + DC blocker + dispersion allpass chain) — ~250 LOC | KS/EKS strings, Surge String, STR-1, sympathetic strings, Objekt "Object" combs, Resonarium-style banks, tube/bore resonators, Collision tube/pipe; **and** chorus, flanger, delay, comb filter, Karplus "resonator FX", FDN reverb lines |
| **P2 Modal resonator bank** (SIMD 2-pole / SVF-bandpass bank, 8–64 modes, per-mode ratio, gain, decay, position weighting) — ~300 LOC | Chromaphone/Collision/Rippler/Objekt/Pigments-Modal/Rings/Elements/Plaits-modal: beams, marimba, glock, vibes, plates, membranes, drumheads, bells, bowls, gongs (approx.), bodies, Corpus-style resonator FX, modal reverb |
| **P3 Mode-table generator** (formulas: harmonic, stiff string, free-free beam, clamped bar, tuned marimba, circular membrane (Bessel zeros), rectangular membrane/plate, open/closed tube, bell partials; plus import of measured/FEM tables) — ~200 LOC + data | Every "material/object" preset, as data |
| **P4 Exciters** (impulse, filtered noise burst with envelope, mallet with stiffness/hardness, plectrum, bow velocity/pressure, breath pressure + turbulence, PhISEM particles, sample/IR player for commuted synthesis, audio input, optional granular) — ~600–900 LOC | Strike/pluck/bow/blow/shake of anything; commuted guitar and piano; Kaivo/Elements-style granular excitation; resonator-as-effect |
| **P5 Nonlinear junctions** (reed table, bow friction table, jet sigmoid, lip biquad + clip, hammer felt power law, Hunt-Crossley contact, soft clip/ADAA) — ~250 LOC | Clarinet, sax, flute, recorder, brass, bowed strings, bowed bars, piano hammer, rattling/buzzing, Sitar bridge |
| **P6 Scattering junction / KL tube** — ~150 LOC | Tone holes (BlowHole), conical bores, Pink-Trombone voice, Airteq-like pipes |
| **P7 Body/radiator** (reuse P2 with low-mode-count body tables, or a short convolution/IR) — ~100 LOC (+ convolution if wanted) | Guitar/violin/piano bodies, cabinet coloration, "pickup" stage |

**About 2–2.5k LOC of DSP primitives therefore covers roughly 90% of the product table in §5, by topology.** It does not reach the polish of the commercial products. RipplerX (≈1.5k LOC for a complete Chromaphone-class engine) and Plaits' PM engines (a few hundred lines each) support that estimate.

---

## 7. Ranking by bang for buck

### Tier S — do first (tiny code, maximum coverage)

1. **Modal resonator bank + mode tables + mallet/noise exciters + dual-resonator coupling (serial/parallel).** This alone is a Chromaphone/Collision/Objekt-modal/Pigments-Modal/Rippler class instrument. Effort: low. Value: enormous (the whole "hit things" universe, and it doubles as an effect).
2. **EKS/waveguide string** with fractional tuning, loss filter, brightness, pick position (feed-forward comb), dispersion allpass, and optional nonlinear bridge (sitar). Covers guitars, harp, koto, clav, bass, STR-1-style "anything plucks a string", and Rings strings. Effort: low.
3. **Sympathetic strings / comb banks.** Rings mode, Objekt "Objects", Resonarium banks. Nearly free once P1 exists.
4. **PhISEM particle exciter.** Shakers, rain, maracas, sleighbells. Low effort, distinctive.
5. **Resonator-as-effect** (audio input into P1/P2). Corpus, Objeq, Objekt external input, Kaivo with live input. Free.
6. **Analog/synthetic drum voices** (Plaits/DaisySP BD/SD/HH, MIT, ≈130–190 LOC each). Not strictly PM, but cheap and a big part of what users expect from a percussion engine.

### Tier A — second wave (moderate code, reuses Tier-S parts)

7. **Bowed string** (STK Bowed / Faust violin; bow friction table + split delay). Expressive, slightly synthetic.
8. **Blown family through one generic "nonlinear mouthpiece + bore" block:** clarinet (reed), sax (conical approximation), flute/recorder (jet), brass (lip), blown bottle (Helmholtz). Each is a parameter set over shared P1/P5/P6.
9. **Commuted guitar/violin/piano:** a body/soundboard IR as the excitation, plus a hammer filter for the piano. Gets "decent" piano/guitar at low cost but **needs IR assets** (record, synthesize, or derive from modal bodies).
10. **Electric piano** (tine/reed modal + pickup nonlinearity + amp): Lounge Lizard / Electric territory.
11. **Voice:** formant/FOF filterbank (cheap) and/or Pink Trombone KL tract (moderate, MIT).
12. **Banded waveguides** (bowed bars, glass harmonica, singing bowl). Alternatively, approximate with P2 + bow.
13. **Sculpture-style positionable objects on a string** (multiple excite/damp points). Moderate, very characterful.
14. **Tension-modulation pitch glide and stiff-string piano dispersion.** Small additions with big realism gains.

### Tier B — optional, expensive or niche

15. **Small mass-spring/scanned-synthesis network** (≤32–64 masses, CPU): Elastika/Anukari-lite textures, spring reverb.
16. **Real-time FDTD 1D stiff string with dynamic grid** (Willemsen): a "premium string" with collisions; high effort and CPU.
17. **Nonlinear plate/gong/cymbal.** Real FDTD is too heavy; fake it with P2 + noise + mode-frequency modulation.
18. **SDT-style Foley** (rolling, crumpling, liquids). Only if procedural sound design is a goal.

### Tier C / skip

- Pianoteq-level piano, SWAM/VL-level solo winds and strings (a tuning and measurement problem, not a code problem).
- 2D/3D waveguide meshes (modal does better per CPU cycle).
- 3D room FDTD, NESS-scale models.
- Run-time FEM. Do it offline instead (Modalys or mesh2faust can generate mode tables).
- Neural/differentiable synthesis (possibly later as an *offline* parameter fitter).
- WDF/port-Hamiltonian instrument models (keep WDF only if you want circuit-accurate filters or drive).

---

## 8. Conventional synth and FX layer

| Block | Lean choice | Permissive sources | Notes |
|---|---|---|---|
| **Oscillators** | PolyBLEP/BLAMP VA (saw/square/tri/pulse + sync), mipmapped wavetable, 2–4-op FM/PM, phase distortion, additive (harmonic bank = reuse P2 math), noise colours (white, pink, brown, velvet, crackle/dust) | Plaits engines (VA, waveshaping, FM, 6-op, wavetable, wave-terrain, PD, additive, chords, speech, chiptune), DaisySP oscillators, Faust `oscillators.lib`/`noises.lib` | Plaits again gives the most per line |
| **Filters** | Topology-preserving SVF (LP/BP/HP/notch/peak/shelf), ZDF Moog ladder, diode ladder, Korg35, Oberheim SEM, Sallen-Key, comb (P1), formant/vowel | Faust `vaeffects.lib`/`filters.lib`; DaisySP SVF/ladder; Zavalishin *The Art of VA Filter Design* and Cytomic SVF papers (free); RBJ cookbook | One SVF core covers most needs |
| **EQ** | RBJ biquads or matched (Vicanek-style) biquads: low/high shelf, peaks, HP/LP | Faust `*2Matched` functions in `vaeffects.lib` | Trivial |
| **Drive** | Waveshaper with antiderivative anti-aliasing (ADAA) + optional 2×/4× oversampling | Faust `aanl.lib`; Airwindows (MIT) saturators | Needed for pickups and amps too |
| **Reverb** | 1 FDN (Jot/Dattorro plate) + optionally 1 "big ambient" | Faust `dattorro_rev`, `zita_rev1`, `jpverb`, `greyhole`, `valhallaSupermassive`, `vital_rev`; **CloudSeed** core (MIT); Mutable Rings/Clouds reverb (≈115 LOC); Airwindows k-series reverbs (MIT) | Plenty of permissive choice |
| **Modulation FX** | Chorus, ensemble, flanger, phaser, tremolo/auto-pan, rotary (optional) | DaisySP, Faust, Airwindows | All P1-based except phaser |
| **Delay** | Stereo/ping-pong with filtered and saturated feedback, tempo sync | P1 | Free |
| **Dynamics** | Per-voice soft limiter + bus compressor/limiter | Faust `compressors.lib` | **Essential for PM**: resonant feedback produces spikes. RipplerX users mention needing a brickwall, and Objekt's reviewer notes resonators are prone to feedback weirdness |
| **Granular** | Optional exciter/FX | Mutable Clouds/Beads (MIT), DaisySP GranularPlayer | Kaivo/Elements/Pigments use granular *as an exciter* |

---

## 9. Architecture options for the leanest code base

### 9.1 One voice topology for everything (recommended conceptual model)

```
          ┌──────────── Exciter(s) ────────────┐
 MIDI/MPE → impulse │ noise │ mallet │ pluck │ bow │ breath │ particles │ sample/IR │ audio-in │ (osc/wavetable)
          └───────────────┬────────────────────┘
                          ▼   (nonlinear junction optional: reed/bow/jet/lip/hammer/contact)
           ┌──── Resonator A ────┐   serial / parallel / coupled   ┌──── Resonator B ────┐
           │ modal bank (table)  │ ◄──────────────────────────────► │ modal bank / string │
           │ or string loop      │                                  │ / tube / comb bank  │
           └─────────┬───────────┘                                  └──────────┬──────────┘
                     └──────────────────────┬──────────────────────────────────┘
                                            ▼
                     Body/radiator (modal-lite or IR) → Pickup/drive → Filter (SVF/ladder) → Amp env
                                            ▼
                               Layer mix (2–4 layers) → Global FX chain (EQ, drive, mod, delay, reverb, limiter)
```

This one graph reproduces Chromaphone/Collision (mallet+noise → A↔B), Tension/String Studio (exciter → string → body), Objekt (exciter → modal ∥ comb banks), Kaivo (granular → resonator), Elements/Rings, the STK winds and bowed strings (junction ↔ bore loop), Korg STR-1 (PCM exciter → string), and a plain subtractive or wavetable synth (oscillator as exciter, resonators bypassed). **Instruments become presets of this graph plus mode tables**, which is what keeps the code base small.

### 9.2 Implementation strategies

| | **A. Faust-first** | **B. Hand C++ kernel** (port MIT code) | **C. Hybrid** (C++ voice core + Faust FX) | **D. Rust** |
|---|---|---|---|---|
| How | Each instrument/FX is a Faust program using `pm`, `fi`, `re`, `ve`, `os`, `no`, `mi`; compiled to C++ classes and hosted by faust2juce/faust2api or your own shell | ~2–3k LOC primitives (P1–P7) built from Plaits/Rings/Elements/STK/DaisySP; models as data | C++ kernel for the run-time-flexible voice graph; Faust-generated classes for filters, EQ, reverbs, modulation FX | fundsp + nice-plug (NIH-plug fork) |
| Hand-written DSP code | **Smallest** (instruments often 10–100 lines of Faust) | Medium | Small–medium | Medium |
| Run-time flexibility | Topology fixed per compiled class; mode count fixed at compile time (allocate the maximum); switching model = switching class | Full (swap exciter/resonator types, mode counts, routing at run time) | Full where it matters (voices), static where it doesn't (FX) | Full |
| Performance | Good (sample-level, auto-vectorized); voice-level SIMD needs care | Best (e.g. Plaits batches modes in SIMD) | Best for voices | Good |
| License | Clean for closed source (LGPL exception) | Clean if MIT/STK sources only | Clean | Clean (ISC/MIT); watch older VST3 bindings that were GPL3 |
| Risks | Generated-code debugging, binary size grows per model, polyphony glue | More to write and test | Two toolchains | Smaller ecosystem |

**Tentative lean recommendation for the grilling:** **C (hybrid)**, or **A** if "least code at any cost" beats run-time flexibility.

### 9.3 Plugin shell and formats

- **Formats:** VST3 is now MIT (SDK 3.8, Oct 2025). CLAP is MIT. AU needs a wrapper (JUCE, iPlug2, or the CLAP wrapper).
- **Frameworks:**
  - **JUCE 8:** AGPLv3 or the JUCE licence. The Starter tier is free up to $20k annual revenue and no longer requires a splash screen; Indie and Pro tiers are paid.
  - **iPlug2:** permissive.
  - **DPF:** ISC (LV2/VST2/VST3/CLAP).
  - **nice-plug / NIH-plug:** ISC, Rust; NIH-plug itself is in maintenance mode, with community forks continuing it.
- **Expect the UI, preset browser, modulation matrix and MPE plumbing to outweigh the DSP in code size.** A lean UI strategy (generic parameter panels with a few custom views) is the largest single saving.

### 9.4 Engineering must-haves specific to PM

- Parameter smoothing everywhere; delay-length changes via interpolated reads, not jumps.
- Fractional-delay tuning compensation for loop-filter phase delay, or high notes go flat.
- Denormal protection (FTZ/DAZ), DC blockers in every feedback loop, per-voice soft limiter, global brickwall.
- Mode culling above Nyquist and below a gain threshold; per-voice mode-count budgets.
- Oversampling only around nonlinear junctions and drive stages.
- Voice stealing with release tails (resonators ring long); voice-level SIMD (process 4–8 voices or modes per instruction).
- MPE: pitch bend into delay length or mode frequencies; pressure into bow force, breath pressure or damping; slide into position or brightness.

### 9.5 Licensing matrix (decides what you may copy)

| OK in a closed-source/commercial plugin | Only if your plugin is GPL/LGPL-compliant |
|---|---|
| Mutable Instruments STM32 code (MIT), STK (MIT-style), DaisySP (MIT), Soundpipe (MIT, check per module), Faust library-generated code (LGPL + exception), Airwindows (MIT), CloudSeed (MIT), Signalsmith DSP (MIT), VST3 SDK ≥3.8 (MIT), CLAP (MIT), iPlug2, DPF, nice-plug (ISC) | Surge XT/sst (GPL3), RipplerX (GPL3), Sapphire (GPL3), SDT (GPL: v2 per its site, v3 per its repo), Vital (GPL3), chowdsp_utils GPL modules, sc3-plugins (GPL), DaisySP-LGPL and Csound (LGPL: relinking obligations), JUCE under AGPLv3 (unless you hold a JUCE licence) |

Patents: the Karplus-Strong patent (US 4,649,783) and the early Stanford waveguide patents have expired. Modal synthesis as a technique is not patented. The scanned-synthesis patent (US 6,647,359, filed 1999) should be past its term, but verify if you ship it. **This is not legal advice.**

---

## 10. Open questions for the grilling session

1. **License goal:** closed/commercial (permissive sources only) or GPL3 (Surge/RipplerX/Sapphire code allowed)?
2. **Positioning:** realism (where the ceiling is Tier A quality) or creative sound design (Chromaphone/Objekt/Kaivo territory, where a lean engine competes well)?
3. **Topology:** a fixed graph (exciter → A↔B → body → FX, with N layers) or a modular patching graph (Multiphonics/EaganMatrix-style)? Modular multiplies UI cost.
4. **v1 instrument families:** which of percussion/mallets, plucked, bowed, blown, keys (EP/piano), voice, drums, textures (particles, mass-spring) are must-haves?
5. **Assets:** are IRs/samples allowed (commuted guitar/piano, sample exciters), or must it be 100% synthesized?
6. **Toolchain:** is Faust acceptable in the build? C++ only? Rust?
7. **Framework/formats:** JUCE (Starter/Indie licence or AGPL) vs iPlug2 vs DPF vs CLAP-first; which formats and OSes?
8. **Polyphony/CPU budget and MPE:** for example 16 voices × 2 layers × 64 modes at 48 kHz?
9. **The "regular synth" layer:** full subtractive/wavetable/FM engine, or oscillators only as exciters plus post-filters?
10. **FX scope:** a minimal fixed chain or a slot-based rack?
11. **UI ambition:** generic or custom; visualizers (mode display, string animation)?
12. **Data format for models/presets:** JSON mode tables? Import of Modalys/mesh2faust tables? User-editable "manual" partials?
13. **Stretch goals:** mass-spring "lite", FDTD premium string, granular exciter, Foley models?

---

## Appendix A — Measured code sizes (non-blank, non-comment-line counts from fresh clones, Dec 2026)

**Mutable Instruments (MIT)**

| Module | Lines |
|---|---|
| Rings resonator (64-mode SVF bank) | 129 |
| Rings string | 255 |
| Rings FM voice | 168 |
| Rings part/glue | 601 |
| Rings reverb | 117 |
| Elements exciter (7 models) | 317 |
| Elements resonator | 202 |
| Elements string | 258 |
| Elements tube | 79 |
| Elements voice | 276 |
| Plaits PM: modal_voice | 83 |
| Plaits PM: resonator (24 modes) | 174 |
| Plaits PM: string | 177 |
| Plaits PM: string_voice | 102 |
| Plaits drums: analog BD | 132 |
| Plaits drums: analog SD | 134 |
| Plaits drums: hi-hat | 190 |
| Plaits drums: synthetic BD | 177 |
| Plaits drums: synthetic SD | 134 |

Plaits engine wrappers (each delegates to the DSP above):

| Engine | Lines |
|---|---|
| modal | 61 |
| string | 79 |
| particle | 87 |
| speech | 134 |
| VA | 180 |
| wavetable | 183 |
| FM | 105 |
| 6-op | 191 |
| wave-terrain | 196 |
| phase distortion | 68 |
| chiptune | 118 |
| string machine | 120 |
| additive | 126 |
| chords | 152 |
| swarm | 229 |
| waveshaping | 110 |
| grain | 77 |
| noise | 92 |
| bass drum | 83 |
| snare | 65 |
| hi-hat | 68 |
| VA+VCF | 108 |

All Plaits DSP: ≈11,063 lines.

**DaisySP (MIT):** KarplusString 238, ModalVoice 169, Resonator 293, StringVoice 185, Drip (PhISEM) 245. PM folder total 1,129; whole library ≈8,713.

**STK (MIT-style), including Doxygen comment blocks:**

| Class | Lines | Class | Lines |
|---|---|---|---|
| Plucked | 157 | StifKarp | 250 |
| Bowed | 255 | Clarinet | 216 |
| Flute | 244 | Brass | 230 |
| Saxofony | 266 | BlowBotl | 200 |
| BlowHole | 304 | Sitar | 166 |
| Mandolin | 248 | ModalBar | 201 |
| Modal | 241 | BandedWG | 405 |
| Shakers | 935 | Mesh2D | 384 |
| Whistle | 297 | VoicForm | 276 |
| Guitar | 349 | Twang | 199 |
| Recorder | 379 | | |

Whole STK ≈36.7k.

**Other projects**

- RipplerX (GPL3): entire DSP 1,516 (Models 121, Resonator 143, Partial 139, Waveguide 78, Mallet 116, Noise 130, Voice 252).
- Sapphire (GPL3): Elastika engine + mesh 338; Tube Unit 248.
- SDT (GPLv3): resonators + interactors ≈1,426.
- Faust libraries (source lines, including docs): physmodels 5,706; filters 7,364; vaeffects 3,058; reverbs 1,772; oscillators 3,239; mi 686; fds 746; pinktrombone 908 file (≈295 code lines).

## Appendix B — Mode-ratio cheat sheet (examples for formula-generated tables)

| Object | Mode-ratio rule (approx.) |
|---|---|
| Ideal string / open tube | n = 1, 2, 3… |
| Closed tube (clarinet-like) | 1, 3, 5, 7… |
| Stiff string | f_n = n·f0·√(1 + B·n²) |
| Free-free uniform beam (xylophone/glock) | 1, 2.756, 5.404, 8.933, 13.34… |
| Clamped-free bar | 1, 6.267, 17.55, 34.39… |
| Tuned marimba bar | ≈1, 4, 10 (undercut tuning) |
| Ideal circular membrane (Bessel zeros) | 1, 1.594, 2.136, 2.296, 2.653, 2.918, 3.156, 3.501… |
| Rectangular membrane (aspect a) | √(m² + (n/a)²) |
| Thin rectangular plate | ∝ (m² + (n/a)²) |
| Church bell (hum, prime, tierce, quint, nominal) | ≈0.5, 1, 1.2, 1.5, 2 (+ higher) |

Measured or FEM tables (Modalys, mesh2faust bells) can be imported as data.

---

## Sources

**Theory and surveys**
- J.O. Smith III, *Physical Audio Signal Processing* — https://ccrma.stanford.edu/~jos/pasp/ (KS history: https://ccrma.stanford.edu/~jos/pasp/Karplus_Strong_Algorithms.html; commuted synthesis: https://ccrma.stanford.edu/~jos/waveguide/Commuted_Synthesis.html; piano: https://ccrma.stanford.edu/~jos/pasp/Piano_Synthesis.html)
- Smith, "Virtual Acoustic Musical Instruments: Review and Update" — https://ccrma.stanford.edu/~jos/jnmr/jnmr.pdf
- Smith, "Physical Modeling Synthesis Update" — https://ccrma.stanford.edu/~jos/pmupd/pmupd.pdf
- Välimäki et al. 2006, *Rep. Prog. Phys.* — https://www.ece.uvic.ca/~bctill/papers/numacoust/V%c3%a4lim%c3%a4ki_etal_2006.pdf
- Tablas de Paula, Smith, Välimäki, Reiss, "Four Decades of Digital Waveguides" (2026) — https://arxiv.org/pdf/2604.12878 (demos: https://joshreiss.github.io/digital-waveguides-review/)
- Bilbao et al., NESS project (CMJ) — https://www.pure.ed.ac.uk/ws/files/121715237/cmj_ness_aam.pdf ; NESS in practice — https://mural.maynoothuniversity.ie/id/eprint/19859/1/comj_a_00517.pdf
- Bilbao, *Numerical Sound Synthesis* (sample chapter) — https://www2.ph.ed.ac.uk/~sbilbao/0470510463.pdf
- Karplus, "The digitar algorithm" — https://users.soe.ucsc.edu/~karplus/digitar.html
- Van Duyne & Smith, "Developments for the Commuted Piano" — https://ccrma.stanford.edu/~jos/pdf/vds95.pdf
- Bank, piano synthesis overview (JASP 2003) — https://air.unimi.it/retrieve/dfa8b99e-d2be-748b-e053-3a05fe0a3a96/bank_jasp03.pdf
- Essl & Cook, banded waveguides — https://www.cs.princeton.edu/techreports/2002/659.pdf ; STK BandedWG — https://ccrma.stanford.edu/software/stk/classstk_1_1BandedWG.html
- PhISEM / PhISM (Scavone course notes) — https://caml.music.mcgill.ca/~gary/307/week11/node12.html ; https://caml.music.mcgill.ca/~gary/618/week12/phism.html
- Waveguide mesh — https://arxiv.org/pdf/cs/0101003
- Willemsen et al., Dynamic Grid (JAES 2022) — https://site.unibo.it/nemus-numerical-sound-restoration/en/resources/publications/21879.pdf/@@download/file/21879.pdf ; real-time stiff string (DAFx 2022) — https://dafx2020.mdw.ac.at/Proceedings/papers/DAFx20in22_paper_11.pdf
- Lee et al., DMSP (NeurIPS 2024) — https://arxiv.org/abs/2407.05516v2
- Zheleznov, Stable Differentiable Modal Synthesis (2026) — https://arxiv.org/html/2601.10453v3
- Scanned synthesis — https://csound.com/manual/siggen/scantop/ ; patent US6647359 — https://patents.google.com/patent/US6647359

**Open source**
- Mutable Instruments eurorack — https://github.com/pichenettes/eurorack
- STK — https://github.com/thestk/stk
- Faust libraries — https://github.com/grame-cncm/faustlibraries ; physmodels docs — https://faustlibraries.grame.fr/libs/physmodels ; Faust PM library paper — https://hal.archives-ouvertes.fr/hal-02158706 ; Faust PM toolkit — https://ccrma.stanford.edu/~rmichon/pmFaust ; Faust tools — https://faustdoc.grame.fr/manual/tools
- DaisySP — https://github.com/electro-smith/DaisySP ; DaisySP-LGPL — https://github.com/electro-smith/DaisySP-LGPL ; v1.0 release notes — https://github.com/electro-smith/DaisySP/releases
- Soundpipe — https://github.com/paulbatchelor/soundpipe
- RipplerX — https://github.com/tiagolr/ripplerx ; KVR — https://www.kvraudio.com/product/ripplerx-by-tilr
- Resonarium manual — https://web.stanford.edu/~gns/resonarium.pdf ; news — https://synthanatomy.com/2025/06/soule-dsp-resonarium-free-open-source-physical-modeling-synthesizer-plugin-mac-linux-win.html
- Surge XT — https://github.com/surge-synthesizer/surge ; https://surge-synthesizer.github.io/rack_xt_manual
- Sapphire — https://github.com/cosinekitty/sapphire
- SDT — https://github.com/SkAT-VG/SDT ; https://sdt.lim.di.unimi.it/
- Pink Trombone — https://dood.al/pinktrombone/ ; fork — https://github.com/zakaton/Pink-Trombone
- sc3-plugins — https://supercollider.github.io/sc3-plugins
- Csound models — https://csound.com/manual/siggen/models/
- Airwindows — https://airwindows.com/ ; CloudSeed — https://github.com/ValdemarOrn/CloudSeed ; CloudSeedCore — https://github.com/GhostNoteAudio/CloudSeedCore
- Signalsmith DSP — https://github.com/Signalsmith-Audio/dsp ; chowdsp_wdf paper — https://arxiv.org/abs/2210.12554v1

**Commercial and hardware**
- AAS — https://applied-acoustics.com ; Chromaphone 3 manual — https://applied-acoustics.com/chromaphone-3/manual ; SOS Chromaphone review — https://www.soundonsound.com/reviews/aas-chromaphone
- Ableton Collision/Corpus — https://www.ableton.com/en/packs/collision/ ; Splice overview — https://splice.com/blog/physical-modeling-devices-ableton-live
- Logic Sculpture — https://support.apple.com/en-ae/guide/logicpro/lgsia12ea31/mac
- Reason Objekt — https://reasonstudios.com/devices/objekt ; review — https://cdm.link/reason-studios-objekt-review/
- Arturia Pigments 6 — https://cdm.link/pigments-6-review/ ; https://www.soundonsound.com/news/arturias-pigments-evolves-version-6
- Madrona Kaivo — https://musicradar.com/reviews/tech/madrona-labs-kaivo-603635
- reFX Rippler — https://synthanatomy.com/2026/08/refx-rippler-review-a-modal-synthesizer-with-chromaphone-like-dna.html
- Audio Modeling SWAM / PolySWAM / Percussion Designer — https://audiomodeling.com/polyswam ; https://synthtopia.com/content/2026/12/05/audio-modeling-swam-percussion-designer-uses-physical-modeling-to-create-percussion
- Modartt Pianoteq 9 / Airteq — https://www.soundonsound.com/news/modartt-release-pianoteq-9 ; https://www.modartt.com/news
- Anukari — https://sonicstate.com/news/2026/06/24/anukari-the-spring-and-masses-synth-leaves-beta/ ; https://midi.org/innovation-award/anukari-3d-physics-synthesizer
- Haken EaganMatrix — https://hakenaudio.com/sound-engine ; https://www.hakenaudio.com/eagan-matrix-v2
- IRCAM Modalys — https://forum.ircam.fr/article/detail/modalys-3-7-release/ ; https://support.ircam.fr/docs/Modalys/current/Finite-Elements/Finite_Elements.html
- Yamaha VL1 — https://www.yamaha.com/en/about/experience/innovation-road/collection/detail/2025/ ; Korg Z1/MOSS — https://en.wikipedia.com/wiki/Korg_Z1 ; Korg STR-1 — https://www.soundonsound.com/reviews/korg-str1-oasys-v11
- Arturia MicroFreak — https://en.wikipedia.org/wiki/Arturia_MicroFreak

**Frameworks and licensing**
- VST 3 MIT licence — https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/VST3+License
- JUCE 8 licence tiers — https://forum.juce.com/t/amendments-to-the-juce-end-user-licence-agreement-for-juce-8/61265
- NIH-plug — https://github.com/robbert-vdh/nih-plug ; nice-plug — https://docs.rs/crate/nice-plug/0.3.0
