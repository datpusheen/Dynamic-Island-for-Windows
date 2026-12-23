---

description: "Actionable, dependency-ordered task list for LocalSend DropZone Clipboard Paste"
---

# Tasks: LocalSend DropZone Clipboard Paste

**Input**: Design documents from `/specs/001-localsend-clipboard-paste/`

**Prerequisites**: `plan.md` (required), `spec.md` (required), `research.md`, `data-model.md`, `contracts/dropzone-paste-contract.md`, `quickstart.md`

**Tests**: Unit tests for pure decision logic (`DropZonePasteFilter` and `SelectClipboardPastePayload`) are included per `plan.md` and `quickstart.md`, compiled and executed via `tests/run_localsend_tests.ps1`.

**Organization**: Tasks are grouped by user story (US1 → US2 → US3) to enable independent implementation and verification while honoring the single-file Windhawk mod architecture and Constitution Principles II, III, IV, VI, and VII.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependencies on incomplete tasks)
- **[Story]**: Maps user story tasks to `spec.md` (`[US1]`, `[US2]`, `[US3]`)
- All source edits target the isolated feature worktree `.worktrees/localsend-paste/` (branch `001-localsend-clipboard-paste`) per Constitution Principle VI

## Path Conventions

- **Feature worktree root**: `.worktrees/localsend-paste/` (branch `001-localsend-clipboard-paste`, never edit `main` directly)
- **Single-file mod source**: `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- **Unit test suite**: `.worktrees/localsend-paste/tests/localsend_tests.cpp` and `.worktrees/localsend-paste/tests/run_localsend_tests.ps1`

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Create the isolated feature worktree and confirm the clean baseline before modifying code (Constitution Principle VI)

- [X] T001 Create isolated git worktree `.worktrees/localsend-paste` on new branch `001-localsend-clipboard-paste` from `main` (copying `tests/.build/wh_defs.h` into `.worktrees/localsend-paste/tests/.build/wh_defs.h` for 3-arch syntax checks)
- [X] T002 Run baseline `tests/run_localsend_tests.ps1` in `.worktrees/localsend-paste/tests/run_localsend_tests.ps1` to confirm `28/28 passed` before edits

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Pure `LocalSendCore` decision helpers, window message constant, atomic paste-gate state, and snapshot notice fields shared by all user stories

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

- [X] T003 Define `PasteKeyAction`, `PasteKeyEvent` (citing `data-model.md` fields `PasteKeyEvent.isKeyDown`, `PasteKeyEvent.isSysKey`, `PasteKeyEvent.vkCode`, `PasteKeyEvent.ctrlDown`, `PasteKeyEvent.altDown`, `PasteKeyEvent.shiftDown`, `PasteKeyEvent.winDown`, `PasteKeyEvent.dropZoneHovered`, `PasteKeyEvent.dropZoneActive`), and `DropZonePasteFilter` (citing `data-model.md` field `DropZonePasteFilter.vConsumed_`) inside `// ==LocalSendCore begin== .. // ==LocalSendCore end==` per `contracts/dropzone-paste-contract.md` in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- [X] T004 Define `ClipboardPasteKind`, `ClipboardPasteSelection`, and `SelectClipboardPastePayload` (citing `data-model.md` fields `ClipboardPasteSelection.kind`, `ClipboardPasteSelection.paths`, `ClipboardPasteSelection.trimmedText`) inside `// ==LocalSendCore begin== .. // ==LocalSendCore end==` per `contracts/dropzone-paste-contract.md` in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- [X] T005 Add `constexpr UINT WM_APP_LOCALSEND_PASTE = WM_APP + 0x44C;` and lock-free `DropZonePasteGate` atomics (citing `data-model.md` fields `DropZonePasteGate.g_localSendDropZoneActive`, `DropZonePasteGate.g_localSendDropZoneHovered`) plus `LocalSendSnapshot` transient notice fields (citing `data-model.md` fields `LocalSendSnapshot.pasteNotice`, `LocalSendSnapshot.pasteNoticeUntil`) in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`

**Checkpoint**: Foundation ready — pure helpers compile in `localsend_core.hpp` and shared state primitives exist for all three user stories

---

## Phase 3: User Story 1 - Paste Copied Files or Folders into LocalSend DropZone (Priority: P1) 🎯 MVP

