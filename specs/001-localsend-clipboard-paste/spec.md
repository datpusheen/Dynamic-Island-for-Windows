# Feature Specification: LocalSend DropZone Clipboard Paste

**Feature Branch**: `001-localsend-clipboard-paste`

**Created**: 2026-12-23

**Status**: Draft

**Input**: User description: "Khi LocalSend đang mở ở DropZone và con trỏ chuột nằm trong vùng đảo, nhấn Ctrl+V sẽ dán nội dung clipboard (file/folder và text) vào LocalSend để chọn thiết bị gửi, đồng thời chặn Ctrl+V không lọt xuống app nền phía dưới"

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Paste Copied Files or Folders into LocalSend DropZone (Priority: P1)

A user copies one or more files or folders anywhere on their computer, opens the LocalSend drop zone on the Dynamic Island, hovers the mouse cursor inside the island area, and presses `Ctrl+V`. The island immediately stages those files and folders for LocalSend transfer and transitions directly to the nearby-device picker, while preventing the paste keystroke from reaching whatever application is focused underneath.

**Why this priority**: Sending copied files and folders without manually arranging windows side-by-side for drag-and-drop is the primary ergonomic gain of this feature.

**Independent Test**: Can be fully tested by copying one or more files or folders, opening the LocalSend drop zone, positioning the cursor inside the island while a text editor or file manager remains focused behind it, pressing `Ctrl+V`, and verifying that the device picker opens with the copied items staged and the underlying app receives nothing.

**Acceptance Scenarios**:

1. **Given** one or more files are copied to the clipboard, LocalSend is open in the drop zone state, and the mouse cursor is inside the island bounds, **When** the user presses `Ctrl+V`, **Then** the copied files are staged for LocalSend transfer and the island transitions smoothly to the device picker.
2. **Given** one or more folders (including nested files) are copied to the clipboard, LocalSend is open in the drop zone state, and the mouse cursor is inside the island bounds, **When** the user presses `Ctrl+V`, **Then** all eligible files within the copied folders are collected and staged identically to dragging and dropping those folders onto the drop zone, and the island transitions to the device picker.
3. **Given** an editable application (such as a chat window or text editor) is focused behind the island, LocalSend is open in the drop zone state, and the mouse cursor is inside the island bounds, **When** the user presses `Ctrl+V`, **Then** the paste action is consumed by LocalSend and nothing is pasted into the focused background application.

---

### User Story 2 - Paste Copied Text into LocalSend DropZone (Priority: P1)

A user copies text or a link to the clipboard, opens the LocalSend drop zone, hovers the mouse cursor inside the island area, and presses `Ctrl+V`. The island stages the copied text as a LocalSend text transfer and transitions to the device picker without leaking the paste command to the background application.

**Why this priority**: The user explicitly requested both file/folder and text pasting so quick text snippets and URLs can be sent to nearby devices as effortlessly as files.

**Independent Test**: Can be fully tested by copying a text snippet, hovering over the open LocalSend drop zone while a text editor has cursor focus underneath, pressing `Ctrl+V`, and verifying the device picker opens ready to send the text while the text editor remains unchanged.

**Acceptance Scenarios**:

1. **Given** non-empty plain text is on the clipboard (and no files are on the clipboard), LocalSend is open in the drop zone state, and the mouse cursor is inside the island bounds, **When** the user presses `Ctrl+V`, **Then** the text is staged as a LocalSend text message and the island transitions to the device picker.
2. **Given** both files and text representations exist on the clipboard simultaneously, LocalSend is open in the drop zone state, and the mouse cursor is inside the island bounds, **When** the user presses `Ctrl+V`, **Then** files and folders take priority over plain text.
3. **Given** an editable application is focused behind the island, **When** the user hovers inside the LocalSend drop zone and presses `Ctrl+V` with text on the clipboard, **Then** the background application does not receive the pasted text.

---

