# canban — 05: MCP integration

Status: proposed implementation specification · 2026-12-26
Source: [design.md](design.md), section 9 and roadmap. Requires [02](02-daemon-cli.md) and [04](04-live-updates.md). This is an adapter, not a second database or agent runtime.


> Planned stage: commands, examples, interfaces and acceptance scenarios describe future behavior, not a currently available product.

## 1. Deliverable

`canban mcp [--read-only] [--allow-board BOARD ...]` starts a Model Context Protocol server over stdio, using the existing local client to talk to canband for the selected data root. No HTTP listener, user prompts, terminal modes, agent orchestration, embeddings or custom authentication in the adapter. MCP host supplies process environment. Reserve stdout exclusively for protocol messages, diagnostics stderr; handle EOF, SIGINT, broken pipe and child shutdown without stopping shared daemon. Follow common auto-start policy unless --no-autostart.

Implement in src/mcp/{server,transport,tools,schemas,policy}. Use yyjson; reuse shared request/value types and dispatch client. Pin an officially documented compatible MCP protocol revision when implementing (record exact version and test with real SDK/client; do not hardcode a guessed future version in this proposal). Support initialize handshake, initialized notification, ping, tools/list and tools/call; advertise tools capability only, no resources/prompts/subscriptions or tool-list-changed unless implemented. JSON-RPC 2.0 IDs strings or numbers, correlate correctly; notifications no response; handle unsupported methods with standard method-not-found and parse/invalid request/invalid params errors as appropriate. MCP initialization negotiation and transport framing follow selected revision: stdio one JSON-RPC message per newline, UTF-8, no literal embedded newlines in messages. Bound incoming lines and outstanding calls (4 MiB and 8 calls), gracefully reject excessive/malformed input. No stdout banners, pretty-printing or logs.

## 2. Tools and schemas

Each tools/list descriptor has stable snake_case name, clear description, JSON Schema object with required fields, additionalProperties:false, bounds and enum from 01. Expose result as plain structured DTO serialized into text content; if negotiated version supports structuredContent, return matching structuredContent plus JSON text fallback and outputSchema. No hidden prompt instructions or arbitrary command execution. All tool args validated, authorization checked, then mapped to the same daemon operation. Never forward arbitrary RPC method names.

| MCP name | Daemon method | Arguments and behavior |
|---|---|---|
| list_boards | board.list | limit, offset, optional at_sequence; only allowlisted boards, deterministic paging |
| get_board | board.get | board (ID or prefix), result metadata and sequence |
| list_cards | card.list | board required for allowlist, optional column, label, assignee, search, limit, offset, at_sequence |
| get_card | card.get | card (ID or PREFIX-number) |
| create_card | card.create | board, title; optional column, description, labels, assignee, priority, due_date, checklist |
| update_card | card.update | card, expected_revision required, patch (title/description/labels/assignee/priority/due_date/checklist); no column/order here |
| move_card | card.move | card, expected_revision required, column or before/after anchor; same validation as 02 |
| delete_card | card.delete | card, expected_revision required, explicit confirm:true; irreversible |

All card reads include IDs, references, revisions and sequence. List default 100 max 1000, advise smaller pages for large descriptions; include next_offset, at_sequence guidance. Do not silently truncate descriptions. Patch omits unchanged fields, null clears nullable values. Create has no revision guard; duplicate requests may create duplicates; client must check resulting board after ambiguous response. MCP tool descriptions instruct caller to fetch revision before editing and reload on conflict; no implicit force or automatic overwrite. No tool for managing daemon, filesystem paths, remote access or arbitrary HTTP requests.

## 3. Policy boundary

Default full local card access consistent with CLI. --read-only only advertises read tools and refuses calls to mutations even if manually invoked. --allow-board accepts repeatable ID/prefix, resolves to immutable IDs at initialization via local IPC, invalid selector is fatal configuration error; unset = all boards. List boards filters before pagination (enumerate allowed IDs/get each or service-side allowed-ID filter; use one observed sequence, bounded retries). list_cards with restriction requires board parameter; for get/move/update/delete resolve card's authoritative board before allowing call. Cards never move across boards, ID immutable, no ID reuse while present; send resolved immutable card ID with guard. Before/after anchor must belong to same board; daemon enforces. Missing/unauthorized object returned as not_found to reduce leakage. Do not forward descriptions or actual revision of denied entities. If allowlisted board removed, permission does not automatically transfer to another board with same prefix. Scope is adapter configuration, not security isolation against a process with local IPC privileges; communicate this explicitly. Do not implement server-side multi-user roles.

## 4. Error handling and lifecycle

A valid tools/call with domain failure returns tool error (isError:true) with stable code, safe message and conflict details from service; JSON-RPC errors reserved for malformed/unknown protocol operations, not ordinary domain conflicts. Distinguish invalid inputs, daemon unavailable, conflict, WIP and outcome_unknown. Transport errors after write submission: do not retry mutations; tell host to read current state before further action. Reconnect read-only requests when safe, with explicitly bounded timeout; no indefinite hangs. Cancel outstanding reads on host cancellation where practical; an admitted mutation may still finish, so cancellation is not rollback. Drain or abandon pending replies on EOF without hanging daemon; close IPC client. Never claim not applied after a possible commit.

Example host config uses command absolute path or PATH-resolved canban with args ["--data-dir","/path/to/tasks","mcp","--read-only","--allow-board","CDB"]; no secrets required for local stdio.

## 5. Tests and implementation plan

1. Validate transport/handshake against pinned MCP spec, test JSON-RPC errors, IDs, multiple messages, notifications, line bounds, stdout purity.
2. Tool descriptors and schemas from shared contract; golden tools/list and calls, required revision and confirm, patch/null/date validators.
3. Adapter against mock IPC and real daemon; cover all tools, errors, pagination and no daemon/start failure.
4. Read-only and allowlist tests: bypass tool discovery, arbitrary board/card IDs, mixed-case prefix, board deletion/recreation, disallowed anchor, paged list filtering and no error detail leakage.
5. End-to-end subprocess with MCP SDK or inspector, create a card, move with revision, update, conflict, delete; verify simultaneous TUI/CLI subscriber sees events. Interrupt during mutation and confirm no auto-replay.
6. Cross-platform stdio tests (Windows binary mode/newline, Unicode paths), resource cleanup and logs.

Exit: an MCP host can discover, read and safely modify tasks through canband using documented tools; read-only/allowlist honored on calls, structured output and protocol streams stable. Remote MCP transports and resources/prompts deferred.