**Goal**: Pressing `Ctrl+V` while hovering inside an open LocalSend `DropZone` consumes the keystroke (preventing leaks to background apps), reads copied files/folders (`CF_HDROP`), and stages them into `DevicePicker` identically to drag-and-drop.

**Independent Test**: Copy one or more files or a folder in Explorer, focus Notepad, open LocalSend `DropZone` (`Ctrl+Alt+L`), hover inside the island, press `Ctrl+V`, and verify `DevicePicker` opens with the files staged while Notepad receives nothing.

### Tests for User Story 1

- [X] T006 [P] [US1] Add unit test `TestSelectClipboardPastePayload` covering file-path priority over text, empty-string filtering, whitespace-trimmed text fallback, and empty/whitespace `None` classification (per `data-model.md` `ClipboardPasteSelection.kind`, `ClipboardPasteSelection.paths`, `ClipboardPasteSelection.trimmedText`) and register it in `main()` in `.worktrees/localsend-paste/tests/localsend_tests.cpp`

### Implementation for User Story 1

- [X] T007 [US1] Implement `LocalSendPasteFromClipboard(HWND hwnd)` using `OpenClipboardRetry(hwnd)` to read `CF_HDROP` via `DragQueryFileW`, close the clipboard immediately before disk I/O, classify via `LocalSendCore::SelectClipboardPastePayload`, and dispatch `ClipboardPasteKind::Paths` to `LocalSendOnDropPaths` in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- [X] T008 [US1] Handle `case WM_APP_LOCALSEND_PASTE:` in `OverlayWndProc`, re-checking `LocalSendIsDropZoneActive()` before invoking `LocalSendPasteFromClipboard(hwnd)` in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- [X] T009 [US1] Wire a keyboard-thread `LocalSendCore::DropZonePasteFilter` instance in `LowLevelKeyboardProc` (posting `WM_APP_LOCALSEND_PASTE` on `TriggerAndSwallow`, returning `1` on `TriggerAndSwallow`/`SwallowOnly`, never taking locks) and install/uninstall `WH_KEYBOARD_LL` on demand in `KeyboardThreadProc` when `CapsLockHookWanted() || g_localSendDropZoneActive.load(std::memory_order_acquire)` in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`

**Checkpoint**: User Story 1 (MVP) is complete — copied files and folders can be pasted into `DropZone` via `Ctrl+V` without leaking to background applications

---

## Phase 4: User Story 2 - Paste Copied Text into LocalSend DropZone (Priority: P1)

**Goal**: When no files are on the clipboard, pressing `Ctrl+V` inside `DropZone` stages copied plain text into `DevicePicker`; when the clipboard is empty, unsupported, or busy, `DropZone` stays open and shows a brief 2.5 s inline notice with zero continuous redraw cost.

**Independent Test**: Copy plain text, focus Notepad, hover inside `DropZone`, press `Ctrl+V` and verify `DevicePicker` opens with `"Text message (...)"` while Notepad stays unchanged; repeat with a bitmap-only screenshot and verify `DropZone` stays open with `"Clipboard has no files or text"` for ~2.5 s.

### Implementation for User Story 2

- [X] T010 [US2] Extend `LocalSendPasteFromClipboard(HWND hwnd)` to read `CF_UNICODETEXT` via `ReadOpenClipboardText()` inside the same `OpenClipboardRetry(hwnd)` lock when `CF_HDROP` is empty, dispatch `ClipboardPasteKind::Text` to `LocalSendOnDropText`, and on clipboard-busy or `ClipboardPasteKind::None` set `LocalSendSnapshot.pasteNotice` and `LocalSendSnapshot.pasteNoticeUntil` (`NowSeconds() + 2.5`, per `data-model.md`) with a nudge while keeping `DropZone` open in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- [X] T011 [US2] Update `DrawLocalSend` (`DropZone` branch) to change the subtitle to `L"Drop files/text or press Ctrl+V"` and render `LocalSendSnapshot.pasteNotice` with an amber dot on line 3 whenever `!ls.pasteNotice.empty() && now < ls.pasteNoticeUntil` (per `contracts/dropzone-paste-contract.md` and `data-model.md` `LocalSendSnapshot.pasteNotice`, `LocalSendSnapshot.pasteNoticeUntil`) in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- [X] T012 [US2] Add a one-shot expiry redraw trigger in `RenderThreadProc` that clears expired `LocalSendSnapshot.pasteNotice` / `LocalSendSnapshot.pasteNoticeUntil` and sets `needsRender = true` once when `now >= pasteNoticeUntil` (without adding `pasteNoticeUntil` to continuous `localSendAnimating`, preserving Constitution Principle VII) in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`

