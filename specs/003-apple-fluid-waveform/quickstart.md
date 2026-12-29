# Quickstart Validation Guide: Apple-Grade Fluid Audio Waveform Bars

**Feature**: `003-apple-fluid-waveform` | **Date**: 2026-12-29 | **Plan**: [plan.md](./plan.md)

Use this guide after implementing `tasks.md` to validate automated invariants, multi-architecture syntax compilation, Windhawk metadata compliance, and live on-machine behavior.

---

## 1. Prerequisites

- Dedicated git branch or worktree for `003-apple-fluid-waveform` (Constitution Principle VI — never edit `main` directly).
- Windhawk toolchain installed at `C:\Program Files\Windhawk\Compiler\bin\clang++.exe`.
- PowerShell 5.1+ on Windows 10/11 with working audio output and Windhawk loaded for live verification.

---

## 2. Automated Verification Gates

Run all commands from the repository root.

### A. Pure `WaveformCore` Unit Tests (new)

```powershell
powershell -ExecutionPolicy Bypass -File tests/run_waveform_core_tests.ps1
```

Expected outcome: Exit code `0`, confirming:
- `MapBandsTo6`: strict left-to-right bass→treble isolation, silence gate (`< 0.025 -> 0`), balanced mid/high lift, clamped `[0, 1]` outputs.
- `ComputeBarLayout`: always returns `6` bars, `gap = 0.90 * barWidth`, right-aligned aspect cap on wide rects (`56×18`), `minHeight == barWidth`.
- `BarSpring` / `Animator`: attack faster than release, refresh-rate parity (`60 Hz` vs `120 Hz` vs `240 Hz`), pause collapse settles `< 0.50 s` with `IsTransitioning() == false`, silence settles `< 0.50 s`.
- `SynthesizeAnalogousGradient` / `ApplyPauseDim`: distinct smooth stops, valid `[0, 1]` bounds, gentle dimming when paused.

### B. Existing Regression Test Suites

```powershell
powershell -ExecutionPolicy Bypass -File tests/run_lyrics_timeline_tests.ps1
powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1
```

Expected outcome: Both exit code `0` with zero regressions.

### C. 3-Architecture Windhawk Syntax Check

Run `clang++.exe -std=c++23 -fsyntax-only` across `x86_64-w64-mingw32`, `i686-w64-mingw32`, and `aarch64-w64-mingw32` against `dynamic-island-for-windows.wh.cpp` using the Windhawk include paths (zero errors across all 3 targets).

### D. Windhawk Settings YAML & Mod Identity Audit

- Confirm `// ==WindhawkMod==` keeps `@id dynamic-island-for-windows` unchanged.
- Parse the entire `// ==WindhawkModSettings==` block as YAML and confirm any `$description` containing `:` is double-quoted with zero parser errors.

---

## 3. Live On-Machine Verification Scenarios (Windhawk)

Load the built mod in Windhawk and verify each scenario mapped to [spec.md](./spec.md):

| Scenario | Check | Expected Outcome |
|---|---|---|
| **SC-001 — Frequency separation** | Play 3 genres (quiet acoustic, vocal pop, bass-heavy EDM/hip-hop) on default **Classic Bars**. | Drum kicks clearly punch bars 1–2 (left); vocals move bars 3–4 (center); hi-hats/treble actively move bars 5–6 (right) instead of sitting flat or mirroring bar 1. |
| **SC-002 — Fluidity & refresh parity** | Observe beats on a 60 Hz display and a 120 Hz+ display (if available). | Crisp upward attack, cushioned decay, zero 16 ms stair-step stutter or teleporting. |
| **SC-003 — Play ↔ Pause morph** | Toggle play/pause across **collapsed pill**, **expanded media player**, and **Lyrics tab**. | Exact `6` bars morph smoothly (`< 0.5 s`) into exact `6` circular dots at identical X positions (no 7-dot mismatch, no hard cut) and expand smoothly on resume. |
| **SC-004 — Zero idle CPU** | Pause music and wait `1 s`, then observe `windhawk.exe` CPU in Task Manager / Process Explorer. | Visualizer stops redrawing, WASAPI loopback stops, and idle CPU returns to `0%` baseline. |
| **SC-005 — Loud/quiet & silence** | Switch between a quiet acoustic track, a loud mastered track, and muted/silent playback while player reports "playing". | Both tracks span >50% bar height range on peaks; silence settles cleanly to 6 resting dots within `0.5 s` with zero jitter. |
| **SC-006 — Artwork gradient & crossfade** | Play tracks with dark, vibrant, pale, and missing album artwork; skip next/previous rapidly. | Smooth 3-stop horizontal artwork gradient flows across the 6 bars, crossfades seamlessly with **no domino-ripple collapse**, stays clearly visible on dark covers, and dims softly when paused. |
| **Edge cases & non-regression** | Trigger mic/camera privacy dot, transfer ring, default audio device switch, fullscreen auto-hide, Strip mode; also switch to `Peak Matrix`, `Plasma Thread`, and `Pulse Orb`. | No overlap/clipping beside privacy dot or transfer ring; auto-recovers after device switch; hides cleanly in fullscreen/Strip mode; alternative styles retain their own track-change animations unchanged. |

---

## 4. Sign-Off Gate

Only merge into `main` after:
1. All automated gates (Section 2) pass with zero errors.
2. All live verification rows (Section 3) pass in Windhawk.
3. No untracked debug artifacts remain in the working tree.
