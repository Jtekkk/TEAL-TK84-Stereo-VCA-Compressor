# TK84 — Implementation notes & agent working agreement

Read `TEAL-TK84-SPEC.md` first — it is the product truth. This file maps the
spec onto the codebase and sets the rules for parallel work.

## Environment quirk (IMPORTANT)

The container's `PATH` env var is broken. Begin **every** bash command with:

```
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:/root/.local/bin
```

## Build

A warm build tree exists at `build/` (JUCE 8.0.8 from `/home/user/JUCE`,
Ninja, Release, tests ON). It was configured with:

```
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DTK84_JUCE_DIR=/home/user/JUCE -DTK84_BUILD_TESTS=ON
```

**Concurrency rule:** multiple agents share this tree. Compile ONLY your own
object files, never full targets (full-target links race with other agents):

```
ninja -C build -j2 CMakeFiles/TK84.dir/Source/dsp/CompressorEngine.cpp.o
```

(Object paths follow that pattern for every file under `Source/`. The
orchestrator does the full link + test runs after integration.)

## Module map & ownership

| Files | Owner | Notes |
|---|---|---|
| `CMakeLists.txt`, `Source/Parameters.h`, `Source/PluginProcessor.{h,cpp}` | orchestrator | **Do not edit.** |
| `Source/dsp/CompressorEngine.cpp` | agent D1 | sidechain + gain computer |
| `Source/dsp/TransientShaper.cpp`, `Source/dsp/VCAModel.cpp` | agent D2 | transient stage + VCA colour |
| `Source/dsp/MeterBallistics.cpp` | agent D3 | GR ladder + ANSI VU ballistics |
| `Source/gui/TealLookAndFeel.cpp`, `Source/gui/SteppedKnob.cpp` | agent G1 | house style + stepped controls |
| `Source/PluginEditor.{h,cpp}`, `Source/gui/LedGRMeter.cpp`, `Source/gui/VUMeterComponent.cpp` | agent G2 | layout + meters |
| `Source/state/PresetManager.cpp` | agent S1 | factory bank, A/B, .tk84p |
| `tests/TestMain.cpp` | agent T1 | validation suite |

Headers under `Source/dsp/`, `Source/gui/`, `Source/state/` carry **frozen
public APIs** (marked in each header). Implementation lives behind pimpl
(`struct X::Impl`) — put your state there; do not change public signatures.
G1/G2 exception: paint/behaviour internals in gui headers marked
"implementation may extend" can gain private members, but ctors and the
setter contracts stay fixed. G2 owns `PluginEditor.h` outright (ctor frozen).

## Architecture decisions (already wired in PluginProcessor.cpp)

- All stepped params are `AudioParameterChoice` (raw value == choice index).
  Value tables/helpers: `Source/Parameters.h` (`tk84::params`).
- Processing order per block: input trim → engine gain computation →
  per-sample gain multiply → `VCAModel` (colour) → `TransientShaper` →
  downsample (if OS) → output gain → VU metering → bypass crossfade.
- Signal-path oversampling: `juce::dsp::Oversampling`, FIR equiripple,
  integer latency; engine/shaper/VCA/GR-ballistics run in the OS domain via
  `setSampleRate(baseRate * factor)`. `prepare(maxRate, maxBlock)` must
  allocate for `192k*4` / `maxBlock*4`; `setSampleRate` must be RT-safe
  (no allocation).
- Hard bypass: pristine pre-trim dry tap, latency-matched delay line,
  10 ms equal-power crossfade; host bypass maps to our param via
  `getBypassParameter()`.
- Meters: audio thread writes `MeterTelemetry` atomics once per block; the
  editor polls on a 30 Hz timer.
- Detector reference: 0 dB detector = −18 dBFS sine RMS
  (`params::kDetectorRefDbFS`). Threshold dBFS values are calibrated against
  this reference: a −10 dBFS threshold means GR starts when the detector
  reads −10 dBFS-equivalent level (see spec §5.2/§3.1).

## Style

C++17, JUCE idioms, 4-space indent, `juce::` explicit. Keep code compatible
with BOTH JUCE 8.0.8 and JUCE 7.0.12 (the Windows cross-build uses 7):
avoid APIs new in 8 (e.g. `juce::FontOptions`, `Slider::onDragEnd` is fine,
`approximatelyEqual` exists in both). When unsure, check
`/home/user/JUCE7/modules` too. Deprecation warnings are acceptable; errors
are not.
