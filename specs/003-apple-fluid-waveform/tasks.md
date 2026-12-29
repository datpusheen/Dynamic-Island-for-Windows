---

description: "Task list for Apple-Grade Fluid Audio Waveform Bars"
---

# Tasks: Apple-Grade Fluid Audio Waveform Bars

**Input**: Design documents from `/specs/003-apple-fluid-waveform/`

**Prerequisites**: `plan.md`, `spec.md`, `research.md`, `data-model.md`, `contracts/waveform-visual-contract.md`, `quickstart.md`

**Tests**: Standalone `WaveformCore` unit tests (`tests/run_waveform_core_tests.ps1`, `tests/waveform_core_tests.cpp`) are included as specified in `plan.md` and `quickstart.md`.

**Organization**: Tasks are grouped by user story (`US1` P1 MVP, `US2` P2, `US3` P3) so each story can be implemented, tested, and verified independently.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependencies on incomplete tasks)
- **[Story]**: User story label (`[US1]`, `[US2]`, `[US3]`) — present on user story tasks only
- Exact file paths are included in every task description

## Path Conventions

- Single-file Windhawk mod at repository root: `dynamic-island-for-windows.wh.cpp`
- Standalone unit tests at repository root: `tests/waveform_core_tests.cpp`, `tests/run_waveform_core_tests.ps1`

---

## Phase 1: Setup (Branch Isolation & Baseline)

**Purpose**: Establish an isolated feature branch per Constitution Principle VI and confirm a clean baseline before editing source code

- [X] T001 Create and checkout isolated feature branch `003-apple-fluid-waveform` from `main` and confirm `@id dynamic-island-for-windows` is present and unchanged in `dynamic-island-for-windows.wh.cpp`
- [X] T002 Run existing regression suites (`tests/run_lyrics_timeline_tests.ps1`, `tests/run_localsend_tests.ps1`) to confirm a green baseline before modifying `dynamic-island-for-windows.wh.cpp`

---

## Phase 2: Foundational (Pure `WaveformCore` & Standalone Test Harness)

**Purpose**: Create the pure, zero-Win32/D2D `WaveformCore` module and its extraction-based test runner that block all user story phases

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

- [X] T003 Add the marker-delimited `// ==WaveformCore begin== .. // ==WaveformCore end==` block containing constants (`kBarCount`, `kSpectrumBandCount`, `kGapRatio`, `kMaxAspectRatio`, `kFixedStepDt`, `kMinFrameDt`, `kMaxFrameDt`, `kSilenceFloor`, spring/tau constants, settle epsilons) and POD types in `dynamic-island-for-windows.wh.cpp` per `data-model.md` (`WaveformCore::ColorRgb.r`, `WaveformCore::ColorRgb.g`, `WaveformCore::ColorRgb.b`, `WaveformCore::GradientStops.stops`, `WaveformCore::BarLayout.count`, `WaveformCore::BarLayout.barWidth`, `WaveformCore::BarLayout.gap`, `WaveformCore::BarLayout.clusterLeft`, `WaveformCore::BarLayout.clusterRight`, `WaveformCore::BarLayout.centerY`, `WaveformCore::BarLayout.minHeight`, `WaveformCore::BarLayout.maxHeight`, `WaveformCore::BarSpring.height`, `WaveformCore::BarSpring.velocity`, `WaveformCore::Animator.bars`, `WaveformCore::Animator.pauseMix`, `WaveformCore::Animator.currentStops`, `WaveformCore::Animator.initialized`, `WaveformCore::Animator.settled`)
- [X] T004 [P] Create `tests/run_waveform_core_tests.ps1` mirroring `tests/run_lyrics_timeline_tests.ps1` to extract `// ==WaveformCore begin== .. // ==WaveformCore end==` from `dynamic-island-for-windows.wh.cpp` into `tests/.build/waveform_core.hpp` and compile/run `tests/waveform_core_tests.cpp` via Windhawk `clang++.exe -std=c++23 -Wall -Wextra`

**Checkpoint**: Foundation ready — `WaveformCore` types/markers and the standalone extractor runner are in place; user story implementation can begin.

