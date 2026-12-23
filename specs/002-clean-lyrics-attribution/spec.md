# Feature Specification: Clean Collapsed Lyrics & Simplified lrc.red Provider Label

**Feature Branch**: `002-clean-lyrics-attribution`

**Created**: 2026-12-23

**Status**: Draft

**Input**: User description: "ở đảo dạng bé như này thì bỏ cái chữ lyrics: ... này đi được không. Với lại provider lrc.red thì ghi mỗi thế thôi, bỏ binilyrics đi" (with screenshot of the collapsed Dynamic Island pill showing synced lyrics above the secondary line `Lyrics: lrc.red / BiniLyrics`).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Uncluttered Collapsed Island Lyrics (Priority: P1)

When a user enables lyrics on the collapsed (compact) Dynamic Island pill, they see only the active lyric line cleanly centered inside the pill without the secondary `Lyrics: ...` attribution line underneath.

**Why this priority**: The collapsed pill is a small, always-visible surface at the edge of the screen. Showing a second credit line beneath every lyric crowds the compact pill, pushes the lyric text off-center vertically, and distracts from reading the active line.

**Independent Test**: Play any track with synced lyrics from any enabled provider while the island is collapsed with collapsed-island lyrics turned on; verify no `Lyrics: ...` text appears on the collapsed pill and the lyric line sits vertically centered.

**Acceptance Scenarios**:

1. **Given** synced lyrics are active from any provider (such as `lrc.red`, LRCLIB, or Spicy Lyrics) and collapsed-island lyrics are enabled, **When** the island is in its collapsed pill state, **Then** no `Lyrics: ...` attribution text is displayed anywhere on the collapsed pill.
2. **Given** the island is in its collapsed pill state displaying synced lyrics, **When** a single-line lyric or long panning karaoke line is shown, **Then** the lyric text is vertically centered within the pill's text area rather than shifted upward to reserve space for a subtitle.
3. **Given** synced lyrics are active for the current track, **When** the user expands the island to an expanded lyrics surface (Lyrics tab, immersive lyrics view, or expanded side-lyrics panel) or opens the right-click menu, **Then** provider attribution and the link to the lyrics source remain visible and accessible.

---

### User Story 2 - Simplified `lrc.red` Provider Branding (Priority: P2)

Wherever the `lrc.red` lyrics provider is displayed to the user, it appears simply as `lrc.red` without the legacy `/ BiniLyrics` suffix.

**Why this priority**: Because the legacy BiniLyrics endpoint redirects to `lrc.red` and both represent a single provider, showing `lrc.red / BiniLyrics` adds unnecessary visual noise in attribution labels, menus, and settings without helping the user.

**Independent Test**: Play a track whose lyrics are resolved by `lrc.red` (both freshly fetched and previously cached) and inspect every expanded lyrics view, the right-click menu, and the mod settings list; verify every user-facing reference displays `lrc.red` (e.g., `Lyrics: lrc.red`) and never displays `BiniLyrics`.

**Acceptance Scenarios**:

1. **Given** a track's lyrics are newly fetched from `lrc.red`, **When** the user views any expanded lyrics surface, **Then** the attribution label reads `Lyrics: lrc.red` (without `/ BiniLyrics`).
2. **Given** a track's lyrics from `lrc.red` were previously cached before this update with the older `lrc.red / BiniLyrics` credit, **When** the user plays that track again without manually clearing the cache, **Then** expanded lyrics views and the right-click menu still display `Lyrics: lrc.red` rather than the legacy `BiniLyrics` text.
3. **Given** the user opens the right-click menu while an `lrc.red` track is active, **When** inspecting the attribution link entry, **Then** the menu label shows `Open Lyrics: lrc.red` and continues opening the corresponding `lrc.red` lyrics page.
4. **Given** the user opens the mod settings, **When** viewing the lyrics provider toggle and descriptions, **Then** the provider is named `lrc.red` cleanly without `/ BiniLyrics` while preserving the existing provider priority order (opt-in Spicy Lyrics, then `lrc.red`, then LRCLIB).

---

### Edge Cases

