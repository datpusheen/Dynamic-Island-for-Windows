# LocalSend Send Fix (Schannel Outbound Client) & UI Redesign Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace WinHTTP in LocalSend outbound HTTPS/HTTP paths (`SendClient` and `PostRegisterRequest`) with a native Windows Schannel outbound TLS client (`SCH_CRED_MANUAL_CRED_VALIDATION`) to fix immediate iOS HTTPS send failures, and redesign `DrawLocalSend` / `LocalSendLayout` / `DrawLocalSendLogo` with the authentic LocalSend logo, concentric clipped geometry, and native Dynamic Island fluid animations.

**Architecture:** Inside `// ==LocalSendCore begin==`..`// ==LocalSendCore end==` of `dynamic-island-for-windows.wh.cpp`, add `SchannelClientSession` (non-blocking Winsock2 TCP + `AcquireCredentialsHandleW(SECPKG_CRED_OUTBOUND)` + `InitializeSecurityContextW` with manual validation and zero IP-literal SNI + `SECPKG_ATTR_REMOTE_CERT_CONTEXT` SHA-256 DER pinning before byte 0 of HTTP) plus a minimal HTTP/1.1 client helper supporting 64 KB streaming uploads and `Content-Length`/`chunked`/EOF responses, then rewire `SendClient` and `detail::PostRegisterRequest` onto it. On the UI side, update `LocalSendLayout` and `Renderer::DrawLocalSend` to draw the official 24×24 LocalSend vector mark (teal center orb + 8 curved outer arcs), clip every phase inside `CreateIslandMaskGeometry`, use a cached concentric dashed `ID2D1StrokeStyle` for `DropZone`, and drive smooth height fade, phase crossfade, drag-over bloom, hover easing, and progress interpolation gated cleanly into `localSendAnimating`.

**Tech Stack:** C++23, Windhawk Clang/MinGW-w64 (`x86_64`, `i686`, `aarch64`), Winsock2 (`ws2_32`), Windows Schannel (`secur32`), CryptoAPI (`crypt32`), CNG (`bcrypt`), Direct2D / DirectWrite.

**Spec:** `docs/superpowers/specs/2026-12-22-localsend-send-fix-and-ui-redesign.md`

## Global Constraints

- Single-file Windhawk mod architecture inside `dynamic-island-for-windows.wh.cpp` with zero external binaries and zero third-party dependencies.
- Must compile cleanly with zero warnings across `x86_64`, `i686-w64-mingw32`, and `aarch64-w64-mingw32` using Windhawk's `clang++.exe`.
- Background worker threads never touch Direct2D resources or `HWND` directly; publish snapshots under `g_stateMutex` and signal `g_layoutDirty = true` / `TriggerNudge()`.
- All visuals are procedural Direct2D geometry (no external image or SVG assets).
- Stream uploads in fixed 64 KB chunks (`kStreamChunkBytes`); never buffer whole multi-GB files in memory.
- All UI strings, settings, diagnostic error messages, logs, and comments are written in English.
- Never log `LocalSendPin` values or full text-message contents in `Wh_Log`.
- Do not break receiving (`HttpServer`), File Tray drag-and-drop isolation, `Ctrl + Alt + L` toggle, pinned received-text banner, or any of the existing 25 unit/loopback tests.

## Review Focus

1. **Pre-first-byte pinning with non-empty PIN:** When `SchannelClientSession` connects to a TLS server whose certificate fingerprint does not match `expectedFingerprint`, **zero HTTP bytes** (no request line, no `?pin=...`, no JSON, no file data) may reach the server (pinned in Task 1).
2. **Schannel client fragmented handshake & response framing:** Server TLS handshake responses split across reads, `SECBUFFER_EXTRA` trailing application data arriving in the final `SEC_E_OK` handshake token, and HTTP/1.1 responses using `100 Continue`, `Content-Length`, `Transfer-Encoding: chunked`, or EOF close must all decode accurately without deadlock (pinned in Task 1).
3. **Diagnostic error classification & responsive cancellation:** TCP refusal (`WSAECONNREFUSED` / `10061`), connect timeout, TLS handshake failure (`SECURITY_STATUS` hex), and mid-upload `Cancel()` must return distinct actionable English messages and clean up server `.localsend.part` state (pinned in Task 1).
4. **Concentric radius & hit-test lockstep across all 3 island shapes:** `DropZone` inner dashed radius `max(6.0f, ContentIslandRadius(h) - 8.0f)` and every button/row hit rect in `LocalSendLayout` must stay strictly inside Apple Pill (`R <= 44`), Notch (`R = 16`), and Win11 (`R = 8`) bounds with zero hit-test drift between `DrawLocalSend` and `LocalSendHitAt` (pinned in Task 2).
5. **Zero idle CPU drain & device-resource reset:** `Renderer`'s cached dashed stroke style and animation state (`localSendDashStroke_`, `localSendPhaseMix_`, `localSendDragMix_`, `localSendHoverMix_`, `localSendProgressVis_`) must release cleanly in `ReleaseCachedResources()` and stop requesting frames in `localSendAnimating` once animations settle (pinned in Task 2).