---

## Phase 3: User Story 1 - Fluid, Musically Responsive Audio Bars (Priority: P1) 🎯 MVP

**Goal**: Drive the 6 Classic Bars from distinct left-to-right FFT frequency bands (sub-bass/kick left → treble/hi-hat right) with moderate mid/high compensation and refresh-rate-independent asymmetric damped spring physics.

**Independent Test**: Play quiet acoustic, vocal pop, and bass-heavy electronic tracks on default Classic Bars across 60 Hz and 120 Hz+ displays; verify drum kicks punch bars 1–2, vocals move bars 3–4, hi-hats animate bars 5–6, and motion is smooth with zero 16 ms stair-stepping.

### Implementation for User Story 1

- [X] T005 [US1] Implement `WaveformCore::MapBandsTo6` and `WaveformCore::ComputeBarLayout` (plus `BarLayout::BarLeft`) inside `// ==WaveformCore begin== .. // ==WaveformCore end==` in `dynamic-island-for-windows.wh.cpp` per `data-model.md` (`WaveformCore::BarLayout.count`, `WaveformCore::BarLayout.barWidth`, `WaveformCore::BarLayout.gap`, `WaveformCore::BarLayout.clusterLeft`, `WaveformCore::BarLayout.clusterRight`, `WaveformCore::BarLayout.centerY`, `WaveformCore::BarLayout.minHeight`, `WaveformCore::BarLayout.maxHeight`) and `contracts/waveform-visual-contract.md` §1–§2
- [X] T006 [US1] Implement playing-state asymmetric fixed-substep spring integration in `WaveformCore::Animator::Step` inside `// ==WaveformCore begin== .. // ==WaveformCore end==` in `dynamic-island-for-windows.wh.cpp` per `data-model.md` (`WaveformCore::BarSpring.height`, `WaveformCore::BarSpring.velocity`, `WaveformCore::Animator.bars`, `WaveformCore::Animator.initialized`) and `contracts/waveform-visual-contract.md` §3
- [X] T007 [US1] Enable `g_spectrumBandsNeeded` for `SpectrumStyle::Bars` in `LoadSettings` (leaving `SpectrumAnalyzer::Analyze()` and `state.waveform` untouched), add `Renderer.waveformAnim_` and `Renderer.waveformLastStepAt_` (`data-model.md`, stepping at most once per frame timestamp `now > waveformLastStepAt_`), and update `Renderer::DrawSpectrum` and `Renderer::DrawWaveform` in `dynamic-island-for-windows.wh.cpp` to render the 6 vertically centered rounded capsule bars from `state.bands` and `waveformAnim_`
- [X] T008 [P] [US1] Create `tests/waveform_core_tests.cpp` covering `MapBandsTo6` (L→R bass/mid/treble isolation, silence gate, `[0, 1]` clamping), `ComputeBarLayout` (fixed 6 bars, `minHeight == barWidth`, right-aligned aspect cap on `56×18`), and `Animator::Step` asymmetric attack vs. release and 60 Hz / 120 Hz / 240 Hz parity, then run `tests/run_waveform_core_tests.ps1`

**Checkpoint**: User Story 1 (MVP) is complete and independently verifiable — Classic Bars now react musically left-to-right with fluid spring motion.

---

## Phase 4: User Story 2 - Seamless Play, Pause, and Silence Morphing (Priority: P2)

**Goal**: Smoothly morph the 6 bars into 6 circular resting dots on pause/silence (`< 0.50 s`) across all 3 surfaces with matching count/positions, then drop cleanly to `0%` ongoing redraws and audio capture once settled.

**Independent Test**: Toggle play/pause across the collapsed media pill, expanded media player, and Lyrics tab, and play a silent/muted track while status reports playing; verify 6 bars morph smoothly to 6 circular dots with no count mismatch and `windhawk.exe` drops to `0%` idle CPU within `1 s` after settling.

### Implementation for User Story 2

