# canban — 02: Daemon and CLI

Status: proposed implementation specification · 2026-12-26
Source: [design.md](design.md), sections 6–8, 12–13. Requires [01 database](01-database.md). Defines the common contract used by stages 03–06.


> Planned stage: commands, examples, interfaces and acceptance scenarios describe future behavior, not a currently available product.

## 1. Deliverable

Build `canband` and `canban` from C11 with libuv and yyjson. A CLI command starts or connects to a local daemon, invokes a shared query/command, prints a result and exits. No production client links a writable database implementation. Keep the IPC protocol stable within major version 1. TUI, subscriptions, MCP and HTTP are delivered later; reserve interfaces now, not stub fake capabilities.

## 2. Modules and concurrency

`src/service/{command,query,events}.c`, `src/protocol/{frame,json,schema}.c`, `src/daemon/{main,connection,dispatch,lifecycle}.c`, `src/client/{connect,request}.c`, `src/cli/{args,commands,output}.c`, platform adapters. Use cb_domain for value types/validation helpers, cb_store only in daemon. A single libuv event-loop thread owns listeners, connection objects, framing, timers and writes; no blocking filesystem or terminal calls there.

One dedicated store worker owns the thread-affine store from 01. FIFO work queue carries validated commands and queries, with copied parameters and response channel; completion goes to loop via async notification. **Initial refinement to source concurrency diagram:** queue both reads and mutations through worker (reads are memory-only), preserving a single consistent read/commit order without cross-thread access. This may delay reads during fsync/checkpoint; measure first, only introduce immutable published snapshots if needed. No per-board locks, thread-per-client or generic scheduler. Checkpoint runs in worker; timer submits low-priority due checkpoint without endlessly duplicating tasks. Each committed result carries effects for later event publication. No network object pointers accessed by worker, use connection IDs/generation to avoid use-after-free.

Cap queued operations globally at 128 and per connection at 8, max 64 clients; return busy rather than blocking loop. Max frame payload 4 MiB; oversized responses return too_large, with bounded list page support. One completed operation may outlive disconnected caller; do not cancel once admitted. Store poison triggers a clear unhealthy state and graceful shutdown/reopen, not transparent mutation retry.

## 3. Lifecycle, config, security

Defaults: Linux XDG_DATA_HOME/canban (fallback ~/.local/share/canban), macOS ~/Library/Application Support/canban, Windows %LOCALAPPDATA%/canban. Config directory separate (XDG_CONFIG_HOME/canban or native user config); per data-root selection includes canonical path and board preference. Resolve explicit `--data-dir`, then CANBAN_DATA_DIR, then default on both binaries. `canban --data-dir ROOT ...` selects daemon for that root; all clients use same discovery.

Endpoint derived by hashing normalized canonical absolute data root (SHA-256 truncated to 128 bits), not raw board names; POSIX socket in secure per-user runtime directory (0700, socket 0600; short path or secure fallback), Windows named pipe with current user's SID and restrictive DACL, local only. Verify peer user if supported. Reject endpoints owned by another user, never unlink live socket. OS lock in store is authoritative; PID files are diagnostic only. Store publishes database_id via handshake, client verifies endpoint/root consistency; normalize aliases so they cannot start conflicting owners. Separate roots support separate daemons. Reject insecure root paths/symlinks per 01.

`canband --data-dir ROOT --foreground`: open/recover, listen only after readiness, log to stderr. Stop on SIGINT/SIGTERM or Windows equivalent: stop acceptance, drain admitted writes, flush/checkpoint, close handles and lock, exit nonzero on durability failure. Local management requests daemon.status/daemon.stop only over authenticated local IPC; HTTP/MCP never expose them. Start from CLI with platform process spawn (no shell), redirect detached logs to a bounded rotating log file in state dir (e.g. 3 × 1 MiB); no inherited terminal handles, retry handshake for max 5s with backoff. Concurrent autostarts: whichever acquires lock wins; loser exits, clients reconnect to winning endpoint. Cleanup stale socket only after acquiring lock and verifying ownership. `daemon start|stop|status|logs` explicitly manage; stop/status/logs never autostart, logs read diagnostic log only. Auto start for normal commands and TUI; configurable `--no-autostart`. Do not auto-restart connected daemon after an ambiguous command failure. Logs omit descriptions, tokens and complete request bodies.

## 4. Local protocol v1

TCP is not used for local IPC. Unix-domain stream sockets and Windows named pipes are libuv stream transports. Frame = 4-byte unsigned big-endian payload length (1..4 MiB), then exactly that many UTF-8 bytes containing one JSON object. Accumulate split reads; extract coalesced frames; length bounds checked before allocation; malformed/oversized frames close connection. On writes, hold buffer ownership until callback, cap outgoing queue (8 MiB), close slow peer on overflow. JSON nesting and string lengths bounded; duplicate keys rejected. A valid malformed request gets correlated error where possible; invalid envelope without usable ID closes.