- **No synced lyrics / fallback to track title on collapsed pill**: When a track has no synced lyrics (loading, not found, or unsynced) and the collapsed pill falls back to the song title, the title remains vertically centered with no attribution line.
- **Instrumental break note glyph on collapsed pill**: During intros or instrumental gaps where the collapsed pill displays the musical note symbol (`♪`), it remains vertically centered cleanly with no attribution line beneath it.
- **Line transition animation on collapsed pill**: When one lyric line slides out upward and the next line slides in from below, both incoming and outgoing lines share the centered vertical baseline without a visual jump.
- **Other providers with uploader/maker credits**: Attribution text for LRCLIB and Spicy Lyrics (including any required uploader or maker credit) continues to appear unchanged on expanded lyrics views and in the right-click menu, while remaining hidden on the collapsed pill.
- **Pre-existing cached lyrics entries**: Cached entries saved prior to this change that contain `lrc.red / BiniLyrics` do not require manual cache deletion to reflect the simplified `lrc.red` label.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The collapsed island pill MUST NOT display lyrics provider attribution text (`Lyrics: ...`) for any lyrics provider.
- **FR-002**: The collapsed island pill MUST vertically center the active lyric line (as well as fallback track titles and instrumental note glyphs) within the pill's text region without reserving bottom padding for an attribution line.
- **FR-003**: Expanded lyrics views (Lyrics dashboard tab, immersive lyrics view, and expanded side-lyrics panel) and the right-click context menu MUST continue displaying lyrics provider attribution and allowing the user to open the attribution link when available.
- **FR-004**: User-facing provider display names and attribution labels for the `lrc.red` provider MUST display `lrc.red` (e.g., `Lyrics: lrc.red`) and MUST NOT include `BiniLyrics` or `/ BiniLyrics`.
- **FR-005**: User-facing settings names and descriptions for the `lrc.red` provider MUST refer to the provider as `lrc.red` without `/ BiniLyrics` while keeping all settings metadata syntactically valid.
- **FR-006**: Previously cached lyrics entries carrying the legacy `lrc.red / BiniLyrics` provider or attribution text MUST present the simplified `lrc.red` / `Lyrics: lrc.red` label to the user automatically without requiring a manual cache wipe.
- **FR-007**: Lyrics lookup behavior and provider resolution order (opt-in Spicy Lyrics, then `lrc.red`, then LRCLIB) MUST remain unchanged, including any existing endpoint compatibility that resolves tracks from `lrc.red`.

### Key Entities

- **Collapsed Island Pill**: The compact, non-expanded overlay bar displaying album art, the active lyric line (or media title fallback), and the audio waveform.
- **Lyrics Attribution Label**: The short credit string identifying the source of the active track's lyrics (for example, `Lyrics: lrc.red`, `Lyrics: LRCLIB`, or Spicy Lyrics credit) paired with an optional source link.
- **Cached Lyrics Entry**: A locally stored lyrics record for a previously played track that retains synced lines alongside provider metadata and attribution text.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: 0% of collapsed-island lyrics states across all supported providers (`lrc.red`, LRCLIB, Spicy Lyrics) render a `Lyrics: ...` attribution line.
- **SC-002**: On the collapsed island pill, active lyrics, instrumental note glyphs, and track-title fallbacks align to the exact vertical center of the text area with zero vertical shift between titled and lyric states.
- **SC-003**: 100% of user-facing surfaces for `lrc.red` (expanded lyrics views, right-click attribution menu item, and mod settings) display `lrc.red` with zero occurrences of `BiniLyrics`, including for songs previously saved in the local lyrics cache.
- **SC-004**: Users can still view provider attribution in every expanded lyrics view and open the source link from the right-click menu in 1 click without regression.

## Assumptions

- Provider attribution is only being removed from the compact collapsed pill; expanded lyrics surfaces and the right-click menu keep attribution visible so provider credit obligations (such as `lrc.red`, LRCLIB, and Spicy Lyrics attribution) continue to be honored cleanly.
- Removing `BiniLyrics` applies to user-facing labels (attribution text, provider display name, context menu item, settings labels/descriptions, and user-facing docs); any underlying lookup fallback that still resolves through `lrc.red` may remain intact to preserve track coverage.
- Settings metadata must continue conforming to project governance (including quoting any description containing a colon so settings always parse cleanly).