- [X] T009 [US2] Implement pause-collapse spring physics, `pauseMix` exponential easing, silence/pause settle snapping, and `WaveformCore::Animator::IsTransitioning()` inside `// ==WaveformCore begin== .. // ==WaveformCore end==` in `dynamic-island-for-windows.wh.cpp` per `data-model.md` (`WaveformCore::Animator.pauseMix`, `WaveformCore::Animator.settled`, `WaveformCore::BarSpring.height`, `WaveformCore::BarSpring.velocity`) and `contracts/waveform-visual-contract.md` §3
- [X] T010 [US2] Route `!state.media.playing` for `SpectrumStyle::Bars` through `DrawSpectrum` → `DrawWaveform` across the collapsed media pill (`DrawMedia`), expanded media player (`DrawMedia`, replacing hardcoded `count = 7` dots for `Bars`), and Lyrics tab (`DrawLyricsTab`, keeping `waveformTarget = (settings.lyricsVisualizer && !state.media.title.empty()) ? 1.0f : 0.0f` for `Bars` so paused dots stay visible instead of fading out) while leaving non-`Bars` paused dots and fade behavior untouched in `dynamic-island-for-windows.wh.cpp` per `contracts/waveform-visual-contract.md` §1
- [X] T011 [US2] Add `Renderer::IsWaveformTransitioning() const` and `Renderer::SnapWaveformSettled()` (`data-model.md`), snap settled when `!mediaShown || stripActive || style != Bars`, and wire `IsWaveformTransitioning()` into `continuousAnimation` for `SpectrumStyle::Bars` while keeping `g_audioCaptureNeeded` strictly gated on `mediaWaveformVisible` (zero periodic redraws and WASAPI shutdown once paused and settled or hidden/fullscreen/Strip mode) in `dynamic-island-for-windows.wh.cpp` per `data-model.md` §4 and `contracts/waveform-visual-contract.md` §3
- [X] T012 [P] [US2] Add pause-collapse (`< 0.50 s` to `settled == true`), resume-from-dots, rapid play/pause toggle, and silence-while-playing (`< 0.50 s`) unit tests to `tests/waveform_core_tests.cpp` and run `tests/run_waveform_core_tests.ps1`

**Checkpoint**: User Stories 1 and 2 are both complete and independently testable — smooth play/pause/silence morphing with zero idle CPU regression.

---

## Phase 5: User Story 3 - Consistent Capsule Craft & Contrast Across All Island Surfaces (Priority: P3)

**Goal**: Render a vibrant 3-stop horizontal artwork gradient across the 6 bars with dark-cover luminance floor, smooth track-change crossfade, pause dimming, and cached Direct2D brush; remove domino-ripple solely on Classic Bars while keeping other visualizer styles unchanged.

**Independent Test**: Play tracks with dark, vibrant, pale, and missing album artwork while skipping next/previous rapidly and switching across collapsed pill, expanded player, Lyrics tab, and `Peak Matrix` / `Plasma Thread` / `Pulse Orb`; verify smooth crossfading gradient with no domino-ripple on Classic Bars, clear legibility on dark covers, soft dimming on pause, and unchanged non-`Bars` styles.

### Implementation for User Story 3

