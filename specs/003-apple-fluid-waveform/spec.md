# Feature Specification: Apple-Grade Fluid Audio Waveform Bars

**Feature Branch**: `003-apple-fluid-waveform`

**Created**: 2026-12-29

**Status**: Draft

**Input**: User description: "mình muốn mấy cái thanh này hoạt động trơn tru mượt mà giống như của apple làm, nghiên cứu cho mình đi" (with screenshot showing the 6 audio visualizer bars on the collapsed media pill).

## Clarifications

### Session 2026-12-29

- Q: Should the Classic Bars visualizer keep a fixed 6-bar count across all island surfaces or scale the bar count with available width? → A: Fixed 6 bars across all three surfaces (collapsed media pill, expanded media player, and Lyrics tab), proportionally scaled in bar thickness and spacing on wider surfaces.
- Q: How should the 6 waveform bars be colored relative to album artwork? → A: Vibrant multi-color horizontal gradient sampled from the album artwork flowing smoothly across the 6 bars, with a minimum brightness floor for dark covers and softer dimmed tones when paused.
- Q: How should musical frequency energy be ordered and balanced across the 6 bars? → A: Left-to-right low-to-high ordering matching iPhone (bars 1–2 for sub-bass/bass and drum kicks on the left, bars 3–4 for midrange vocals/melody in the center, bars 5–6 for treble/hi-hats on the right) with moderate perceptual compensation on mid/high bands so right-side bars remain expressive while kick hits clearly punch the leftmost bars.
- Q: How should the 6 Classic Bars respond when switching tracks? → A: Apple-style seamless continuity—remove the domino-ripple track-change animation on Classic Bars, keeping the 6 bars flowing continuously with live audio while smoothly crossfading their horizontal gradient to the new track's artwork palette (other visualizer styles keep their own track-change animations).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Fluid, Musically Responsive Audio Bars (Priority: P1)

When media is playing, the default Classic Bars audio visualizer maps distinct musical frequency regions strictly from left to right—low bass and drum kicks on the leftmost bars (bars 1–2), midrange vocals and melody in the center (bars 3–4), and high percussion and treble on the rightmost bars (bars 5–6)—with moderate sensitivity compensation on mid/high bands so every bar stays expressive rather than mirroring a single uniform loudness wave. Each bar moves with continuous, cushioned spring-like motion—rising crisply on beats and settling smoothly afterward—so the animation feels fluid on both standard and high-refresh-rate displays.

**Why this priority**: Lifelike, musically differentiated, jitter-free bar motion is the core problem the user reported and the defining quality of Apple's Dynamic Island audio visualizer.

**Independent Test**: Play a multi-instrument track while observing the default Classic Bars visualizer on the collapsed media pill across quiet acoustic, vocal pop, and bass-heavy electronic genres on standard and high-refresh-rate displays; verify bars move independently with smooth, continuous motion rather than stuttering or rising and falling as delayed copies of one another.

**Acceptance Scenarios**:

1. **Given** a multi-instrument track with distinct bass, vocal, and percussion layers is playing, **When** observing the Classic Bars visualizer, **Then** bars move independently left-to-right from low to high frequencies—with drum kicks punching the leftmost bars, vocals/melody driving the center bars, and hi-hats/treble animating the rightmost bars with balanced visibility—rather than repeating the same loudness shape across adjacent bars.
2. **Given** a track hits a sudden beat or drum transient and then drops off, **When** observing bar motion, **Then** bars accelerate upward quickly on the beat and decelerate smoothly downward without abrupt snapping, flickering, or stair-stepped jumps.
3. **Given** the user switches between a quiet acoustic track and a loud, bass-heavy track, **When** both tracks reach their normal musical peaks, **Then** automatic level adaptation keeps bar movement lively and balanced without leaving quiet tracks nearly flat or pinning loud tracks permanently at maximum height.
4. **Given** the island is displayed on either a 60 Hz monitor or a high-refresh-rate (120 Hz+) monitor, **When** media plays continuously, **Then** bar responsiveness, speed, and smoothness feel consistent regardless of display refresh rate.

---

### User Story 2 - Seamless Play, Pause, and Silence Morphing (Priority: P2)

When playback pauses, resumes, or enters silence, the bars transition smoothly between active rounded vertical capsules and compact resting circular dots without abrupt visual cuts, bar-count mismatches, or lingering background work once settled.

**Why this priority**: Apple's visualizer feels cohesive largely because play/pause transitions and silent gaps glide naturally between motion and stillness, and settled paused states must consume no idle resources.

**Independent Test**: Toggle play and pause repeatedly and play a track containing a silent passage while watching the visualizer and monitoring idle activity; verify smooth collapse/expand transitions with matching bar counts and zero ongoing animation or audio-monitoring work once paused and settled.

**Acceptance Scenarios**:

