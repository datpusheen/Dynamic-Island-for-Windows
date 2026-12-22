# LocalSend Send Fix (Schannel Outbound Client) & UI Redesign Spec

**Date:** 2026-12-22
**Branch / Worktree:** `feat/localsend` (`.worktrees/localsend`)
**Parent Spec:** `docs/superpowers/specs/2026-12-22-localsend-integration-design.md`
**Status:** Ready for approval

---

## 1. Intent and Why

Live LAN testing against an **iOS LocalSend** peer (HTTPS encryption enabled by default) confirmed that **receiving works**, while **sending fails immediately (<1 s)** with `"Failed to reach recipient."`, and revealed three visual/polish gaps in the LocalSend island cards:

1. **Immediate iOS HTTPS send failure:** Failure occurs inside `WinHttpSendRequest` during the TLS handshake before any JSON leaves. `ConfigureWinHttpRequestSecurity` lacked `SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE` and relied on WinHTTP's strict Windows certificate-chain validation against iOS LocalSend's `rcgen`/`rustls` self-signed certificates (1975–4096 validity, no SAN, non-standard EKU), while swallowing `GetLastError()` into a generic message. Meanwhile, Windows **Schannel** on the receive side already completed TLS handshakes cleanly with the exact same iPhone.
2. **Protruding corners & unbalanced layout:** In Apple Pill mode (`outerR = min(h/2, 44)` = `44 px` on `DropZone`), the inner dashed rectangle used a fixed `14 px` corner radius (`10 px` inset) without island mask clipping, so all four dashed corners protruded beyond the curved pill ends and the top-right `[×]` button collided with the `44 px` shoulder.
3. **Incorrect LocalSend logo & stiff animations:** `DrawLocalSendLogo` rendered concentric rotated diamonds instead of the official LocalSend mark (teal solid center circle surrounded by 8 curved outer ring segments), and `DrawLocalSend` used hard height cutoffs (`if (h < 60) break;`) with no pill mask clipping, no height-driven fade, no phase crossfade, no hover easing, and no progress smoothing.

---

## 2. Goals, Non-Goals, and Anti-Goals

### Goals
- **Reliable HTTPS sending to iOS, Android, macOS, Linux, and Windows LocalSend peers** via a native Windows Schannel outbound TLS client (`SCH_CRED_MANUAL_CRED_VALIDATION`) with mandatory pre-first-byte SHA-256 DER certificate pinning and diagnostic error reporting.
- **Authentic official LocalSend logo** drawn procedurally in Direct2D (solid teal center orb + 8 curved outer ring segments).
- **Zero protrusion across Apple Pill, Notch, and Win11 shapes:** Universal `CreateIslandMaskGeometry` clipping, strictly concentric dashed `DropZone` (`innerR = max(6, outerR - inset)`), and balanced proportions across all 5 LocalSend phases.
- **Native Dynamic Island animation quality:** Height-driven `SmoothStep01` content fade, phase crossfade with subtle vertical settle, hover easing, smooth 60–360 Hz progress bar & ring interpolation, drag-over teal bloom + logo scale, and subtle outer-ring rotation while scanning or transferring.

### Non-Goals
- Changing the working receive-side `HttpServer` / `SchannelSession` protocol behavior.
- Changing hotkey (`Ctrl + Alt + L` toggle), Windhawk settings schema, File Tray isolation rules, or pinned received-text behavior.
- Bundling external PNG/SVG image assets.

### Anti-Goals
- Breaking any of the existing 25 unit/loopback tests.
- Logging `LocalSendPin` values or full text payloads in `Wh_Log`.
- Relying on fragile WinHTTP chain-validation flags that could still fail on non-Windows `rcgen` certificates.

---

## 3. Approaches Considered

| Approach | Summary | Trade-offs | Decision |
| :--- | :--- | :--- | :--- |
| **1. Native Schannel Outbound Client + Full UI/Logo/Animation Redesign** | Replace WinHTTP in `SendClient` and `PostRegisterRequest` with `SchannelClientSession` (`InitializeSecurityContextW` + `SCH_CRED_MANUAL_CRED_VALIDATION`) over Winsock2 TCP + minimal HTTP/1.1 client; verify `SECPKG_ATTR_REMOTE_CERT_CONTEXT` SHA-256 DER fingerprint before writing byte 0 of HTTP; redesign `DrawLocalSend` / `LocalSendLayout` / `DrawLocalSendLogo`. | ~250–300 LOC more than a flag patch, fully covered by loopback tests. Eliminates all WinHTTP cert-chain / `CERT_WRONG_USAGE` / `4096`-date quirks, eliminates the 2-connection PIN pre-flight TOCTOU, and replaces sync `WinHttpCloseHandle` cancellation with clean `select()` + `cancelFlag`. | **Selected** |
| **2. WinHTTP Flag Patch + Same UI Redesign** | Keep WinHTTP and add `SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE`, `WINHTTP_OPTION_SECURE_PROTOCOLS`, `WINHTTP_NO_CLIENT_CERT_CONTEXT`, and error-code logging. | Smaller network diff (~40–60 LOC), but leaves WinHTTP chain-validation fragility against non-Windows `rcgen` certs and keeps separate-connection PIN pre-flight + WinHTTP cancel window. | Rejected |

