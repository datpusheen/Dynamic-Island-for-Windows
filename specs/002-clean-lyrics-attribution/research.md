# Phase 0 Research: Clean Collapsed Lyrics & Simplified lrc.red Provider Label

**Feature**: `002-clean-lyrics-attribution` | **Date**: 2026-12-23 | **Spec**: [spec.md](./spec.md)

## Decision 1: Collapsed Pill Attribution Removal & Vertical Centering

- **Decision**: Remove `showAttribution` and the `DrawLyricsAttribution(...)` call from `Renderer::DrawCollapsedLyrics` (`dynamic-island-for-windows.wh.cpp:39908-39909, 40006-40010`), setting `const float cy = (area.top + area.bottom) * 0.5f;` unconditionally. Leave `DrawLyricsAttribution(...)` untouched in the 3 expanded lyrics surfaces (`DrawLyricsDashboard:37631`, `DrawImmersiveLyricsView:39530`, `DrawMediaSideLyrics:39763`) and keep the right-click attribution menu item (`31732-31750`).
- **Rationale**: On the compact collapsed pill, the secondary `Lyrics: ...` line crowds the limited pill height and shifts every active lyric upward by `5.0f`. Removing it exclusively on the collapsed pill gives lyrics, instrumental note glyphs (`♪`), and title fallbacks one identical vertical baseline while preserving provider attribution and clickable source links in every expanded surface and the right-click menu.
- **Alternatives considered**:
  - *Add a new setting toggle for collapsed attribution*: Rejected — adds unnecessary YAML settings surface and complexity when attribution already lives on expanded lyrics views and the right-click menu.
  - *Hide attribution on all surfaces*: Rejected — drops visible provider credits and source-link discoverability required by LRCLIB, Spicy Lyrics, and `lrc.red` attribution expectations.

## Decision 2: Simplified `lrc.red` Provider Branding

- **Decision**: Update `FetchLrcCandidate` (`dynamic-island-for-windows.wh.cpp:25207-25208`) from `L"lrc.red / BiniLyrics"` / `L"Lyrics: lrc.red / BiniLyrics"` to `L"lrc.red"` / `L"Lyrics: lrc.red"`. Update user-facing text in `// ==WindhawkModSettings==` (`lines 559, 567-568`) and `// ==WindhawkModReadme==` (`lines 103, 117, 120`) to name the provider strictly `lrc.red` without `/ BiniLyrics`, keeping every `$description` containing a colon double-quoted per Constitution Principle II. Preserve underlying HTTP endpoint resolution and priority order (`FetchLyricsFromLrcRed`: Spicy Lyrics opt-in → `lrc.red` → LRCLIB) unchanged.
- **Rationale**: BiniLyrics now redirects to `lrc.red` as a single backend. Displaying `lrc.red / BiniLyrics` adds visual noise across expanded views, the context menu, and settings without distinguishing providers. Preserving the underlying request fallback retains full track coverage (FR-007, Constitution Principle V).
- **Alternatives considered**:
  - *Remove the legacy fallback HTTP path inside `FetchLyricsFromLrcRed`*: Rejected — risks lowering hit rate for tracks that resolve through the redirect while offering no user-facing benefit; FR-007 explicitly keeps lookup behavior unchanged.
  - *Rename the `LyricsProviderLrcRed` setting key*: Rejected — Windhawk persists user settings by key name, so renaming it would reset user preferences (and the key itself already uses `LrcRed`, not `BiniLyrics`).

## Decision 3: Read-Time Normalization of Legacy Cached Labels

- **Decision**: Add pure, unit-testable helper functions `NormalizeLyricsProviderLabel(std::wstring)` and `NormalizeLyricsAttributionText(std::wstring)` inside `// ==LyricsModelCore begin== .. // ==LyricsModelCore end==` in `dynamic-island-for-windows.wh.cpp`, and invoke them when reading `provider=` and `attribution=` fields in `LyricsCache::ParseEntry` (`lines 24041-24056`). Exact normalization rules:
  - Replace `L"lrc.red / BiniLyrics"` with `L"lrc.red"` (covering exact provider string `L"lrc.red / BiniLyrics"` → `L"lrc.red"`, exact attribution string `L"Lyrics: lrc.red / BiniLyrics"` → `L"Lyrics: lrc.red"`, and any composite string containing the legacy substring).
  - Leave `LRCLIB`, `Spicy Lyrics` (including maker/uploader credits), and empty strings completely unchanged.
- **Rationale**: Existing on-disk cache entries (`DIWLC 4`) already hold valid synced lyrics and word-level `end_ms` timestamps; only the stored label strings contain `/ BiniLyrics`. Normalizing at read time immediately fixes every cached track on first playback with zero network requests, zero cache version bump, and zero manual cache deletion.
- **Alternatives considered**:
  - *Bump `LyricsCache` magic header (`DIWLC 4` → `DIWLC 5`) to force refetch*: Rejected — creates unnecessary network traffic and startup latency for every cached song just to shorten a display string.
  - *Rewrite every cached file on disk during startup cleanup*: Rejected — adds unnecessary disk write I/O for a pure display-string normalization.

## Unresolved Unknowns

None. All target code paths, settings lines, cache fields, and test extraction markers are directly verified in `dynamic-island-for-windows.wh.cpp`.
