# ACNA TEMPORAL | Technical Specification

## Product purpose
A modular audio multi-effect for spectral, temporal, pitch, frequency and rhythmic
manipulation. Five engines remain simultaneously available in the rack. The
signal path is a hybrid graph: a serial main chain with optional parallel
branches and an explicit bounded feedback edge.

## Functional requirements

### Processing engines
- Spectral Delay: FFT analysis/synthesis, frequency-dependent delay, per-band
  feedback, diffusion, blur, stereo and mid/side operation, freezeable bands.
- Time Stop: transient capture, buffer hold, spectral hold, loop, granular and
  reverse modes; capture quantisation and decay.
- Pitch Shifter: semitone/cents control, stereo voice offsets, formant options,
  time preservation and modulation.
- Frequency Shifter: signed Hz offset, true single-sideband translation,
  stereo offsets and feedback.
- Beat Repeater: host-synchronised slice grid, divisions 1/1 through 1/64,
  triplets/dotted values, probability, reverse, repeat decay, swing and pitch.

### Modulation
- Four LFOs: sine, triangle, square, saw, reverse saw, sample/hold, smooth
  random; free and tempo-synchronised modes.
- Four MSEGs: breakpoint data model with per-segment curves, loop, transport
  sync, sustain flag and depth.
- Envelope follower and random sources.
- Source-to-destination matrix (64 routes) with bipolar depth; one source may
  target many destinations.
- Destinations come from the shared `ParameterRegistry`, not from per-effect
  wiring, so future ACNA modules join the same system by registering parameters.
- The MSEG breakpoint editor is implemented, and a source can be dragged from
  the SOURCES list directly onto any knob to create a matrix route. Modulation
  depth rings and explicit routing lines are the remaining interface polish.

### Global controls
Input gain, output gain, global wet/dry, master limiter, limiter ceiling,
global freeze, global feedback, stereo width, bypass.

### Routing
Hybrid graph with:
- a serial main chain in user-defined order;
- two parallel branches, each with level and pan, summed with the main chain;
- per-path latency compensation before summing;
- a feedback edge represented as an explicit delay (minimum one block) from
  graph output to graph input, softly saturated and gain-bounded, so arbitrary
  cycles cannot exist;
- immutable graph snapshots exchanged at block boundaries via a lock-free
  mailbox; all graph construction happens off the audio thread.

## Non-functional requirements
- VST3 and Standalone builds, mono/stereo support.
- Resizable UI, minimum target 760x560, default 1180x780.
- No allocation, locks, I/O or GUI access in the audio callback.
- Correct host latency reporting (derived from the graph snapshot) and transport
  synchronisation.
- Parameter smoothing, denormal protection and sample-rate-safe buffers.
- Preset/state recall and DAW automation for effect parameters.
- Test at 44.1, 48, 88.2 and 96 kHz; 32/64/128/256/512/1024 block sizes.

## DSP design choices
- Spectral Delay: STFT with configurable FFT size (1024/2048/4096), 75% overlap,
  windowing, banded complex delay with per-bin phase history, and a Taps mode
  with per-bin complex frame taps (delay quantised to the STFT hop). Freeze,
  feedback, diffusion, blur, spectral shift and color.
- Time Stop: independent time-domain circular capture buffer and spectral
  magnitude/phase freeze. Do not conflate buffer hold with spectral freeze.
- Pitch Shifter: phase vocoder (Hann STFT, 75 % overlap, phase propagation,
  ratio time-stretch and fractional resampling) with cents and formant tilt.
- Frequency Shifter: 127-tap windowed FIR Hilbert transformer followed by IQ
  frequency rotation (true SSB), with a ring-modulation mode for comparison.
- Beat Repeater: transport-synchronised slice capture and loop with host PPQ
  alignment, gate, reverse, swing, probability, transient triggering and
  crossfades.
- Limiter: lookahead true-peak limiter with oversampling, ceiling, attack/release
  and gain-reduction metering.

## Architecture

```
PluginProcessor
  ParameterRegistry          shared destinations, base + modulation + smoothing
  ModulationEngine           sources + matrix -> registry
  ModuleManager              hybrid graph execution, feedback, PDC
    ModuleBase x5
  Editor                     edits parameters and structural ValueTree only
```

### Audio-thread data flow
1. Copy dry signal.
2. Read host transport; apply input gain.
3. Measure envelope follower.
4. Snapshot base parameter values.
5. Generate modulation sources; apply matrix; commit (clamp + smooth).
6. Execute the graph snapshot (main chain, parallel branches, feedback).
7. Apply width, dry/wet, output gain, limiter.

### Structural state
Routing and modulation configuration live in child ValueTrees of the APVTS
state, so they travel with presets and session recall:

```
TEMPORAL_STATE
  ROUTING     FEEDBACK / MODULE... / BRANCH...
  MODULATION  LFO... / MSEG...(+POINT) / ROUTE...
```

Effect parameters remain APVTS parameters (automatable). Modulation route
depths and source shapes are preset state today; promoting them to automatable
parameters is a planned refactor.

## Current milestone boundary
The source package contains a compiled and validated plugin shell, the shared
parameter registry, the hybrid graph with parallel branches and bounded
feedback, the modulation source and matrix engine, and a functional resizable
editor. The Spectral Delay runs a true STFT engine (banded complex delay with
per-bin phase history plus a per-bin Taps mode), the Frequency Shifter is a
true SSB Hilbert/IQ design, the Pitch Shifter is a phase vocoder, and the Beat
Repeater is transport-synchronised with transient triggering and probability.
Remaining work is release engineering: localisation, a full accessibility
audit, code signing, and validation in a broader DAW matrix.
