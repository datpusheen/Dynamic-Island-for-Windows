# Data Model: Apple-Grade Fluid Audio Waveform Bars

**Feature**: `003-apple-fluid-waveform` | **Date**: 2026-12-29 | **Spec**: [spec.md](./spec.md)

This document defines the data structures, invariants, validation rules, and playback visual state machine for the upgraded 6-bar Classic Bars visualizer.

---

## 1. Extended Existing Entity: `BitmapPixels`

Located in `dynamic-island-for-windows.wh.cpp` (`L14922-L14928`), immutable and shared via `PixelsRef`.

| Field | Type | Default | Description |
|---|---|---|---|
| `sampledAccent` | `D2D1_COLOR_F` | `#4cc9f0` | Existing dominant vibrant accent (unchanged). |
| `waveformGradient` *(new)* | `D2D1_COLOR_F[3]` | Harmonious cyan→blue→violet stops derived from `#4cc9f0` | Left, middle, and right horizontal gradient stops extracted from the album artwork histogram and contrast-checked against the island background. |
| `hasWaveformGradient` *(new)* | `bool` | `false` | `true` when `DecodeBitmapToPixels` populated `waveformGradient` from qualifying artwork pixels (or synthesized analogous stops from a qualifying primary bucket). |

---

## 2. Pure Core Module: `WaveformCore`

Delimited by `// ==WaveformCore begin==` and `// ==WaveformCore end==` in `dynamic-island-for-windows.wh.cpp` (zero Win32/D2D dependencies, extracted by `tests/run_waveform_core_tests.ps1`).

### Constants

- `kBarCount = 6`
- `kFftSize = 2048`, `kFftHalf = 1024`, `kFftLog2 = 11`, `kFftHop = 1024`
- `kBandEdges[7] = {20.0f, 81.0f, 170.0f, 527.0f, 1500.0f, 4500.0f, 10000.0f}`
- `kWindowCal[6] = {1.828f, 1.765f, 1.324f, 1.351f, 1.369f, 1.424f}`
- `kBandGain[6] = {0.706f, 0.706f, 0.433f, 0.433f, 0.339f, 0.300f}`
- `kBandExp[6] = {1.15f, 0.85f, 0.75f, 0.85f, 0.70f, 0.75f}`
- `kPunch[6] = {3.45f, 2.07f, 3.45f, 11.5f, 1.38f, 1.38f}`, `kPunchBase = 1.05f`
- `kRefKernel[3] = {0.5f, 0.3f, 0.2f}`, `kGateLow = 0.35f`, `kSlowTau = 0.80f`, `kDeadbandLow = 0.01f`, `kDeadbandHigh = 0.06f`
- `kWidthExpansion = 0.145f`
- `kMaxAspectRatio = 1.95f` (`clusterW = min(rectW, rectH * kMaxAspectRatio)`)
- `kFixedStepDt = 0.002f` (500 Hz physics substep)
- `kMinFrameDt = 0.001f`, `kMaxFrameDt = 0.050f`
- `kPlayStiffness = 758.45f`, `kPlayDamping = 45.72f` (`ω_n = 27.54 rad/s`, `ζ = 0.83`)
- `kPauseStiffness = 484.0f`, `kPauseDamping = 44.0f` (`ζ = 1.0`, critically damped)
- `kPauseMixTau = 0.075f` (seconds)
- `kGradientCrossfadeTau = 0.22f` (seconds)
- `kHeightSettleEps = 0.003f`, `kVelocitySettleEps = 0.010f`, `kMixSettleEps = 0.005f`, `kColorSettleEps = 0.002f`

### `WaveformCore::ColorRgb`

| Field | Type | Range | Description |
|---|---|---|---|
| `r`, `g`, `b` | `float` | `[0.0f, 1.0f]` | Linear-safe display RGB triplet for pure gradient math and testing. |

### `WaveformCore::GradientStops`

| Field | Type | Description |
|---|---|---|
| `stops` | `std::array<ColorRgb, 3>` | Left (bar 1–2), center (bar 3–4), and right (bar 5–6) horizontal stops. |

