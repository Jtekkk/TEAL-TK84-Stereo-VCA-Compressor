# TEAL TK84 — Stereo VCA Compressor

Implementation of the TK84 stereo VCA bus compressor + transient processor per
[`TEAL-TK84-SPEC.md`](TEAL-TK84-SPEC.md): feed-forward stepped-control VCA
compressor with linked stereo sidechain, program-dependent Auto release,
dual-envelope transient stage, THAT-2181-class VCA colour model, 12-segment
LED gain-reduction ladder and ANSI-ballistics illuminated VU metering.

## Downloads / Installing (Windows)

Run `dist/TEAL-TK84-Setup-<version>.exe`. It installs:

- **VST3** → `C:\Program Files\Common Files\VST3\TEAL TK84.vst3` (always)
- **Standalone app** → `C:\Program Files\TEAL\TK84` + Start Menu shortcut (optional)

64-bit Windows 10 (21H2) or later. Uninstall via Settings → Apps.

## Building from source

Requires CMake ≥ 3.22, Ninja, and a JUCE checkout (or let CMake fetch JUCE 8.0.8).

### Linux (native, used for the validation suite)

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DTK84_JUCE_DIR=/path/to/JUCE -DTK84_BUILD_TESTS=ON
ninja -C build
./build/tk84_tests_artefacts/Release/tk84_tests   # DSP validation suite
```

### Windows x64 (cross-compiled from Linux with mingw-w64)

The Windows build uses **JUCE 7.0.12** (JUCE 8's mandatory Direct2D renderer
needs `d2d1_3.h`, which mingw-w64 ≤ 11 doesn't ship). The plugin code is
version-agnostic across JUCE 7/8.

```sh
cmake -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x64.cmake \
      -DTK84_JUCE_DIR=/path/to/JUCE7
ninja -C build-win
# NOTE: makensis resolves paths relative to the .nsi script — pass absolute paths
makensis "-DARTEFACTS=$PWD/build-win/TK84_artefacts/Release" \
         "-DOUTFILE=$PWD/dist/TEAL-TK84-Setup-1.0.0.exe" installer/tk84.nsi
```

## Format / scope notes vs. the spec

- **Built here:** VST3 (Windows x64 + Linux) and Standalone. 
- **Not built in this environment:** AU (requires macOS), AAX (requires the
  licensed Avid SDK), CLAP (omitted from this build; the spec lists it — can
  be added via clap-juce-extensions).
- Host-side processing is 32-bit float (JUCE plugin client); detector,
  ballistics and filter state run in 64-bit double internally.
- Reported latency is 0 (OS off) and the exact FIR group delay at 2×/4×
  (JUCE equiripple half-band, integer latency mode) — nominally the spec's
  32/64 samples.

## Repository layout

- `Source/` — plugin code (`dsp/`, `gui/`, `state/`)
- `tests/` — offline DSP validation suite (spec acceptance numbers)
- `installer/tk84.nsi` — NSIS script for the Windows installer
- `cmake/mingw-w64-x64.cmake` — proven cross-compile toolchain
- `DESIGN-NOTES.md` — architecture map and build notes

License: AGPL-3.0 (see `LICENSE`). JUCE under its (A)GPL terms.
