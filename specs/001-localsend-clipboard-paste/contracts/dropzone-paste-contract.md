# Interface Contract: LocalSend DropZone Clipboard Paste

**Feature**: `001-localsend-clipboard-paste` | **Date**: 2026-12-23

## 1. User & Desktop Input Contract

| Context | Keystroke | Expected System Action | Background App Impact |
|---|---|---|---|
| `DropZone` visible + pointer inside island + `!ctrlHoverCT` | `Ctrl+V` (initial key-down) | Consume keystroke; read clipboard (`CF_HDROP` -> `CF_UNICODETEXT`); stage payload into `DevicePicker` or show inline notice | Zero paste event received |
| `DropZone` visible + pointer inside island | `Ctrl+V` (held auto-repeat) | Consume keystroke without re-triggering | Zero paste event received |
| Paired release after consumed `Ctrl+V` | `V` key-up | Consume key-up, reset filter | Zero orphan `V` key-up |
| Paired release after consumed `Ctrl+V` | `Ctrl` key-up | Pass through, reset filter | Background app observes `Ctrl` released cleanly |
| `DropZone` visible + pointer inside island | `Ctrl+Shift+V`, `Ctrl+Alt+V`, `Win+V`, `Alt+V` | Pass through untouched | Normal OS/app behavior |
| `DropZone` visible + pointer outside island | `Ctrl+V` | Pass through untouched | Normal paste in background app |
| `DevicePicker`, `PinPrompt`, `IncomingPrompt`, `Preparing`, `Uploading`, `Receiving`, or `Idle` | `Ctrl+V` anywhere | Pass through untouched (hook uninstalled when not in `DropZone` and Caps Lock off) | Normal paste / PIN entry |
| Hidden (`g_manuallyHidden`, `isHidden`, `fullscreenSuppressed`, `stripActive`) | `Ctrl+V` anywhere | Pass through untouched | Normal paste in background app |

## 2. Internal Window Message Contract

- **Message ID**: `constexpr UINT WM_APP_LOCALSEND_PASTE = WM_APP + 0x44C;`
- **Producer**: `LowLevelKeyboardProc` via `PostMessageW(g_hwnd, WM_APP_LOCALSEND_PASTE, 0, 0)` (non-blocking, zero locks).
- **Consumer**: `OverlayWndProc` (`case WM_APP_LOCALSEND_PASTE:`), executing on the overlay window thread:
  1. Re-verify `LocalSendIsDropZoneActive()` (no-op if phase changed or expired before dispatch).
  2. Call `LocalSendPasteFromClipboard(hwnd)`.

## 3. Pure Helper Contract (`LocalSendCore`)

Exposed inside `// ==LocalSendCore begin== .. // ==LocalSendCore end==` and unit-tested by `tests/localsend_tests.cpp`:

```cpp
enum class PasteKeyAction {
    PassThrough,
    TriggerAndSwallow,
    SwallowOnly,
};

struct PasteKeyEvent {
    bool isKeyDown = false;
    bool isSysKey = false;
    uint32_t vkCode = 0;
    bool ctrlDown = false;
    bool altDown = false;
    bool shiftDown = false;
    bool winDown = false;
    bool dropZoneActive = false;
    bool dropZoneHovered = false;
};

class DropZonePasteFilter {
   public:
    PasteKeyAction Process(const PasteKeyEvent& ev);
    void Reset();
    bool IsConsumingV() const;
};

enum class ClipboardPasteKind {
    None,
    Paths,
    Text,
};

struct ClipboardPasteSelection {
    ClipboardPasteKind kind = ClipboardPasteKind::None;
    std::vector<std::wstring> paths;
    std::wstring trimmedText;
};

ClipboardPasteSelection SelectClipboardPastePayload(
    const std::vector<std::wstring>& rawPaths,
    const std::wstring& rawText);
```

## 4. UI Visual Contract (`DrawLocalSend` — `DropZone`)

- Line 1 (Title): `L"Send to LocalSend"`
- Line 2 (Subtitle): `L"Drop files/text or press Ctrl+V"`
- Line 3 (Status):
  - When `!ls.pasteNotice.empty() && now < ls.pasteNoticeUntil`: amber status dot + `ls.pasteNotice` (e.g., `L"Clipboard has no files or text"` or `L"Clipboard busy — try again"`).
  - Otherwise: existing peer status (`L"Scanning network..."` / `L"1 device nearby"` / `L"N devices nearby"`).