### `WaveformCore::BarLayout`

Computed from any caller `rect` (`left`, `top`, `right`, `bottom`).

| Field | Type | Validation / Invariant |
|---|---|---|
| `count` | `int` | Always `6` (`kBarCount`). |
| `barWidth` | `float` | `> 0.0f` when `rect` has positive width/height; equals `clusterW / (6.0f + 5.0f * kGapRatio)`. |
| `gap` | `float` | `barWidth * kGapRatio`. |
| `clusterLeft` | `float` | `right - clusterW` (right-aligned inside caller rect). |
| `clusterRight` | `float` | `right`. |
| `centerY` | `float` | `(top + bottom) * 0.5f`. |
| `minHeight` | `float` | Equals `barWidth` (exact circular dot at rest). |
| `maxHeight` | `float` | `std::max(minHeight, (bottom - top) * 0.88f)`. |

Helper `BarLeft(int i)` returns `clusterLeft + i * (barWidth + gap)` for `0 <= i < 6`.

### `WaveformCore::BarSpring`

| Field | Type | Range | Description |
|---|---|---|---|
| `height` | `float` | `[0.0f, 1.0f]` | Normalized bar extension (`0.0` = circular dot, `1.0` = `maxHeight`). |
| `velocity` | `float` | finite float | Current rate of change of `height` (units/sec). |

### `WaveformCore::Animator`

Render-thread-owned state tracking the continuous Classic Bars lifecycle.

| Field | Type | Default | Description |
|---|---|---|---|
| `bars` | `std::array<BarSpring, 6>` | `{0, 0}` × 6 | Independent per-bar spring states (left bass → right treble). |
| `pauseMix` | `float` | `1.0f` | `0.0f` = active playing tone/state, `1.0f` = paused dimmed dot state. |
| `currentStops` | `GradientStops` | default accent stops | Crossfaded active 3-stop horizontal gradient. |
| `initialized` | `bool` | `false` | Snaps `currentStops` and `pauseMix` on first draw after creation/reset. |
| `settled` | `bool` | `true` | `true` when paused and all springs, `pauseMix`, and gradient stops have reached their targets within settle epsilons. |

### `WaveformCore` Pure Functions

- `MapBandsTo6(const float bands24[24], float out6[6])` — Left-to-right 4-band grouping (`0.55 * max + 0.45 * mean`), moderate perceptual calibration, power shaping, silence gate (`< 0.025f → 0.0f`), clamp `[0.0f, 1.0f]`.
- `ComputeBarLayout(float left, float top, float right, float bottom) -> BarLayout`
- `SynthesizeAnalogousGradient(ColorRgb base) -> GradientStops` — Used for monochrome covers, missing artwork, and non-`Auto` accent overrides.
- `ApplyPauseDim(const GradientStops& base, float pauseMix) -> GradientStops` — Softly dims color intensity/saturation toward neutral gray-white as `pauseMix → 1.0f`, preserving legibility on dark surfaces.
- `Animator::Step(float dt, bool playing, const float target6[6], const GradientStops& targetStops)` — Clamps `dt`, substeps all 6 springs asymmetrically (or toward `0.0f` when `!playing`), eases `pauseMix` and `currentStops`, snaps to exact targets when within epsilons, and updates `settled`.
- `Animator::IsTransitioning() const -> bool` — Returns `!settled`.

---

## 3. Renderer Additions (Render Thread Only)

Added to `Renderer` (`L43941+`):

| Member | Type | Purpose |
|---|---|---|
| `waveformAnim_` | `WaveformCore::Animator` | Shared continuous physics & gradient state for Classic Bars. |
| `waveformLastStepAt_` | `double` | Last frame timestamp `now` processed by `waveformAnim_.Step(...)` (`-1.0` default); prevents double-stepping when expand/collapse crossfades draw twice in the same frame. |
| `waveformBrush_` | `ComPtr<ID2D1LinearGradientBrush>` | Cached horizontal linear gradient brush (reset on device loss in `ReleaseCachedResources` alongside cached brushes). |
| `waveformBrushStops_` | `WaveformCore::GradientStops` | Last gradient stops uploaded to `waveformBrush_`. |
| `waveformBrushPauseMix_` | `float` | Last `pauseMix` applied to `waveformBrush_` (`-1.0f` forces rebuild). |
| `IsWaveformTransitioning() const` | method | Exposes `waveformAnim_.IsTransitioning()` to the render loop's `continuousAnimation` gate. |
| `SnapWaveformSettled()` | method | Calls `waveformAnim_.SnapSettled()` and resets `waveformLastStepAt_ = -1.0` when `!mediaShown || stripActive || style != Bars`. |