## File Structure

- **Modify `dynamic-island-for-windows.wh.cpp`:**
  - Inside `// ==LocalSendCore begin==` .. `// ==LocalSendCore end==`: add `SchannelClientSession` + minimal HTTP/1.1 outbound client helper; rewire `detail::PostRegisterRequest` and `SendClient::RunSendWorker` + `SendBestEffortCancel`; preserve `VerifyWinHttpServerCertFingerprint` so Task 2's existing test stays green.
  - In `StartLocalSendToPeer` `cb.onFailure`: log peer IP, port, protocol, and sanitized error reason via `Wh_Log` (never PIN or text).
  - `namespace LocalSendLayout` & `LocalSendHitAt`: update dimensions and padded button/row rects for all 5 phases + collapsed pill.
  - `Renderer` class (`ReleaseCachedResources`, `DrawLocalSendLogo`, `DrawLocalSend`): add cached dashed stroke + frame-eased animation state + `IsLocalSendTransitioning()`, official 24×24 LocalSend logo, `CreateIslandMaskGeometry` + `PushLayer(..., openAlpha * phaseAlpha)`, concentric `DropZone`, rebalanced cards, and fluid animations.
  - `RenderThreadProc` (`localSendAnimating`): include `renderer->IsLocalSendTransitioning()` and `g_localSendDragOver.load()`.
- **Modify `tests/localsend_tests.cpp`:** add `TestSchannelClientLoopbackAndPinning` and preserve all 25 existing tests (`26/26 passed`).

---

### Task 1: Native `SchannelClientSession`, HTTP/1.1 Outbound Client, & Rewiring `SendClient` / `PostRegisterRequest`

**Files:**
- Modify: `dynamic-island-for-windows.wh.cpp` (inside `// ==LocalSendCore begin==`..`// ==LocalSendCore end==` + safe `Wh_Log` in `StartLocalSendToPeer`)
- Modify: `tests/localsend_tests.cpp`

**Interfaces:**
- Consumes: `Sha256Hex`, `ChunkedBodyDecoder`, `ParseAnnouncementJson`, `BuildPrepareUploadJson`, `ParsePrepareUploadResponse`, `SchannelSession` raw socket helpers (`WaitSocketReady`, `SendAllRaw`, `RecvSomeRaw`), `HttpServer` (for loopback tests)
- Produces (in `namespace LocalSendCore`):
  - `class SchannelClientSession { public: void SetCancelFlag(const std::atomic<bool>* cancelFlag); bool ConnectAndHandshake(SOCKET sock, int timeoutMs); const std::string& PeerFingerprintHex() const; SECURITY_STATUS LastSecurityStatus() const; int LastWsaError() const; int Read(uint8_t* out, int maxBytes, int timeoutMs = -1); bool WriteAll(const uint8_t* data, size_t len, int timeoutMs = -1); void Shutdown(); };`
  - `struct OutboundHttpResponse { int statusCode = 0; std::string body; std::vector<std::pair<std::string, std::string>> headers; };`
  - `enum class OutboundHttpError { None, Cancelled, ConnectRefused, ConnectTimeout, ConnectFailed, TlsHandshakeFailed, CertPinMismatch, WriteFailed, ReadFailed, ProtocolError };`
  - `struct OutboundHttpResult { OutboundHttpError error = OutboundHttpError::None; int wsaError = 0; SECURITY_STATUS secStatus = SEC_E_OK; std::string peerFingerprintHex; OutboundHttpResponse response; };`
  - `std::wstring FormatOutboundHttpError(const OutboundHttpResult& res);`