### User Story 3 - Safe Pass-Through Outside DropZone Context (Priority: P2)

Whenever the user presses `Ctrl+V` while the cursor is outside the LocalSend drop zone, or while LocalSend is closed, hidden, suppressed by fullscreen or app exclusions, or in another LocalSend stage (such as device picker, PIN entry, incoming prompt, or active transfer), normal system paste behavior proceeds completely unimpeded.

**Why this priority**: Global paste interception that fires at the wrong time would break everyday desktop workflows and PIN input; strict contextual gating is essential for daily usability and zero idle overhead.

**Independent Test**: Can be fully tested by pressing `Ctrl+V` in a background editor in each non-qualifying state (cursor outside island, LocalSend closed, LocalSend in device picker or PIN entry, or island hidden in fullscreen) and verifying normal paste works every time.

**Acceptance Scenarios**:

1. **Given** LocalSend is open in the drop zone state and the mouse cursor is outside the island bounds, **When** the user presses `Ctrl+V`, **Then** the keystroke is not intercepted and pastes normally into the focused application.
2. **Given** LocalSend is closed or is showing another stage (device picker, PIN prompt, incoming prompt, or transfer progress), **When** the user hovers over the island and presses `Ctrl+V`, **Then** LocalSend does not trigger drop-zone file/text staging and does not swallow normal paste behavior for that stage or underlying app.
3. **Given** the island is hidden by fullscreen auto-hide, an excluded application, or manual hide, **When** the user presses `Ctrl+V` anywhere on screen, **Then** LocalSend does not intercept the keystroke.
4. **Given** the user presses `Ctrl+Alt+V`, `Ctrl+Shift+V`, or `Win+V` while hovering over the drop zone, **When** those modifier combinations are pressed, **Then** LocalSend does not intercept them as a plain `Ctrl+V` paste.

---

### Edge Cases

- **Empty or unsupported clipboard**: When the clipboard is empty, contains only whitespace text, or contains only unsupported data (such as an image-only bitmap without file paths or text), pressing `Ctrl+V` while hovering over the drop zone is still safely handled without crashing or opening an empty device picker; the island displays brief, clear feedback (e.g., informing the user that nothing sendable was found on the clipboard) and remains in the drop zone or recovers cleanly.
- **Missing, deleted, or inaccessible copied files**: When a copied file path on the clipboard no longer exists on disk or cannot be read (or a copied folder is empty), LocalSend reports a clear failure/empty message consistent with drag-and-drop behavior instead of staging an invalid transfer.
- **Clipboard locked by another application**: If the system clipboard is temporarily busy when `Ctrl+V` is pressed, the system briefly retries reading the clipboard before failing gracefully without freezing desktop input.
- **Repeated or held `Ctrl+V` keystrokes**: Holding `Ctrl+V` (key auto-repeat) while hovering over the drop zone triggers at most one paste transition and does not double-stage or re-trigger once the island leaves the drop zone.
- **Drop zone visual hint**: The LocalSend drop zone prompt text communicates that users can either drop or paste items (e.g., mentioning drop or `Ctrl+V`) while keeping the concentric pill layout clean and balanced.
- **Zero idle resource overhead**: When the LocalSend drop zone is not active, no paste-interception listener remains running for this feature, preserving zero idle CPU impact.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: System MUST detect `Ctrl+V` (with Control pressed and without Alt, Shift, or Windows key modifiers) only when LocalSend is visible in the drop zone state and the mouse cursor is positioned inside the rendered island bounds.
- **FR-002**: When a qualifying `Ctrl+V` occurs inside the LocalSend drop zone, the system MUST consume the keystroke so the currently focused background application does not receive the paste event.
- **FR-003**: When a qualifying `Ctrl+V` occurs, the system MUST inspect the system clipboard in priority order: copied files/folders first, and non-empty plain text second.
- **FR-004**: When copied files or folders are present on the clipboard, the system MUST collect and stage them using the same validation, folder traversal, size/count rules, and transition to the device picker as dragging and dropping those items onto the LocalSend drop zone.
- **FR-005**: When no copied files or folders are present and non-empty plain text is on the clipboard, the system MUST stage the text as a LocalSend text payload and transition smoothly to the device picker, identical to dropping text onto the drop zone.
- **FR-006**: When the clipboard contains no sendable files, folders, or non-whitespace text (or copied paths are invalid/empty), the system MUST NOT open an empty device picker and MUST present brief, understandable feedback without disrupting the user.
- **FR-007**: System MUST NOT intercept `Ctrl+V` when the mouse cursor is outside the island bounds, when LocalSend is not in the drop zone state, when the LocalSend module is disabled, or when the island is hidden by manual hide, fullscreen auto-hide, or application exclusions.
- **FR-008**: System MUST ignore key auto-repeat events for a held `Ctrl+V` so a single hold does not trigger duplicate paste operations.
- **FR-009**: System MUST handle temporary clipboard contention cleanly without blocking or stalling desktop keyboard responsiveness.
- **FR-010**: System MUST activate clipboard-paste interception only while the LocalSend drop zone is open and deactivate it immediately upon leaving the drop zone, preserving zero additional idle CPU usage when LocalSend is not in the drop zone.
- **FR-011**: System MUST preserve all existing LocalSend drag-and-drop workflows, File Tray paste behavior, fullscreen/exclusion rules, smooth island transition animations, and mod identity without regression.
- **FR-012**: The LocalSend drop zone subtitle text SHOULD concisely indicate both drag-and-drop and `Ctrl+V` paste availability in English without overflowing or unbalancing the pill layout.

