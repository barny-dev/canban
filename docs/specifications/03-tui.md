# canban — 03: Terminal UI

Status: proposed implementation specification · 2026-12-26
Source: [design.md](design.md), sections 1, 11–13. Requires [02 daemon/CLI](02-daemon-cli.md). Live updates arrive in [04](04-live-updates.md); design refresh path now.


> Planned stage: commands, examples, interfaces and acceptance scenarios describe future behavior, not a currently available product.

## 1. Deliverable and implementation shape

`canban` with no arguments, or `canban tui [--board ...]`, opens a keyboard-first full-screen board client. Uses cb_client and the common command contract; never reads store files. C11 custom lightweight renderer with ANSI/VT sequences and platform input/mode adapters, not a second application toolkit. Validate Windows Console/Terminal support early (VT processing, input, resize, UTF-8 output); if unsupported restore terminal and give useful CLI alternative. No mouse, rich Markdown layout, plugins, complex drag-and-drop or animations required.

Modules: src/tui/{app,model,layout,render,input,board_view,card_view,board_switcher,search,dialog,editor}. Platform functions enter/leave raw alternate screen, input event abstraction, terminal dimensions/resize, external editor. Pure renderer outputs a cell grid of codepoint/grapheme, width, attributes; terminal writer diffs old/new frames or redraws on resize. Keep model/view state separate from drawing and networking. Use one event loop for IPC, input, resize, repaint scheduling; no blocking request on UI thread. Editor subprocess is deliberately modal.

## 2. State and navigation

State: daemon connection/health, selected board ID, board metadata, loaded cards keyed by immutable IDs, global observed sequence, selected column and card ID, scroll origin per column, active view, pending operation, filter/search, status message. Derive sorted cards by position, not arrival order. Save remembered board via same config as CLI. Start with board preference if valid, otherwise board switcher; if none, show create-board action. Query board metadata + paged cards using a common sequence in stage 02; retry bounded on conflict. No stale result for a previous board selection may overwrite new board (request generation IDs).

Board view: header board name/prefix and connection state; horizontally arranged column panels with name, count and WIP indicator; each card shows ref and one/two wrapped title lines, optionally compact labels. Keep selection visible horizontally and vertically. Independent scroll per column; left/right select column and closest previous vertical index; up/down move card; empty columns selectable. Use color optionally but selection has noncolor marker/attribute. At small width (<60 columns proposed), show selected column full width with neighboring navigation; at height <8 show resize prompt and quit binding. Do not hardcode three columns.

Card view: title/ref, column, labels, assignee, priority, due date, checklist, plain Markdown text and scrolling. Title/metadata editing via small modal text fields; description via external editor. Board switcher lists boards, prefix, search and create. Search view text/label/assignee filters board or all boards; show board and column context, select result to open card. Empty and no-result states explicit; do not render unbounded lists. Board operations include create/rename/delete, add/rename/move/delete columns, set WIP, label definitions, switch board (confirm destructive operations with scope).

## 3. Keymap

- h/l or left/right: columns; j/k or down/up: cards; PgUp/PgDn scroll; Home/End jump first/last; Enter opens card; Esc back/cancel.
- n create card in selected column; e edit open card title/metadata; E edit description; m choose destination column; J/K reorder card one place (before/after adjacent ID); d delete with confirmation; x toggle selected checklist item in card view.
- b board switcher; B board settings; c column actions; / search/filter; r refresh; ? help; q quit or close current modal. Ctrl-C clean exit unless editor owns terminal.
- In text input mode normal characters never invoke board shortcuts; Esc cancels unsaved input, Enter confirms. Tab moves fields; Backspace edits by grapheme. Do not bind terminal escape sequence prefixes directly without timeout; parse common arrows and modifiers, bound escape buffer, use distinct Ctrl-C event.

## 4. Mutations and editor

Use expected_revision observed at start of edit or selection. Stage 03 may support guard even before live subscription (server already validates). Resolve actions by immutable IDs, not filtered index. Move across columns via destination picker (show WIP capacity); reorder in filtered view disabled unless all cards visible to avoid hidden anchor surprises. Create sends title plus selected column; default required prefix prompts board creation. On submit show pending and disable repeated mutation of same target; do not optimistically write authoritative local state. On success refresh affected board or entire query, retain selection by ID; on error preserve modal text and display actionable message, especially conflicts (reload latest and let user compare/reapply explicitly), WIP, disconnected, and outcome_unknown. No automatic replay. On removed selection choose nearest surviving card or empty column.

External editor: create secure per-user temporary file, write UTF-8 Markdown; temporarily restore cooked terminal and leave alternate screen before spawning editor with argv, no shell evaluation of text/paths. Parse configured editor command using documented quoting rules or separate argv config; platform default when none. Re-enter terminal and force redraw even if editor fails. Successful unchanged content -> discard temp; changed content -> submit patch with original card revision, not refreshed revision. Validate size/encoding; on nonzero exit keep draft if changed and report path; on conflict, disconnect or ambiguous outcome preserve draft for recovery. On successful confirmed save delete temp. Protect file permissions and avoid logging content. Changes from another client during editor are discovered on refresh; stage 04 handles live subscription reconnection.

## 5. Terminal correctness

POSIX termios and signal/resize handling; Windows console mode and UTF-16/UTF-8 conversion. Always restore original modes, cursor visibility, alternate screen and mouse/paste mode on normal exit/error/handled termination. Hard kill cannot guarantee cleanup; document reset. Respect NO_COLOR, TERM=dumb (explain unsupported fullscreen). Escape untrusted fields: render terminal control sequences as visible safe replacements, never emit title OSC, ANSI embedded in cards or clipboard escapes. Width computation via tested Unicode width library/implementation (combining marks, wide glyphs, emoji clusters, ambiguous width default 1); crop on valid grapheme/cell boundaries. Use safe fallback replacement for non-renderable characters. Layout pure function against dimensions; no negative widths or indexes. Limit screen allocations and resize storms; repaint only changed view/model, coalesce input bursts (~16ms). Terminal input EOF exits cleanly.

## 6. Refresh and reconnect

Stage 03 queries on entry, board switch, manual r and successful local mutation; no claim of automatic live updates yet. Pending queries time out with disconnected indicator. Read-only stale view may remain visible, clearly marked; prohibit mutation until reconnected and refreshed. Reconnect backoff 250ms→5s with explicit retry; never launch another daemon if uncertain identity/root. Stage 04 replaces refresh-only path with subscriptions but uses same fetch/apply interface and selection logic.

## 7. Implementation order and acceptance

1. Prototype terminal enter/restore, key decode, resize and Unicode on Linux/macOS/Windows; choose rendering dependency only if necessary.
2. Pure cell-grid renderer and layout golden fixtures (wide/narrow, no cards, many columns, long/Unicode titles, monochrome, malicious escape text); key mapping unit tests.
3. Board selection and asynchronous queries, navigation/scroll/empty states, then card and search views.
4. Dialogs and commands (CRUD, ordering, board/column/label settings), preserve selection; error/conflict fixtures.
5. Editor handoff and secure draft handling; stub editor integration tests (success, unchanged, nonzero, conflict, special paths).
6. PTY/console end-to-end tests, terminal restoration, resize, expected_revision and disconnect; manual smoke keyboard flows on all three OSes.

Exit: all essential board/card interactions usable without mouse, board data accurate after refresh/restart, small screens and Unicode don't corrupt layout, terminal restored, editor round-trip works, no direct filesystem database access. Live concurrent updates explicitly excluded until 04.
