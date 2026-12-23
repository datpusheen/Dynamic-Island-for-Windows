# Phase 0 Research: LocalSend DropZone Clipboard Paste

**Feature**: `001-localsend-clipboard-paste` | **Date**: 2026-12-23

## Decision 1: Contextual `Ctrl+V` Interception Mechanism

- **Decision**: Reuse the existing `KeyboardThreadProc` (`WH_KEYBOARD_LL`) hook lifecycle, dynamically installing `WH_KEYBOARD_LL` whenever `CapsLockHookWanted() || g_localSendDropZoneActive.load(std::memory_order_acquire)`, and uninstalling immediately when neither is needed. In `LowLevelKeyboardProc`, check a lock-free `std::atomic<bool> g_localSendDropZoneHovered` plus modifier state (`Ctrl` down, `Alt`/`Shift`/`Win` up), swallow matching `V` key-down (including auto-repeat) and paired `V` key-up (`return 1`), and post `WM_APP_LOCALSEND_PASTE` (`WM_APP + 0x44C`) to `g_hwnd`.
- **Rationale**: Dynamic Island is a `WS_EX_NOACTIVATE` overlay window, so it does not receive `WM_KEYDOWN` directly when hovering over `DropZone`. `WH_KEYBOARD_LL` is the only Win32 mechanism that can both detect `Ctrl+V` over a non-activating overlay and prevent the keystroke from leaking to the focused background application (`return 1`). Reusing `KeyboardThreadProc` avoids spawning a new OS thread, guarantees zero mutex locking on the desktop input path, and ensures zero idle CPU drain when `DropZone` is closed (mirroring `RouteDashboardWheel`).
- **Alternatives considered**:
  - `RegisterHotKey(MOD_CONTROL, 'V')`: Rejected because a system-wide hotkey steals `Ctrl+V` across the entire desktop even when the pointer is outside the island; re-injecting `Ctrl+V` when outside the island is racy and fragile.
  - Temporarily activating the overlay window on hover to receive `WM_KEYDOWN`: Rejected because stealing window focus disrupts the user's active application, breaks titlebars/selection highlights, and violates Dynamic Island's non-intrusive overlay design.
  - Installing a second dedicated keyboard hook thread: Rejected as redundant complexity when `KeyboardThreadProc` already exists and manages `WH_KEYBOARD_LL` cleanly with `MsgWaitForMultipleObjects`.

## Decision 2: Lock-Toggle Isolation Inside `KeyboardThreadProc`

- **Decision**: Separate `const bool capsWanted = CapsLockHookWanted();` and `const bool pasteWanted = g_localSendDropZoneActive.load(std::memory_order_acquire);` inside `KeyboardThreadProc`. Install/keep `WH_KEYBOARD_LL` when `capsWanted || pasteWanted`, but run `PublishLockToggles()` ONLY when `capsWanted` is true (and only invoke `PublishLockToggles()` from `LowLevelKeyboardProc` when `capsWanted` is true).
- **Rationale**: Prevents opening LocalSend `DropZone` from triggering unnecessary Caps/Num Lock state polling or spurious indicator events when the Caps Lock module is turned off.
- **Alternatives considered**:
  - Folding `pasteWanted` into `CapsLockHookWanted()`: Rejected because `KeyboardThreadProc` calls `PublishLockToggles()` whenever `wanted` is true and uses a shorter `500 ms` poll timeout for lock toggles.

## Decision 3: Modifier & Repeat Handling (Preventing Stuck Modifiers and Orphan Key-Up)

- **Decision**: Extract a pure, unit-testable state machine (`LocalSendCore::DropZonePasteFilter`) inside `// ==LocalSendCore begin== .. // ==LocalSendCore end==`:
  - Only intercept physical/standard `WM_KEYDOWN` (never `WM_SYSKEYDOWN`) for `'V'` when `dropZoneHovered == true`, `ctrlDown == true`, and `altDown == false && shiftDown == false && winDown == false`.
  - On first qualifying `WM_KEYDOWN` for `'V'`, set `vConsumed_ = true` and return `TriggerAndSwallow`.
  - On subsequent auto-repeat `WM_KEYDOWN` for `'V'` while `vConsumed_ == true`, return `SwallowOnly` (no duplicate paste trigger, zero leak to background app).
  - On `WM_KEYUP`/`WM_SYSKEYUP` for `'V'` while `vConsumed_ == true`, clear `vConsumed_ = false` and return `SwallowOnly` (prevents orphan `V` key-up in background app).
  - On `Ctrl` key-up (`VK_CONTROL`/`VK_LCONTROL`/`VK_RCONTROL`) or when `DropZone` closes, clear `vConsumed_ = false` and return `PassThrough` (never swallow modifier release!).
