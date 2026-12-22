# LocalSend Integration Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add native LAN LocalSend v2.1 sending (toggle-hotkey armed drag-and-drop + device picker) and receiving (background Schannel HTTPS server + Accept/Decline prompts + pinned received-text banner) directly inside `dynamic-island-for-windows.wh.cpp`.

**Architecture:** Place a self-contained `namespace LocalSendCore` inside `dynamic-island-for-windows.wh.cpp` between `// ==LocalSendCore begin==` and `// ==LocalSendCore end==` markers (matching the repository's existing `// ==ClipCore begin==` convention) containing protocol types, path sanitization, JSON helpers built on `SharedJson`, HTTP/1.1 + chunked body decoding, persisted DPAPI/CNG `CertIdentity`, Windows Schannel TLS 1.2/1.3 `SchannelSession`, bounded-worker `HttpServer`, UDP multicast `DiscoveryService`, and certificate-pinned WinHTTP `SendClient`. A PowerShell test runner extracts `SharedJson` + `LocalSendCore` into a temporary header compiled by Windhawk's `clang++` against `tests/localsend_tests.cpp` so core protocol, crypto, TLS, server, and client behavior are verified without altering the single-file Windhawk distribution. Thin UI/lifecycle glue connects `LocalSendCore` to `IslandKind::LocalSend`, `LocalSendSnapshot`, `TrayDropTarget` DropZone routing, `DropSnapshot` pinned text, `ID_LOCALSEND_HOTKEY` toggle, and the right-click context menu.

**Tech Stack:** C++23, Windhawk Clang/MinGW-w64 (`C:\Program Files\Windhawk\Compiler\bin\clang++.exe`), Win32 / OLE (`IDropTarget`), Direct2D / DirectWrite, Winsock2 (`ws2_32`), IP Helper (`iphlpapi`), WinHTTP (`winhttp`), CryptoAPI (`crypt32`), CNG (`ncrypt`, `bcrypt`), Windows Schannel (`secur32`).

**Spec:** `docs/superpowers/specs/2026-12-22-localsend-integration-design.md`

## Global Constraints

- Single-file Windhawk mod architecture inside `dynamic-island-for-windows.wh.cpp` with zero external binaries and zero third-party dependencies.
- Must compile with Windhawk's Clang/MinGW-w64 toolchain (`x86_64`, `i686`, `aarch64`); extend `// @compilerOptions` with `-lsecur32 -lncrypt -lbcrypt`.
- Background worker threads never touch Direct2D resources or `HWND` directly; publish snapshots under `g_stateMutex` and signal `g_layoutDirty = true` / `TriggerNudge()` / `PostMessage`.
- `RegisterHotKey` / `UnregisterHotKey` MUST execute on the overlay window thread (same pattern as `ID_HIDE_SHOW_HOTKEY`, `ID_LOOKUP_HOTKEY`, `ID_SONGID_HOTKEY`, `ID_MIC_MUTE_HOTKEY`).
- All visuals are procedural Direct2D geometry (no external image or SVG assets).
- Stream uploads and downloads in fixed 64 KB chunks; never buffer whole multi-GB files in memory.
- All UI strings, settings labels, descriptions, logs, code identifiers, and README disclosures for LocalSend are written in English.
- Normal drag-and-drop continues routing exclusively to File Tray whenever `IslandKind::LocalSend` is not in `DropZone`.
- Opt-in by default (`LocalSendModule: false`), receive enabled by default (`LocalSendReceiveEnabled: true`), Quick Save off by default (`LocalSendQuickSave: false`), HTTPS encryption on by default (`LocalSendEncryption: true`), default hotkey toggle `Ctrl + Alt + L` (press-and-release toggle; no key held during drag).
- Never log `LocalSendPin` values or full text-message contents in `Wh_Log`.
- One active LocalSend session at a time (`409 Conflict` to incoming `prepare-upload` when `phase != Idle`).
- When `g_manuallyHidden` or `g_isFullscreen` is active: reject `prepare-upload` immediately with `403 Forbidden` if `LocalSendQuickSave` is off; silently receive in the background if `LocalSendQuickSave` is on.
- Received text-only banners stay pinned (no expiry) until the user clicks `Copy` or dismisses (`[×]` / `Esc`); never silently overwrite the clipboard.

## Review Focus

1. **Path sanitization edge cases:** Unicode/non-ASCII filenames, trailing dots/spaces (`"report. "`, `"dir /file.txt"`), and case-insensitive Windows DOS reserved names with extensions (`"con.png"`, `"a/NUL/b.txt"`) inside incoming `prepare-upload` requests must reject the entire batch with `400 Bad Request` (pinned in Task 1).
2. **Fragmented wire framing:** `SECBUFFER_EXTRA` leftover bytes / multi-record TLS payloads in `SchannelSession` and chunk boundaries split mid-hex-size or mid-CRLF in `ChunkedBodyDecoder` must stream without corruption or deadlock (pinned in Task 1 & Task 2).
3. **Zero-byte files and empty folders:** Uploading a 0-byte file (`Content-Length: 0`) must succeed cleanly; dropping only empty folders must return a clear error instead of issuing an empty `prepare-upload` (pinned in Task 1 & Task 3).
4. **Mid-stream abort recovery:** Sender disconnect or `POST /cancel` while receiving into `.localsend.part` must delete the `.part` file and reset server session state to `Idle` so subsequent transfers do not stall returning `409 Conflict` (pinned in Task 3 & Task 4).
5. **Adapter & port failures:** Failing `IP_ADD_MEMBERSHIP` on one VPN/down adapter during multicast join must not stop other active IPv4 adapters from joining; if ports `preferredPort..preferredPort+10` are all busy, `HttpServer::Start` must fail cleanly without leaking sockets (pinned in Task 3 & Task 4).

## File Structure

- **Modify `dynamic-island-for-windows.wh.cpp`:**
  - Line 10: add `-lsecur32 -lncrypt -lbcrypt` to `// @compilerOptions`.
  - Lines ~97–105: add LocalSend disclosure to `// ==WindhawkModReadme==` `Network access`.
  - Lines ~695–753: add `Modules.LocalSend*` and `Shortcuts.LocalSend*` entries to `// ==WindhawkModSettings==`.
  - Lines 764–802: add `#define SECURITY_WIN32`, `<security.h>`, `<schannel.h>`, `<ncrypt.h>`, `<bcrypt.h>` after `<wincrypt.h>`.
  - After line 1039 (`namespace SharedJson` closing brace): insert `// ==LocalSendCore begin==` ... `// ==LocalSendCore end==` containing `namespace LocalSendCore` (Tasks 1–4).
  - Line 8183: add `constexpr int ID_LOCALSEND_HOTKEY = 5;` and `WM_APP_LOCALSEND_EVENT` if needed.
  - Line 8496: add `LocalSend` to `enum class IslandKind`.
  - Line 8832: add LocalSend fields to `struct Settings`.
  - Lines 9425–9497: extend `DropSnapshot` with `bool pinnedText = false; std::wstring copyText;` and add `LocalSendSnapshot localSend;` to `SharedState`.
  - Lines 11599+: read LocalSend settings in `LoadSettings()` and trigger selective service reconfiguration.
  - Lines ~23488: add `"Send via LocalSend"` item in right-click context menu.
  - Lines 25599–25612: dispatch `IslandKind::LocalSend` to `DrawLocalSend(...)` and update `DrawDrop(...)` (line 27260) for pinned text (`Copy` + dismiss).
  - Lines 35079–35132: add `IslandKind::LocalSend` to `ComputeActivitySize` and `ChooseActivities` (right after `Lookup`, before `Drop`).
  - Lines 36749–36850: route `TrayDropTarget::DragEnter/DragOver/Drop` to LocalSend when in `DropZone`.
  - Lines 37024, 37604, 38038: wire `ApplyLocalSendHotkey()`, `LocalSend` hit-test/click/wheel/keyboard input, pinned text banner clicks, and `ID_LOCALSEND_HOTKEY` toggle handler in `OverlayWndProc`.
  - Lines 39984–40093: wire granular start/stop/reconfigure in `StartThreads()`, `StopThreads()`, and `WhTool_ModUninit()`.
- **Modify `README.md`:** add LocalSend entry under `## Network access` (around line 125).
- **Create `tests/run_localsend_tests.ps1`:** extracts `SharedJson` and `// ==LocalSendCore begin==`..`// ==LocalSendCore end==` into `tests/.build/localsend_core.hpp`, compiles `tests/localsend_tests.cpp` with Windhawk's `clang++.exe`, and runs the test binary.
- **Create `tests/localsend_tests.cpp`:** standalone assertion-based unit and loopback integration test suite covering Tasks 1–4.

---

### Task 1: Core Protocol Types, Path Sanitization, JSON, HTTP/1.1 & Chunked Decoder, and Test Harness

**Files:**
- Modify: `dynamic-island-for-windows.wh.cpp` (insert `// ==LocalSendCore begin==`..`// ==LocalSendCore end==` after line 1039)
- Create: `tests/run_localsend_tests.ps1`
- Create: `tests/localsend_tests.cpp`

**Interfaces:**
- Consumes: `SharedJson::Json`, `SharedJson::ParseJson`, `SharedJson::FromUtf8`
- Produces (in `namespace LocalSendCore`):
  - `constexpr uint16_t kDefaultPort = 53317;`
  - `constexpr size_t kMaxPrepareJsonBytes = 1024 * 1024;`
  - `constexpr size_t kStreamChunkBytes = 64 * 1024;`
  - `constexpr char kMulticastGroup[] = "224.0.0.167";`
  - `struct PeerInfo { std::string alias, model, deviceType, ip, protocol, fingerprint; uint16_t port = kDefaultPort; bool download = false; uint64_t lastSeenMs = 0; };`
  - `struct FileEntry { std::string id, fileName, fileType, sha256, preview; uint64_t size = 0; std::wstring sourcePath; bool isText = false; };`
  - `struct PrepareUploadRequest { PeerInfo sender; std::vector<FileEntry> files; };`
  - `struct PrepareUploadResponse { std::string sessionId; std::vector<std::pair<std::string, std::string>> fileTokens; };`
  - `struct HttpRequestHead { std::string method, target, path, query; std::vector<std::pair<std::string, std::string>> headers; uint64_t contentLength = 0; bool hasContentLength = false; bool chunked = false; bool expectContinue = false; };`
  - `std::string ToUtf8(std::wstring_view w);`
  - `std::string JsonEscape(std::string_view s);`
  - `std::string BuildAnnouncementJson(const PeerInfo& self, bool announce);`
  - `bool ParseAnnouncementJson(std::string_view json, PeerInfo* out, bool* announceOut = nullptr);`
  - `std::string BuildPrepareUploadJson(const PeerInfo& self, const std::vector<FileEntry>& files);`
  - `bool ParsePrepareUploadRequest(std::string_view json, PrepareUploadRequest* out);`
  - `std::string BuildPrepareUploadResponseJson(const PrepareUploadResponse& resp);`
  - `bool ParsePrepareUploadResponse(std::string_view json, PrepareUploadResponse* out);`
  - `bool SanitizeRelativePath(std::string_view rawUtf8, std::wstring* normalizedRelPath);`
  - `bool ValidatePrepareBatch(const std::vector<FileEntry>& files, std::vector<std::wstring>* sanitizedRelPaths);`
  - `std::wstring ResolveUniqueFilePath(const std::wstring& saveRoot, const std::wstring& sanitizedRelPath);`
  - `bool ParseHttpRequestHead(std::string_view rawHead, HttpRequestHead* out);`
  - `std::string GetHeaderValue(const HttpRequestHead& head, std::string_view lowerName);`
  - `std::string GetQueryParam(std::string_view query, std::string_view key);`
  - `std::string UrlDecode(std::string_view s);`
  - `class ChunkedBodyDecoder { public: enum class FeedResult { NeedMore, Done, Error }; FeedResult Feed(const uint8_t* data, size_t len, const std::function<bool(const uint8_t*, size_t)>& onChunk); };`
  - `std::string GuessMimeType(const std::wstring& path);`
  - `bool CollectDropPayload(const std::vector<std::wstring>& paths, std::vector<FileEntry>* out, std::wstring* errorOut);`
  - `std::wstring FormatTransferSummary(const std::vector<FileEntry>& files);`
  - `std::wstring FormatSpeed(double bytesPerSec);`

- [ ] **Step 1: Create `tests/run_localsend_tests.ps1`**
  Extract lines from `namespace SharedJson {` through `} // namespace SharedJson` and from `// ==LocalSendCore begin==` through `// ==LocalSendCore end==` of `dynamic-island-for-windows.wh.cpp` into `tests/.build/localsend_core.hpp` with the required Windows/STL includes, compile `tests/localsend_tests.cpp` via `C:\Program Files\Windhawk\Compiler\bin\clang++.exe -std=c++23 -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -DSECURITY_WIN32 -lws2_32 -liphlpapi -lwinhttp -lcrypt32 -lsecur32 -lncrypt -lbcrypt -o tests/.build/localsend_tests.exe`, and execute it returning its exit code.

- [ ] **Step 2: Write failing tests in `tests/localsend_tests.cpp`**
  Add tests asserting:
  - `SanitizeRelativePath` accepts `"photo.png"`, `"vacation/day 1/img.jpg"`, and Unicode `"ảnh/tài liệu.pdf"` (normalizing `/` -> `\`).
  - `SanitizeRelativePath` rejects `""`, `"../secret.txt"`, `"a/../../b"`, `"/abs.txt"`, `"\\abs.txt"`, `"C:/win.ini"`, `"bad:name.txt"`, `"report. "`, `"dir /file.txt"`, `"con.png"`, `"a/NUL/b.txt"`, `"lpt9.tar.gz"`, and control characters (`"a\x01b.txt"`).
  - `ValidatePrepareBatch` rejects the entire batch if one of two entries is invalid (all-or-nothing).
  - `ResolveUniqueFilePath` produces `"file.txt"`, then `"file (1).txt"`, `"file (2).txt"` inside a temp directory, preserving subdirectories (`"sub\\file (1).txt"`).
  - JSON round-trips for `Announcement`, `PrepareUploadRequest`, and `PrepareUploadResponse` preserve Unicode strings, quotes, newlines, `size`, `fileType`, `sha256`, `preview`, and `announce`; invalid JSON and payloads exceeding `kMaxPrepareJsonBytes` return `false`.
  - `ParseHttpRequestHead` parses method, path, query string, URL-decoded `GetQueryParam`, case-insensitive headers, `Content-Length`, `Transfer-Encoding: chunked`, and `Expect: 100-continue`.
  - `ChunkedBodyDecoder` fed **1 byte at a time** (including extensions like `"5;ext=1\r\n"` and trailers) reconstructs the exact payload and rejects malformed hex sizes.
  - `CollectDropPayload` returns `false` with a non-empty error for a directory containing only empty subdirectories, and succeeds for a 0-byte file and a nested folder tree (forward-slash relative `fileName`).

- [ ] **Step 3: Run tests to verify failure**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: FAIL (markers `// ==LocalSendCore begin==` not yet present / undefined symbols).

- [ ] **Step 4: Implement Task 1 declarations and pure helpers in `dynamic-island-for-windows.wh.cpp`**
  Add `// ==LocalSendCore begin==` ... `// ==LocalSendCore end==` right after `namespace SharedJson` (line 1039), implementing every signature listed in **Interfaces** above. Use `GetFileSizeEx` / `FindFirstFileW` for recursive folder walk in `CollectDropPayload` (skipping reparse-point loops) and a strict state machine in `ChunkedBodyDecoder` (`SizeLine`, `Data`, `DataCr`, `DataLf`, `Trailer`, `Done`, `Error`).

- [ ] **Step 5: Run tests to verify pass**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: PASS (exit code 0, all Task 1 assertions green).

---

### Task 2: Persisted `CertIdentity` and Windows Schannel `SchannelSession`

**Files:**
- Modify: `dynamic-island-for-windows.wh.cpp` (line 10 `@compilerOptions`, lines 791–798 includes, and inside `// ==LocalSendCore begin==`..`end==`)
- Modify: `tests/localsend_tests.cpp`

**Interfaces:**
- Consumes: Task 1 types & `ToUtf8`
- Produces (in `namespace LocalSendCore`):
  - `std::string Sha256Hex(const uint8_t* data, size_t len);`
  - `class Sha256Hasher { public: bool Init(); bool Update(const uint8_t* data, size_t len); bool FinishHex(std::string* outHex); };`
  - `std::string RandomHex(size_t byteCount);`
  - `class CertIdentity { public: bool Initialize(const std::wstring& storageDir, bool encryptionEnabled); void Shutdown(); PCCERT_CONTEXT CertContext() const; const std::string& Fingerprint() const; };`
  - `class SchannelSession { public: bool AcceptHandshake(SOCKET sock, PCCERT_CONTEXT cert, int timeoutMs); int Read(uint8_t* out, int maxBytes); bool WriteAll(const uint8_t* data, size_t len); void Shutdown(); };`
  - `bool VerifyWinHttpServerCertFingerprint(HINTERNET hRequest, std::string_view expectedHex);`

- [ ] **Step 1: Add failing crypto, cert-persistence, and Schannel loopback tests in `tests/localsend_tests.cpp`**
  Assert:
  - `Sha256Hex` on `""` equals `"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"` and streaming `Sha256Hasher` split across arbitrary chunk sizes matches.
  - `CertIdentity::Initialize(tempDir, true)` creates a valid `PCCERT_CONTEXT` and 64-char lowercase hex SHA-256 fingerprint matching `Sha256Hex(pbCertEncoded, cbCertEncoded)`. Calling `Shutdown()` then `Initialize(tempDir, true)` again yields the **exact same fingerprint**.
  - Corrupting the persisted PFX file causes `Initialize(tempDir, true)` to regenerate cleanly with a valid new cert and fingerprint.
  - `Initialize(tempDir, false)` persists and reuses a 64-char lowercase hex random fingerprint across reload.
  - Live loopback TLS test: accept one TCP socket with `SchannelSession::AcceptHandshake`, receive an HTTP `POST` sent by `WinHTTP` with `SECURITY_FLAG_IGNORE_*`, verify `VerifyWinHttpServerCertFingerprint` returns `true` for the real fingerprint and `false` for a modified fingerprint, and echo a **128 KB** body (spanning multiple TLS records to pin `SECBUFFER_EXTRA` and chunked `EncryptMessage` framing).

- [ ] **Step 2: Run tests to verify failure**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: FAIL (undefined `Sha256Hex`, `CertIdentity`, `SchannelSession`, etc.).

- [ ] **Step 3: Update `@compilerOptions`, includes, and implement Task 2 in `dynamic-island-for-windows.wh.cpp`**
  - Line 10: append `-lsecur32 -lncrypt -lbcrypt`.
  - After `<wincrypt.h>`: add `#ifndef SECURITY_WIN32`, `#define SECURITY_WIN32`, `#endif`, `#include <security.h>`, `#include <schannel.h>`, `#include <ncrypt.h>`, `#include <bcrypt.h>`.
  - Implement `CertIdentity` persisting a DPAPI-protected (`CryptProtectData` / `CryptUnprotectData`) PFX blob (`localsend-cert.dpapi`) and random HTTP ID (`localsend-id.txt`) under `storageDir`. Generate self-signed 2048-bit RSA cert (CN=`"LocalSend User"`, 1-year validity) via CryptoAPI/CNG + `CertCreateSelfSignCertificate`.
  - Implement `SchannelSession` handling TLS 1.2/1.3 inbound credentials (`AcquireCredentialsHandleW`), `AcceptSecurityContext` with `SEC_I_CONTINUE_NEEDED` / `SEC_E_INCOMPLETE_MESSAGE`, `DecryptMessage` keeping `SECBUFFER_EXTRA` bytes and leftover plaintext across `Read()` calls, `EncryptMessage` chunked to `sizes.cbMaximumMessage`, and `SCHANNEL_SHUTDOWN`.
  - Implement `VerifyWinHttpServerCertFingerprint` reading `WINHTTP_OPTION_SERVER_CERT_CONTEXT`, comparing case-insensitive SHA-256 hex of `pbCertEncoded`, and freeing the cert context with `CertFreeCertificateContext`.

- [ ] **Step 4: Run tests to verify pass**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: PASS (all Task 1 & Task 2 assertions green, including 128 KB loopback TLS round-trip).

---

### Task 3: `HttpServer` (Receive Endpoints, Port Fallback, Streaming Upload, & Cancellation)

**Files:**
- Modify: `dynamic-island-for-windows.wh.cpp` (inside `// ==LocalSendCore begin==`..`end==`)
- Modify: `tests/localsend_tests.cpp`

**Interfaces:**
- Consumes: Task 1 & Task 2 (`PeerInfo`, `FileEntry`, `HttpRequestHead`, `ChunkedBodyDecoder`, `ValidatePrepareBatch`, `ResolveUniqueFilePath`, `Sha256Hasher`, `CertIdentity`, `SchannelSession`)
- Produces (in `namespace LocalSendCore`):
  - `struct ServerConfig { uint16_t preferredPort = kDefaultPort; bool encryption = true; bool quickSave = false; std::string pin; std::wstring saveFolder; PCCERT_CONTEXT cert = nullptr; std::function<PeerInfo()> getSelfInfo; };`
  - `struct ServerCallbacks { std::function<void(const PeerInfo&)> onPeerRegistered; std::function<bool()> isBusyOrBlockedForPrompt; std::function<bool()> isSessionBusy; std::function<void(const std::string& sessionId, const PeerInfo& sender, const std::vector<FileEntry>& files)> onIncomingPrompt; std::function<void(const std::string& sessionId, const PeerInfo& sender, const std::wstring& fileName, int fileIndex, int fileCount, uint64_t done, uint64_t total, double speedBps)> onReceiveProgress; std::function<void(const std::string& sessionId, const PeerInfo& sender, const std::vector<std::wstring>& savedPaths, const std::wstring& textPayload)> onReceiveComplete; std::function<void(const std::string& sessionId, const std::wstring& reason)> onReceiveFailed; };`
  - `class HttpServer { public: bool Start(const ServerConfig& cfg, ServerCallbacks cb); void Stop(); void UpdateConfig(const ServerConfig& cfg); uint16_t BoundPort() const; bool RespondToPrompt(const std::string& sessionId, bool accepted); void CancelActiveSession(); bool HasActiveSession() const; };`

- [ ] **Step 1: Add failing loopback `HttpServer` tests in `tests/localsend_tests.cpp`**
  Assert:
  - Port fallback: pre-bind a dummy TCP listener on a test port `P`; `HttpServer::Start` binds `P + 1`. When all 11 ports `P..P+10` are pre-bound, `Start` returns `false` and `BoundPort() == 0`.
  - `POST /api/localsend/v2/register` returns `200 OK` with self JSON and invokes `onPeerRegistered`.
  - `POST /api/localsend/v2/prepare-upload`:
    - Oversized body (> 1 MB) returns `413 Payload Too Large`.
    - Wrong `?pin=` returns `401 Unauthorized`; valid `?pin=` passes.
    - `isSessionBusy()` returning `true` yields `409 Conflict`.
    - `isBusyOrBlockedForPrompt()` returning `true` with `quickSave == false` immediately yields `403 Forbidden`; with `quickSave == true` proceeds silently.
    - Any invalid path in a multi-file batch returns `400 Bad Request` (all-or-nothing).
    - Decline via `RespondToPrompt(id, false)` returns `403 Forbidden`; accept returns `200 OK` with `sessionId` and per-file tokens (or `204 No Content` for text-only).
  - `POST /api/localsend/v2/upload`:
    - Wrong token returns `403 Forbidden`.
    - 0-byte upload (`Content-Length: 0`) succeeds and creates an empty file on disk.
    - Chunked transfer-encoding upload streams accurately to disk inside nested subdirectories.
    - SHA-256 mismatch returns `422 Unprocessable Entity` and removes `.localsend.part`.
    - Dropping the TCP connection mid-upload OR calling `POST /api/localsend/v2/cancel?sessionId=...` deletes `.localsend.part`, clears `HasActiveSession()`, and lets a subsequent `prepare-upload` succeed immediately (no stuck `409`).

- [ ] **Step 2: Run tests to verify failure**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: FAIL (`HttpServer` undefined).

- [ ] **Step 3: Implement `HttpServer` in `dynamic-island-for-windows.wh.cpp`**
  - Bind `0.0.0.0` across `preferredPort..preferredPort+10` on `WSAEADDRINUSE`; fail cleanly and close socket if exhausted.
  - Cap concurrent connection worker threads at `8` (returning `503` or closing cleanly when full).
  - Handle `Content-Length` (including `0`) and `Transfer-Encoding: chunked` (via `ChunkedBodyDecoder`) streaming directly to `<uniquePath>.localsend.part` in 64 KB chunks; create validated parent dirs with `SHCreateDirectoryExW`; atomically commit with `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)`.
  - Enforce 60-second prompt wait via `std::condition_variable` (interruptible by `RespondToPrompt`, `CancelActiveSession`, `/cancel`, or `Stop()`), returning `408 Request Timeout` on expiry.
  - On any upload error, cancel, disconnect, or `Stop()`, delete all uncommitted `.localsend.part` files and clear active session state so `HasActiveSession()` returns `false`.
  - Never log configured `pin` or full text payloads.

- [ ] **Step 4: Run tests to verify pass**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: PASS (all Task 1–3 tests green).

---

### Task 4: `DiscoveryService` (UDP Multicast + Register) and `SendClient` (WinHTTP Sender)

**Files:**
- Modify: `dynamic-island-for-windows.wh.cpp` (inside `// ==LocalSendCore begin==`..`end==`)
- Modify: `tests/localsend_tests.cpp`

**Interfaces:**
- Consumes: Tasks 1–3 (`PeerInfo`, `FileEntry`, JSON helpers, `VerifyWinHttpServerCertFingerprint`, `HttpServer` for integration tests)
- Produces (in `namespace LocalSendCore`):
  - `class PeerTable { public: void Upsert(const PeerInfo& peer, const std::string& selfFingerprint, uint64_t nowMs); void PruneStale(uint64_t nowMs, uint64_t ttlMs = 90000); std::vector<PeerInfo> Snapshot() const; };`
  - `struct DiscoveryConfig { std::function<PeerInfo()> getSelfInfo; bool receiveEnabled = true; uint16_t preferredPort = kDefaultPort; };`
  - `class DiscoveryService { public: bool Start(const DiscoveryConfig& cfg); void Stop(); void UpdateConfig(const DiscoveryConfig& cfg); void AnnounceNow(); void RefreshWithSubnetScan(); void RecordPeer(const PeerInfo& peer); std::vector<PeerInfo> Peers() const; };`
  - `struct SendCallbacks { std::function<void(const std::wstring& fileName, int fileIndex, int fileCount, uint64_t done, uint64_t total, double speedBps)> onProgress; std::function<void()> onPinRequired; std::function<void(const std::wstring& summary)> onSuccess; std::function<void(const std::wstring& reason)> onFailure; };`
  - `class SendClient { public: bool StartSend(const PeerInfo& self, const PeerInfo& target, const std::vector<FileEntry>& files, const std::string& pin, SendCallbacks cb); void Cancel(); bool IsSending() const; };`

- [ ] **Step 1: Add failing `PeerTable` and loopback `SendClient` -> `HttpServer` tests in `tests/localsend_tests.cpp`**
  Assert:
  - `PeerTable::Upsert` ignores packets matching `selfFingerprint`, updates existing peer by fingerprint, and `PruneStale` drops peers older than `90000 ms`.
  - `SendClient` -> `HttpServer` (HTTPS with real `CertIdentity` + `SchannelSession`):
    - Single file transfer matches byte-for-byte on disk and fires `onSuccess`.
    - Nested folder batch (`sub/a.txt`, `sub/deep/b.txt`) preserves directory hierarchy on disk.
    - Text-only payload completes on `204 No Content` and delivers exact text to `onReceiveComplete`.
    - PIN-protected server triggers `onPinRequired` when PIN is empty/wrong, then succeeds when retried with correct PIN.
    - Peer with mismatched `fingerprint` fails immediately with a certificate verification error (never sends payload bytes).
    - Calling `SendClient::Cancel()` during upload aborts promptly, removes `.localsend.part`, and leaves `HttpServer::HasActiveSession() == false`.

- [ ] **Step 2: Run tests to verify failure**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: FAIL (`PeerTable`, `DiscoveryService`, `SendClient` undefined).

- [ ] **Step 3: Implement `PeerTable`, `DiscoveryService`, and `SendClient` in `dynamic-island-for-windows.wh.cpp`**
  - `DiscoveryService`: bind UDP `0.0.0.0:53317` with `SO_REUSEADDR`; enumerate up, non-loopback IPv4 adapters with `GetAdaptersAddresses` and attempt `IP_ADD_MEMBERSHIP` (`224.0.0.167`) on each — log and continue if an adapter fails (VPN/virtual). Respond to incoming `announce: true` (when `receiveEnabled`) via WinHTTP `POST /api/localsend/v2/register` with cert pinning, falling back to UDP `announce: false`. When `RefreshWithSubnetScan()` yields no peers after ~1.5s, perform a bounded concurrent `/24` HTTP(S) `POST /api/localsend/v2/register` scan on the primary local adapter (respecting stop event).
  - `SendClient`: dedicated worker thread using WinHTTP (`SECURITY_FLAG_IGNORE_*` plus mandatory `VerifyWinHttpServerCertFingerprint` before sending body bytes), `prepare-upload` handling (`200`, `204`, `401`, `403`, `409`), 64 KB chunk streaming with throttled progress callbacks, responsive `Cancel()` setting atomic flag + best-effort `POST /cancel` + closing active `HINTERNET` handle.

- [ ] **Step 4: Run tests to verify pass**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: PASS (all Task 1–4 tests green).

---

### Task 5: Settings, Toggle Hotkey (`Ctrl + Alt + L`), Right-Click Menu, & Service Lifecycle

**Files:**
- Modify: `dynamic-island-for-windows.wh.cpp` (`// ==WindhawkModSettings==` ~lines 695–753, hotkey constants line 8183, `Settings` line 8832, `LoadSettings` line 11599+, context menu ~line 23488, `WM_APP_APPLY_HOTKEY` line 37024, `WM_HOTKEY` line 38038, `StartThreads`/`StopThreads` lines 39984–40093)

**Interfaces:**
- Consumes: Task 1–4 `LocalSendCore` classes
- Produces (inside anonymous namespace of `dynamic-island-for-windows.wh.cpp`):
  - `constexpr int ID_LOCALSEND_HOTKEY = 5;`
  - `Settings` fields: `localSendModule` (`false`), `localSendAlias` (`""`), `localSendPort` (`53317`), `localSendEncryption` (`true`), `localSendReceiveEnabled` (`true`), `localSendQuickSave` (`false`), `localSendSaveFolder` (`""`), `localSendPin` (`""`), `localSendModifiers` (`MOD_CONTROL | MOD_ALT`), `localSendVk` (`'L'`).
  - `void ApplyLocalSendHotkey();`
  - `void ToggleLocalSendDropZone(HWND hwnd);`
  - `void SyncLocalSendServices(const Settings& next);`
  - `void StopLocalSendServices();`

- [ ] **Step 1: Add English settings schema in `// ==WindhawkModSettings==`**
  Add under `Modules`: `LocalSendModule` (`false`), `LocalSendAlias` (`""`), `LocalSendPort` (`53317`), `LocalSendEncryption` (`true`), `LocalSendReceiveEnabled` (`true`), `LocalSendQuickSave` (`false`), `LocalSendSaveFolder` (`""`), `LocalSendPin` (`""`).
  Add under `Shortcuts`: `LocalSendModifiers` (default `ctrl_alt`, matching existing options) and `LocalSendKey` (default `"L"`, empty disables shortcut).

- [ ] **Step 2: Extend `struct Settings` and `LoadSettings()`**
  Parse all 10 fields cleanly (clamp `localSendPort` to `1024..65535`, fallback to `53317`; reuse existing hotkey parser for `LocalSendModifiers` + `LocalSendKey`; default alias to Windows computer name via `GetComputerNameW` and save folder to `FOLDERID_Downloads` when blank). Never log `localSendPin`.

- [ ] **Step 3: Implement `ApplyLocalSendHotkey()`, `ToggleLocalSendDropZone(hwnd)`, and right-click menu entry**
  - Register/unregister `ID_LOCALSEND_HOTKEY` on the overlay window thread inside `WM_APP_APPLY_HOTKEY` (only when `localSendModule && localSendVk != 0`).
  - `ToggleLocalSendDropZone(hwnd)` behaves as a **press-and-release toggle**: if `phase == DropZone`, close back to `Idle`; if `phase == Idle`, open `DropZone`, set 60s expiry, trigger `DiscoveryService::AnnounceNow()`, expand island, and nudge render loop. Ignore if `!localSendModule || g_manuallyHidden.load()`.
  - Add `"Send via LocalSend"` to the right-click context menu when `localSendModule` is enabled, invoking `ToggleLocalSendDropZone(hwnd)`.

- [ ] **Step 4: Wire granular service lifecycle in `StartThreads()`, `WhTool_ModSettingsChanged()`, and `StopThreads()`**
  - `SyncLocalSendServices(next)`: ref-count `WSAStartup`/`WSACleanup`; if `!next.localSendModule`, stop all services. Otherwise keep `CertIdentity` persisted across alias/port/receive changes; restart `HttpServer` only when encryption, port, or `localSendReceiveEnabled` toggled; stop `HttpServer` completely when `localSendReceiveEnabled == false`; update `DiscoveryService` config without restarting cert.
  - `StopLocalSendServices()` in `StopThreads()` / `WhTool_ModUninit()`: cancel active send/receive, stop `DiscoveryService` and `HttpServer`, join worker threads cleanly, release in-memory `CertIdentity` handles, and unregister `ID_LOCALSEND_HOTKEY`.

- [ ] **Step 5: Verify full `.wh.cpp` compilation**
  Run Windhawk's `clang++.exe` syntax/compile check against `dynamic-island-for-windows.wh.cpp` with all flags from `// @compilerOptions` (plus `-I"C:\Program Files\Windhawk\Compiler\include" -std=c++23 -c -o tests/.build/mod.o`).
  Expected: exit code 0, zero compile errors.

---

### Task 6: Dynamic Island UI (`IslandKind::LocalSend`), `TrayDropTarget` Routing, Pinned Text Banner, & README Disclosure

**Files:**
- Modify: `dynamic-island-for-windows.wh.cpp` (`IslandKind`, `DropSnapshot`, `SharedState`, `IslandRenderer::DrawLocalSend`, `DrawDrop`, `ComputeActivitySize`, `ChooseActivities`, `TrayDropTarget`, `OverlayWndProc`, `// ==WindhawkModReadme==`)
- Modify: `README.md` (`## Network access` section)

**Interfaces:**
- Consumes: Task 5 `Settings` / `ToggleLocalSendDropZone` / `LocalSendCore` service instances
- Produces:
  - `enum class LocalSendPhase { Idle, DropZone, DevicePicker, PinPrompt, Preparing, Uploading, IncomingPrompt, Receiving };`
  - `struct LocalSendSnapshot { LocalSendPhase phase = LocalSendPhase::Idle; std::vector<LocalSendCore::PeerInfo> peers; int peerScroll = 0; std::wstring payloadSummary, textPreview, activePeerAlias, activePeerType, currentFileName, pinBuffer, pinError, errorMessage; int fileCount = 0, currentFileIndex = 0; uint64_t bytesTransferred = 0, bytesTotal = 0; double speedBps = 0.0, expiresAt = 0.0; };`
  - `DropSnapshot` additions: `bool pinnedText = false; std::wstring copyText;`
  - `IslandKind::LocalSend` rendered by `DrawLocalSend(const SharedState&, D2D1_RECT_F, const Settings&, double now)` + collapsed progress indicator when mid-transfer and collapsed.

- [ ] **Step 1: Add `LocalSendSnapshot`, `IslandKind::LocalSend`, and `DropSnapshot` pinned-text fields**
  - Add `LocalSend` to `enum class IslandKind` (line 8496).
  - Add `LocalSendSnapshot localSend;` to `SharedState` (line 9466).
  - In `ChooseActivities` (line 35122), insert `IslandKind::LocalSend` immediately after `IslandKind::Lookup` and before `IslandKind::Drop` when `settings.localSendModule && state.localSend.phase != LocalSendPhase::Idle` (skipping `expiresAt` check for active transfers).
  - In `ComputeActivitySize` (line 35079), size `DropZone` (~360×96), `DevicePicker` (~380×184), `PinPrompt` (~340×104), `IncomingPrompt` (~380×118), `Preparing`/`Uploading`/`Receiving` (~360×92).
  - Add `pinnedText` and `copyText` to `DropSnapshot`; in `ChooseActivities` treat `state.drop.pinnedText` as non-expiring until dismissed; in `DropButtonCount`/`DrawDrop` render `[Copy]` and `[×]` for pinned text banners.

- [ ] **Step 2: Implement `DrawLocalSend` and collapsed transfer ring**
  Render procedurally in Direct2D matching the island's theme palette (no external assets):
  - Procedural LocalSend logo (concentric diamond/swirl mark) + device-type icons (`mobile`, `desktop`, `web`, `headless`, `server`).
  - `DropZone`: logo, `"Send to LocalSend"`, `"Drop files, folders, or text here"`, live nearby-device count (`"Scanning network..."` / `"N device(s) nearby"`), `[×]`.
  - `DevicePicker`: payload summary header, `[↻]` refresh (calls `RefreshWithSubnetScan()`), `[×]`, clickable device rows (3 visible at once, scrollable via wheel), empty state `"No devices found"` + `"Make sure LocalSend is open on the same network"` + `[Retry]`.
  - `PinPrompt`: masked PIN input box, optional error text (`"Incorrect PIN"`), `[Send]` and `[×]`.
  - `Preparing` / `Uploading` / `Receiving`: peer alias, filename, `i/N`, progress bar, speed (`FormatSpeed`), percentage, `[Cancel]`.
  - `IncomingPrompt`: sender alias + device icon, file count/size or text preview, `[Decline]` and `[Accept]`.
  - Collapsed pill during `Uploading`/`Receiving`: compact progress ring/percentage; hovering re-expands to the full progress card.

- [ ] **Step 3: Route `TrayDropTarget` when in `DropZone`**
  In `TrayDropTarget::DragEnter`, `DragOver`, and `Drop` (lines 36768–36844), check `LocalSendIsDropZoneActive()`:
  - When `true`, accept `CF_HDROP`, `UniformResourceLocatorW`, and `CF_UNICODETEXT`, extract paths or text, call `LocalSendOnDropPaths(paths)` / `LocalSendOnDropText(text)` (which builds `FileEntry` list, shows `LocalTransfer::SetPill(DropMode::Error, ...)` on empty-only folders, otherwise transitions to `DevicePicker`), and DO NOT touch File Tray.
  - When `false`, execute the existing File Tray path completely unchanged.

- [ ] **Step 4: Wire `OverlayWndProc` hit testing, wheel scroll, `Esc`, PIN keyboard input, and pinned text actions**
  - Mirror `DropHitGeometry` with `g_localSendHit` published from `DrawLocalSend`.
  - Handle clicks on `[×]`, `[↻]`, `[Retry]`, device rows (starting `SendClient::StartSend`), `[Accept]` / `[Decline]` (calling `HttpServer::RespondToPrompt`), `[Cancel]` (calling `SendClient::Cancel` or `HttpServer::CancelActiveSession`), and pinned text `[Copy]` / `[×]`.
  - Handle `WM_MOUSEWHEEL` over `DevicePicker` to scroll peers; `WM_KEYDOWN`/`WM_CHAR` for `Esc` (close `DropZone`/`DevicePicker`/`PinPrompt` or dismiss pinned text banner) and PIN entry (`Enter` submits, `Backspace` deletes).
  - Never auto-copy received text to the clipboard; copy only when the user clicks `[Copy]`.

- [ ] **Step 5: Update `Network access` disclosures**
  Add a concise English bullet describing LocalSend's opt-in LAN-only UDP multicast (`224.0.0.167:53317`) and TCP HTTP/HTTPS traffic (default port `53317`, fallback `53318–53327`, plus standard Windows Defender Firewall inbound prompt when receiving is enabled) in both `README.md` (line ~125) and `// ==WindhawkModReadme==` (line ~104).

- [ ] **Step 6: Run automated tests and full mod compilation**
  Run:
  1. `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1` -> Expected: PASS (exit code 0).
  2. Windhawk `clang++.exe` full compile check on `dynamic-island-for-windows.wh.cpp` -> Expected: exit code 0, zero errors.
  3. Record manual LAN interoperability checklist results (send file/folder/text over HTTPS, receive with prompt & Quick Save, hidden/fullscreen `403` vs Quick Save silent receive, pinned received text banner, File Tray isolation when not in `DropZone`, port fallback with official LocalSend running, mid-transfer cancel `.part` cleanup).
