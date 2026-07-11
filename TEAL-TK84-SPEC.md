# TEAL TK84 — Stereo VCA Compressor

**Product:** TEAL TK84 Stereo VCA Compressor
**Manufacturer:** TEAL (Tekk Engineering Audio Labs) — a TEKK product line
**Category:** Stereo bus / mix compressor with integrated transient processor
**Formats:** VST3 · AU · AAX · CLAP (64-bit)
**Document:** Engineering Specification Sheet — Rev. A
**Status:** Pre-release / development specification

---

## 1. Product Overview

The TK84 is a stereo VCA compressor in the classic bus-compressor tradition: a
feed-forward gain computer driving a matched pair of precision VCA gain cells,
with a shared (linked) stereo sidechain for rock-solid imaging. On top of the
core compressor, the TK84 adds a dedicated **transient processing stage** with
independent level and intensity controls, allowing attack energy to be
reinforced or suppressed *after* the compressor has done its work — glue and
punch in one box.

All primary controls are **stepped**, making settings instantly recallable and
perfectly matched across sessions and channels. Gain reduction is shown on a
12-segment LED ladder; the output working point is monitored on an
**illuminated analog-ballistics VU meter**. A true hard-bypass switch removes
the entire processing path from the signal chain.

### Feature Summary

| Feature | Implementation |
|---|---|
| Topology | Feed-forward stereo VCA, linked sidechain |
| Threshold | Stepped, −40 dB to +10 dB |
| Ratio | 8-position switch, 1.5:1 to ∞:1 (limit) |
| Attack | 8-position switch, 0.05 ms – 100 ms |
| Release | 7-position switch, 50 ms – 2.4 s + program-dependent Auto |
| Transient stage | Level (±12 dB) and Intensity (0–100 %) controls |
| GR metering | 12-segment LED ladder, 0.5–20 dB |
| Output metering | Illuminated stereo VU, VU ballistics, switchable reference |
| Output level | Stepped make-up gain, −20 dB to +20 dB |
| Bypass | Hard bypass, click-free, latency-compensated |

---

## 2. Signal Path Topology

```
IN L ──┬─► [Input Trim] ──► [VCA Gain Cell L] ──► [Transient Stage L] ──► [Output Gain] ──► OUT L
       │                          ▲                        ▲
       │                          │                        │
       ├─► ┌──────────────────────┴─────────┐   ┌──────────┴─────────┐
       │   │  LINKED STEREO SIDECHAIN       │   │ TRANSIENT DETECTOR │
       │   │  (max-of-L/R RMS+peak hybrid)  │   │ (envelope split)   │
       ├─► │  Threshold → Ratio → Knee      │   │ Level / Intensity  │
       │   │  Attack / Release timing       │   └──────────▲─────────┘
       │   └──────────────────────┬─────────┘              │
       │                          ▼                        │
IN R ──┴─► [Input Trim] ──► [VCA Gain Cell R] ──► [Transient Stage R] ──► [Output Gain] ──► OUT R
                                                            │
                              [12-seg GR LED]     [Illuminated VU meter]
```

- **Feed-forward detection:** the sidechain taps the input (pre-VCA), giving
  the fast, assertive character associated with modern VCA bus compressors.
- **Linked stereo sidechain:** a single control voltage drives both gain
  cells. Detection uses the maximum of the L/R detector outputs, preventing
  image shift on hard-panned material.
- **Transient stage placement:** post-compressor, pre-output-gain. This lets
  the compressor set the density and the transient stage restore (or further
  tame) the attack portion independently.

---

## 3. Front Panel Controls

All rotary controls are **stepped potentiometers / rotary switches**. Every
detent is an exact, recallable value; there are no in-between positions.
Double-click resets any control to its default. Fine automation between steps
is not generated — automation snaps to detents, matching hardware behavior.

### 3.1 THRESHOLD

| Property | Specification |
|---|---|
| Type | Stepped potentiometer, 26 detents |
| Range | −40 dBFS to +10 dBFS |
| Step size | 2 dB |
| Default | −10 dBFS |
| Law | Linear-in-dB |

Sets the level above which gain reduction begins. Calibrated against the
internal detector reference (see §5.2).

### 3.2 RATIO