1. **Given** media is playing with active bouncing bars, **When** the user pauses playback, **Then** the bars smoothly collapse with cushioned motion into neat resting circular dots at the exact same horizontal positions and count (no sudden swap or jump in count).
2. **Given** media is paused with settled resting dots, **When** the user resumes playback, **Then** the dots smoothly expand back into active, musically responsive bars from their resting state.
3. **Given** media is paused and the collapse transition has finished settling, **When** the island remains idle, **Then** the bars stay completely still and ongoing visualizer redraws and active audio monitoring stop completely until playback resumes or another interaction occurs.
4. **Given** playback is active but the audio output drops into a quiet break or silence, **When** the silence continues, **Then** the bars gracefully settle down to their compact circular resting shape without jitter, flicker, or bars stuck mid-height.

---

### User Story 3 - Consistent Capsule Craft & Contrast Across All Island Surfaces (Priority: P3)

The upgraded Classic Bars visualizer maintains harmonious proportions, smooth rounded capsule geometry, adaptive album-artwork contrast, and consistent behavior across every island surface where it appears (collapsed media pill, expanded media player, and Lyrics tab), while leaving all other selectable visualizer styles unaffected.

**Why this priority**: Users move fluidly between collapsed, expanded, and lyrics views and play songs with both dark and bright album covers; visual polish and legibility must hold everywhere without breaking existing style choices.

**Independent Test**: Play tracks with dark, vibrant, and pale album artwork while switching among the collapsed media pill, expanded media player, Lyrics tab, and alternative visualizer styles; verify consistent capsule alignment, dot-count parity, legible bar contrast, smooth track-change continuity, and unchanged behavior for non-default styles.

**Acceptance Scenarios**:

1. **Given** the default Classic Bars style is active, **When** the user views the collapsed media pill, expanded media player, and Lyrics tab during both playback and pause, **Then** all three surfaces display exactly 6 vertically centered rounded capsule bars (proportionally scaled in thickness and spacing on wider surfaces) sharing the same smooth motion language and morphing into exactly 6 resting circular dots when paused.
2. **Given** a track with album artwork (including very dark or low-contrast covers) is playing, **When** viewing the 6 bars against the dark island backdrop, **Then** the bars display a smooth multi-color horizontal gradient drawn from the artwork that crossfades smoothly on track changes, remains clearly legible through a minimum brightness floor on dark covers, and softly dims when paused.
3. **Given** the user skips to the next or previous track (or playback auto-advances) while music is playing, **When** the track changes, **Then** Classic Bars omits any domino-ripple collapse animation and keeps the 6 bars moving continuously with live audio while smoothly crossfading their horizontal gradient into the new track's artwork palette without freezing, flashing, or snapping abruptly.
4. **Given** the user selects Peak Matrix, Plasma Thread, or Pulse Orb instead of Classic Bars, **When** media plays, **Then** those alternative visualizer styles continue functioning unchanged.

---

### Edge Cases

- **Silence or muted output while playback reports active**: If the player status remains "playing" while system audio is muted or outputs silence, bars settle smoothly down to their circular resting dots instead of staying frozen mid-height or twitching randomly.
- **Rapid play/pause toggling or track skipping**: If the user rapidly toggles pause/play or skips multiple tracks in succession, each bar transitions continuously from its current height, momentum, and gradient colors without triggering a domino-ripple reset, teleporting, or desynchronizing.
- **Audio output device switch mid-song**: If the default playback device changes while music is playing, the visualizer recovers automatically and resumes smooth movement once audio resumes on the new device.
- **Extreme dynamic range**: Both very quiet tracks and heavily compressed loud tracks remain expressive, avoiding both flat motionless stubs and bars constantly pinned against the top boundary.
- **Adjacent collapsed-pill indicators**: When a microphone/camera privacy indicator dot or a download/upload transfer ring appears beside the visualizer in the collapsed pill, bar spacing, count, and alignment remain clean without overlap or clipping.
- **Hidden or suspended states**: When the island hides for fullscreen apps, excluded apps, manual hide, or Strip mode, audio monitoring and visualizer animation suspend cleanly and resume smoothly when the island becomes visible again.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The default Classic Bars audio visualizer MUST drive its 6 bars from distinct musical frequency bands ordered strictly left to right from low to high (bars 1–2 for sub-bass/bass and drum kicks, bars 3–4 for midrange vocals and melody, bars 5–6 for treble and high percussion) so each bar responds independently to the audio content rather than replaying a single uniform volume history.
- **FR-002**: Each bar MUST animate its height continuously with physical spring-like inertia (fast, responsive upward reaction on musical transients and smooth, cushioned downward settling) independent of display refresh rate and audio update arrival intervals.
- **FR-003**: The visualizer MUST apply perceptual loudness shaping, moderate sensitivity compensation on midrange and high-frequency bands (so right-side bars remain expressive while bass kicks punch most clearly on the leftmost bars), and automatic level adaptation so both quiet passages/tracks and loud tracks produce balanced, legible bar movement without flattening into near-static stubs or remaining pinned at maximum height.
- **FR-004**: During silence or near-zero audio output while playback is active, bars MUST gracefully settle to their compact circular resting shape without jitter, flicker, or lingering elevated bars.
- **FR-005**: The Classic Bars visualizer MUST display exactly 6 vertically centered rounded capsule bars with semicircular endcaps—proportionally scaled in bar thickness and spacing on wider surfaces—whose minimum resting height equals bar width (forming 6 clean circular dots at rest).
- **FR-006**: Transitioning between playing and paused states MUST smoothly animate the bars down into resting dots on pause and back up into live motion on resume, preserving the exact same bar count and horizontal positions across both states on every surface where the visualizer appears.
- **FR-007**: Once the pause-collapse animation finishes settling, the visualizer MUST cease periodic animation updates and stop active audio monitoring until playback resumes or another animation requires redraws (zero idle CPU regression).
- **FR-008**: The 6 bars MUST be colored with a vibrant multi-color horizontal gradient sampled from the active track's album artwork (falling back smoothly to a balanced default accent when no artwork is available), crossfading smoothly when artwork changes, enforcing a minimum contrast/luminance floor against the dark island surface, and softly dimming in tone when paused.
- **FR-009**: The upgraded 6-bar Classic Bars behavior MUST apply consistently across the collapsed media pill, the expanded media player, and the Lyrics tab visualizer (scaling bar thickness and spacing proportionally rather than adding or removing bars), omitting the domino-ripple track-change collapse on Classic Bars in favor of continuous audio-driven motion with smooth artwork-gradient crossfading across track changes, while preserving privacy indicator spacing and fullscreen/exclusion hiding.
- **FR-010**: Existing alternative audio visualizer styles (Peak Matrix, Plasma Thread, Pulse Orb)—including their own track-change animations—and existing user settings compatibility MUST remain intact with no breaking changes to user preferences or mod identity.