- [X] T013 [US3] Extend `BitmapPixels` (`BitmapPixels.waveformGradient`, `BitmapPixels.hasWaveformGradient`, keeping `BitmapPixels.sampledAccent` intact per `data-model.md`) and extract up to 3 distinct vibrant contrast-enforced stops inside the existing 16×16×16 histogram pass in `DecodeBitmapToPixels` (with analogous fallback for monochrome/grayscale covers) in `dynamic-island-for-windows.wh.cpp` per `contracts/waveform-visual-contract.md` §4
- [X] T014 [US3] Implement `WaveformCore::SynthesizeAnalogousGradient`, `WaveformCore::ApplyPauseDim`, and smooth `currentStops` crossfade plus color-delta settle checks in `WaveformCore::Animator::Step` inside `// ==WaveformCore begin== .. // ==WaveformCore end==` in `dynamic-island-for-windows.wh.cpp` per `data-model.md` (`WaveformCore::ColorRgb.r`, `WaveformCore::ColorRgb.g`, `WaveformCore::ColorRgb.b`, `WaveformCore::GradientStops.stops`, `WaveformCore::Animator.currentStops`, `WaveformCore::Animator.settled`) and `contracts/waveform-visual-contract.md` §4
- [X] T015 [US3] Add cached `Renderer.waveformBrush_`, `Renderer.waveformBrushStops_`, and `Renderer.waveformBrushPauseMix_` per `data-model.md`, reset `waveformBrush_` in `Renderer::ReleaseCachedResources`, paint the 6 capsules in `DrawWaveform` using the cached horizontal 3-stop linear gradient brush (rebuilt only on delta `> 0.002f`, `StartPoint`/`EndPoint` per rect, honoring `AccentMode` and no-artwork fallback with `EnsureContrastAgainstBackground` applied to all 3 synthesized stops), and disable `specStart_`/`specT_` domino-ripple plus its `g_layoutDirty` trigger specifically for `SpectrumStyle::Bars` in `DrawSpectrum` (preserving `Orb`, `Plasma`, and `Led` track-change animations) in `dynamic-island-for-windows.wh.cpp` per `contracts/waveform-visual-contract.md` §4
- [X] T016 [P] [US3] Add unit tests for `SynthesizeAnalogousGradient`, `ApplyPauseDim`, dark-cover/no-artwork fallback, and gradient crossfade settle behavior in `tests/waveform_core_tests.cpp` and run `tests/run_waveform_core_tests.ps1`

**Checkpoint**: All three user stories (`US1`, `US2`, `US3`) are complete and independently testable.

---

## Phase 6: Polish & Cross-Cutting Concerns

**Purpose**: Settings metadata alignment, full multi-architecture automated verification, and live Windhawk sign-off

- [X] T017 Update `Appearance.SpectrumStyle.$description` in `// ==WindhawkModSettings==` in `dynamic-island-for-windows.wh.cpp` (double-quoting any string containing `:` per Constitution Principle II) while preserving `@id dynamic-island-for-windows` and existing `SpectrumStyle` option keys per `contracts/waveform-visual-contract.md` §5
- [X] T018 [P] Run all automated unit and regression test suites (`tests/run_waveform_core_tests.ps1`, `tests/run_lyrics_timeline_tests.ps1`, `tests/run_localsend_tests.ps1`) and confirm zero warnings and exit code `0`
- [X] T019 [P] Run 3-architecture Windhawk `clang++.exe -std=c++23 -fsyntax-only` (`x86_64-w64-mingw32`, `i686-w64-mingw32`, `aarch64-w64-mingw32`) on `dynamic-island-for-windows.wh.cpp` and confirm zero errors
- [X] T020 Execute the YAML settings audit (`unquoted_colon_issues == 0`), `@id dynamic-island-for-windows` check, and full live on-machine Windhawk verification checklist in `specs/003-apple-fluid-waveform/quickstart.md` (`SC-001`–`SC-006`, edge cases, and non-`Bars` style regression) before merging into `main`

---

## Dependencies & Execution Order

### Phase Dependencies

- **Phase 1 (Setup)**: No dependencies — start immediately (`T001` → `T002`).
- **Phase 2 (Foundational)**: Depends on Phase 1 (`T003` and `T004` can run in parallel once `T002` passes). BLOCKS all user stories.
- **Phase 3 (US1 - P1)**: Depends on Phase 2 (`T005` → `T006` → `T007`, with `T008` in parallel after `T006`).
- **Phase 4 (US2 - P2)**: Depends on US1 (`T007`) because pause-morphing extends `WaveformCore::Animator` and the same `DrawMedia`/`DrawWaveform` paths in `dynamic-island-for-windows.wh.cpp` (`T009` → `T010` → `T011`, with `T012` in parallel after `T009`).
- **Phase 5 (US3 - P3)**: Depends on US2 (`T011`) because gradient crossfade settles through `Animator::settled` and replaces the `accentBrush_` draw inside `DrawWaveform` (`T013` → `T014` → `T015`, with `T016` in parallel after `T014`).
- **Phase 6 (Polish)**: Depends on US1, US2, and US3 (`T017`, then `T018` and `T019` in parallel, then `T020`).

### Parallel Opportunities

