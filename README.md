# ACNA TEMPORAL

**Version:** 0.2.0 release candidate  
**Framework:** JUCE 8.0.10  
**Language:** C++17  
**Formats:** VST3 + Standalone  
**Routing:** Hybrid serial main chain + two parallel branches + bounded feedback  
**Product family:** ACNA Audio

![ACNA TEMPORAL main interface](docs/images/main.png)

TEMPORAL is a modular multi-effect processor for manipulating time, pitch,
frequency and rhythmic structure. Its five engines are:

1. **Spectral Delay** — STFT spectral delay with feedback, freeze, diffusion,
   blur, spectral shift, color, per-bin phase handling and a per-bin Taps mode.
2. **Time Stop** — capture hold with Freeze / Buffer / Grain / Reverse modes,
   buffer size, grain size and decay.
3. **Pitch Shifter** — phase vocoder with ±12 st, cents and formant tilt.
4. **Frequency Shifter** — true single-sideband Hilbert/IQ translation with a
   ring-modulation mode.
5. **Beat Repeater** — transport-synchronised slice capture and loop with gate,
   reverse, swing, probability, transient triggering and crossfades.

All five share one modulation system: four LFOs, four MSEGs, an envelope
follower and a random source, distributed through a shared parameter registry.

## Screenshots

### Main interface
![Main interface](docs/images/main.png)

*Rack, per-module editor with live spectrum, master section and modulation
studio.*

### Hybrid routing
![Hybrid routing](docs/images/routing.png)

*Main chain plus Parallel A/B lanes. Drag modules between lanes or reorder the
chain by dragging cards in the rack.*

### Compact layout (1180 × 780)
![Compact layout](docs/images/compact.png)

*The same rack, editor, master and modulation studio at the minimum size.*

## Install

### Installer (recommended)

Run as administrator:

```
dist\ACNA_TEMPORAL_Setup_0.2.0.exe
```

It installs:

- VST3: `C:\Program Files\Common Files\VST3\ACNA TEMPORAL.vst3`
- Standalone: `C:\Program Files\ACNA Audio\ACNA TEMPORAL\ACNA TEMPORAL.exe`

### Manual

Copy `dist\ACNA TEMPORAL.vst3` to
`C:\Program Files\Common Files\VST3\` and run
`dist\ACNA TEMPORAL.exe` for the standalone.

`dist\INSTALL.txt` contains the same instructions.

## Build

Requirements: CMake 3.22+, a C++17 compiler (MSVC 2022, Xcode/Clang or GCC),
Git, and internet access on first configure unless JUCE is local.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The VST3 target is generated under the build tree. On Windows JUCE copies it
after every successful link to the system VST3 folder. The copy is controlled by
`ACNA_TEMPORAL_COPY_VST3_AFTER_BUILD` (ON by default).

- Refresh it explicitly:
  `cmake --build build --config Release --target install_vst3`.
- Disable the automatic copy:
  `-DACNA_TEMPORAL_COPY_VST3_AFTER_BUILD=OFF`.
- For a local JUCE checkout:
  `-DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE`.
- Close any DAW holding the plugin before rebuilding, otherwise the copy can
  fail because the bundle is locked.

The `build/` tree is not shipped; `dist/` contains the installer and binaries.

## Validation

This release is compiled, exercised and host-validated.

- Built on Windows with MSVC 19.44 (Visual Studio 2022 Build Tools) against
  JUCE 8.0.10. VST3 and Standalone targets compile and link.
- **Headless smoke test** (`Tests/SmokeTest.cpp`) links the real shared code
  and checks:
  1. sustained block processing stays finite and bounded;
  2. the parallel-branch + feedback graph is stable;
  3. the spectral engine works at 1024/2048/4096 FFT sizes, in freeze and in
     Taps mode;
  4. the SSB frequency shifter, phase-vocoder pitch shifter and beat repeater
     (with a mock transport) produce audio;
  5. the modulation matrix audibly changes the render;
  6. state save/restore preserves parameters and structural children;
  7. the editor constructs, lays out and paints at 1500×960 and 1180×780,
     including the routing board.
- **pluginval 1.0.4** — strictness level 5 and level 10 (parameter fuzzing),
  GUI tests skipped: **SUCCESS**. Validated at 44.1/48/88.2/96/192 kHz and
  32–2048 sample blocks, covering state, automation, buses and the oversampled
  limiter.
- **CPU:** all five engines active at ~**13.7× real-time** (5 s of audio in
  0.36 s on the build machine).
- **Installer:** built and silently installed; the installed standalone runs
  and the installed VST3 is byte-identical to `dist/`.

Build and run the smoke test:

```bash
cmake --build build --config Release --target ACNA_TEMPORAL_SmokeTest
build/ACNA_TEMPORAL_SmokeTest_artefacts/Release/ACNA_TEMPORAL_SmokeTest
```

Disable it with `-DACNA_TEMPORAL_BUILD_SMOKE_TEST=OFF`.

## Architecture

Four layers, with the audio engine independent of the interface:

1. **Audio engine** — `PluginProcessor` runs the block: input gain, envelope
   follower, modulation, graph processing, width, dry/wet, limiter.
2. **Module rack** — `ModuleManager` owns the five modules and executes the
   hybrid graph.
3. **Modulation engine** — `ModulationEngine` generates sources and distributes
   them through `ParameterRegistry`.
4. **Presentation layer** — the editor edits parameter values and structural
   state only; it never mutates DSP objects directly.

### Hybrid routing graph

The graph is an immutable `RoutingSnapshot` published from the message thread
and consumed at a block boundary through a lock-free mailbox. No allocation or
blocking locks occur on the audio thread.

- **Main** is the serial chain, in user-defined order.
- **Parallel A / B** are summed branches with level and pan.
- Every path is **latency compensated** before summing.
- **Feedback** is an explicit delay edge (minimum one block) from output to
  input; the feedback signal is softly saturated and bounded.
- Graph edits are prepared off the audio thread and published atomically.

Structural state lives in the APVTS state:

```
ROUTING
  FEEDBACK  enabled timeMs toneHz
  MODULE    id="spectral" path="main"      (child order = chain order)
  MODULE    id="timestop" path="a"
  ...
  BRANCH    index=0 gain pan
  BRANCH    index=1 gain pan