- [ ] **Step 1: Add failing `SchannelClientSession` & error-diagnostic tests in `tests/localsend_tests.cpp`**
  Add `TestSchannelClientLoopbackAndPinning` asserting:
  - Live loopback `SchannelClientSession::ConnectAndHandshake` against `HttpServer` (HTTPS with `CertIdentity`) succeeds and `PeerFingerprintHex()` matches `cert.Fingerprint()` (case-insensitive).
  - Sending a 128 KB payload over `SendClient` (now backed by `SchannelClientSession`) matches byte-for-byte on disk.
  - Connecting to a raw mismatched-cert TLS server with a non-empty PIN (`"SECRET_PIN_9876"`) returns `CertPinMismatch` and delivers **zero decrypted application bytes** (0 bytes total — no `POST`, no `pin=`, no JSON) to the server.
  - Connecting to a closed loopback port fails promptly with `ConnectRefused` and `FormatOutboundHttpError` includes `"Connection refused"` and `"10061"` (plus check timeout formatting includes `"timed out"` and TLS failure includes hex `SECURITY_STATUS`).
  - `OutboundHttpResponse` chunked + `100 Continue` parsing handles fragmented responses cleanly.
  - Existing 25 tests stay intact and green.

- [ ] **Step 2: Run tests to verify failure (RED)**
  Run: `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1`
  Expected: FAIL (`SchannelClientSession`, `OutboundHttpResult`, `FormatOutboundHttpError` undefined).

