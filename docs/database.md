# Database implementation and integration

The standalone database is a C library, not a daemon or a public service. Its entry points and ownership rules are in [store.h](../include/canban/store.h); typed commands are in [domain_types.h](../include/canban/domain_types.h). The eventual service and clients are not yet implemented.

## Modules and mutation flow

`cb_domain` plans against a supplied view and supplied IDs and time, without filesystem operations. `cb_store` coordinates planning, candidate state, JSON encoding, journal commit, in-memory publication, queries, checkpointing and recovery. `cb_journal` implements framing, reading and writing; `cb_platform` provides the injectable [filesystem interface](../include/canban/fs.h) and, on POSIX, [system adapters](../include/canban/posix.h). See [domain](../src/domain), [store](../src/store), [journal.h](../include/canban/journal.h) and [platform](../src/platform).

A typed mutation is validated, including any expected revision, and deterministically planned. The store prepares candidate state and results before I/O, appends a checksummed journal frame, flushes it, publishes the candidate in memory and returns the sequence and changed entities. A transaction can include multiple image changes atomically. A no-op does not increment sequence or transaction count, although it can service due maintenance. Inputs use stable IDs; resolving human references is a responsibility of the planned service. Domain validation enforces relationships, revisions and WIP limits; queries return owned JSON and sequence. Board lists are sorted by ID. Card lists are sorted by board ID, column order, position and ID, and can filter by board, column, label and assignee or search for a byte substring in title or description (see [query implementation](../src/store/store.c) and [tests](../tests/store/test_query.c)). The implementation may repeat planning when more generated inputs are needed; it does not promise constant-time queries or incremental snapshots.

## Owning a store

Create requires an existing empty root. The filesystem is already rooted there, is caller-owned and must outlive the store; callback contexts in `cb_store_options` must also remain valid. Open/create acquire exclusive ownership. A single thread owns all store calls, including queries and maintenance. Free returned results with `cb_commit_result_free` and `cb_query_result_free`. `cb_store_close` attempts a checkpoint, consumes the store even on error, and attempts writer close and unlock; examine the result.

A successful mutation remains committed even if its `maintenance_status` reports a subsequent maintenance failure. `CB_OUTCOME_UNKNOWN` means a mutation may have committed; do not blindly retransmit it. Close and reopen for recovery and reconcile the outcome. After an error inspect `cb_store_health`: `CB_OK` permits maintenance retry with backoff; `CB_REOPEN_REQUIRED` requires close and reopen before further writes or retries; `CB_CORRUPT` reports terminal corruption. Health is distinct from the mutation result.

The default checkpoint triggers are 100 effective transactions or 60 seconds dirty. The dirty interval starts with the first effective transaction, or at open for recovered dirty work; later mutations do not reset it. Mutations check for due work, including successful no-ops, without making a no-op a transaction.

There is no timer thread. The owner must call `cb_store_maintenance_deadline` and arrange for `cb_store_poll` on the owning thread when due, including while idle. On `CB_OK`, `present=0` means no timer; `present=1` with deadline zero means immediate work, including pending reclaim or an unknown dirty-time deadline. Otherwise the deadline is absolute **seconds** in the same clock domain as `options.monotonic`, not a relative delay. Independently of these outputs, inspect the return status: terminal health `CB_REOPEN_REQUIRED` or `CB_CORRUPT` is returned with both outputs cleared, so do not schedule a timer. For retryable maintenance errors with `CB_OK` health, the owner should retry with backoff.

A clock read failure, observed regression or deadline overflow requests an immediate checkpoint; a safely failed attempt remains immediately due. `cb_store_take_clock_anomaly` retrieves and clears the latched indication, even after a successful poll; downtime and clock changes between observations cannot be reconstructed.

A reclaim-only failure leaves immediate work due while retaining the durable checkpoint. Retrying reclaim removes only covered sealed segments, retains the active segment and syncs the journal directory even if no names remain after a failed sync. It preserves unrelated dirty work; a due dirty checkpoint takes precedence. Recovery schedules immediate reclaim after validating a successor and covered segment and establishing its durability barrier. A preparation failure before materialization may be retryable; materialization or uncertain manifest failures require reopening, not blind command retry.

The planned daemon must integrate deadline scheduling with its event loop and dispatch actual store calls to its single owner worker.

## Durability and backup

A complete journal frame flush is the acknowledgement boundary. Snapshot images may be ahead of or behind the checkpoint; recovery validates and replays under the lock before serving and establishes the required durability. Only the permitted torn tail of the newest segment may be repaired; observable gaps and corruption fail closed. There is no independent persisted commit frontier, so a completely lost synchronized suffix with no surviving evidence cannot be detected. Arbitrary loss of previously synchronized data is outside the supported filesystem model. Checksums detect accidental corruption, not malicious tampering. See [durability](durability.md) and [format v1](format-v1.md).

For backup, checkpoint and close the store where possible, check errors, then copy the entire closed data root including journal and manifest. Selected snapshots are not an independent backup. Never modify live files or use a network or cloud-synchronized live root. A daemon-based procedure is future work.

## Test evidence and limits

- [Domain planning](../tests/unit/test_domain_plan.c) and [filesystem-free planning](../tests/store/test_plan_without_fs.c) exercise pure planning. [Store API](../tests/store/test_store_api.c) and [queries](../tests/store/test_query.c) exercise integration.
- The [simulated filesystem](../tests/support/sim_fs.c) models file and directory synchronization and call-boundary failures. [Complex crash tests](../tests/store/test_complex_crash.c) exercise card creation and rebalancing, column deletion and relocation, and board deletion; [store API tests](../tests/store/test_store_api.c) include column movement and used-label deletion; [store crash](../tests/store/test_store_crash.c), [recovery](../tests/store/test_recovery.c), [checkpoint](../tests/store/test_store_schedule.c) and [ambiguous flush](../tests/store/test_ambiguous_flush.c) cover persistence and failure handling.
- [Process crash tests](../tests/store/test_process_crash.c) kill and reopen a real POSIX process. [Parser smoke](../tests/fuzz/test_parser_smoke.c) is deterministic; optional libFuzzer support is described in the contributor guide.

The simulator explores selected partial persistence states and failures, not every possible image or invalid combination. Process kill is not a power-loss test; parser smoke is not exhaustive fuzzing. Windows portable CI does not validate native storage. See the [Stage 01 retrospective](history/stage-01.md) and [follow-ups](FOLLOWUPS.md).
