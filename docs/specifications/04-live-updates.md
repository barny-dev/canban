# canban — 04: Live updates and concurrent editing

Status: proposed implementation specification · 2026-12-26
Source: [design.md](design.md), sections 5–8, 11, 13. Requires [01](01-database.md), [02](02-daemon-cli.md), [03](03-tui.md).


> Planned stage: commands, examples, interfaces and acceptance scenarios describe future behavior, not a currently available product.

## 1. Goal

Every successful mutation from any interface becomes observable in connected views without polling. Provide an ordered event stream, explicit loss detection, race-free snapshot/subscription handshake, and guarded edits. Keep single durable transaction sequence from 01. This is notification of committed state, not an authoritative event store or persistent message broker.

## 2. Event contract

Exactly one logical event per effective committed transaction; no event for rejected or no-op operations. Sequence is the database-wide durable commit sequence; unchanged after restart. Each event envelope is {"event":"transaction.committed","sequence":1249,"data":{"changes":[...]}}. Each change includes entity type, action put/delete, board_id, card_id where applicable, and revision if put. Changes are the final keys affected by the transaction (including counter increment, relocated or rebalanced cards). Include complete resulting entity images when total serialized event fits 1 MiB; otherwise send {"event":"transaction.committed","sequence":1249,"data":{"refresh_required":true}}. No multiple independently sequenced events for one transaction. Source example card.updated is an illustrative specialized notification; the canonical transaction envelope avoids ambiguity for multi-entity updates. No sensitive fields in logs; local clients may receive descriptions because they already have database access.

All subscribers receive all sequence numbers (v1 single-user, no board filters on stream). Client may ignore irrelevant changes only AFTER advancing/checking sequence. For HTTP events same global contract; for CLI watch optional presentation filter must still track all sequences. Max 1 MiB event payload separate from general frame bound. Event delivered after store flush and successful in-memory publication, never before. Service forwards completions in worker's commit order; event and correlated response may arrive in either order (clients deduplicate by sequence, not request ID). No promise of exactly-once presentation across reconnects; don't replay user writes.

## 3. Subscribe and snapshot without a race

Advertise "events.v1" handshake capability. IPC methods:
- events.subscribe params {} -> result {subscription_id, database_id, daemon_instance_id, sequence:S}.
- events.unsubscribe params {subscription_id} -> result success.
One active subscription per connection. Subscribe enters same FIFO worker queue as reads/writes. Worker reports barrier sequence S when it reaches request. Event loop processes worker completions in FIFO order, installs connection subscription and queues subscribe response before any event with sequence>S. A subscriber receives every later transaction, no events <=S; unsubscribe barrier stops future enqueues. If queue/stream overflow, close connection, not silent drop. Event connection may also issue queries or use a separate query connection. No replay cursor or retained ring in first version: reconnect always takes fresh snapshot. Persisted journal is not a consumer replay API.

Client sync algorithm:
1. Connect/hello; compare database_id and daemon_instance_id. A changed identity invalidates all cached state. Start subscription; buffer later events in bounded queue (e.g. 1024 events or 8 MiB).
2. Fetch board.get and card.list pages (or board.list for switcher), with common observed sequence Q>=S; use at_sequence for all subsequent pages; on conflict retry whole snapshot, within bounded budget. To ensure metadata and first page match, require at_sequence=Q on first card.list; board.get/board.list provide sequence. Stage 04 also adds at_sequence to board.get as needed. Snapshot consists of consistent metadata + cards; do not display partially collected pages.
3. Drop buffered events <=Q (already included in reads); apply Q+1, Q+2, … in order. If a sequence is missing, duplicate inconsistent, buffer limit exceeded, or refresh_required, discard snapshot and restart from fresh subscription. A duplicate <=last_sequence after snapshot may be ignored; same connection expected contiguous. Update selected board from complete final transaction atomically (apply all puts/deletes together; derive ordering only after batch). Unrelated transactions advance sequence but don't change board content.
4. Transition from syncing to live; drain buffer and route subsequent events through same apply function. No race between snapshot install and event handling because client event loop serializes both. On board switch use a new snapshot while maintaining sequence buffer; simplest implementation unsubscribe/re-subscribe. If repeated write contention prevents a consistent paginated snapshot, show explicit syncing/stale state and retry backoff instead of spinning.
5. On reconnect (EOF, timeout, protocol error, daemon restart), discard buffered data, mark stale, subscribe and fetch full snapshot. Keep selected IDs if still available. No writes while stale. For a commit response with sequence ahead of the applied stream, leave pending until applied sequence reaches result.sequence or trigger refresh; do not insert result and later double-apply event.

