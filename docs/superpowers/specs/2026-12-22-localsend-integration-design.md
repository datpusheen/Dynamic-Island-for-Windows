# LocalSend Integration Design Spec

**Date:** 2026-12-22
**Project:** Dynamic Island for Windows (`dynamic-island-for-windows.wh.cpp`)
**Status:** Approved

---

## 1. Intent and Why

Add native LAN file, folder, and text sharing via the **LocalSend v2.1** protocol directly into **Dynamic Island for Windows**, supporting both **sending** and **receiving** without requiring the official LocalSend desktop app to be installed or running.

- **Sending:** Pressing a configurable global hotkey arms the island into a `"Send to LocalSend"` drop zone displaying the LocalSend logo. Dropping files, folders, or text onto the island displays available LocalSend devices on the LAN; clicking a device sends immediately with live progress and cancellation.
- **Receiving:** When enabled, the island advertises itself on the LAN so phones and other PCs running LocalSend can discover it and send files or text directly to the island, with Accept/Decline prompts (or optional Quick Save), streaming progress, and completion actions.
- **Why this matters:** It eliminates switching to a separate desktop app for quick LAN transfers while leaving everyday drag-and-drop into the existing **File Tray** completely untouched.

---

## 2. Goals, Non-Goals, and Anti-Goals

### Goals
- **Single-file Windhawk mod:** Keep the entire implementation inside `dynamic-island-for-windows.wh.cpp` with zero external binaries and zero third-party dependencies.
- **Full LocalSend v2.1 interoperability:** Work out of the box with official LocalSend apps on Android, iOS, macOS, Linux, and Windows — including **HTTPS encryption enabled by default** using a self-signed TLS certificate and SHA-256 DER certificate fingerprint pinning.
- **Hotkey-armed Send UX:** Press hotkey -> island opens with the LocalSend logo and `"Send to LocalSend"` -> drag & drop files/folders/text -> island lists available LAN devices -> click a device to start sending immediately.
- **Background Receive UX:** Advertise on LAN, accept incoming `prepare-upload` / `upload` / `cancel` requests, prompt Accept/Decline (or auto-accept via Quick Save), stream incoming files safely to disk, and expose Open / Show in folder / Copy completion actions.
- **Coexistence:** Preserve normal File Tray drag-and-drop when LocalSend mode is not armed, and automatically fall back ports (`53317 -> 53318..53327`) if the official LocalSend Windows app is already bound to the default port.
- **English-only UI and settings:** All labels, descriptions, status messages, and documentation introduced for LocalSend are written in English.