- **Rationale**: Prevents duplicate staging when holding `Ctrl+V`, prevents leaking auto-repeat `V` into background editors, avoids orphan `WM_KEYUP`, and guarantees `Ctrl` is never left stuck down in background apps. Putting the state machine in `LocalSendCore` enables thorough automated unit tests without requiring a live `WH_KEYBOARD_LL` hook.
- **Alternatives considered**:
  - Inline ad-hoc booleans inside `LowLevelKeyboardProc`: Rejected because edge cases (repeat, Ctrl-up before V-up, hover-leave mid-press) are harder to test reliably.

## Decision 4: Clipboard Extraction & Priority Order

- **Decision**: On `WM_APP_LOCALSEND_PASTE` in `OverlayWndProc`, verify `LocalSendIsDropZoneActive()`, then open the clipboard once via existing `OpenClipboardRetry(hwnd)`:
  1. Check `CF_HDROP` via `DragQueryFileW`; collect all non-empty file/folder paths.
  2. Only if `paths.empty()`, read `CF_UNICODETEXT` via existing `ReadOpenClipboardText()`.
  3. Call `CloseClipboard()` immediately before any filesystem traversal or UI staging.
  4. Dispatch via pure selection helper + existing `LocalSendOnDropPaths(paths)` (when paths exist) or `LocalSendOnDropText(text)` (when trimmed text is non-empty).
- **Rationale**: Reuses the battle-tested `OpenClipboardRetry`, `ReadOpenClipboardText`, `LocalSendOnDropPaths`, and `LocalSendOnDropText` paths verbatim, guaranteeing identical validation, folder traversal, size limits, and spring-animated `DevicePicker` transitions as drag-and-drop. Closing the clipboard before `CollectDropPayload` avoids holding the system clipboard lock during disk I/O.
- **Alternatives considered**:
  - Reading clipboard inside `LowLevelKeyboardProc`: Rejected because `OpenClipboardRetry` sleeps/blocks and would stall desktop input.
  - Copying `PasteIntoFileTray` image-saving logic: Deferred as out of scope per `spec.md` Assumptions (files/folders and plain text only for v1).

## Decision 5: Empty / Unsupported / Busy Clipboard Feedback

- **Decision**: Add two lightweight fields to `LocalSendSnapshot`: `std::wstring pasteNotice` and `double pasteNoticeUntil = 0.0`. When the clipboard is busy (`OpenClipboardRetry` fails) or contains no sendable files/folders/non-whitespace text, stay in `DropZone`, set `pasteNotice` (`L"Clipboard busy — try again"` or `L"Clipboard has no files or text"`) with `pasteNoticeUntil = NowSeconds() + 2.5`, trigger a single nudge & repaint, and schedule a single one-shot expiry repaint in `RenderThreadProc` (NOT continuous 60 Hz redraws!). When `CF_HDROP` paths exist on the clipboard but fail `CollectDropPayload` (e.g., deleted file or empty folder), reuse `LocalSendOnDropPaths` verbatim so error behavior matches drag-and-drop.
- **Rationale**: Because `IslandKind::LocalSend` takes priority over `IslandKind::Drop` in `ChooseActivities`, keeping `DropZone` open with an inline 2.5 s status notice lets the user immediately see why nothing staged and press `Ctrl+V` again after copying valid content, without losing `DropZone` or adding idle CPU wakeups.
- **Alternatives considered**:
  - Closing `DropZone` to show a `DropMode::Error` pill on empty clipboard: Rejected as worse UX because it forces the user to press `Ctrl+Alt+L` again just to reopen `DropZone`.
  - Adding `pasteNoticeUntil` to `localSendAnimating` (60 fps continuous): Rejected because it violates Constitution Principle VII (idle CPU discipline); a single timestamp expiry check in `RenderThreadProc` repaints exactly once when the notice expires.

## Decision 6: DropZone Copy & Layout Fit

- **Decision**: Update the `DropZone` subtitle line (`DrawLocalSend`, line `35355`) from `L"Drop files, folders, or text"` to `L"Drop files/text or press Ctrl+V"`.
- **Rationale**: Concise English phrasing (31 chars vs 28 chars), easily fits within the `222 px` text column (`tw = w - 138` at `360 x 92`) with zero ellipsis or `[×]` collision across Apple Pill, Notch, and Win11 shapes.
- **Alternatives considered**:
  - `"Drop files, folders, text or press Ctrl+V"`: Rejected because it risks truncation inside `222 px`.