| Property | Specification |
|---|---|
| Type | 8-position rotary switch |
| Positions | 1.5:1 · 2:1 · 3:1 · 4:1 · 6:1 · 8:1 · 10:1 · ∞:1 (LIMIT) |
| Default | 4:1 |

At ∞:1 the gain computer operates as a limiter with the knee narrowed
automatically (see §5.3). The 1.5:1 and 2:1 positions pair with slow attack
settings for transparent mix-bus glue.

### 3.3 ATTACK

| Property | Specification |
|---|---|
| Type | 8-position rotary switch |
| Positions | 0.05 ms · 0.1 ms · 0.3 ms · 1 ms · 3 ms · 10 ms · 30 ms · 100 ms |
| Default | 10 ms |
| Definition | Time to reach 63 % (1 − 1/e) of final gain reduction for a 10 dB overshoot step |

The two fastest positions (0.05 / 0.1 ms) engage automatic 4× sidechain
oversampling to keep the detector accurate at high frequencies and to control
attack-stage aliasing.

### 3.4 RELEASE

| Property | Specification |
|---|---|
| Type | 7-position rotary switch |
| Positions | 50 ms · 100 ms · 200 ms · 400 ms · 800 ms · 1.6 s · 2.4 s + **AUTO** |
| Default | AUTO |
| Definition | Time to recover 63 % of gain reduction after signal falls below threshold |

**AUTO** is a program-dependent dual time-constant release: a fast integrator
(~120 ms) handles transient recovery while a slow integrator (~1.2 s) tracks
average density. The composite curve releases quickly after short peaks and
slowly after sustained level, minimizing pumping on full mixes.

### 3.5 TRANSIENT — LEVEL

| Property | Specification |
|---|---|
| Type | Stepped potentiometer, 25 detents |
| Range | −12 dB to +12 dB |
| Step size | 1 dB |
| Default | 0 dB (stage neutral) |

Sets the gain applied to the isolated transient component. Positive values
restore or exaggerate attack energy lost to compression; negative values
soften attacks further. At 0 dB the stage is mathematically transparent
(unity, no envelope split applied to the output).

### 3.6 TRANSIENT — INTENSITY

| Property | Specification |
|---|---|
| Type | Stepped potentiometer, 21 detents |
| Range | 0 % to 100 % |
| Step size | 5 % |
| Default | 50 % |

Controls the sensitivity and window of the transient detector:

- **Low intensity:** only the sharpest, fastest onsets are treated (short
  detection window, high onset-slope threshold). Surgical snare/kick front-edge
  work.
- **High intensity:** broader onset detection (longer window, lower slope
  threshold) — more of the attack body of each hit is included in the
  transient component. Bigger, more obvious shaping.

Internally, Intensity scales the differential between the fast envelope
follower (0.1–2 ms, intensity-mapped) and the slow follower (20–80 ms,
intensity-mapped), and sets the crest-slope gate that qualifies an event as a
transient.

### 3.7 OUTPUT

| Property | Specification |
|---|---|
| Type | Stepped potentiometer, 41 detents |
| Range | −20 dB to +20 dB |
| Step size | 1 dB |
| Default | 0 dB |

Clean make-up gain applied at the end of the chain, after the transient stage.
Fully linear; no additional coloration.

### 3.8 BYPASS

| Property | Specification |
|---|---|
| Type | Latching switch with status LED |
| Behavior | True hard bypass — entire DSP path removed |
| Transition | 10 ms equal-power crossfade (click-free) |
| Latency | Reported latency held constant in both states (bypass is delay-compensated so A/B comparisons stay time-aligned) |

### 3.9 Secondary Controls (shift-layer / rear panel)

| Control | Range | Default | Notes |
|---|---|---|---|
| SC HPF | Off · 60 · 90 · 120 · 185 Hz | Off | Sidechain high-pass; keeps low end from pumping the bus |
| Stereo Link | 100 % / 50 % / 0 % (dual mono) | 100 % | 0 % splits detectors per channel |
| Input Trim | ±6 dB, 0.5 dB steps | 0 dB | Pre-detector calibration |
| VU Reference | −20 / −18 / −14 dBFS = 0 VU | −18 dBFS | Sets VU meter operating point |
| GR Meter Range | ×1 (0.5–20 dB) / ×0.5 (0.25–10 dB) | ×1 | High-resolution mode for gentle bus settings |