**Checkpoint**: User Stories 1 and 2 both work end-to-end (files, folders, text, and empty/busy clipboard feedback)

---

## Phase 5: User Story 3 - Safe Pass-Through Outside DropZone Context (Priority: P2)

**Goal**: Strictly gate `Ctrl+V` interception on visible `DropZone` + pointer hover + plain `Ctrl+V` modifiers so all other island stages, cursor positions, modifiers, fullscreen/excluded/hidden states, and Caps Lock isolation remain unaffected with 0% idle CPU.

**Independent Test**: Press `Ctrl+V` in Notepad while cursor is outside `DropZone`, while LocalSend is closed or in `DevicePicker`/`PinPrompt`, while fullscreen, and press `Ctrl+Shift+V`/`Ctrl+Alt+V`/`Win+V` over `DropZone` — verify 100% pass-through and 0% idle CPU after closing `DropZone`.

### Tests for User Story 3

- [X] T013 [P] [US3] Add unit test `TestDropZonePasteFilter` exercising every `DropZonePasteFilter` / `PasteKeyEvent` rule in `data-model.md` (`PasteKeyEvent.isKeyDown`, `PasteKeyEvent.isSysKey`, `PasteKeyEvent.vkCode`, `PasteKeyEvent.ctrlDown`, `PasteKeyEvent.altDown`, `PasteKeyEvent.shiftDown`, `PasteKeyEvent.winDown`, `PasteKeyEvent.dropZoneHovered`, `PasteKeyEvent.dropZoneActive`, `DropZonePasteFilter.vConsumed_`): initial trigger+swallow, auto-repeat swallow-only, paired `V` key-up swallow, non-swallowed `Ctrl` key-up reset, rejected `Ctrl+Shift+V`/`Ctrl+Alt+V`/`Win+V`/`WM_SYSKEYDOWN`, pass-through when unhovered or inactive, and register it in `main()` in `.worktrees/localsend-paste/tests/localsend_tests.cpp`

### Implementation for User Story 3

- [X] T014 [US3] Publish `DropZonePasteGate.g_localSendDropZoneActive` and `DropZonePasteGate.g_localSendDropZoneHovered` (citing `data-model.md` invariants) in `RenderThreadProc` gated on `frameSettings->localSendModule`, `primary.kind == IslandKind::LocalSend`, `snapshot.localSend.phase == LocalSendPhase::DropZone`, `!fullscreenSuppressed`, `!g_manuallyHidden.load()`, `!isHidden`, `!stripActive`, `hover`, and `!ctrlHoverCT`; wake `KeyboardThreadProc` via `NotifyKeyboardThreadSettingChanged()` on `g_localSendDropZoneActive` edge transitions; reset both atomics to `false` on `StopLocalSendServicesLocked()` and `RenderThreadProc` exit in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- [X] T015 [US3] Isolate Caps/Num Lock toggle polling in `KeyboardThreadProc` and `LowLevelKeyboardProc` so `PublishLockToggles()` runs ONLY when `CapsLockHookWanted()` is true (never solely because `DropZone` is open), and reset `DropZonePasteFilter` whenever `WH_KEYBOARD_LL` is detached in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`

**Checkpoint**: All three user stories are independently functional, contextually gated, and idle-safe

---

## Phase 6: Polish & Cross-Cutting Verification

**Purpose**: Full automated verification, Constitution compliance checks, and live validation readiness (`quickstart.md`)

- [X] T016 Run unit & loopback test suite `powershell -ExecutionPolicy Bypass -File .worktrees/localsend-paste/tests/run_localsend_tests.ps1` and confirm `30/30 passed` with zero warnings
- [X] T017 [P] Run 3-arch Windhawk `clang++ -fsyntax-only` (`x86_64`, `i686-w64-mingw32`, `aarch64-w64-mingw32`) on `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp` and confirm all exit `0` with zero warnings
- [X] T018 [P] Audit `// ==WindhawkModSettings==` YAML block (Constitution Principle II) and verify `@id dynamic-island-for-windows` is unchanged (Constitution Principle III) in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp`
- [X] T019 Commit verified feature changes on branch `001-localsend-clipboard-paste` in `.worktrees/localsend-paste` and present live desktop validation checklist from `specs/001-localsend-clipboard-paste/quickstart.md` (do not merge into `main` until user confirms live test per Constitution Principle VI)