---

## 4. Playback Visual State Machine

```mermaid
stateDiagram-v2
    [*] --> PausedIdle
    PausedIdle --> Playing: "media.playing == true & visible"
    Playing --> Playing: "track change (no domino; crossfade gradient)"
    Playing --> SilenceWhilePlaying: "all 6 mapped targets == 0"
    SilenceWhilePlaying --> Playing: "any mapped target > 0"
    Playing --> PauseSettling: "media.playing == false"
    SilenceWhilePlaying --> PauseSettling: "media.playing == false"
    PauseSettling --> Playing: "media.playing == true (resumes from current height)"
    PauseSettling --> PausedIdle: "all springs, pauseMix & colors settled"
    Playing --> HiddenSuspended: "fullscreen / excluded / hidden / Strip mode"
    PauseSettling --> HiddenSuspended: "fullscreen / excluded / hidden / Strip mode"
    SilenceWhilePlaying --> HiddenSuspended: "fullscreen / excluded / hidden / Strip mode"
    HiddenSuspended --> Playing: "visible & media.playing == true"
    HiddenSuspended --> PausedIdle: "visible & media.playing == false"
```

| State | `g_audioCaptureNeeded` | `IsWaveformTransitioning()` | Bar Targets | Visual Result |
|---|---|---|---|---|
| `Playing` | `true` | `true` (active motion) | `MapBandsTo6(state.bands)` | 6 lively independent capsules with artwork gradient. |
| `SilenceWhilePlaying` | `true` (listening for audio) | `true` while decaying, then `false` once bars settle | `0.0f` × 6 | Bars glide to 6 circular dots; no jitter or flicker. |
| `PauseSettling` | `false` (loopback stops immediately) | `true` | `0.0f` × 6, `pauseMix → 1.0f` | Smooth cushioned collapse (`< 0.5 s`) into 6 dimmed dots. |
| `PausedIdle` | `false` | `false` | N/A (not stepping) | 6 still circular dots; `0%` periodic redraws & audio CPU. |
| `HiddenSuspended` | `false` | `false` | Reset/paused cleanly | Island hidden or Strip mode; zero audio/render activity. |

---

## 5. Validation Rules Traceability

| Rule | Enforced By | Spec Requirement |
|---|---|---|
| Exactly 6 bars on all 3 surfaces, matching 6 dots when paused | `WaveformCore::kBarCount == 6` & routing `!playing` through `DrawWaveform` | `FR-005`, `FR-006`, `FR-009` |
| Strict left-to-right low-to-high band order with compensated mid/high | `WaveformCore::MapBandsTo6` | `FR-001`, `FR-003` |
| Refresh-rate independent spring physics (60/120/144/240 Hz parity) | `kFixedStepDt = 0.002f` substep loop | `FR-002`, `SC-002` |
| Silence produces clean resting dots without jitter | `kSilenceFloor = 0.025f` + settle snap | `FR-004`, `SC-005` |
| Zero idle CPU after pause collapse settles | `IsWaveformTransitioning()` + `g_audioCaptureNeeded` | `FR-007`, `SC-004` |
| 3-stop artwork gradient, dark-cover floor, crossfade & pause dim | `DecodeBitmapToPixels` + `EnsureContrastAgainstBackground` + `ApplyPauseDim` | `FR-008`, `SC-006` |
| No domino-ripple on `Bars`; intact animations on `Orb`/`Plasma`/`Led` | `DrawSpectrum` style check | `FR-009`, `FR-010` |