### Non-Goals (v1)
- LocalSend Web Share (`download: true` / browser download links / `prepare-download`).
- LocalSend v3, WebRTC, or internet relay transfers.
- Automatic firewall rule elevation (Windows Defender Firewall's standard prompt or manual LAN allow rule handles inbound TCP/UDP traffic; documented in the README's `Network access` section).
- Multi-language localization entries for LocalSend strings in v1 (explicitly English-only per user request; can integrate into the mod's localization table later).

### Anti-Goals
- Hijacking or breaking normal File Tray drag-and-drop when LocalSend mode is not armed.
- Blocking or stalling the Direct2D render/UI thread during LAN discovery, TLS handshakes, or large file transfers.
- Buffering entire multi-GB files in memory (uploads and downloads must stream in fixed 64 KB chunks).
- Allowing silent execution or path traversal from untrusted received files.

---

## 3. Constraints

Verified directly from the repository and local toolchain:

- **Single-file architecture:** Everything lives in `dynamic-island-for-windows.wh.cpp` (~40k LOC, C++23), compiled by Windhawk's Clang/MinGW-w64 toolchain (`C:\Program Files\Windhawk\Compiler\bin\clang++.exe`) targeting `x86_64`, `i686`, and `aarch64`.
- **Linker libraries:** Existing `// @compilerOptions` already links `-lws2_32 -liphlpapi -lwinhttp -lcrypt32`. Extending it with `-lsecur32 -lncrypt -lbcrypt` is confirmed available across all three Windhawk MinGW-w64 targets (`x86_64-w64-mingw32`, `i686-w64-mingw32`, `aarch64-w64-mingw32`).
- **Process model and lifecycle:** The mod runs in its own tool-mod process (`windhawk.exe -tool-mod "dynamic-island-for-windows"`), initialized/reconfigured/torn down through `WhTool_ModInit()`, `WhTool_ModSettingsChanged()`, and `WhTool_ModUninit()`.
- **Concurrency model:** Background worker threads never touch Direct2D resources or `HWND` directly. They publish immutable/copied snapshots into `g_state` under `g_stateMutex` and wake the UI via `g_layoutDirty = true`, `TriggerNudge()`, or `PostMessage`.
- **Hotkey threading:** `RegisterHotKey` and `UnregisterHotKey` MUST execute on the overlay window thread (same pattern as `ID_LOOKUP_HOTKEY` and `ID_SONGID_HOTKEY`).
- **Procedural visuals:** No external image/SVG assets; the LocalSend logo and device icons are rendered procedurally with Direct2D geometry.
- **Codebase integration points:**
  - `TrayDropTarget` (`IDropTarget`) handles external OLE drag-and-drop (`CF_HDROP`, `UniformResourceLocatorW`, `CF_UNICODETEXT`).
  - `SharedState`, `IslandKind`, `ChooseActivities`, and `ComputeActivitySize` control overlay priority and layout (`Lookup` -> `Drop` -> `SongId` -> ... -> `Media` -> `Idle`).
  - `LocalTransfer::SetPill(DropMode::Received / Error / Info, ...)` and `RunsCodeWhenOpened()` already implement completion banners with `Open` / `Show in folder` / `Copy` and double-click confirmation for executable files.

---

## 4. Approaches Considered

| Approach | Summary | Trade-offs | Decision |
| :--- | :--- | :--- | :--- |
| **1. Pure Native C++ LocalSend v2 (Schannel HTTPS + WinHTTP + Winsock2)** | Full protocol inside `dynamic-island-for-windows.wh.cpp`: UDP multicast discovery (`ws2_32`), WinHTTP client with SHA-256 DER cert pinning, and HTTPS server using Windows Schannel (`secur32`) + self-signed cert (`crypt32` / `ncrypt` / `bcrypt`). | More code for the Schannel TLS server (~400–500 LOC) and standard Windows Firewall LAN prompt on first run. Zero external dependencies, true 1-file Windhawk mod, works out of the box with official mobile/desktop apps using default HTTPS encryption. | **Selected** |
| **2. Native C++ Client + HTTP-Only Receiver** | Same discovery and HTTPS/HTTP sender, but receive server only speaks plain HTTP (skips Schannel). | Simpler receive code (~400–500 fewer lines). Fails to receive from official LocalSend apps unless the user manually disables encryption on every sending device. | Rejected |
| **3. Mod UI + External Go/Rust Sidecar Binary** | Mod renders UI and communicates over localhost IPC with a companion `.exe` handling LocalSend v2 and TLS. | Reuses mature Go/Rust HTTP/TLS stacks. Breaks Windhawk's single-file distribution model and requires shipping/managing an extra executable. | Rejected |

---

## 5. User-Decided UX and Interaction Flow

Items marked **(Our call)** are defaults proposed by the design that the user may adjust.

### 5.1 Send Activation (`DropZone`)
- **Trigger:** Press the configured global hotkey (user-decided; **Our call:** default `Ctrl + Alt + L`, registered as `ID_LOCALSEND_HOTKEY` under `Shortcuts & Hotkeys`) or select **"Send via LocalSend"** from the island's right-click context menu (**Our call**). The hotkey works as a **press-and-release toggle**: press once and release so the island stays open in `DropZone` waiting for drag-and-drop (no keys need to be held while dragging); press the hotkey again, `Esc`, or `[×]` to toggle it off.
- **Display:** The island expands to `IslandKind::LocalSend` (priority: immediately below `IslandKind::Lookup`, above `IslandKind::Drop` and dashboard tabs) in the **`DropZone`** state showing:
  - Procedural LocalSend logo
  - Title: `"Send to LocalSend"`
  - Subtitle: `"Drop files, folders, or text here"`
  - Live nearby-device count (e.g., `"Scanning network..."` / `"2 devices nearby"`)
  - Close button `[×]`
- **Eager discovery:** Entering `DropZone` immediately triggers a UDP multicast announcement (`announce: true`) so nearby peers reply before the user finishes dragging.
- **Dismissal:** Pressing `Esc`, clicking `[×]`, pressing the hotkey again, or 60 seconds of inactivity (**Our call**) closes `DropZone` and restores the previous island state.
- **File Tray isolation:** Whenever `IslandKind::LocalSend` is not active in `DropZone`, drag-and-drop continues routing exclusively to **File Tray** with zero behavior change.

### 5.2 Drop -> Device Picker -> Send
- **Drop capture:** While in `DropZone`, `TrayDropTarget::DragEnter` / `DragOver` / `Drop` accepts:
  - `CF_HDROP` (one or more files and/or folders; folders are walked recursively to build LocalSend relative forward-slash paths such as `folder/sub/file.png`) — **Our call** to include folders and text in addition to files.
  - Text / URL drops (`UniformResourceLocatorW`, `CF_UNICODETEXT`) sent as `text/plain` with inline `preview`.
  - Drops are routed to LocalSend instead of File Tray.
- **Device Picker (`DevicePicker`):** Immediately after drop, the island transitions to the device list:
  - Header: payload summary (e.g., `"2 files · 14.2 MB"`, `"1 folder · 8 files"`, or `"Text snippet"`), refresh button `[↻]` (re-triggers multicast announcement + subnet HTTP `/register` fallback on the local `/24` when multicast yields no peers or is manually refreshed), and cancel/close button `[×]`.
  - Body: clickable list of discovered LAN devices, each showing a procedural device-type icon (`mobile`, `desktop`, `web`, `headless`, `server`), `alias`, and `deviceModel` (or IP address fallback). Paginates/scrolls if more than 3 devices are available (**Our call**).
  - Empty state: `"No devices found"` with `"Make sure LocalSend is open on the same network"` and a `[Retry]` action.
- **PIN prompt (`PinPrompt`):** If a target returns `401 Unauthorized`, transition inline to a PIN input state (reusing Quick Lookup's keyboard input capture pattern) so the user can enter the target's PIN and retry without re-dropping the payload (**Our call**).
- **Transfer progress (`Preparing` / `Uploading`):** Clicking a device immediately starts the upload:
  - Displays target alias, current file name, file index (`i/N`), progress bar, current byte speed (e.g., `"18.4 MB/s"`), percentage, and `[Cancel]` button.
  - If the user clicks outside or collapses the island mid-transfer, the **collapsed pill** displays a compact LocalSend progress ring/percentage indicator; hovering re-expands to the full progress card (**Our call**).
- **Completion / failure:** Shows feedback via `LocalTransfer::SetPill(DropMode::Info / Error, ...)` for 4 seconds (e.g., `"Sent to iPhone"` / `"2 files · 14.2 MB"` or `"Transfer declined"` / error detail). Received-file banners use the existing 8-second `DropMode::Received` timeout.

### 5.3 Receive Flow
- **Availability:** Active whenever `LocalSendModule` and `LocalSendReceiveEnabled` are enabled.
- **Send-only mode (`LocalSendReceiveEnabled: false`) (Our call):** `HttpServer` remains completely stopped (no listening TCP port, no Windows Firewall inbound prompt, and this PC is not advertised as a receive target). `DiscoveryService` still listens passively for UDP multicast announcements and sends outbound discovery probes on `DropZone` / `[↻]` refresh (using UDP `announce: false` fallback and `/24` HTTP `POST /api/localsend/v2/register` responses to populate the device picker).
- **Concurrency & preemption (Our call):** Only one active LocalSend session runs at a time. Incoming `POST /api/localsend/v2/prepare-upload` returns `409 Conflict` whenever `phase != Idle` (i.e., while sending, waiting in `DropZone`/`DevicePicker`/`PinPrompt`, prompting for an earlier incoming transfer, or receiving).
- **Incoming prompt (`IncomingPrompt`):** On valid `POST /api/localsend/v2/prepare-upload`:
  - If `LocalSendQuickSave` is off (**Our call:** default `false`), the island expands into `IncomingPrompt` showing sender alias, device type icon, summary (file count & total size, or text preview), **`[Decline]`** and **`[Accept]`** buttons, with a 60-second timeout (`408 Request Timeout` on expiry, `403 Forbidden` on decline).
  - If `LocalSendQuickSave` is on, the server immediately responds `200 OK` with upload tokens (or `204 No Content` for text-only) and enters `Receiving` without prompting.
  - **Hidden / fullscreen behavior (User-decided):** When the island is manually hidden (`g_manuallyHidden`) or auto-hidden behind a fullscreen app (`g_isFullscreen`), stay hidden and immediately reject incoming `prepare-upload` requests with `403 Forbidden` (so the sender does not hang waiting 60s) — **except** when `LocalSendQuickSave` is enabled, in which case accept and receive silently in the background without popping over fullscreen or unhiding.
- **Receiving progress (`Receiving`):** Shows sender alias, current file name, file index (`i/N`), progress bar, byte speed, percentage, and `[Cancel]` button. Collapsed pill displays the compact progress ring while active.
- **Completion:**
  - Files: triggers `LocalTransfer::SetPill(DropMode::Received, ...)` (8s timeout, matching existing received-transfer banners) with the received file path (or first file / folder when multiple files were received), enabling `Open`, `Show in folder`, and `Copy`, while preserving `RunsCodeWhenOpened` double-click confirmation for executables.
  - Text-only payload: triggers `LocalTransfer::SetPill(DropMode::Received, ...)` with a preview subtitle and `Copy` action (**Our call** — never auto-overwrites the user's clipboard silently). **(User-decided)** Keep the received-text banner **pinned** (no expiry timeout) until the user clicks `Copy` or explicitly dismisses it (`[×]` / `Esc`), so received text is never lost silently.

---

## 6. Technical Architecture

All LocalSend code lives in a dedicated `namespace LocalSend` inside `dynamic-island-for-windows.wh.cpp`, split into cohesive subcomponents:

### 6.1 `CertIdentity` (Self-Signed TLS & Fingerprint)
- **(Our call)** Persists a 2048-bit RSA keypair and self-signed X.509 certificate (CN = `"LocalSend User"`, 1-year validity) across restarts and settings edits — stored under `Wh_GetModStoragePath()` as a DPAPI-protected PFX blob (or per-user persisted CNG key) — so peer **Favorites** and trusted-device pairing survive reboots, mod reloads, and alias/port changes. Only regenerated if missing, expired, or unreadable.
- Computes the LocalSend v2.1 `fingerprint` when encryption is enabled as the **64-character lowercase hex SHA-256 digest** of the certificate's raw DER bytes (`pCertContext->pbCertEncoded`, `cbCertEncoded`) via `BCryptHashData`.
- When `LocalSendEncryption` is disabled (`http` mode), persists and reuses a random 64-character hex string as `fingerprint`.
- Exposes `PCCERT_CONTEXT` for Schannel inbound credentials and releases in-memory handles cleanly on `WhTool_ModUninit()` without deleting the persisted identity.

### 6.2 `SchannelSession` (Server-Side TLS 1.2/1.3)
- Wraps a connected `SOCKET` using Windows SSPI / Schannel (`secur32`):
  - `AcquireCredentialsHandleW(nullptr, UNISP_NAME_W, SECPKG_CRED_INBOUND, ...)` with `SCHANNEL_CRED` containing the self-signed `PCCERT_CONTEXT` (configured for TLS 1.2 / 1.3 via `grbitEnabledProtocols` or modern `SCH_CREDENTIALS` when supported).
  - Non-blocking-friendly handshake loop using `AcceptSecurityContext` with explicit `SEC_I_CONTINUE_NEEDED` / `SEC_E_INCOMPLETE_MESSAGE` handling and socket timeouts.
  - `Read()` / `Write()` helpers wrapping `DecryptMessage` (retaining `SECBUFFER_EXTRA` leftovers across reads) and `EncryptMessage` (chunking plaintext to `sizes.cbMaximumMessage`).
  - Graceful TLS shutdown via `ApplyControlToken(..., SCHANNEL_SHUTDOWN)` before closing the socket.

### 6.3 `DiscoveryService` (UDP Multicast + Register)
- Runs on a dedicated background thread using a UDP socket bound to `0.0.0.0:53317` with `SO_REUSEADDR`.
- Enumerates active, up, non-loopback IPv4 adapters via `GetAdaptersAddresses` and joins multicast group `224.0.0.167` (`IP_ADD_MEMBERSHIP`) on each interface.
- Broadcasts LocalSend v2.1 JSON announcement packets:
  ```json
  {
    "alias": "...",
    "version": "2.1",
    "deviceModel": "Windows",
    "deviceType": "desktop",
    "fingerprint": "...",
    "port": 53317,
    "protocol": "https",
    "download": false,
    "announce": true
  }
  ```
- On receiving a peer announcement with a different `fingerprint`:
  - Upserts the peer record (IP, port, protocol, alias, deviceModel, deviceType, fingerprint, lastSeen).
  - If `announce == true`, responds by sending `POST <protocol>://<ip>:<port>/api/localsend/v2/register` (using `SendClient`'s WinHTTP helper with cert pinning); if HTTP registration fails, falls back to sending a unicast/multicast UDP announcement with `announce: false`.
- **Manual refresh fallback:** When the user clicks `[↻]` in `DevicePicker`, sends a fresh multicast announcement; if no peers respond within ~1.5s, performs a bounded concurrent `/24` HTTP(S) `POST /api/localsend/v2/register` scan on the primary local adapter's subnet (targeting `LocalSendPort`, default `53317`).
- Prunes peers whose `lastSeen` exceeds 90 seconds.
- Ignores packets matching the local `fingerprint`.

### 6.4 `HttpServer` (Receive Endpoints)
- Dedicated background accept thread binding `0.0.0.0:<port>`, starting at `LocalSendPort` (default `53317`) and falling back across `53318..53327` on `WSAEADDRINUSE` (**Our call**). Stores the actual bound port in the discovery announcement so peers connect to the right port even when the official LocalSend app occupies `53317`.
- Spawns bounded worker threads per connection (capped, e.g., max 8 concurrent connections) with per-socket send/receive timeouts.
- When `LocalSendEncryption` is true, wraps each accepted socket in `SchannelSession`; otherwise reads/writes plain TCP.
- HTTP/1.1 parser supporting:
  - Case-insensitive headers, query string decoding, URL-decoded parameters.
  - `Content-Length` bodies and `Transfer-Encoding: chunked` streaming (for uploads).
  - `Expect: 100-continue` handling if sent by a client.
- Endpoints implemented:
  - `POST /api/localsend/v2/register`: Upserts peer in `DiscoveryService` and returns our own announcement JSON (`200 OK`).
  - `POST /api/localsend/v2/prepare-upload`: Validates body size (<= 1 MB), checks optional `?pin=` (`401` on mismatch), rejects if `phase != Idle` (`409 Conflict`), rejects immediately with `403 Forbidden` if `g_manuallyHidden` or `g_isFullscreen` is active while `LocalSendQuickSave` is off, sanitizes all file names/relative paths all-or-nothing (`400 Bad Request` if any entry is invalid), handles text-only payloads (`204 No Content` after accept/quick-save), waits for user Accept/Decline (60s timeout -> `408`), returns `sessionId` and per-file `token` map (`200 OK`), or `403` on decline.
  - `POST /api/localsend/v2/upload?sessionId=...&fileId=...&token=...`: Validates session ID, file ID, and token (`403` on invalid/missing), creates validated subdirectories under `LocalSendSaveFolder`, streams raw body in 64 KB chunks to `<finalPath>.localsend.part`, computes running SHA-256 via `BCryptHashData` if metadata supplied `sha256` (`422 Unprocessable Entity` and deletes `.part` on mismatch), updates progress snapshot throttled (~15–20 Hz), then atomically moves `.part` to final deduplicated path (`MoveFileExW`).
  - `POST /api/localsend/v2/cancel?sessionId=...`: Aborts the matching active receive session, closes/deletes `.part` temp files, and dismisses the island prompt/progress state.

### 6.5 `SendClient` (WinHTTP Sender)
- Uses `WinHttpOpen` / `WinHttpConnect` / `WinHttpOpenRequest` on a dedicated worker thread.
- For `https` peers:
  - Sets `SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID` so self-signed certificates can complete the TLS handshake.
  - Immediately after the handshake (on `WINHTTP_CALLBACK_STATUS_SENDING_REQUEST` / before sending payload bytes via `WINHTTP_OPTION_SERVER_CERT_CONTEXT`), computes the SHA-256 hex digest of the server certificate's DER bytes and **rejects the connection if it does not match the peer's discovered `fingerprint`** (case-insensitive).
- Workflow:
  1. Walks dropped files/folders (collecting relative forward-slash `fileName`, size, MIME type, optional preview for text) or packages dropped text as `text/plain`.
  2. Sends `POST /api/localsend/v2/prepare-upload` (with `?pin=...` if supplied).
  3. Handles `200 OK` (file tokens), `204 No Content` (text accepted immediately — no upload needed), `401` (trigger `PinPrompt`), `403` (rejected), `409` (recipient busy), and network errors.
  4. For each accepted file, streams 64 KB chunks with `WinHttpSendRequest` (known total `Content-Length`) + `WinHttpWriteData`, updating throttled progress snapshots.
  5. Supports responsive cancellation: sets atomic cancel flag, sends best-effort `POST /api/localsend/v2/cancel?sessionId=...`, and closes active WinHTTP request handle so blocking I/O aborts promptly.

### 6.6 State, Rendering, and Input Integration
- **Snapshot (`LocalSendSnapshot` in `SharedState`):**
  - `phase`: `Idle`, `DropZone`, `DevicePicker`, `PinPrompt`, `Preparing`, `Uploading`, `IncomingPrompt`, `Receiving`
  - `peers`: vector of `{ alias, model, deviceType, ip, port, protocol, fingerprint }`
  - `payloadSummary`, `fileCount`, `totalBytes`, `textPreview`
  - `activePeerAlias`, `activePeerType`, `currentFileName`, `currentFileIndex`, `bytesTransferred`, `bytesTotal`, `speedBps`
  - `pinBuffer`, `pinError`, `errorMessage`, `expiresAt`, `transferring`
- **Overlay priority:** Add `IslandKind::LocalSend` to `enum class IslandKind`, `ChooseActivities` (immediately after `IslandKind::Lookup`, before `IslandKind::Drop`), and `ComputeActivitySize`.
- **Hit testing & controls:** Mirror the `DropHitGeometry` / `Lookup` hit-test pattern inside `OverlayWndProc` for `[×]`, `[↻]`, device rows, scroll wheel over device list, `[Accept]`, `[Decline]`, `[Cancel]`, and PIN keyboard input (`WM_CHAR` / `WM_KEYDOWN` for digits/chars, Backspace, Enter, Esc).
- **Drag-and-drop hook:** In `TrayDropTarget::DragEnter` / `DragOver` / `Drop`, check whether LocalSend is currently in `DropZone` phase; if so, accept files/folders/text and dispatch to `LocalSend::OnDrop(...)` instead of File Tray.
- **Lifecycle:**
  - `WhTool_ModInit()` / settings load: initialize Winsock (`WSAStartup` ref-counted); if `LocalSendModule` is enabled, initialize `CertIdentity` and `DiscoveryService`, and start `HttpServer` **only when `LocalSendReceiveEnabled` is also true** (**Our call**).
  - `WhTool_ModSettingsChanged()`: cleanly start/stop/restart only the affected services (e.g., changing `LocalSendAlias` updates announcements without regenerating the persisted certificate; toggling `LocalSendReceiveEnabled` starts/stops `HttpServer` without tearing down `DiscoveryService` or `CertIdentity`); post hotkey re-registration message to the overlay window thread.
  - `WhTool_ModUninit()`: signal stop event, cancel active transfers, close listening/multicast sockets to unblock `accept`/`recvfrom`, join worker threads cleanly, release in-memory cert/Schannel handles, and unregister `ID_LOCALSEND_HOTKEY`.

---

## 7. Security and Safety

- **Path traversal & reserved names:** Every incoming `fileName` is normalized (`/` -> `\`), split into segments, and rejected if empty or containing `..`, leading `\` or `/`, drive colons (`:`), control characters (`< 0x20`), invalid Windows filename chars, trailing dots/spaces, or reserved DOS device names (`CON`, `PRN`, `AUX`, `NUL`, `COM1`–`COM9`, `LPT1`–`LPT9`, with or without extension). **(Our call)** Nested relative subdirectories are preserved under `LocalSendSaveFolder` (created after validation), collisions are resolved per file as `folder\sub\name (1).ext` (merging into existing folders), and if **any** entry in a `prepare-upload` batch fails validation the entire request is rejected with `400 Bad Request` (all-or-nothing).
- **Certificate pinning on HTTPS send:** Self-signed CA errors are ignored only in conjunction with strict SHA-256 DER fingerprint verification against the peer's announced fingerprint.
- **Executable safety:** Received files reuse the existing `RunsCodeWhenOpened()` guard inside the completion pill so programs require a second click on `Open`.
- **Resource & DoS caps:** Maximum 1 concurrent receive session (`409 Conflict` when busy), 1 MB cap on `prepare-upload` JSON body, max 8 concurrent HTTP server connections, 60-second prompt timeout, and automatic deletion of `.localsend.part` files on failure, checksum mismatch, or cancellation.
- **Privacy & disclosure:** The module is **opt-in** (`LocalSendModule: false` by default — **Our call**). Update the `Network access` section of `README.md` and the Windhawk mod readme header to document LAN-only multicast (`224.0.0.167:53317`) and HTTP(S) communication when enabled.
- **Safe logging:** Never log configured `LocalSendPin` values or full text-message contents in `Wh_Log`.

---

## 8. Settings Schema (All English)

Under `Modules`:
- `LocalSendModule` (bool, default `false` — **Our call**): `"LocalSend (LAN file sharing)"` — Enable sending and receiving files, folders, and text with LocalSend devices on your local network.
- `LocalSendAlias` (string, default `""`): `"LocalSend device name"` — Name shown to other devices. Leave blank to use your Windows computer name.
- `LocalSendPort` (int, default `53317`): `"LocalSend port"` — Preferred TCP port for receiving (falls back to 53318–53327 if already in use by another app).
- `LocalSendEncryption` (bool, default `true`): `"LocalSend HTTPS encryption"` — Use self-signed TLS encryption (recommended; required by official LocalSend apps by default).
- `LocalSendReceiveEnabled` (bool, default `true`): `"LocalSend receive files"` — Advertise on the local network and accept incoming transfers.
- `LocalSendQuickSave` (bool, default `false` — **Our call**): `"LocalSend Quick Save"` — Automatically accept incoming transfers without asking.
- `LocalSendSaveFolder` (string, default `""`): `"LocalSend save folder"` — Folder for received files. Leave blank to use your Downloads folder.
- `LocalSendPin` (string, default `""`): `"LocalSend PIN"` — Optional PIN required from senders before receiving transfers.

Under `Shortcuts`:
- `LocalSendModifiers` (options matching existing shortcuts, default `ctrl_alt` — **Our call**): `"LocalSend hotkey modifiers"`
- `LocalSendKey` (string, default `"L"` — **Our call**): `"LocalSend hotkey key"` — Single A–Z or 0–9 key, Space, or F1–F12. Leave empty to disable the shortcut.

---

## 9. Verification Strategy

- **Host unit tests:** Extract pure-logic helpers cleanly enough (or compile targeted test harness against the `LocalSend` logic with Windhawk's `clang++`) to test:
  - Incoming `fileName` sanitization (traversal, drive letters, reserved names, collision deduplication).
  - LocalSend JSON encoding/decoding (announcements, `prepare-upload` request/response, escaping Unicode/control chars, size limits).
  - HTTP/1.1 header, query-string, and `Transfer-Encoding: chunked` parsing.
  - SHA-256 DER fingerprint calculation and cert-pin comparison.
- **Full mod compile check:** Compile `dynamic-island-for-windows.wh.cpp` with `C:\Program Files\Windhawk\Compiler\bin\clang++.exe` matching `// @compilerOptions` (with `-lsecur32 -lncrypt -lbcrypt`) for zero errors.
- **Manual interoperability verification (after implementation):**
  - Send file, folder, and text from the island (hotkey -> drop -> click device) to official LocalSend on phone/PC with HTTPS on.
  - Receive file and text from official LocalSend on phone/PC with HTTPS on (both prompt Accept/Decline and Quick Save).
  - Verify normal drag-and-drop still lands in File Tray when LocalSend mode is not armed.
  - Verify port fallback when official LocalSend desktop app is already holding `53317`.
  - Verify cancellation mid-transfer (both sender and receiver) cleans up `.part` files and resets the island.

---

## 10. What's Left to the Builder

- Exact pixel spacing, margins, and typography constants inside the `IslandKind::LocalSend` Direct2D card (consistent with the existing `380x184` dashboard and `QuickLookup` styling).
- Exact procedural Direct2D path coordinates for the LocalSend logo and device-type icons.
- Whether to reuse existing JSON string helpers in `dynamic-island-for-windows.wh.cpp` or add minimal LocalSend-scoped JSON read/write helpers.
- Exact thread-synchronization structure (e.g., `std::mutex` + `std::condition_variable` for the Accept/Decline wait and connection-count cap) and graceful socket-wakeup mechanism on shutdown.
- Exact unit test harness location and build command using Windhawk's `clang++`.
- Adding the LocalSend `Network access` disclosure in both `README.md` and the `// ==WindhawkModReadme==` block inside `dynamic-island-for-windows.wh.cpp`.