---

## 4. Design — Part A: Native Schannel Outbound Client & Diagnostics

All additions live inside `// ==LocalSendCore begin==` .. `// ==LocalSendCore end==` in `dynamic-island-for-windows.wh.cpp`:

- **`SchannelClientSession` (Outbound TLS 1.2/1.3 over `SOCKET`):**
  - Connects non-blocking TCP (`connect()` + `select()` with `timeoutMs` and `cancelFlag` polling every 50 ms).
  - Acquires outbound credentials via `AcquireCredentialsHandleW(nullptr, UNISP_NAME_W, SECPKG_CRED_OUTBOUND, ...)` with `SCHANNEL_CRED` flags `SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_NO_SERVERNAME_CHECK | SCH_CRED_IGNORE_NO_REVOCATION_CHECK | SCH_CRED_IGNORE_REVOCATION_OFFLINE`.
  - Protocol fallback order: `SP_PROT_TLS1_2_CLIENT | SP_PROT_TLS1_3_CLIENT` -> `SP_PROT_TLS1_2_CLIENT` -> `0` (OS default).
  - Runs `InitializeSecurityContextW` with `pszTargetName = nullptr` (omits IP-literal SNI per RFC 6066 so `rustls` never rejects IP SNI) and `ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY | ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_MANUAL_CRED_VALIDATION`.
  - Records the exact `SECURITY_STATUS` on handshake failure (`LastSecurityStatus()`) and `WSAGetLastError()` on TCP failure (`LastWsaError()`).
  - Queries `SECPKG_ATTR_REMOTE_CERT_CONTEXT` immediately after `SEC_E_OK`, computes 64-char lowercase hex SHA-256 of DER `pbCertEncoded`, frees the cert context, and exposes `PeerFingerprintHex()` so callers verify pinning **before writing byte 0 of HTTP** (zero bytes of `?pin=...`, JSON, or file data ever leave on mismatch — eliminating the 2-connection PIN pre-flight and TOCTOU window!).
  - Shares/mirrors `SchannelSession`'s `Read(..., timeoutMs)`, `WriteAll(..., timeoutMs)`, `SetCancelFlag`, `SECBUFFER_EXTRA` preservation, and `Shutdown()` behavior.
- **Minimal HTTP/1.1 Client Helper (`LocalSendCore::detail`):**
  - Sends HTTP/1.1 requests over either `SchannelClientSession` (HTTPS) or plain TCP (HTTP) with `Connection: close`.
  - Streams upload bodies in fixed 64 KB chunks (`Content-Length` for files <= 4 GiB or exact `uint64_t` `Content-Length` cleanly in HTTP/1.1!).
  - Parses HTTP/1.1 responses including interim `100 Continue`, `Content-Length`, `Transfer-Encoding: chunked` (reusing `ChunkedBodyDecoder`), and close-delimited bodies.
- **Rewiring `SendClient` and `DiscoveryService::PostRegisterRequest`:**
  - `SendClient` (`prepare-upload`, `upload`, `cancel`) and `PostRegisterRequest` (both pinned replies and blind `/24` scans) use `SchannelClientSession` / plain TCP HTTP/1.1 client.
  - Keep `VerifyWinHttpServerCertFingerprint` intact so existing Task 2 tests continue passing without regressions.
- **Diagnostic Error Reporting (No Secret Leakage):**
  - `SendClient` returns clear, actionable English error messages on failure: e.g., `"Connection refused (10061)"`, `"Connection timed out"`, `"TLS handshake failed (0x800903xx)"`, `"Certificate fingerprint mismatch"`.
  - Log failures via `Wh_Log` in the runtime callback with peer IP, port, protocol, and failure reason only — never PIN or text payload.

---

## 5. Design — Part B: Official LocalSend Logo, Concentric Layout, & Fluid Animations

### 5.1 Official LocalSend Logo (`DrawLocalSendLogo`)
- Procedural Direct2D rendering matching the official 24×24 LocalSend brand vector (`#14B8A6` on dark / `#008080` on light):
  - **Center orb:** solid circle centered at `(cx, cy)` with radius `r = 0.538 * R`.
  - **Outer ring:** 8 evenly spaced curved outer arc segments at `k * 45°` (`k = 0..7`), spanning outer radius `1.0 * R` to inner radius `0.835 * R` with rounded concave end-caps.
  - Accepts `float ringAngleRad = 0.0f` so the outer 8-segment ring rotates slowly (`~0.22 rad/s`) while scanning, transferring, or hovering a drag, while the center orb stays steady.