### Key Entities

- **Classic Bars Audio Visualizer**: The fixed 6-bar rounded-capsule visualizer (proportionally scaled in thickness and spacing on wider surfaces) rendered with a smooth multi-color horizontal gradient sampled from active album artwork alongside media playback on the collapsed media pill, expanded media player, and Lyrics tab.
- **Per-Bar Motion State**: The continuous visual state of each individual bar (current height, motion momentum, resting dot baseline, and energy-linked brightness) that evolves smoothly between audio updates.
- **Frequency Band Energy Profile**: The real-time, left-to-right perceptual energy distribution across 6 musical frequency regions (low bass/kick on the left, midrange vocals/melody in the center, and compensated treble/hi-hats on the right) derived from active system playback audio.
- **Playback Visual State**: The active visual lifecycle of the visualizer (actively playing, settling into pause, settled at rest, or hidden/suspended) governing both motion targets and idle power suspension.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: During active playback of music containing distinct bass, vocal, and percussion elements, drum kicks visibly punch the leftmost bars while vocals and treble independently animate the middle and rightmost bars (with clear, balanced activity on the right-side bars rather than flat stubs or uniform stair-stepped copies), verified across at least 3 distinct genres (quiet acoustic, vocal pop, and bass-heavy electronic).
- **SC-002**: Frame-to-frame bar motion exhibits zero visible teleporting or periodic stair-step stutter across both 60 Hz and high-refresh-rate (120 Hz+) displays, achieving perceived fluidity comparable to Apple's native Dynamic Island waveform.
- **SC-003**: Play-to-pause and pause-to-play transitions complete smoothly in under 0.5 seconds with exactly 6 bars morphing continuously into 6 resting dots (100% bar-count and horizontal-position continuity, zero abrupt jumps or mismatched dot counts) across the collapsed media pill, expanded media player, and Lyrics tab.
- **SC-004**: Within 1 second after playback is paused and the collapse transition settles, ongoing visualizer redraws and audio-capture activity drop to 0% (zero idle CPU regression).
- **SC-005**: On quiet tracks and loud tracks alike, active bars span at least 50% of their visual height range during normal musical peaks while returning to clean circular dots within 0.5 seconds of complete silence.
- **SC-006**: Across dark, vibrant, and pale album covers (and tracks without artwork), the 6-bar horizontal gradient reflects the active cover's color palette, crossfades smoothly between tracks, remains clearly legible against the dark island backdrop with zero invisible or clipped bars, and dims softly upon pause.

## Assumptions

- This specification upgrades the default Classic Bars visualizer style across all surfaces that render it (collapsed media pill, expanded media player, and Lyrics tab); other selectable visualizer styles remain unchanged.
- The Classic Bars visualizer displays exactly 6 bars across all three surfaces (collapsed media pill, expanded media player, and Lyrics tab), scaling bar thickness and spacing proportionally on wider surfaces; paused resting states always show the matching 6 circular dots.
- Live audio reactivity relies on active system playback audio while media is playing and visible; when hidden (fullscreen, excluded apps, manual hide, or Strip mode) or paused and settled, audio monitoring remains off.
- Exact internal numeric tuning parameters from Apple's proprietary iOS software are not publicly distributed; Apple-grade behavior is specified through observable perceptual, physical, and visual outcomes rather than proprietary constants.