- **Foundational**: `T004` (`tests/run_waveform_core_tests.ps1`) in parallel with `T003` (`dynamic-island-for-windows.wh.cpp`).
- **Within US1**: `T008` (`tests/waveform_core_tests.cpp`) in parallel with `T007` (`dynamic-island-for-windows.wh.cpp`) once `T005`–`T006` define `MapBandsTo6`, `ComputeBarLayout`, and playing `Animator::Step`.
- **Within US2**: `T012` (`tests/waveform_core_tests.cpp`) in parallel with `T010`–`T011` (`dynamic-island-for-windows.wh.cpp`) once `T009` is complete.
- **Within US3**: `T016` (`tests/waveform_core_tests.cpp`) in parallel with `T015` (`dynamic-island-for-windows.wh.cpp`) once `T014` is complete.
- **Within Polish**: `T018` (unit + regression test suites) and `T019` (3-arch `clang++ -fsyntax-only`) in parallel after `T017`.

---

## Parallel Example: User Story 1 & Phase 6

```text
# After T005-T006 define MapBandsTo6, ComputeBarLayout, and playing Animator::Step:
Task T007:    Wire g_spectrumBandsNeeded, Renderer.waveformAnim_, DrawSpectrum, and DrawWaveform in dynamic-island-for-windows.wh.cpp
Task T008 [P]: Create tests/waveform_core_tests.cpp and run tests/run_waveform_core_tests.ps1

# In Phase 6 after T017:
Task T018 [P]: Run tests/run_waveform_core_tests.ps1, tests/run_lyrics_timeline_tests.ps1, and tests/run_localsend_tests.ps1
Task T019 [P]: Run 3-arch Windhawk clang++.exe -std=c++23 -fsyntax-only on dynamic-island-for-windows.wh.cpp
```

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Complete Phase 1 (`T001`–`T002`) and Phase 2 (`T003`–`T004`).
2. Complete Phase 3 (`T005`–`T008`) for live left-to-right 6-band FFT + asymmetric spring physics.
3. **STOP and VALIDATE**: Confirm `tests/run_waveform_core_tests.ps1` passes and visually verify fluid bass/mid/treble separation on Classic Bars.

### Incremental Delivery

1. Phase 1–2 → Isolated branch `003-apple-fluid-waveform` + pure `WaveformCore` & test harness.
2. Phase 3 (`US1`) → Fluid, musically responsive 6-bar motion (MVP).
3. Phase 4 (`US2`) → Seamless play/pause/silence morphing into 6 resting dots + `0%` idle CPU settle gate.
4. Phase 5 (`US3`) → 3-stop horizontal artwork gradient, cached D2D brush, dark-cover contrast floor, and seamless track changes without domino-ripple.
5. Phase 6 (Polish) → Settings description, full automated test & 3-arch syntax checks, YAML/`@id` audit, and live Windhawk verification before merging into `main`.

---

## Notes

- All `[P]` tasks operate on distinct files from their concurrent sibling tasks (`tests/*` vs. `dynamic-island-for-windows.wh.cpp`, or independent verification runs).
- Because `dynamic-island-for-windows.wh.cpp` is a single-file Windhawk mod, edit tasks touching that file sequentially within each phase to avoid merge/line-drift conflicts.
- Never merge into `main` until `T018`, `T019`, and `T020` all pass (Constitution Principle VI).

## Phase 7: Convergence

- [X] T021 Guard `waveformSettling` against hidden, fullscreen, and non-waveform views (Weather/Calendar tabs, Immersive Lyrics) in `dynamic-island-for-windows.wh.cpp` (`L49033-L49045`) by tracking whether `DrawWaveform` actually drew on the previous frame and calling `SnapWaveformSettled()` when unrendered while paused or hidden per FR-007, SC-004, Constitution VII (partial)
- [X] T022 Gate `g_appleWaveformAnalyzer.engine.Reset()` in `AudioThreadProc` (`dynamic-island-for-windows.wh.cpp:L26696-L26700`) so it resets only once when leaving active capture rather than zeroing the 2048-float ring buffer on every 250 ms idle poll per FR-007, Constitution VII (partial)
