---

description: "Task list for Clean Collapsed Lyrics & Simplified lrc.red Provider Label"
---

# Tasks: Clean Collapsed Lyrics & Simplified lrc.red Provider Label

**Input**: Design documents from `/specs/002-clean-lyrics-attribution/`
**Prerequisites**: `plan.md`, `spec.md`, `research.md`, `data-model.md`, `contracts/lyrics-attribution-contract.md`, `quickstart.md`

**Tests**: Unit tests for legacy cache/provider label normalization are included as specified in `plan.md` and `quickstart.md`.

**Organization**: Tasks are grouped by user story (`US1` P1 MVP, `US2` P2) so each story can be implemented and validated independently.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependencies on incomplete tasks)
- **[Story]**: User story label (`[US1]`, `[US2]`) — present on user story tasks only
- Exact file paths are included in every task description

## Path Conventions

- Single-file Windhawk mod at repository root: `dynamic-island-for-windows.wh.cpp`
- Standalone unit tests at repository root: `tests/lyrics_timeline_tests.cpp`, `tests/run_lyrics_timeline_tests.ps1`

## Phase 1: Setup (Branch Isolation)

**Purpose**: Establish an isolated feature branch per Constitution Principle VI before making source edits

- [X] T001 Create and checkout isolated feature branch `002-clean-lyrics-attribution` from `main` and confirm clean baseline with `@id dynamic-island-for-windows` in `dynamic-island-for-windows.wh.cpp`

---

## Phase 2: Foundational (Baseline Verification)

**Purpose**: Verify existing test harnesses and extraction markers before modifying production code

**⚠️ CRITICAL**: Complete before starting User Story implementation

- [X] T002 Run existing suites (`tests/run_lyrics_timeline_tests.ps1`, `tests/run_localsend_tests.ps1`) and confirm `// ==LyricsModelCore begin== .. // ==LyricsModelCore end==` extraction in `tests/run_lyrics_timeline_tests.ps1` covers helpers added to `dynamic-island-for-windows.wh.cpp`

**Checkpoint**: Branch isolated and baseline test suites green — user story work can begin.

---

## Phase 3: User Story 1 - Uncluttered Collapsed Island Lyrics (Priority: P1) 🎯 MVP

**Goal**: Remove the secondary `Lyrics: ...` attribution line from the collapsed Dynamic Island pill and vertically center active lyrics, instrumental `♪` glyphs, and title fallbacks.

**Independent Test**: Play any synced-lyrics track while the island is collapsed with collapsed-island lyrics enabled; verify zero `Lyrics: ...` text renders on the collapsed pill, lyrics/note/title share the exact vertical center, and expanded views plus the right-click menu still display provider attribution.

### Implementation for User Story 1

- [X] T003 [US1] Remove `showAttribution` and the `DrawLyricsAttribution(...)` block in `Renderer::DrawCollapsedLyrics` and set `cy = (area.top + area.bottom) * 0.5f` unconditionally in `dynamic-island-for-windows.wh.cpp` per `data-model.md` (`DrawCollapsedLyrics.showAttribution`, `DrawCollapsedLyrics.cy`) and `contracts/lyrics-attribution-contract.md` §1
- [X] T004 [US1] Verify expanded lyrics attribution call sites (`DrawLyricsDashboard`, `DrawImmersiveLyricsView`, `DrawMediaSideLyrics`) and the right-click attribution link menu item (`kLyricsAttributionMenuId`) remain unchanged in `dynamic-island-for-windows.wh.cpp` per `contracts/lyrics-attribution-contract.md` §1

**Checkpoint**: User Story 1 (MVP) is complete and independently verifiable on the collapsed pill and expanded views.

---

## Phase 4: User Story 2 - Simplified `lrc.red` Provider Branding (Priority: P2)

**Goal**: Display `lrc.red` (and `Lyrics: lrc.red`) cleanly everywhere `lrc.red` appears to the user — including fresh fetches, legacy cached entries without a manual cache wipe, the right-click menu, settings, and embedded readme — while preserving lookup order and fallback compatibility.

**Independent Test**: Play both a freshly fetched `lrc.red` track and a pre-existing cached track storing `lrc.red / BiniLyrics`; verify expanded views show `Lyrics: lrc.red`, right-click menu shows `Open Lyrics: lrc.red` and opens the `lrc.red` link, and Mod Settings show `Lyrics provider - lrc.red` with zero `BiniLyrics` text and valid YAML.

### Implementation for User Story 2