Store worker owns state; event loop owns subscriber registry and output; no event publishing under store locks. Bound buffering at daemon per-client output cap from 02; slow client disconnect does not block commits. Client timers detect disconnected/dead peers; optional heartbeat via daemon.status or protocol ping/pong (not sequence-bearing); no heartbeat increments sequence. Use monotonic time for retry and timeouts.

## 4. Concurrent edits

Guard card update/move/delete by card expected_revision; guard column/label/board configuration by board expected_revision. TUI sends original observed revision, including editor sessions. CLI interactive edit and destructive confirmation read and guard target; direct scripting commands can explicitly provide --expected-revision N, optional as in 02. API and MCP will expose guards. Store compare-and-mutate in same serialized planning step. Conflict includes actual and expected revision; never automatically overwrite. Stale anchor missing or moved out of target column => not_found/invalid_argument or conflict with details. Anchor position resolved against current state; unrelated card changes need not reject a valid target edit. If user needs board-wide snapshot guard, optional at_sequence for queries only; no global write precondition added in v1.

When external edit touches open card, keep local draft, show remote change state with latest revision. User may reload, cancel, or reapply explicitly against new revision after inspecting current state. If deleted, preserve draft and close edit only with acknowledgement; don't recreate automatically. Board deletion invalidates view and opens switcher. Changes to filters recompute from committed state, not mutable selection indexes.

## 5. CLI watch and usability

`canban card watch --json [--board/--column/--label]`: subscribe, output one NDJSON initial snapshot marker (sequence, database_id, data subject to bounded pages; emit per-page records and snapshot_end for large sets), then event objects. A lost connection emits explicit resync marker and new snapshot, or exits nonzero with --no-reconnect. stdout only data, stderr diagnostics. Sequence tracking always global even if output filtered; emit sequence-only marker for irrelevant transactions so consumer detects gaps, do not claim remote filtering. Human watch optional concise lines. Interrupt exits cleanly and closes subscription. Document stream shape in fixtures and stage 07 docs.

## 6. Implementation and acceptance

1. Event serialization from 01 commit result; tests for one event per transaction, rebalances/cascades/no-op, oversized refresh marker.
2. FIFO barrier and event loop subscription registry, backpressure, teardown, protocol capability negotiation. Test write before/during/after subscribe and concurrent clients.
3. Shared client snapshot/buffer state machine; test events during paging, gap/duplicate, restart with same sequence, daemon/database identity changes, slow queue and refresh marker.
4. Wire TUI selection/draft/conflict behavior and CLI watch, integrate concurrent CLI mutations. Tests for two editors at same revision, stale column/WIP, board deletion, lost mutation response, reconnect.
5. Stress 4+ clients making hundreds of edits while one reader deliberately stalls; no global blockage, all healthy subscribers reach store sequence, stale readers explicitly refresh. Reopen after kill and verify durable sequence; no false committed notification.

Exit: CLI/TUI converge on daemon state under interleaved writes, loss is detected and recoverable, guarded edits never silently overwrite, slow peers cannot block the writer. Replay history, persistent subscribers and filtered server-side streams are deferred.