### 5.2 Universal Mask Clipping & Concentric Geometry
- **Pill mask clipping:** Wrap all `DrawLocalSend` rendering in `CreateIslandMaskGeometry(rect, ContentIslandRadius(h), settings.notchStyle)` + `PushLayer(..., openAlpha)` (matching `DrawLookup` and `DrawMedia`). Nothing can protrude beyond Apple Pill, Notch, or Win11 silhouettes at any animation frame.
- **Concentric `DropZone` (`360 × 92`):**
  - Inner dashed pill inset `pad = 8.0f`, corner radius **`innerR = std::max(6.0f, ContentIslandRadius(h) - pad)`** (`36 px` in Apple Pill, `8 px` in Notch, `4 px` in Win11 — perfectly parallel to the outer shell!).
  - Cached dashed `ID2D1StrokeStyle` member on `Renderer` (released in `ReleaseCachedResources()`, eliminating per-frame creation).
  - Left `44 × 44` circular/squircle badge centered vertically at `cy` (`left + 22`), holding the official LocalSend logo (subtle pulsing sonar ripple inside badge while scanning).
  - Middle vertically centered 3-line stack (`Send to LocalSend`, `Drop files, folders, or text`, `● N device(s) nearby` / `Scanning network...`).
  - Right **circular `28 × 28` `[×]` button centered vertically at `cy`** (`right - 22`) — concentric with the right cap, clear of the `44 px` top-right shoulder.
- **Rebalanced Expanded Cards (all clear of 44 px shoulders):**
  - `DevicePicker` (`380 × 192`): `22 px` horizontal header inset, circular `26 × 26` `[↻]` and `[×]` buttons cleanly inside the top chord (`y = 18..44`, `right - 22`), `kRowPadX = 18 px`, 3 sleek fill-only device rows (`kRowH = 38`, `kRowGap = 6`, bottom clearance `18 px` above bottom curve).
  - `PinPrompt` (`360 × 112`): `22 px` header inset, circular `[×]` inside top chord, pill-rounded input + `[Send]` button (`y = 46..76`, `padX = 20 px`), clean hint/error line (`y = 92`).
  - `IncomingPrompt` (`380 × 126`): `20 px` side padding, `42 × 42` device badge + sender alias + payload summary + optional text preview, bottom pill-rounded `[Decline]` and `[Accept]` buttons (`height = 30`, `radius = 15`, `22 px` right inset, `18 px` bottom clearance).
  - `Preparing / Uploading / Receiving` (`360 × 96`): left `40 × 40` badge (`left + 20`, `top + 16`), middle peer/file lines, right pill `[Cancel]` button (`right - 20`, `radius = 14`), smooth progress track (`padX = 24 px`, `y = 64..69`), speed + percentage at `y = 80`.
  - `Collapsed transfer pill` (`104 × 36`): smooth progress ring + eased percentage.

### 5.3 Native Fluid Animations
Stored as lightweight `Renderer` frame-eased fields (updated via `dt = clamp(now - lastT, 0.001, 0.05)`):
- **Height-driven open fade (`openAlpha`):** `SmoothStep01((h - targetH * 0.52f) / (targetH * 0.48f))` applied via the masked `PushLayer`, eliminating abrupt `if (h < ...)` pop-in.
- **Phase transition crossfade & settle (`localSendPhaseMix_`):** Eases `0 -> 1` (`tau = 0.085 s`) on phase change with subtle `5 px` vertical glide into place.
- **Drag-over bloom (`localSendDragMix_`):** Eases `0 -> 1` (`tau = 0.08 s`) when dragging files over `DropZone`, driving a soft radial teal bloom from the logo, brightening the concentric dashed border, and gently scaling the logo up to `1.08×`.
- **Hover easing (`localSendHoverMix_`):** Smooth exponential highlight transitions (`tau = 0.07 s`) for hovered rows and buttons.
- **Smooth progress interpolation (`localSendProgressVis_`):** Chases `bytesTransferred / bytesTotal` smoothly (`tau = 0.09 s`) at 60–360 Hz for both the progress bar and collapsed ring.
- **Continuous animation gating:** Keep high-FPS pacing active only while any local animation is settling, scanning, dragging, or actively transferring — zero idle CPU drain when settled.

---

## 6. Verification & What's Left to the Builder

- **Unit & loopback tests (`tests/localsend_tests.cpp`):**
  - `SchannelClientSession` loopback against `HttpServer` (HTTPS): single file, 128 KB streaming, folder batch, text-only (`204`), PIN retry (`401`), mismatched fingerprint proving **zero HTTP bytes and zero `pin=` bytes** leave the socket, connection refused (`10061`) / timeout diagnostic messages, and mid-upload `Cancel()` cleanup.
  - All existing 25 tests stay green.
- **Multi-arch syntax checks:** `x86_64`, `i686-w64-mingw32`, and `aarch64-w64-mingw32` `-fsyntax-only` all exit 0 with zero warnings.
- **Live user verification:** Send file/folder/text to iOS LocalSend (encryption ON) and inspect visual alignment, official logo, and animation fluidity across all phases.
- **Left to the builder:** Exact `ID2D1PathGeometry` arc math for the 8 outer logo petals, exact `Renderer` animation member names/reset in `ReleaseCachedResources()`, and keeping hit-test rectangles in `LocalSendLayout` locked to the new padded dimensions.
