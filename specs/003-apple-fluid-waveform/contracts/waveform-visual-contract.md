# Interface & Behavior Contract: Classic Bars Audio Waveform

**Feature**: `003-apple-fluid-waveform` | **Date**: 2026-12-29 | **Spec**: [spec.md](./spec.md)

Defines the observable UI, audio-mapping, animation, rendering, idle-power, and Windhawk settings contracts for the upgraded `SpectrumStyle::Bars` visualizer.

---

## 1. Surface Geometry Contract

All three surfaces that render `SpectrumStyle::Bars` MUST invoke `DrawSpectrum` → `DrawWaveform` for **both** `state.media.playing == true` and `state.media.playing == false`, using `WaveformCore::ComputeBarLayout(rect)`.

| Surface | Existing Caller Rect | Bar Count (Playing / Paused) | Alignment & Spacing |
|---|---|---|---|
| **Collapsed media pill** (`DrawMedia`, ~`L39032`) | `28 × 20` (shifted left by `22px` when mic/camera/muted dot visible, transfer ring placed to `waveRect.left`) | `6` / `6` | Right-aligned inside `waveRect`; zero overlap with privacy dot or transfer ring. |
| **Expanded media player** (`DrawMedia`, ~`L38772`) | `32 × 20` | `6` / `6` *(replaces old hardcoded `7` dots)* | Right-aligned inside `waveRect`; vertically centered with album art. |
| **Lyrics tab** (`DrawLyricsTab`, ~`L37264`) | `56 × 18 * scale` | `6` / `6` | Right-aligned inside `waveRect` via aspect cap (`clusterW <= rectH * 1.95f`); preserves existing fade layer opacity. For `SpectrumStyle::Bars`, `waveformTarget = (settings.lyricsVisualizer && !state.media.title.empty()) ? 1.0f : 0.0f` so pausing morphs into 6 resting dots instead of fading out (non-`Bars` styles keep `(state.media.playing && settings.lyricsVisualizer) ? 1.0f : 0.0f`). |

- Capsule geometry: semicircular endcaps (`radiusX = radiusY = barWidth * 0.5f`), minimum height strictly equals `barWidth` (circular dot at rest).
- Non-`Bars` styles (`Orb`, `Plasma`, `Led`) preserve their existing rendering and paused dot behavior unchanged.

---

## 2. Frequency-to-Bar Mapping Contract

- `g_appleBarsNeeded` MUST be `true` whenever `settings.spectrumStyle == SpectrumStyle::Bars`, and `g_spectrumBandsNeeded` stays `Orb || Plasma`.
- `WaveformCore::SpectrumEngine` clones Apple's iOS 18.2 `MRUAudioAnalyzer` / `MRUWaveformData` 6-band octave FFT (`2048`-pt periodic Hann, `{20, 81, 170, 527, 1500, 4500, 10000}` Hz, `kBandGain`/`kBandExp`/`kPunch` with Bar 0 `1.15` kick expansiveness, and slow global WASAPI volume follower).
  - Strict monotonic low-to-high band partitioning from left (`out6[0]`, sub-bass/kick) to right (`out6[5]`, brilliance/hi-hats).
  - Pure silence input (`bands24[i] == 0.0f`) produces exact zero output (`out6[i] == 0.0f`).
  - Inputs below `kSilenceFloor` (`0.025f`) gate cleanly to `0.0f`.
  - Pure low-frequency energy excites `out6[0]` markedly more than `out6[5]`; pure high-frequency energy excites `out6[5]` markedly more than `out6[0]`.
  - Moderate perceptual compensation lifts mid/high bars (`out6[2..5]`) so typical balanced music drives visible movement across all 6 bars while preserving left-side kick punch.
  - All outputs are finite and clamped to `[0.0f, 1.0f]`.

---

## 3. Spring Physics & Settling Contract

- `WaveformCore::Animator::Step` MUST advance all 6 bars independently using fixed substeps (`kFixedStepDt = 0.002f`), clamping frame `dt` to `[0.001f, 0.050f]`.
- Refresh-rate parity: stepping `1.0s` at `60 Hz`, `120 Hz`, and `240 Hz` for the same target sequence MUST produce visually consistent heights (unit-tested within tight tolerance).
- Spring dynamics: playing uses Apple's under-damped spring (`ω_n = 27.54 rad/s`, `ζ = 0.83`, `kPlayStiffness = 758.45f`, `kPlayDamping = 45.72f`); pausing uses critically damped collapse (`kPauseStiffness = 484.0f`, `kPauseDamping = 44.0f`, `ζ = 1.0`).
- Pause morph bound: transitioning from full height (`1.0f`) across all 6 bars to `playing == false` MUST reach `settled == true` (`height < 0.003f`, `fabs(velocity) < 0.01f`, `pauseMix` converged) in **< 0.50 s** (`SC-003`).
- Silence settling bound: transitioning from active peaks to all-zero targets while playing MUST collapse bars cleanly to circular dots (`height < 0.02f`) within **0.50 s** (`SC-005`).
- Zero idle CPU gate: once `settled == true` and `!media.playing`, `Renderer::IsWaveformTransitioning()` MUST return `false`, and `g_audioCaptureNeeded` MUST remain `false`.

---

## 4. Artwork Gradient & Contrast Contract

- `DecodeBitmapToPixels` computes `waveformGradient[3]` inside its existing 16×16×16 histogram pass (no extra image decode).
- Contrast floor: every stop uploaded for dark backgrounds MUST meet minimum legibility against `pillBgColor` (via `EnsureContrastAgainstBackground`).
- Fallback behavior:
  - Grayscale/monochrome cover or `< 3` distinct histogram buckets → synthesize analogous 3-stop gradient (`±20°` hue shift) from primary accent, and run `EnsureContrastAgainstBackground` on all 3 stops.
  - No artwork or `settings.accentMode != AccentMode::Auto` → synthesize analogous 3-stop gradient from resolved `currentAccent_`, and run `EnsureContrastAgainstBackground` on all 3 stops against `settings.pillBgColor`.
- Crossfade: track/artwork color changes ease smoothly (`tau = 0.22s`) without snapping or flashing.
- Pause dimming: `ApplyPauseDim` gently softens tone as `pauseMix → 1.0f` while keeping resting dots clearly visible against the dark island.
- Brush lifecycle: `Renderer::waveformBrush_` is cached across frames, rebuilt only when stop color or `pauseMix` changes by `> 0.002f`, and cleared in `DiscardDeviceResources()`.
- Track-change continuity: `SpectrumStyle::Bars` MUST NOT trigger `specT_` domino-ripple collapse or set `g_layoutDirty = true` on track changes. `Orb`, `Plasma`, and `Led` keep their existing track-change animations unchanged.

---

## 5. Windhawk Settings & Identity Contract

- `@id dynamic-island-for-windows` MUST remain untouched (Constitution Principle III).
- Existing `Appearance.SpectrumStyle` option keys (`bars`, `led`, `plasma`, `orb`) and default (`bars`) MUST remain unchanged (`FR-010`).
- If `Appearance.SpectrumStyle.$description` is updated in `// ==WindhawkModSettings==` to note that Classic Bars now also uses real frequency analysis, any string containing `:` MUST be double-quoted and the full YAML block MUST parse with zero errors (Constitution Principle II).
- Zero new required settings, zero breaking preference migrations.
