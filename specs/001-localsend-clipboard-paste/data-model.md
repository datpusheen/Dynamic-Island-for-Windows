# Phase 1 Data Model: LocalSend DropZone Clipboard Paste

**Feature**: `001-localsend-clipboard-paste` | **Date**: 2026-12-23

## Entities & State Structures

### 1. `DropZonePasteGate` (Render Thread → Keyboard Hook Atomic State)

Published by `RenderThreadProc` each frame using lock-free atomics so `LowLevelKeyboardProc` never acquires `g_stateMutex` or `g_settingsMutex`:

| Field | Type | Meaning |
|---|---|---|
| `g_localSendDropZoneActive` | `std::atomic<bool>` | `true` iff `frameSettings->localSendModule && primary.kind == IslandKind::LocalSend && snapshot.localSend.phase == LocalSendPhase::DropZone && !fullscreenSuppressed && !g_manuallyHidden && !isHidden && !stripActive`. Edge transitions wake `KeyboardThreadProc` via `NotifyKeyboardThreadSettingChanged()`. |
| `g_localSendDropZoneHovered` | `std::atomic<bool>` | `true` iff `g_localSendDropZoneActive` is `true`, `hover` is `true` (cursor within visible rendered `pillRect`), and `!ctrlHoverCT`. |

**Invariants**:
- Whenever `g_localSendDropZoneActive` is `false`, `g_localSendDropZoneHovered` MUST also be `false`.
- On shutdown (`StopLocalSendServices` / `RenderThreadProc` exit), both atomics reset to `false` and wake `KeyboardThreadProc` to unhook `WH_KEYBOARD_LL` if Caps Lock is disabled.

### 2. `LocalSendCore::DropZonePasteFilter` (Pure Input State Machine)

Encapsulates `Ctrl+V` interception, modifier filtering, key auto-repeat suppression, and paired key-up cleanup inside `LocalSendCore` for deterministic unit testing:

| Field / Input | Type | Validation / Rule |
|---|---|---|
| `vConsumed_` | `bool` (internal state, default `false`) | Tracks whether an active `'V'` press was intercepted by LocalSend so auto-repeats and the matching `V` key-up are swallowed without leaking. |
| `PasteKeyEvent::isKeyDown` | `bool` | `true` for `WM_KEYDOWN`; `false` for `WM_KEYUP` / `WM_SYSKEYUP`. (`WM_SYSKEYDOWN` passes `isSysKey = true` and is never intercepted.) |
| `PasteKeyEvent::isSysKey` | `bool` | `WM_SYSKEYDOWN` MUST NOT trigger paste interception. |
| `PasteKeyEvent::vkCode` | `uint32_t` | Targets `'V'` (`0x56`) and resets consumed state on `VK_CONTROL` / `VK_LCONTROL` / `VK_RCONTROL` key-up. |
| `PasteKeyEvent::ctrlDown`, `altDown`, `shiftDown`, `winDown` | `bool` | Qualifying paste requires `ctrlDown && !altDown && !shiftDown && !winDown`. |
| `PasteKeyEvent::dropZoneHovered` | `bool` | Snapshot of `g_localSendDropZoneHovered`. |
| `PasteKeyEvent::dropZoneActive` | `bool` | Snapshot of `g_localSendDropZoneActive`; when `false`, clears `vConsumed_` unless completing an already-consumed `V` key-up. |

**Output Enum (`PasteKeyAction`)**:
- `PassThrough`: Forward event to `CallNextHookEx`.
- `TriggerAndSwallow`: Post `WM_APP_LOCALSEND_PASTE` to `g_hwnd` and return `1`.
- `SwallowOnly`: Return `1` without posting (auto-repeat `'V'` key-down or paired `'V'` key-up).

### 3. `LocalSendCore::ClipboardPasteSelection` (Pure Clipboard Classification)

Classifies extracted raw clipboard data into a concrete LocalSend action:

| Field | Type | Rule |
|---|---|---|
| `kind` | `enum class ClipboardPasteKind { None, Paths, Text }` | `Paths` when `paths` is non-empty (priority over `text`); `Text` when `paths` is empty and trimmed `text` is non-empty; otherwise `None`. |
| `paths` | `std::vector<std::wstring>` | Non-empty paths extracted from `CF_HDROP` (empty strings stripped). |
| `trimmedText` | `std::wstring` | Leading/trailing whitespace removed from `CF_UNICODETEXT`. |

### 4. `LocalSendSnapshot` Extension (Transient DropZone Inline Notice)

| Field | Type | Rule |
|---|---|---|
| `pasteNotice` | `std::wstring` | Optional brief feedback shown on line 3 of `DropZone` when clipboard is empty, unsupported, or busy (e.g., `"Clipboard has no files or text"`). Cleared on phase change or expiry. |
| `pasteNoticeUntil` | `double` (`NowSeconds()` domain) | `0.0` when inactive; set to `NowSeconds() + 2.5` when `pasteNotice` is shown. `RenderThreadProc` triggers one single redraw when `now >= pasteNoticeUntil` to clear the notice (zero continuous redraws). |

## State Transitions

```text
[LocalSend Idle] --(Ctrl+Alt+L / Menu)--> [DropZone]
   g_localSendDropZoneActive: false -> true (wakes KeyboardThreadProc -> installs WH_KEYBOARD_LL)

[DropZone, cursor outside] --(Ctrl+V)--> PassThrough (background app receives Ctrl+V)

[DropZone, cursor inside] --(Ctrl+V)-->
   LowLevelKeyboardProc: DropZonePasteFilter -> TriggerAndSwallow (returns 1, posts WM_APP_LOCALSEND_PASTE)
   OverlayWndProc: LocalSendPasteFromClipboard(hwnd)
     ├── Clipboard locked/busy -> set pasteNotice ("Clipboard busy — try again", +2.5s), stay in [DropZone]
     ├── CF_HDROP non-empty   -> LocalSendOnDropPaths(paths)
     │     ├── CollectDropPayload ok   -> [DevicePicker] (g_localSendDropZoneActive -> false -> unhooks WH_KEYBOARD_LL if CapsLock off)
     │     └── CollectDropPayload fail -> [Idle] + DropMode::Error pill ("Nothing to send")
     ├── Trimmed text non-empty -> LocalSendOnDropText(text) -> [DevicePicker] (unhooks WH_KEYBOARD_LL if CapsLock off)
     └── Empty / unsupported   -> set pasteNotice ("Clipboard has no files or text", +2.5s), stay in [DropZone]
```
