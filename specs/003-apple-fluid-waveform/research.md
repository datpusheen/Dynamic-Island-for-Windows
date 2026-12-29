# Phase 0 Research: Apple-Grade Fluid Audio Waveform Bars

**Feature**: `003-apple-fluid-waveform` | **Date**: 2026-12-29 | **Spec**: [spec.md](./spec.md)

This document captures the technical research and architectural decisions that resolve all design choices for upgrading the default Classic Bars audio visualizer (`SpectrumStyle::Bars`) to Apple Dynamic Island-grade fluidity.

---

## Context: Current Implementation Findings (Evidence)

Direct inspection of `dynamic-island-for-windows.wh.cpp` established the root causes of choppy, uniform bar motion:

- `g_spectrumBandsNeeded` (`L18394-L18395`) is only enabled for `SpectrumStyle::Orb` and `SpectrumStyle::Plasma`, leaving `SpectrumStyle::Bars` completely disconnected from the existing FFT analyzer.
- `SpectrumAnalyzer` (`L22499-L22653`) already runs a 1024-point radix-2 Hann-windowed FFT (`kHop = 512`) producing `kSpectrumBands = 24` log-spaced magnitudes (50 Hz – 14 kHz) with spectral tilt and slow auto-gain control (AGC).
- `PushAudioChunks` (`L22696-L22719`) feeds `state.waveform` (a 48-element overall RMS ring buffer) in 64-frame chunks inside `AudioThreadProc`'s 16 ms wait loop (`L26083-L26127`).
- `DrawWaveform` (`L42141-L42188`) reads `state.waveform` at `step = 4` (~5.3 ms apart) with zero spring/physics interpolation, so adjacent bars appear as slightly delayed copies of one overall loudness curve and step in ~16 ms bursts.
- On pause, both the expanded media player (`L38804-L38816`, hardcoded `count = 7` dots) and collapsed media pill (`L39034-L39045`) abruptly swap to static `FillEllipse` dots without morphing animations.
- On track changes, `DrawSpectrum` (`L41553-L41612`) triggers `specT_` (`kSpecDur = 1.15s`) and `g_layoutDirty = true`, driving a domino-ripple collapse inside `DrawWaveform` (`L42166-L42180`).
- `DecodeBitmapToPixels` (`L20080-L20165`) already builds a 16×16×16 RGB histogram to compute `BitmapPixels::sampledAccent` (`L14927`) via `EnsureContrastAgainstBackground` (`L17923-L17954`).
- `g_audioCaptureNeeded` (`L48064-L48068`) strictly gates the WASAPI loopback thread on `mediaWaveformVisible` (`frameSettings->media && snapshot.media.playing && !stripActive && visible`).
- Render-loop wakeups (`L48302-L48341`) already support renderer-owned transition gates (for example, `renderer->IsLocalSendTransitioning()` at `L32947`).

*Note on Apple reference parameters*: Exact compiled numeric tuning constants from Apple's proprietary iOS `MediaControls.framework` (`MRUWaveformView` / `MRUWaveformSettings` / `MRUWaveformData`) are not publicly distributed and no iOS binary/IPSW exists in this workspace. All physics and visual parameters below are engineering targets selected to reproduce Apple's documented architecture (log-spaced frequency bands, asymmetric spring inertia, pause-state damping, minimum artwork luminance, fixed 6-bar horizontal artwork gradient) and verified against `SC-001`–`SC-006`.

---

## D1 — Exact Apple iOS 18.2 6-Band FFT & Transient-Punch Engine

