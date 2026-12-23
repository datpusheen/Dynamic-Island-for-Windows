# Quickstart Validation Guide: LocalSend DropZone Clipboard Paste

**Feature**: `001-localsend-clipboard-paste` | **Date**: 2026-12-23

## Prerequisites

- Feature developed on an isolated git branch or worktree (Constitution Principle VI — never edit `main` directly).
- Windhawk toolchain installed at `C:\Program Files\Windhawk\Compiler\bin\clang++.exe`.
- Dynamic Island for Windows loaded in Windhawk with `Modules.LocalSendModule` enabled.
- A second LocalSend device (e.g., iPhone/Android/PC) on the same LAN for end-to-end send validation.

## 1. Automated Unit & Loopback Verification

Run the standalone LocalSend C++ test suite (validates `DropZonePasteFilter`, `SelectClipboardPastePayload`, plus all existing LocalSend protocol/mTLS tests):

```powershell
powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1
```

**Expected outcome**: Exit code `0`, all tests pass (`30/30 passed` once the 2 new paste unit tests are added), zero compiler warnings.

## 2. Multi-Architecture Compile & Settings YAML Verification

Verify clean syntax across all 3 Windhawk targets and validate `// ==WindhawkModSettings==` YAML (Constitution Principle II) plus `@id dynamic-island-for-windows` preservation (Constitution Principle III):

```powershell
& "C:\Program Files\Windhawk\Compiler\bin\clang++.exe" -std=c++23 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -I"C:\Program Files\Windhawk\Compiler\include" -include "tests\.build\wh_defs.h" -DWIN32_LEAN_AND_MEAN -fsyntax-only "dynamic-island-for-windows.wh.cpp"
& "C:\Program Files\Windhawk\Compiler\bin\clang++.exe" --target=i686-w64-mingw32 -std=c++23 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -I"C:\Program Files\Windhawk\Compiler\include" -include "tests\.build\wh_defs.h" -DWIN32_LEAN_AND_MEAN -fsyntax-only "dynamic-island-for-windows.wh.cpp"
& "C:\Program Files\Windhawk\Compiler\bin\clang++.exe" --target=aarch64-w64-mingw32 -std=c++23 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -I"C:\Program Files\Windhawk\Compiler\include" -include "tests\.build\wh_defs.h" -DWIN32_LEAN_AND_MEAN -fsyntax-only "dynamic-island-for-windows.wh.cpp"
```

**Expected outcome**: All three exit `0` with zero warnings; YAML settings block has zero unquoted colons; `@id` remains `dynamic-island-for-windows`.

## 3. Live Desktop End-to-End Validation Scenarios

Refer to [contracts/dropzone-paste-contract.md](./contracts/dropzone-paste-contract.md) for the full input matrix.

1. **Paste copied file(s) & folder(s) without background leak**:
   - Open Notepad and focus the editor cursor.
   - In Explorer, select a file (and in a second run, a folder) and press `Ctrl+C`, then click back in Notepad.
   - Press `Ctrl+Alt+L` to open LocalSend `DropZone`; verify subtitle reads `"Drop files/text or press Ctrl+V"`.
   - Move cursor inside the island and press `Ctrl+V`.
   - **Expected**: Island smoothly transitions to `DevicePicker` showing staged file count/size; Notepad receives nothing; clicking the nearby device completes transfer cleanly.
2. **Paste copied text without background leak**:
   - Copy `"Hello from Dynamic Island"` to clipboard, focus Notepad, open `DropZone` (`Ctrl+Alt+L`), hover inside island, press `Ctrl+V`.
   - **Expected**: Island transitions to `DevicePicker` showing `"Text message (...)"`; Notepad remains unchanged; sending delivers the text message to the peer.
3. **Pass-through outside island & in other states**:
   - With `DropZone` open and cursor *outside* the island, press `Ctrl+V` -> Notepad pastes normally.
   - Inside `DevicePicker` or `PinPrompt`, hover island and press `Ctrl+V` -> LocalSend does not re-stage or swallow paste.
   - Press `Ctrl+Shift+V` / `Ctrl+Alt+V` while hovering `DropZone` -> not intercepted.
   - Enter a fullscreen app -> `Ctrl+V` passes through normally.
4. **Empty / image-only clipboard feedback**:
   - Copy a screenshot (bitmap only, no file/text), open `DropZone`, hover inside island, press `Ctrl+V`.
   - **Expected**: Island stays in `DropZone` and displays `"Clipboard has no files or text"` briefly (~2.5 s) then returns to normal peer count without opening an empty `DevicePicker`.
5. **Idle CPU check (Constitution Principle VII)**:
   - Close `DropZone` (with Caps Lock module off) and observe `windhawk.exe` CPU in Task Manager -> `0%` idle overhead, zero periodic wakeups.