---

## 4. Metering

### 4.1 LED Gain Reduction Meter

| Property | Specification |
|---|---|
| Type | 12-segment LED ladder, amber |
| Scale (×1) | 0.5 · 1 · 1.5 · 2 · 3 · 4 · 5 · 6 · 8 · 10 · 15 · 20 dB |
| Ballistics | Attack: instantaneous (sample-accurate peak GR); Release: 300 ms per 10 dB fallback |
| Peak hold | Top-most lit segment held 1.5 s (defeatable) |
| Source | Composite control voltage (post stereo link) |

### 4.2 Illuminated VU Meter (Working Point Control)

| Property | Specification |
|---|---|
| Type | Stereo needle VU, warm-white backlit, teal face |
| Ballistics | True VU per ANSI C16.5: 300 ms integration, 99 % deflection at 300 ms, ≤1.5 % overshoot |
| Reference | 0 VU = −18 dBFS (switchable −20 / −18 / −14) |
| Range | −20 VU to +3 VU |
| Source | Post-output-gain (final working point) |
| Peak LED | Per-channel red LED at −0.3 dBFS true peak, 2 s hold |

The VU is intentionally placed **after** the output control so the meter shows
the actual level being handed to the next stage — set the needle to ride
around 0 VU and the TK84 is at its calibrated working point.

---

## 5. Compressor Section — DSP Specification

### 5.1 Gain Cell Model

- Modeled on a precision monolithic VCA gain cell (THAT 2181-class,
  exponential control law, Class-A output stage).
- Control-voltage law: exactly exponential (dB-linear), 6.1 mV/dB modeled
  constant.
- VCA nonlinearity model: level-dependent low-order odd harmonics under heavy
  gain reduction (≤0.05 % THD at 10 dB GR, 1 kHz, matching spec-grade VCA
  behavior); switchable off ("Clean" mode) for zero-distortion operation.

### 5.2 Detector

| Property | Specification |
|---|---|
| Type | Hybrid RMS + peak detector |
| Blend | RMS-weighted at slow attacks, peak-weighted at fast attacks (automatic, tied to Attack switch) |
| RMS window | 5 ms equivalent |
| Reference | 0 dB detector reference = −18 dBFS sine RMS |
| Link | Max(L, R) at 100 % link; per-channel at 0 % |

### 5.3 Gain Computer

| Property | Specification |
|---|---|
| Knee | Soft knee, width auto-scaled: 6 dB at 1.5:1 narrowing to 1 dB at ∞:1 |
| Transfer accuracy | ±0.1 dB against ideal static curve |
| Max gain reduction | 40 dB |
| Smoothing | One-pole attack / dual-pole release ballistics computed in the log domain |

### 5.4 Timing Implementation

- Attack/release coefficients recomputed per sample rate; time constants are
  sample-rate invariant.
- Fast-attack positions (≤0.1 ms) run the sidechain at 4× internal rate with
  polyphase decimation of the control signal.
- AUTO release: parallel fast/slow integrators (120 ms / 1.2 s) with
  crest-factor-weighted mixing.

---

## 6. Transient Processing Section — DSP Specification

| Property | Specification |
|---|---|
| Method | Dual envelope-follower differential (fast vs. slow), level-independent onset detection |
| Fast follower | 0.1–2 ms attack (mapped from Intensity) |
| Slow follower | 20–80 ms attack (mapped from Intensity) |
| Sustain handling | Sustain component passed at unity; only the transient differential is gained |
| Gain application | Smooth multiplicative envelope; no lookahead required, zero added latency in Clean mode |
| Clip safety | Soft-saturating ceiling at +6 dBFS internal to prevent transient-boost overs before the output control |
| Stereo behavior | Linked detection (follows Stereo Link setting) to preserve imaging on boosted hits |

Because detection is **level-independent** (slope/differential based, not
threshold based), the Transient stage responds identically at any input level
— consistent behavior whether it is fed a quiet drum bus or a hot 2-bus.

---

## 7. Audio Performance