---

## Dependencies & Execution Order

### Phase Dependencies

- **Phase 1 (Setup)**: Starts immediately (`T001` → `T002`)
- **Phase 2 (Foundational)**: Depends on Phase 1; `T003` → `T004` → `T005` (sequential on single-file mod) — BLOCKS all user stories
- **Phase 3 (US1 — MVP)**: Depends on Phase 2; `T006` (in `tests/localsend_tests.cpp`) can run in parallel with `T007`–`T009` (in `dynamic-island-for-windows.wh.cpp`)
- **Phase 4 (US2)**: Depends on `T007` (extends `LocalSendPasteFromClipboard`) and `T005`; `T010` → `T011` → `T012`
- **Phase 5 (US3)**: Depends on `T009`; `T013` (in `tests/localsend_tests.cpp`) can run in parallel with `T014`–`T015` (in `dynamic-island-for-windows.wh.cpp`)
- **Phase 6 (Polish)**: Depends on Phases 3–5; `T016`, `T017`, `T018` can run in parallel, followed by `T019`

### Parallel Opportunities

```bash
# Phase 3 (US1) — different files:
Task T006 [P] [US1]: Add TestSelectClipboardPastePayload in .worktrees/localsend-paste/tests/localsend_tests.cpp
Task T007 [US1]:     Implement LocalSendPasteFromClipboard (CF_HDROP) in .worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp

# Phase 5 (US3) — different files:
Task T013 [P] [US3]: Add TestDropZonePasteFilter in .worktrees/localsend-paste/tests/localsend_tests.cpp
Task T014 [US3]:     Publish DropZonePasteGate atomics in .worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp

# Phase 6 (Verification) — read-only checks:
Task T016:           Run tests/run_localsend_tests.ps1 (30/30 passed)
Task T017 [P]:       Run 3-arch Windhawk clang++ -fsyntax-only
Task T018 [P]:       Audit YAML settings and @id metadata
```

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Complete Phase 1 (`T001`–`T002`) + Phase 2 (`T003`–`T005`)
2. Complete Phase 3 (`T006`–`T009`) + `T014` (live DropZone gate publication) to validate file/folder paste end-to-end

### Full Incremental Delivery

1. Setup + Foundational (`T001`–`T005`)
2. US1 File/Folder Paste (`T006`–`T009`)
3. US2 Text Paste & Inline Notice (`T010`–`T012`)
4. US3 Strict Contextual Gate & Lock-Toggle Isolation (`T013`–`T015`)
5. Verification & Commit on `001-localsend-clipboard-paste` (`T016`–`T019`) → Live desktop test → Merge to `main`

---

## Phase 7: Convergence

- [X] T020 Check `ev.vkCode == kVkV && vConsumed_` before `!ev.dropZoneActive` on key-down in `LocalSendCore::DropZonePasteFilter::Process` in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp` so held `Ctrl+V` auto-repeat after transitioning from `DropZone` to `DevicePicker` stays swallowed until `V` or `Ctrl` is released per FR-002, FR-008 (partial)
- [X] T021 Keep `WH_KEYBOARD_LL` attached while `g_localSendPasteFilter.IsConsumingV()` is true in `KeyboardThreadProc` and wake `KeyboardThreadProc` via `NotifyKeyboardThreadSettingChanged()` in `LowLevelKeyboardProc` when `IsConsumingV()` clears while `!dropActive` in `.worktrees/localsend-paste/dynamic-island-for-windows.wh.cpp` so paired `V` key-up and held auto-repeats never leak when Caps Lock module is off per FR-002, contracts/dropzone-paste-contract.md (partial)
- [X] T022 Extend `TestDropZonePasteFilter` in `.worktrees/localsend-paste/tests/localsend_tests.cpp` to assert held `V` auto-repeat with `dropZoneActive == false` still returns `SwallowOnly` until `V` or `Ctrl` key-up, then re-run `tests/run_localsend_tests.ps1` and 3-arch Windhawk `clang++ -fsyntax-only` per FR-008, SC-002 (partial)
