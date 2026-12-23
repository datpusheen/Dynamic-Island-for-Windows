# Contract: Lyrics Attribution Visibility & `lrc.red` Labeling

**Feature**: `002-clean-lyrics-attribution` | **Date**: 2026-12-23 | **Spec**: [spec.md](./spec.md)

## 1. UI Surface Visibility Matrix

| Surface | Code Path (`dynamic-island-for-windows.wh.cpp`) | Attribution Shown? | Vertical Alignment / Label Behavior |
|---|---|---|---|
| Collapsed Island Pill | `Renderer::DrawCollapsedLyrics` | **No** (for all providers) | Active lyric, instrumental `♪`, title fallback, and slide transitions all centered at `cy = (area.top + area.bottom) * 0.5f`. |
| Expanded Lyrics Tab | `Renderer::DrawLyricsDashboard` | **Yes** | Displays `state.lyrics.attributionText` (`Lyrics: lrc.red`, `Lyrics: LRCLIB`, Spicy credit). |
| Immersive Lyrics View | `Renderer::DrawImmersiveLyricsView` | **Yes** | Displays `state.lyrics.attributionText`. |
| Expanded Side-Lyrics Panel | `Renderer::DrawMediaSideLyrics` | **Yes** | Displays `state.lyrics.attributionText`. |
| Right-Click Context Menu | Context menu builder (`kLyricsAttributionMenuId`) | **Yes** | Shows `Open Lyrics: lrc.red` (or provider equivalent) and opens validated `https://lrc.red/s/<isrc>` link. |

## 2. Label Normalization Helper Contract (`LyricsModelCore`)

Both helpers reside inside `// ==LyricsModelCore begin== .. // ==LyricsModelCore end==` so `tests/run_lyrics_timeline_tests.ps1` extracts and tests them directly.

- `inline std::wstring NormalizeLyricsProviderLabel(std::wstring label)`
  - Replaces every occurrence of `L"lrc.red / BiniLyrics"` with `L"lrc.red"`.
  - Preserves all other strings verbatim (including empty string, `L"lrc.red"`, `L"LRCLIB"`, `L"Spicy Lyrics"`).
- `inline std::wstring NormalizeLyricsAttributionText(std::wstring text)`
  - Replaces every occurrence of `L"lrc.red / BiniLyrics"` with `L"lrc.red"`.
  - Preserves `L"Lyrics: "` prefix, uploader/maker credits, `LRCLIB`, `Spicy Lyrics`, and empty strings verbatim.

### Call Sites

1. `LyricsCache::ParseEntry`:
   - `e.provider = NormalizeLyricsProviderLabel(Utf8ToWide(val.substr(0, 128)));`
   - `e.attributionText = NormalizeLyricsAttributionText(Utf8ToWide(val.substr(0, 1024)));`
2. `FetchLrcCandidate`:
   - `pick.provider = L"lrc.red";`
   - `pick.attributionText = L"Lyrics: lrc.red";`
   - `pick.attributionUrl = L"https://lrc.red/s/" + isrc;` (unchanged)

## 3. Windhawk Settings & Readme Text Contract

| Location | Target String | Contract |
|---|---|---|
| `// ==WindhawkModSettings==` (`Modules.Lyrics.$description`) | `lrc.red / BiniLyrics` → `lrc.red` | Double-quoted string; valid YAML; zero occurrences of `BiniLyrics`. |
| `// ==WindhawkModSettings==` (`Modules.LyricsProviderLrcRed.$name`) | `Lyrics provider - lrc.red` | No `/ BiniLyrics`. |
| `// ==WindhawkModSettings==` (`Modules.LyricsProviderLrcRed.$description`) | `"On by default. Title, artist, album and duration are sent to lrc.red. Lyrics are credited to lrc.red with a link in the right-click menu."` | Double-quoted (safe for YAML parser); zero occurrences of `BiniLyrics`; preserves privacy disclosure. |
| `// ==WindhawkModReadme==` (lines 103, 117, 120) | Replace `lrc.red / BiniLyrics` (and redundant BiniLyrics redirect wording) with `lrc.red` | User-facing documentation matches UI labels while keeping provider priority order explicit. |
| Underlying HTTP fallback (`FetchLyricsFromLrcRed`) | Unchanged | Existing fallback compatibility remains intact (FR-007, Constitution Principle V). |

## 4. Non-Regression Guarantees

- `// @id dynamic-island-for-windows` remains unchanged (Constitution Principle III).
- Provider lookup order remains: Spicy Lyrics (opt-in with user key) → `lrc.red` → `LRCLIB` (Constitution Principle V).
- `LyricsCache` format stays at `DIWLC 4` (no forced refetch).
- Karaoke word-timing rules and `MediaTimelineCore` sync smoothing are completely unchanged (Constitution Principles I & VII).