### Key Entities *(include if feature involves data)*

- **Clipboard Transfer Payload**: The staged content extracted from the system clipboard on a qualifying paste — either a list of one or more local file/folder entries or a single non-empty text message — normalized into the same transfer payload structure used by LocalSend drag-and-drop.
- **DropZone Paste Gate**: The live contextual condition determining whether `Ctrl+V` is owned by LocalSend (LocalSend module enabled, island visible and not fullscreen/excluded/hidden, LocalSend in DropZone state, and pointer coordinates within the visible island bounds).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: 100% of qualifying `Ctrl+V` actions inside the LocalSend drop zone with copied files, folders, or non-empty text transition to the device picker within 150 ms of key press.
- **SC-002**: 0% of qualifying `Ctrl+V` actions leak pasted content into a focused background application (text editor, chat app, or file manager).
- **SC-003**: 100% of `Ctrl+V` actions performed outside the island bounds, while LocalSend is closed, in another LocalSend stage, or while hidden/fullscreen pass through normally to the focused application.
- **SC-004**: 0% measurable increase in idle CPU usage when the LocalSend drop zone is not open.
- **SC-005**: End-to-end delivery of pasted files, folders, and text to a nearby LocalSend peer succeeds with identical reliability and animation smoothness as drag-and-drop transfers.

## Assumptions

- **Scope boundary for clipboard types**: This feature covers copied files/folders and plain text as explicitly requested; clipboard-only bitmap images (screenshots without a file on disk) are out of scope for v1 unless requested later.
- **Priority rule**: When the clipboard simultaneously contains file references and text representations, files/folders take priority over text, matching standard desktop and File Tray conventions.
- **Modifier exclusivity**: Only plain `Ctrl+V` triggers drop-zone paste; modified combinations (`Ctrl+Shift+V`, `Ctrl+Alt+V`, `Win+V`) remain untouched for the OS and other apps.
- **Language convention**: All UI text, copy, and feedback strings are written in English, consistent with the rest of the application.
- **Existing LocalSend foundation**: The existing LocalSend drop staging, device picker, transfer engine, and smooth spring transitions are reused directly once clipboard content is extracted.