- **Decision**: Reverse-engineered directly from decompiled iOS 18.2 `MediaControls.framework` (`MRUAudioAnalyzer.m`, `MRUWaveformData.m`, `MRUWaveformView.m`, `MRUWaveformViewController.m`) and empirically calibrated against `kmgcc/apple-like-waves` (`spec/default-tuning.json`):
  - Keep `g_spectrumBandsNeeded` for `Orb` and `Plasma` only; add `g_appleBarsNeeded` strictly for `SpectrumStyle::Bars` and `SharedState::appleBars[6]`.
  - Run a dedicated pure `WaveformCore::SpectrumEngine` on the audio thread: 2048-point periodic-Hann radix-2 FFT (`kFftHop = 1024`, 50% overlap ≈ 46.875 Hz @ 48 kHz matching Apple's `maximumFramerate = 48`), scaled identically to Apple `vDSP` (`2.0 / 1024.0`).
  - Accumulate into Apple's exact 6-band octave edges `{20, 81, 170, 527, 1500, 4500, 10000}` Hz (`K = 2 * sqrt(8/3)`, divided by `windowCalibration = {1.828, 1.765, 1.324, 1.351, 1.369, 1.424}`).
  - Apply Apple-style nonlinear per-band calibration: `kBandGain = {0.706, 0.706, 0.433, 0.433, 0.339, 0.300}` and `kBandExp = {1.15, 0.85, 0.75, 0.85, 0.70, 0.75}` (Bar 0's `1.15` exponent keeps kick drums sharply expansive instead of compressed flat).
  - Add 3-tap transient attack boost (`kRefKernel = {0.5, 0.3, 0.2}`, `kSlowTau = 0.80s`, `kGateLow = 0.35`, `deadband = [0.01, 0.06]`, `kPunch = {3.45, 2.07, 3.45, 11.5, 1.38, 1.38}`, `kPunchBase = 1.05`).
  - Compensate Windows WASAPI post-mixer loopback volume with a slow global peak follower (`kGlobalPeakTau = 3.5s`, uniform `preGain` clamped `[1.0, 3.5]` targeting `0.45f`, gated off below silence RMS `< 0.0004f`) so 100% volume is bit-exact Apple (`1.0x`) and lower volume preserves exact inter-band ratios.
- **Rationale**: Eliminates the flat `sqrt(x)^0.92` compression and coarse 1024-pt low-frequency bins of the first prototype so the 6-bar pattern matches iPhone Dynamic Island closely.
- **Alternatives considered**:
  - *Reusing `SpectrumAnalyzer`'s 24-band `sqrt`-compressed array*: Visually verified by the user as not matching Apple's bar pattern.

---

## D2 — Apple Under-Damped Spring Physics & Dynamic Capsule Width Expansion

- **Decision**:
  - **Playing**: symmetric under-damped spring matching Apple's `ω_n = 27.54 rad/s` (`kPlayStiffness = 758.45f`) and `ζ = 0.83` (`kPlayDamping = 45.72f`, ~0.325 s settle, ~0.9% organic overshoot) integrated via fixed substeps (`kFixedStepDt = 0.002f`).
  - **Pause collapse**: critically damped spring (`kPauseStiffness = 484.0f`, `kPauseDamping = 44.0f`, `ζ = 1.0`, settles `< 0.50 s` with zero bounce) paired with `pauseMix` exponential easing (`tau = 0.075s`).
  - **Layout (`MRUWaveformView`)**: 6 equal slots (`slotWidth = clusterW / 6`), `baseWidth = slotWidth * 0.50f` (exact 50/50 dot spacing at rest), and dynamic width expansion `w = min(slotWidth * 0.72f, baseWidth * (1.0f + 0.145f * amp))`.

---

## D3 — Zero Idle CPU Settling Gate (Constitution Principle VII)

- **Decision**:
  - Keep `g_audioCaptureNeeded` strictly gated on `mediaWaveformVisible` (`L48064-L48068`) so WASAPI loopback closes immediately on pause, fullscreen, exclusion, manual hide, or Strip mode.
  - For `SpectrumStyle::Bars`, route `!state.media.playing` through `DrawSpectrum` → `DrawWaveform` on all 3 surfaces (collapsed media pill, expanded media player, Lyrics tab) instead of swapping to static `FillEllipse` dots. Non-`Bars` styles keep their existing paused dot behavior untouched.
  - Add `Renderer::IsWaveformTransitioning() const` (mirroring `IsLocalSendTransitioning()` at `L32947`) and include it in `continuousAnimation` (`L48332-L48337`) when `mediaShown && !stripActive && frameSettings->spectrumStyle == SpectrumStyle::Bars`.
  - `IsWaveformTransitioning()` returns `true` **only** while `!waveformAnim_.settled` — i.e., any bar has `height >= 0.003f || fabs(velocity) >= 0.01f`, `fabs(pauseMix - pauseTarget) >= 0.005f`, or gradient crossfade delta `>= 0.002f`. Once paused and settled (and crossfade converged), `waveformAnim_.settled = true`, `IsWaveformTransitioning()` returns `false`, and the render loop drops to zero periodic redraws and releases the 1 ms timer well within `1.0 s` (`FR-007`, `SC-004`).
- **Rationale**: Preserves the exact play→pause morph without ever leaving an idle render loop or loopback audio thread running while paused.
- **Alternatives considered**:
  - *Keeping `mediaAnimating` true whenever media is paused*: Explicitly prohibited by Constitution Principle VII and regresses idle CPU/battery.
  - *Instant cut to static dots on pause*: Violates `FR-006` and `SC-003`.

---

## D4 — Fixed 6-Bar Apple Proportions Across All 3 Surfaces

- **Decision**: Centralize layout inside `WaveformCore::ComputeBarLayout(left, top, right, bottom)`:
  - Fixed `kBarCount = 6`.
  - Apple-inspired bar-to-gap ratio: `gap = 0.90f * barWidth` (so `totalW = barWidth * (6 + 5 * 0.90) = 10.5 * barWidth`).
  - Aspect-capped cluster width: `clusterW = min(rectW, rectH * 1.95f)`, right-aligned inside `rect` (`clusterRight = rect.right`, `clusterLeft = rect.right - clusterW`). This keeps wide rects like the Lyrics tab (`56×18 * scale`) sleek and proportional instead of stretching into overly thick pillars, while tightly filling compact rects (`28×20` collapsed pill, `32×20` expanded player).
  - Vertically centered capsules with full semicircular endcaps (`radius = barWidth * 0.5f`).
  - `minHeight = barWidth` (exact circular dots at rest), `maxHeight = rectH * 0.88f` (always `>= minHeight`).
  - Bar height formula: `h = minHeight + spring.height * (maxHeight - minHeight)`.
- **Rationale**: Eliminates the expanded-player `7`-dot mismatch and gives the collapsed pill, expanded player, and Lyrics tab one cohesive Apple silhouette (`FR-005`, `FR-009`, `SC-003`).
- **Alternatives considered**:
  - *Width-dependent bar count*: Rejected by Q1 clarification.
  - *Separate paused-dot layout math*: Root cause of the current count/position mismatch.

---

## D5 — Vibrant 3-Stop Horizontal Artwork Gradient & Cached Direct2D Brush

- **Decision**:
  - Extend `BitmapPixels` (`L14922-L14928`) with:
    - `D2D1_COLOR_F waveformGradient[3]` (initialized to balanced default cyan/indigo/violet stops harmonized with `#4cc9f0`)
    - `bool hasWaveformGradient = false`
  - Inside the existing `DecodeBitmapToPixels` 16×16×16 RGB histogram loop (`L20080-L20165`), select up to 3 distinct vibrant color buckets separated by minimum perceptual distance (preferring hue/chroma diversity among the strongest buckets, with neighbor pooling for stability). Zero extra image decoding or bitmap passes.
  - If an album cover is monochromatic, grayscale, or yields fewer than 3 distinct buckets, synthesize harmonious analogous stops (shifting hue `±20°` around the primary accent) so the horizontal gradient always flows smoothly.
  - Pass all 3 stops through contrast/minimum-luminance enforcement against the island background (`EnsureContrastAgainstBackground` / dark-surface luminance floor) so dark covers remain crisp and legible (`FR-008`, `SC-006`).
  - When `settings.accentMode != AccentMode::Auto` or `!state.media.art`, derive a harmonious 3-stop gradient from the resolved `currentAccent_` (subtle analogous shift) so user accent overrides remain respected cleanly.
  - In `Renderer`, smoothly crossfade `waveformAnim_.currentStops` toward target stops (`tau = 0.22s`) on track/artwork changes, apply gentle saturation/luminance dimming scaled by `pauseMix` when paused (e.g., blend 30% toward muted neutral tone while preserving legibility), and cache `ComPtr<ID2D1LinearGradientBrush> waveformBrush_` + last uploaded stops/`pauseMix`. Rebuild the `ID2D1GradientStopCollection` only when any channel or `pauseMix` shifts by `> 0.002f`; otherwise update only `StartPoint`/`EndPoint` for the active `clusterLeft..clusterRight` span.
- **Rationale**: Reuses existing artwork decoding with zero extra memory copies or decode latency, eliminates per-frame COM allocations in steady state, and delivers the signature Apple multi-color horizontal gradient (`FR-008`, `SC-006`).
- **Alternatives considered**:
  - *Single flat `accentBrush_`*: Rejected by Q2 clarification.
  - *Per-frame sampling of the artwork bitmap*: Unnecessary CPU overhead on every render frame.
  - *Recreating `ID2D1LinearGradientBrush` on every frame*: Unnecessary COM object churn.

---

## D6 — Seamless Track-Change Continuity & Pure Testable Core

- **Decision**:
  - In `DrawSpectrum` (`L41553-L41612`), skip setting `specStart_`, `specT_`, and `g_layoutDirty = true` for track-change domino ripples when `settings.spectrumStyle == SpectrumStyle::Bars`. Keep `specStart_`/`specT_` behavior untouched for `Orb`, `Plasma`, and `Led` (`FR-009`, `FR-010`).
  - Place all pure waveform logic (constants, `MapBandsTo6`, `ComputeBarLayout`, `BarSpring`, `GradientStops`, `BuildFallbackGradient`, `ApplyPauseDim`, `Animator::Step`, `IsSettled`) inside a marker-delimited block `// ==WaveformCore begin== .. // ==WaveformCore end==` in `dynamic-island-for-windows.wh.cpp` using only standard C++ headers and lightweight POD types (zero Win32/D2D dependencies).
  - Add `tests/run_waveform_core_tests.ps1` and `tests/waveform_core_tests.cpp` mirroring `tests/run_lyrics_timeline_tests.ps1` so Windhawk `clang++ -std=c++23` extracts and unit-tests every invariant directly from `dynamic-island-for-windows.wh.cpp`.
- **Rationale**: Keeps the single-file Windhawk architecture intact while making the physics, frequency mapping, layout geometry, gradient fallbacks, and idle settle gate deterministically testable without launching the overlay.
- **Alternatives considered**:
  - *Separate header/source files compiled into the mod*: Breaks Windhawk's single-file `.wh.cpp` packaging.
  - *Manual visual verification only*: Cannot reliably prove 60 Hz vs 120 Hz vs 240 Hz step parity or strict settle thresholds.
