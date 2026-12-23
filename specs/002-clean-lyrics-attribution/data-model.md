# Data Model: Clean Collapsed Lyrics & Simplified lrc.red Provider Label

**Feature**: `002-clean-lyrics-attribution` | **Date**: 2026-12-23 | **Spec**: [spec.md](./spec.md)

## 1. Collapsed Island Pill Layout State (`Renderer::DrawCollapsedLyrics`)

Represents the vertical placement of text rendered in the compact pill text area (`area`).

| Field / Computed Value | Previous | Updated | Validation / Invariant |
|---|---|---|---|
| `showAttribution` | `lyricsUsable && !state.lyrics.attributionText.empty()` | Removed | Attribution is never rendered on the collapsed pill (FR-001). |
| `cy` | `(area.top + area.bottom) * 0.5f - (showAttribution ? 5.0f : 0.0f)` | `(area.top + area.bottom) * 0.5f` | Identical vertical center for synced lyrics, instrumental note glyph (`♪`), title fallback, and outgoing/incoming transition lines (FR-002). |
| Attribution rect draw | `DrawLyricsAttribution(...)` at `area.bottom - 13.0f` | Removed | Zero pixels reserved below the lyric line; zero change to pill width/height. |

## 2. Lyrics Attribution & Provider Metadata

Shared across `LyricsPick` (provider fetch result), `LyricsCache::Entry` (on-disk cache record), and `LyricsSnapshot` (immutable UI state).

| Field | Type | Source / Meaning | Constraints & Normalization |
|---|---|---|---|
| `provider` | `std::wstring` | Provider display name (e.g., `L"lrc.red"`, `L"LRCLIB"`, `L"Spicy Lyrics"`) | Normalized on cache read via `NormalizeLyricsProviderLabel`: any `L"lrc.red / BiniLyrics"` becomes `L"lrc.red"`. Newly fetched `lrc.red` results emit `L"lrc.red"` directly. |
| `attributionText` | `std::wstring` | Visible credit string shown in expanded views and right-click menu (`L"Open " + attributionText`) | Normalized on cache read via `NormalizeLyricsAttributionText`: `L"Lyrics: lrc.red / BiniLyrics"` (and any substring `L"lrc.red / BiniLyrics"`) becomes `L"lrc.red"`. Newly fetched `lrc.red` results emit `L"Lyrics: lrc.red"` directly. Other providers (`LRCLIB`, `Spicy Lyrics` + maker credits) pass through unchanged. |
| `attributionUrl` | `std::wstring` | Optional source link opened from the right-click menu (e.g., `https://lrc.red/s/<isrc>`) | Unchanged; remains gated by `IsSafeLyricsAttributionUrl` (`https://` on `lrc.red`, `lrclib.net`, `spicylyrics.org`). |

### Label Normalization Transitions

| Input | Helper | Output |
|---|---|---|
| `L"lrc.red / BiniLyrics"` | `NormalizeLyricsProviderLabel` | `L"lrc.red"` |
| `L"lrc.red"` | `NormalizeLyricsProviderLabel` | `L"lrc.red"` |
| `L"LRCLIB"` | `NormalizeLyricsProviderLabel` | `L"LRCLIB"` |
| `L"Spicy Lyrics"` | `NormalizeLyricsProviderLabel` | `L"Spicy Lyrics"` |
| `L""` | `NormalizeLyricsProviderLabel` | `L""` |
| `L"Lyrics: lrc.red / BiniLyrics"` | `NormalizeLyricsAttributionText` | `L"Lyrics: lrc.red"` |
| `L"Lyrics: lrc.red"` | `NormalizeLyricsAttributionText` | `L"Lyrics: lrc.red"` |
| `L"Lyrics: LRCLIB"` | `NormalizeLyricsAttributionText` | `L"Lyrics: LRCLIB"` |
| `L"Lyrics: Spicy Lyrics (maker)"` | `NormalizeLyricsAttributionText` | `L"Lyrics: Spicy Lyrics (maker)"` |
| `L""` | `NormalizeLyricsAttributionText` | `L""` |

## 3. Windhawk Settings Metadata (`// ==WindhawkModSettings==`)

No new setting keys are added; existing keys retain their exact identifiers so persisted user preferences are untouched.

| Setting Key | Field Updated | Requirement |
|---|---|---|
| `Modules.Lyrics` | `$description` | Replace `lrc.red / BiniLyrics` with `lrc.red`; keep value double-quoted because it contains `:`. |
| `Modules.LyricsProviderLrcRed` | `$name`, `$description` | Replace `lrc.red / BiniLyrics` and `BiniLyrics` references with `lrc.red`; keep `$description` double-quoted if it contains `:`; preserve `LyricsProviderLrcRed` key name and default `true`. |
