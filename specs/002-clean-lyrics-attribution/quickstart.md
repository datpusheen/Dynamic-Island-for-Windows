# Quickstart Validation Guide: Clean Collapsed Lyrics & Simplified lrc.red Provider Label

**Feature**: `002-clean-lyrics-attribution` | **Date**: 2026-12-23 | **Spec**: [spec.md](./spec.md) | **Contract**: [lyrics-attribution-contract.md](./contracts/lyrics-attribution-contract.md)

## Prerequisites

- Windhawk LLVM/MinGW compiler available at `C:\Program Files\Windhawk\Compiler\bin\clang++.exe`.
- Changes implemented on an isolated feature branch per Constitution Principle VI (never directly on `main`).
- Track available from `lrc.red` (and optionally a pre-existing cached `lrc.red` entry containing `lrc.red / BiniLyrics`).

## Automated Checks

1. **Lyrics timeline, karaoke & attribution normalization unit tests**:
   ```powershell
   powershell -ExecutionPolicy Bypass -File tests/run_lyrics_timeline_tests.ps1
   ```
   Expected: exit `0`, all existing tests plus the new `NormalizeLyricsProviderLabel` / `NormalizeLyricsAttributionText` test cases (per `contracts/lyrics-attribution-contract.md` §2) pass with zero warnings.

2. **Existing LocalSend regression suite**:
   ```powershell
   powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1
   ```
   Expected: exit `0`, `30/30 passed`.

3. **3-arch Windhawk syntax check**:
   Run `clang++.exe -fsyntax-only` across `x86_64-w64-mingw32`, `i686-w64-mingw32`, and `aarch64-w64-mingw32` against `dynamic-island-for-windows.wh.cpp` using `tests/.build/wh_defs.h` and Windhawk's `compile_flags.txt` flags.
   Expected: exit `0` on all 3 targets.

4. **YAML settings, `@id`, and `BiniLyrics` string audit**:
   - Audit `// ==WindhawkModSettings==` for unquoted colons in `$name` / `$description` → `unquoted_colon_issues=0`.
   - Confirm line 2 remains `// @id              dynamic-island-for-windows`.
   - Search user-facing sections (`// ==WindhawkModReadme==`, `// ==WindhawkModSettings==`, `FetchLrcCandidate`, UI draw/menu code) for `BiniLyrics` → `0` remaining matches outside normalization rules and internal fallback comments.

## Live Windhawk Verification Scenarios

1. **Collapsed pill — synced lyrics**: Play an `lrc.red` track with collapsed-island lyrics enabled while collapsed. Verify **no** `Lyrics: ...` line appears below the lyric and the lyric text sits vertically centered in the pill.
2. **Collapsed pill — transitions & fallbacks**: Observe an intro/instrumental break (`♪`), a line slide transition, and a track without synced lyrics (title fallback). Verify all states share the exact same vertical center with zero shift.
3. **Expanded surfaces & right-click menu**: Expand the Lyrics tab, immersive lyrics view, and side-lyrics panel; verify each displays `Lyrics: lrc.red` (without `/ BiniLyrics`). Right-click the island and verify the menu item reads `Open Lyrics: lrc.red` and opens the `https://lrc.red/s/...` page.
4. **Legacy cache entry (no manual wipe)**: Play a track previously cached with `lrc.red / BiniLyrics` metadata. Verify expanded views and the right-click menu display `Lyrics: lrc.red` immediately without clearing the lyrics cache.
5. **Windhawk Mod Settings**: Open Mod Settings and verify the toggle reads `Lyrics provider - lrc.red` and all settings parse and render cleanly with no YAML errors or `BiniLyrics` text.
6. **Other providers unaffected**: If testing an LRCLIB or Spicy Lyrics track, confirm attribution stays hidden on the collapsed pill and remains visible (with uploader/maker credit) on expanded views and in the right-click menu.