- [X] T005 [US2] Add pure helpers `NormalizeLyricsProviderLabel(std::wstring)` and `NormalizeLyricsAttributionText(std::wstring)` inside `// ==LyricsModelCore begin== .. // ==LyricsModelCore end==` in `dynamic-island-for-windows.wh.cpp` per `contracts/lyrics-attribution-contract.md` §2 and `data-model.md` (`LyricsCache::Entry.provider`, `LyricsCache::Entry.attributionText`)
- [X] T006 [US2] Update `FetchLrcCandidate` in `dynamic-island-for-windows.wh.cpp` to assign `pick.provider = L"lrc.red"` and `pick.attributionText = L"Lyrics: lrc.red"` while preserving `pick.attributionUrl` validation and `FetchLyricsFromLrcRed` lookup order/fallback per `data-model.md` (`LyricsPick.provider`, `LyricsPick.attributionText`, `LyricsSnapshot.attributionUrl`)
- [X] T007 [US2] Invoke `NormalizeLyricsProviderLabel` and `NormalizeLyricsAttributionText` on `provider=` and `attribution=` fields in `LyricsCache::ParseEntry` in `dynamic-island-for-windows.wh.cpp` per `data-model.md` (`LyricsCache::Entry.provider`, `LyricsCache::Entry.attributionText`), keeping `DIWLC 4` unchanged
- [X] T008 [US2] Update user-facing `lrc.red` strings in `// ==WindhawkModSettings==` (`Modules.Lyrics.$description`, `Modules.LyricsProviderLrcRed.$name`, `Modules.LyricsProviderLrcRed.$description` per `data-model.md`) and `// ==WindhawkModReadme==` in `dynamic-island-for-windows.wh.cpp` per `contracts/lyrics-attribution-contract.md` §3, keeping all descriptions containing colons double-quoted
- [X] T009 [P] [US2] Add `TestNormalizeLyricsLabels` to `tests/lyrics_timeline_tests.cpp` covering the full transition table in `data-model.md` (`LyricsCache::Entry.provider`, `LyricsCache::Entry.attributionText`) and `contracts/lyrics-attribution-contract.md` §2

**Checkpoint**: User Stories 1 and 2 are both complete and independently testable.

---

## Phase 5: Polish & Cross-Cutting Concerns

**Purpose**: Full automated verification, Constitution compliance checks, and live Windhawk validation

- [X] T010 [P] Run unit and regression suites (`tests/run_lyrics_timeline_tests.ps1`, `tests/run_localsend_tests.ps1`) and confirm all tests pass with zero warnings
- [X] T011 [P] Run 3-arch Windhawk `clang++.exe -fsyntax-only` (`x86_64-w64-mingw32`, `i686-w64-mingw32`, `aarch64-w64-mingw32`) on `dynamic-island-for-windows.wh.cpp` using `tests/.build/wh_defs.h`
- [X] T012 Run the YAML settings audit (`unquoted_colon_issues=0`), `@id dynamic-island-for-windows` check, user-facing `BiniLyrics` audit, and live Windhawk verification checklist in `specs/002-clean-lyrics-attribution/quickstart.md`

---

## Dependencies & Execution Order

### Phase Dependencies

- **Phase 1 (Setup)**: No dependencies — start immediately.
- **Phase 2 (Foundational)**: Depends on Phase 1 — confirms clean baseline before code edits.
- **Phase 3 (US1 - P1)** and **Phase 4 (US2 - P2)**: Both depend on Phase 2; they are functionally independent (US1 edits `DrawCollapsedLyrics`, US2 edits `LyricsModelCore`/`FetchLrcCandidate`/`LyricsCache::ParseEntry`/settings/readme + `tests/lyrics_timeline_tests.cpp`). Because both touch `dynamic-island-for-windows.wh.cpp`, apply C++ edits sequentially (`T003`–`T004`, then `T005`–`T008`).
- **Phase 5 (Polish)**: Depends on completion of US1 and US2 (`T003`–`T009`).

### Parallel Opportunities

- Within US2: `T009` (`tests/lyrics_timeline_tests.cpp`) can be authored in parallel with `T006`–`T008` once `T005` defines the helper signatures.
- Within Phase 5: `T010` (unit + regression test suites) and `T011` (3-arch Windhawk syntax check) can execute in parallel.

## Parallel Example: User Story 2 & Verification

```text
# After T005 defines NormalizeLyricsProviderLabel / NormalizeLyricsAttributionText:
Task T006-T008: Update FetchLrcCandidate, LyricsCache::ParseEntry, settings & readme in dynamic-island-for-windows.wh.cpp
Task T009 [P]:  Add TestNormalizeLyricsLabels in tests/lyrics_timeline_tests.cpp

# In Phase 5:
Task T010 [P]:  Run tests/run_lyrics_timeline_tests.ps1 and tests/run_localsend_tests.ps1
Task T011 [P]:  Run 3-arch clang++.exe -fsyntax-only on dynamic-island-for-windows.wh.cpp
```

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Complete Phase 1 (`T001`) and Phase 2 (`T002`).
2. Complete Phase 3 (`T003`–`T004`) to remove collapsed-pill attribution and center text cleanly.
3. Validate collapsed pill visually if desired, then proceed to US2.

### Incremental Delivery

1. Phase 1–2 → Isolated branch `002-clean-lyrics-attribution` + green baseline.
2. Phase 3 (US1) → Clean, centered collapsed-island lyrics.
3. Phase 4 (US2) → Simplified `lrc.red` branding across fresh fetches, legacy cache entries, settings, and readme + unit test coverage.
4. Phase 5 → Full automated + live verification before merging into `main`.