```

### Modulation

Every parameter is registered once in `ParameterRegistry`. Float parameters are
modulatable; bool/choice parameters are pass-through. Modules resolve indices at
`bind()` and read smoothed, modulated values each block — no string lookups and
no allocations on the audio thread.

Sources (four LFOs, four multi-point MSEGs, envelope follower, random) produce
values in [-1, +1]. The matrix accumulates `depth × source` before the registry
clamps and de-zippers the result. Source configuration and the matrix are also
published through lock-free snapshots.

```
MODULATION
  LFO    index shape rate sync division phase depth enabled
  MSEG   index loop sync lengthBeats sustain depth enabled
    POINT x y curve
  ROUTE  source dest depth enabled
```

### Modulation workflow

- Drag any **SOURCES** row onto a module or master knob.
- Right-click any knob to assign, toggle or remove modulation for that
  destination.
- Select a source, press **ASSIGN SOURCE…**, and choose a destination grouped by
  module.
- Assigned knobs show a mint depth ring and a modulation badge; the matrix is
  the precise editor.

### Latency

The spectral and pitch engines have fixed internal latencies (4096 samples each);
the frequency shifter is 63 samples, and the oversampled limiter adds its own
small latency. The graph reports the total, compensates parallel paths, and
delays bypassed latency-producing modules and the global dry path so switching
modules does not break host alignment.

## Current status

Implemented:

- JUCE AudioProcessor with VST3/Standalone targets and host automation/state.
- Shared parameter registry — the extension seam for future ACNA modules.
- Hybrid routing graph with serial main, two parallel branches, PDC and bounded
  feedback.
- Five module editors with the full control set and drag routing.
- Spectral delay STFT engine including per-bin phase history and per-bin Taps.
- SSB frequency shifter and phase-vocoder pitch shifter.
- Transport-aware Beat Repeater with transient triggering and probability.
- Four LFOs, four MSEGs, envelope follower, random, 64-route matrix.
- Drag/right-click/ASSIGN modulation workflow with depth rings and badges.
- Master section: gain, feedback, width, freeze, 2× oversampled limiter.
- Resizable mockup-driven editor, live analyser, meters, preset browser.
- Snapshot undo/redo across parameters, routing, modulation and presets.
- Windows installer and release binaries in `dist/`.

Remaining release engineering:

- Localisation and a full accessibility audit.
- Code-signing certificate and release signing.
- Validation in a broader matrix of real DAWs (pluginval covers API, audio,
  state, automation, fuzzing and bus behaviour).
- Production upgrade for Time Stop beyond the current capture/hold modes.
- Sample-accurate per-bin taps (the Taps mode is quantised to the STFT hop);
  this is a deliberate memory/behaviour trade-off.

## Design decisions

### Audio thread
- No heap allocation, file I/O, GUI calls or blocking locks in `processBlock`.
- Parameter values flow through `ParameterRegistry`; structural changes use
  immutable snapshots consumed at block boundaries.
- Module buffers are prepared in `prepareToPlay`.
- GUI changes are parameter or state writes followed by a republish.

### Freeze semantics
- Time Stop uses a time-domain capture buffer and hold state.
- Spectral Delay freeze stops the STFT delay lines.
They are intentionally different algorithms and remain separate modes.

### Modulation depths
Modulation routing and depths are preset state rather than host-automatable
parameters. The effect parameters they target remain fully automatable.
Promoting route depths to automatable parameters is a future refactor.

## Post-release roadmap

1. Localisation, accessibility audit, code signing, installer signing.
2. Broader real-DAW validation and CPU profiling on lower-end machines.
3. Sample-accurate per-bin spectral taps and a production Time Stop engine.
4. Automatable modulation depths and deeper preset management.