- [ ] **Step 3: Implement `SchannelClientSession`, minimal HTTP/1.1 outbound client, and rewire `SendClient` & `PostRegisterRequest` in `dynamic-island-for-windows.wh.cpp`**
  - `detail::ConnectTcpWithTimeout(ip, port, timeoutMs, cancelFlag, &wsaErr)` using non-blocking `connect()` + 50 ms `select()` slices (`SO_ERROR` check, maps `WSAECONNREFUSED`, `WSAETIMEDOUT`).
  - `SchannelClientSession`: `AcquireCredentialsHandleW(SECPKG_CRED_OUTBOUND)` with `SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_NO_SERVERNAME_CHECK | SCH_CRED_IGNORE_NO_REVOCATION_CHECK | SCH_CRED_IGNORE_REVOCATION_OFFLINE`; protocol fallback `TLS 1.2 | TLS 1.3` -> `TLS 1.2` -> `0`; `InitializeSecurityContextW` with `pszTargetName = nullptr` (no IP-literal SNI); preserve `SECBUFFER_EXTRA`; query `SECPKG_ATTR_STREAM_SIZES` and `SECPKG_ATTR_REMOTE_CERT_CONTEXT`; compute lowercase 64-char SHA-256 DER hex into `PeerFingerprintHex()`; free cert context with `CertFreeCertificateContext`; implement `Read`/`WriteAll`/`Shutdown` with per-call `timeoutMs` and `cancelFlag`.
  - Minimal HTTP/1.1 outbound client over `SchannelClientSession` (HTTPS) or plain TCP (HTTP) supporting `Host: <ip>:<port>`, `Connection: close`, `Content-Length: <uint64>` streaming in 64 KB chunks, `100 Continue`, and response body reading (`Content-Length`, `Transfer-Encoding: chunked`, close-delimited EOF capped at `kMaxPrepareJsonBytes`).
  - Verify `PeerFingerprintHex()` against `expectedFingerprint` **before** calling `WriteAll` on HTTP headers (eliminates 2-connection PIN pre-flight and TOCTOU window).
  - Rewire `detail::PostRegisterRequest` and `SendClient::RunSendWorker` + `SendBestEffortCancel` onto this outbound client. Cancel sets `cancelled_ = true` and calls `shutdown(SD_BOTH)` under `handleMu_` (never `closesocket` under another thread's `select`).
  - In `StartLocalSendToPeer` `cb.onFailure`, log `Wh_Log(L"LocalSend send failed to %s:%u (%s): %s", ...)` with IP, port, protocol, and reason only (never PIN or text).
  - Keep `VerifyWinHttpServerCertFingerprint` intact for existing Task 2 test.

- [ ] **Step 4: Run tests & 3-arch syntax checks (GREEN)**
  - `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1` -> `26/26 passed`, zero warnings.
  - `clang++ -fsyntax-only` for `x86_64`, `i686-w64-mingw32`, and `aarch64-w64-mingw32` -> all exit 0, zero warnings.

---

### Task 2: Official LocalSend Logo, Universal Pill Mask Clipping, Concentric Layout, & Fluid Animations

**Files:**
- Modify: `dynamic-island-for-windows.wh.cpp` (`LocalSendLayout`, `Renderer`, `RenderThreadProc`)

**Interfaces:**
- Consumes: `ContentIslandRadius`, `CreateIslandMaskGeometry`, `AcquireLayer`, `AcquireBrush`, `DrawCard`, `DrawAccentTrack`, `SmoothStep01`, `LocalSendSnapshot`, `g_localSendDragOver`, `g_localSendHoverKind`, `g_localSendHoverPeer`
- Produces:
  - Updated `LocalSendLayout` dimensions & hit rects shared verbatim between `DrawLocalSend` and `LocalSendHitAt`.
  - `Renderer::DrawLocalSendLogo(D2D1_RECT_F box, float alpha = 1.0f, float ringAngleRad = 0.0f)`.
  - `Renderer::IsLocalSendTransitioning() const`.
  - Redesigned `Renderer::DrawLocalSend(...)` with universal mask clipping, concentric `DropZone`, rebalanced margins, and fluid animations.

- [ ] **Step 1: Update `LocalSendLayout` geometry and hit-test rects**
  - `DropZone` (`360 × 92`): circular `28 × 28` `[×]` centered vertically at `cy` (`x = w - 48 .. w - 20`, `y = cy - 14 .. cy + 14`).
  - `DevicePicker` (`380 × 192`): circular `26 × 26` `[↻]` (`x = w - 78 .. w - 52`, `y = 18..44`) and `[×]` (`x = w - 46 .. w - 20`, `y = 18..44`), `kRowTop = 52.0f`, `kRowH = 38.0f`, `kRowGap = 6.0f`, `kRowPadX = 18.0f`.
  - `PinPrompt` (`360 × 112`): circular `26 × 26` `[×]` (`x = w - 46 .. w - 20`, `y = 16..42`), `PinBoxRect` (`x = 20 .. w - 92`, `y = 48..78`), `PinSendBtn` (`x = w - 84 .. w - 20`, `y = 48..78`).
  - `IncomingPrompt` (`380 × 126`): `IncomingDeclineBtn` (`x = w - 198 .. w - 112`, `y = 78..108`), `IncomingAcceptBtn` (`x = w - 104 .. w - 22`, `y = 78..108`), pill-rounded (`radius = 15.0f`).
  - `Progress` (`360 × 96`): `ProgressCancelBtn` (`x = w - 84 .. w - 20`, `y = 18..46`, pill `radius = 14.0f`).
  - `Collapsed` (`104 × 36`).
  - Ensure `LocalSendHitAt` reuses every helper verbatim with zero duplicate literals.

- [ ] **Step 2: Implement official `DrawLocalSendLogo` and cached dashed stroke in `Renderer`**
  - Add `ComPtr<ID2D1StrokeStyle> localSendDashStroke_;` and frame animation state (`localSendAnimPhase_`, `localSendPhaseMix_`, `localSendDragMix_`, `localSendHoverMix_`, `localSendProgressVis_`, `localSendAnimLastT_`, `localSendTransitioning_`), releasing `localSendDashStroke_` in `ReleaseCachedResources()`.
  - Official 24×24 LocalSend logo: teal (`#14B8A6` dark / `#008080` light) solid center orb (`r = 0.538f * R`) + 8 curved outer ring arc segments at `ringAngleRad + k * (pi / 4)` (`rIn = 0.835f * R`, `rOut = 1.0f * R`, rounded concave caps).

- [ ] **Step 3: Redesign `DrawLocalSend` with universal mask clipping, concentric `DropZone`, and fluid animations**
  - Update frame-eased animation state (`tau = 0.085s` phase mix + `5 px` vertical glide, `0.08s` drag mix, `0.07s` hover mix, `0.09s` progress vis).
  - Wrap all content in `CreateIslandMaskGeometry(rect, ContentIslandRadius(h), settings.notchStyle)` + `PushLayer(..., openAlpha * phaseAlpha)` using `SmoothStep01` height-driven open fade; replace abrupt `if (h < ...)` cutoffs and smooth compact↔full crossfade around `54 px`.
  - Concentric `DropZone`: `pad = 8.0f`, `innerR = std::max(6.0f, ContentIslandRadius(h) - pad)`, cached `localSendDashStroke_`, soft radial teal bloom + `1.08×` logo scale on `localSendDragMix_`, pulsing sonar rings while scanning, slow outer-ring rotation while scanning/dragging.
  - Wire `renderer->IsLocalSendTransitioning()` and `g_localSendDragOver.load(std::memory_order_relaxed)` into `localSendAnimating` in `RenderThreadProc`.

- [ ] **Step 4: Run full verification (tests + 3-arch compile)**
  - `powershell -ExecutionPolicy Bypass -File tests/run_localsend_tests.ps1` -> `26/26 passed`, zero warnings.
  - `clang++ -fsyntax-only` for `x86_64`, `i686-w64-mingw32`, and `aarch64-w64-mingw32` -> all exit 0, zero warnings.