| Parameter | Specification |
|---|---|
| Internal processing | 64-bit floating point throughout |
| Sample rates | 44.1 kHz – 192 kHz native |
| Oversampling | Sidechain: automatic 4× on fast attacks; Signal path: switchable Off / 2× / 4× (linear-phase decimators) |
| Frequency response | 20 Hz – 20 kHz ±0.05 dB (unity, no GR, Clean mode) |
| THD+N (Clean mode) | < 0.0001 % (unity gain, 1 kHz, −6 dBFS) |
| THD (VCA model, 10 dB GR) | ≤ 0.05 %, predominantly 3rd harmonic |
| Dynamic range | > 140 dB (limited only by host I/O) |
| Latency | 0 samples (Clean, OS Off) · 32 samples at 2× OS · 64 samples at 4× OS — reported to host |
| Channel matching | Perfect (shared control voltage at 100 % link) |

---

## 8. Host Integration & UI

| Property | Specification |
|---|---|
| Formats | VST3, AU (v2), AAX Native, CLAP — 64-bit only |
| Framework | JUCE 8 |
| Automation | All front-panel and shift-layer parameters; stepped parameters exposed as discrete/enumerated to the host |
| Presets | Factory bank (bus glue, drum bus, parallel crush, limit, transient-restore) + user bank, host-agnostic .tk84p format |
| A/B | Two-slot compare with copy |
| GUI | Vector, resizable 80–200 %, HiDPI/Retina; teal-on-charcoal TEAL house style; VU face illumination follows plugin power state |
| Mouse behavior | Detent-snapped drag; scroll-wheel steps one detent; double-click = default; Ctrl/Cmd-drag not applicable (stepped by design) |
| State | Full state saved in session; settings identical across formats |

### System Requirements

| Platform | Minimum |
|---|---|
| Windows | Windows 10 (21H2) or later, x64, SSE4.2 |
| macOS | macOS 12+, Intel & Apple Silicon (universal binary) |
| RAM / CPU | 4 GB RAM; approx. 0.3 % of one modern core per instance (Clean, OS Off) |

---

## 9. Calibration & Operating Notes

1. **Set the working point first.** With Bypass engaged, trim your source so
   the VU reads around 0 VU (−18 dBFS reference). The detector calibration
   and factory presets assume this operating point.
2. **Glue recipe:** Ratio 2:1, Attack 30 ms, Release AUTO, Threshold for
   1–3 dB on the GR ladder, Transient Level +2 dB / Intensity 40 % to give
   back the front edge.
3. **Drum bus punch:** Ratio 4:1, Attack 10 ms, Release 200 ms, 4–6 dB GR,
   Transient Level +6 dB / Intensity 65 %.
4. **Limit mode:** ∞:1, Attack 0.05 ms (4× SC oversampling engages
   automatically), Release 100 ms; use GR meter ×0.5 range off, watch the
   peak LEDs.
5. Stepped controls mean any setting can be written down and recalled exactly
   — log detent positions, not knob pictures.

---

## 10. Specification Summary (Quick Reference)

```
THRESHOLD   −40 … +10 dBFS, 2 dB steps                (default −10)
RATIO       1.5 / 2 / 3 / 4 / 6 / 8 / 10 / ∞ : 1      (default 4:1)
ATTACK      0.05 / 0.1 / 0.3 / 1 / 3 / 10 / 30 / 100 ms (default 10)
RELEASE     50 / 100 / 200 / 400 / 800 / 1600 / 2400 ms / AUTO (default AUTO)
TRANS LVL   −12 … +12 dB, 1 dB steps                  (default 0)
TRANS INT   0 … 100 %, 5 % steps                      (default 50)
OUTPUT      −20 … +20 dB, 1 dB steps                  (default 0)
SC HPF      Off / 60 / 90 / 120 / 185 Hz              (default Off)
LINK        100 / 50 / 0 %                            (default 100)
GR METER    12-seg LED, 0.5–20 dB (×1) or 0.25–10 dB (×0.5)
VU METER    Illuminated stereo VU, 0 VU = −20/−18/−14 dBFS
BYPASS      Hard, delay-compensated, 10 ms crossfade
LATENCY     0 / 32 / 64 samples (OS Off / 2× / 4×)
```

---

*TEAL TK84 — Rev. A engineering specification. Subject to change during
development. TEAL and TK84 are product designations of Tekk Engineering Audio Labs.*