Handshake first: {"id":1,"method":"hello","params":{"protocol_major":1,"protocol_minor":0}} -> result containing protocol_major/minor, database_id, commit_sequence, daemon_instance_id (random per start), capabilities array. Major mismatch returns unsupported_version then closes; minor additions backward compatible. Stage 02 capabilities exclude events. Requests {"id":123,"method":"card.move","params":{...}}; positive safe JSON integer id unique among in-flight requests in connection. Responses exactly id + result OR id + error; errors contain code, message, optional details. A mutation result includes primary entity or deletion ID, sequence, changed boolean; read result includes data and observed sequence. No raw OS error or secret. Out-of-order response delivery allowed; request IDs are correlation, not deduplication. No automatic replay after disconnect. Handshake timeout 5s, ordinary request timeout configurable default 30s; timeout after send is outcome_unknown for mutations.

Canonical methods:
- board.list/get/create/update/delete; board selector id or prefix. create name, prefix, optional description; update patch of name/description/config.
- column.add/update/move/delete: board selector, column ID or exact name, optional expected_revision of board; move before/after column; delete optional relocate_to.
- label.add/update/delete: board + label ID/name, patch; delete explicitly documented cascade; optional expected_revision of board.
- card.list/get/create/update/move/delete. card selector globally unique ID or PREFIX-number; create board, title, optional column (default first), description, labels, assignee, priority, due_date, checklist. update card + patch (omitted unchanged, nullable fields null clears; replace arrays atomically). Move card + optional column and before/after anchor (if omitted column, anchor supplies column, otherwise append in specified column). Delete card + optional expected_revision. Board/column/label changes return board revision; card mutations return card revision; sequence in every result.
- card.list filters board/column/label/assignee/search; board required for column/label name; list supports limit default 100 max 1000, offset, deterministic sort from 01; result data, sequence and next_offset or null. board.list similarly paginated. For a stable multi-page scan pass optional at_sequence; if state changes return conflict and restart. Response too_large can be avoided via smaller page; one card fits frame bounds.
- board.get returns board metadata only; card.get returns complete card. Later stage 04 snapshot uses metadata plus paged cards under one sequence.
- daemon.status/stop only local.

Service resolves selectors at execution time on worker to avoid TOCTOU. Unknown fields rejected (except future explicitly negotiated minor additions), type and length checks centralized; domain is final validator. Every mutation supports expected_revision in stage 02, optional for scripting convenience; stage 04 wires clients to use guards by default. Schema result DTOs use fields identical to 01 images, not ad hoc client formats.

## 5. CLI behavior

Global flags before command: --data-dir PATH, --board BOARD, --json or --tsv (mutually exclusive), --no-autostart, --timeout MS, --help, --version. Human output compact, predictable; JSON stdout only one object per request except streaming stage 04; TSV list includes header and escaped tab/newline/backslash, UTF-8. Errors stderr (JSON error object with --json), stdout empty on failure. Exit codes: 0 success, 2 usage/invalid_argument, 3 not_found, 4 conflict/already_exists/wip_limit, 5 unavailable/busy/io_error, 6 outcome_unknown, 7 corrupt/unsupported_version/internal, 8 too_large/exhausted. Interrupt follows platform conventions. Structured output disables color; non-TTY no prompts.

Commands from source plus board edit/delete, column delete, label list/add/edit/delete, card update flags and list. `board use PREFIX` saves local preferred ID atomically in client config scoped to canonical root; missing/deleted preference gives explicit selection error, no silently switching board. `--board` overrides preference; globally qualified card ref doesn't require a board. Resolve exact names server-side. `card edit REF` reads current details, opens a temporary Markdown file via configured editor ($VISUAL then $EDITOR, platform default, no shell interpolation), submits description and explicitly changed metadata with revision; external editor shared with TUI stage 03. `card update REF --title ... --description-file ...` for script use, options for clear due date/assignee, labels/checklist patch via JSON file/stdin. Do not mix editor and flags. No change -> no request. On conflict preserve edited temp path. Destructive delete commands require explicit --yes in noninteractive mode; interactive confirm only in human TTY mode, never prompt in structured/script output. Board/column cascade needs explicit options. Shortcuts add/list/show/move map same handlers; no args opens TUI once stage 03 present (until then clear not-yet-supported message).

## 6. Implementation and acceptance

1. Build daemon/CLI/client/service targets, parser schemas and frame tests (fragmentation, coalescing, invalid lengths/UTF-8, max sizes).
2. In-process service dispatch against test store; query/mutation response and error fixtures; ensure all methods share one validation path.
3. Worker queue and lifecycle on POSIX then Windows; readiness and root isolation. Integration tests launch fresh daemon and temp root, race two starts, kill/recover, verify lock, stop and no-autostart behavior.
4. CLI commands, output golden tests and exit mapping. Test parallel CLI mutations, duplicate prefix, stale revisions, WIP, failed durability, pagination change, and disconnect after commit. Never claim failure means not applied when outcome is uncertain.
5. Exercise client backpressure, teardown with in-flight work, process leaks, graceful and abrupt stop. Test via subprocess and real IPC; no test writes db files directly except explicit corruption/recovery fixtures.

Exit: CLI can manage boards/columns/labels/cards and scripts reliably on target platforms; daemon owns data throughout; restart retains acknowledged edits; common protocol documented by fixtures and ready for the TUI and later adapters.
