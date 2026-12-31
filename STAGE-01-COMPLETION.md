# Stage 01 completion — engineering handoff

## 1/5 — Focused correctness review (2026-12-28)

**Disposition: changes required; ready for task 2, not ready to merge.**

Reviewed PR [#2](https://github.com/barny-dev/canban/pull/2), branch `stage-01/database`, exact implementation head `ea9c5c88d93e7b6f3081728045e2d97ed9687faa`. Current master `e061058cfd16326aeb6dfc4a98b8274306ca3a3f` is the merge base (ahead 37, behind 0); no integration required. The review does not modify production code, existing tests, or canonical specifications.

Canonical inputs retrieved directly from Dropbox:

- `/canban/canban-design.md`, rev `66388dbbe9dc39f014290`, modified 2026-12-26 12:48:33 UTC.
- `/canban/canban-01-database.md`, rev `6639621e52bd89f014290`, modified 2026-12-27 04:38:45 UTC; includes the 2026-12-27 durability clarification.
- `/canban/canban-01-completion-01-review.md`, rev `663ac34c51bf39f014290`, modified 2026-12-28 06:58:51 UTC.
- Repository-root AGENTS.md at the reviewed SHA.

Reviewed all changed implementation files, interfaces, build/test targets and documentation; traced command planning, candidate publication, filesystem ownership, journal framing, rotation/replay, snapshot materialization, teardown and scheduler. Line references below are to the **reviewed implementation SHA**, not this document commit.

### Evidence and limits

GitHub Actions [run 52172823315](https://github.com/barny-dev/canban/actions/runs/52172823315) succeeded at the reviewed SHA: Linux GCC, Linux Clang, macOS Clang, Windows MSVC (portable only), sanitizer. This establishes build/test status, not correctness. Source was retrieved via GitHub connector at the exact head; local CMake/CTest and yyjson were unavailable, so no full local integration/JSON test rerun. Direct GCC strict-warning builds of existing journal framing/reader/writer, validation, ordering, FS path, POSIX FS/system and snapshot helper tests passed (9 test executables). Two temporary, non-repository C probes reproduced the R01 rotation/unsynced-directory loss and R02 length-swallowed record classification with the actual journal modules and simulator. R03/R04 are code-traced counterexamples, not locally executed integration tests. No claims of exhaustive allocation-failure coverage or real power-loss testing.

### Specification and acceptance matrix

| Obligation (Stage 01) | Reviewed code and representative tests | Disposition |
|---|---|---|
| §§2–4 ownership, typed requests, pure planning | `domain_types.h`, `domain/planner.c`, `store/planner.c`, `plan_execute.c`; `test_domain_plan`, `test_plan_without_fs` | Pure boundary exists; no refactor needed. |
| §§3–4 text/date/enum/size, IDs, revisions, uniqueness, numbers, WIP | `validation.c`, `entity.c`, `state_validation.c`, planner board/card/column/label paths; `test_validation`, `test_entity`, `test_state_validation`, `test_planner_{board,card,column,timestamp}` | Main admission rules present; R03/R04, R06. |
| §§3–4 deterministic order, rebalances, cascades, query copies | `ordering.c`, planner card move/create and column/label/board deletion, `state_index.c`, `store.c`; `test_ordering`, `test_planner_move`, `test_query`, `test_complex_crash` | Main logic present; R03/R06. |
| §§4,6 commit preparation, no-op/invalid paths, allocation, flush/publication | `plan_execute.c`, `commit.c`, `journal_writer.c`, `store.c`; `test_commit`, `test_store_api`, `test_ambiguous_flush` | Normal and ambiguous append paths sound in isolation, but reopen breaks durability (R01); R06/R08 for validation/error mapping. |
| §§5–7 safe FS, secure initialization, lock, temp replacement, short I/O | `fs_path.c`, `fs_posix.c`, `system_posix.c`, `bootstrap.c`, `snapshot.c`, `store_open.c`; `test_posix_fs`, `test_bootstrap`, `test_snapshot`, `test_process_crash` | POSIX separation and ordering present; R01 at reopen; R07 for coverage; Windows expressly deferred. |
| §5 v1 formats, CRC32C, integer/rotation bounds | `journal_codec.c`, `journal_reader.c`, `journal_writer.c`, `change_codec.c`, `manifest.c`, `snapshot_load.c`; framing/reader/writer/manifest/entity/change-codec tests | Framing matches specification; R02/R04. |
| §6 checkpoint, durable frontier, reclaim, idle scheduling, close | `snapshot.c`, `checkpoint.c`, `store_checkpoint.c`, `store.c`; `test_checkpoint`, `test_store_schedule`, `test_store_crash` | Correct primary ordering, retains active segment, distinguishes uncertain frontier; R04/R05/R07. |
| §6 replay, independent snapshots, observable gaps, torn newest tail, invariant rebuild | `recovery.c`, `journal_reader.c`, `snapshot_load.c`, `state.c`, `store_open.c`; `test_recovery`, `test_store_open`, `test_snapshot_load`, `test_store_crash` | R01–R04 block acceptance; suffix-loss clarification implemented. |
| §§2,7 API lifetime, error taxonomy, nulls, counters | `store.h`, `store.c`, `state.c`, planner, `plan_execute.c` | Owned results, candidate ownership and checked arithmetic generally present; R06/R08. |
| §8 crash/prefix, fuzz, sanitizer, real process, docs | `tests/support/sim_fs.c`, complex/store/ambiguous crash tests, checkpoint and process tests, parser smoke + opt-in fuzz target; README, format/durability docs, CI | Meaningful initial tests, not complete boundary coverage; R06/R07. |

### Findings — task 2 production fixes

#### R01 — BLOCKING: recovery does not establish durability of reused active segment and replayed tail
- **Location:** `src/store/journal_writer.c:46–65` (`cb_writer_append`), `src/store/recovery.c:87–99` (`cb_recover_journal`), `src/store/store_open.c:45–75` (`open_locked`); initialization `bootstrap.c:67–75`.
- **Contract:** §§5–7: flush establishes commit durability; the new segment directory must be synchronized before acknowledging its first transaction; recovered state must be safe before serving. Supported crash model, **not** arbitrary deletion of synchronized data.
- **Counterexample A (locally reproduced at writer/FS boundary):** segment 1 contains an acknowledged record. Rotation creates segment 2 and flushes its header, but journal-directory sync fails before effect. Writer poisons and returns outcome_unknown. Close without checkpoint (or process death, not power loss), then reopen: segment 2 is visible and has a valid empty header; recovery adopts it. The next append flushes its file and acknowledges sequence 2, but never syncs the journal directory. A subsequent power loss removes segment 2's unsynced name, losing the acknowledged transaction. Probe used actual writer and simulator, injecting failure on rotation call 4 and forcing rotation as existing checkpoint tests do; reopened writer acknowledged seq 2; sim power crash retained segment 1 and lost segment 2.
- **Counterexample B (code trace):** an ambiguous failed flush leaves a complete valid record visible in an oversized segment, not durable. Process-only reopen replays it without a flush. Next append rotates, flushing only the new segment, then acknowledges a later sequence. Subsequent power loss can discard the previously replayed record and leave an observable gap before the newly acknowledged record.
- **Related initialization:** if initial manifest replacement is visible but root sync fails, a subsequent open can accept the marker and later acknowledge commands without making the root entry durable. A later crash can lose the manifest.
- **Narrow fix:** after successful validation under the lock, establish the durability of the recovered active tail (flush even if no truncation was required), synchronize the journal directory, and establish root metadata durability before publishing an open store. If any required sync fails, fail open and release resources. Preserve poison and clarified suffix semantics; no new persisted frontier. Verify the order also covers a process-only restart after a visible manifest replacement.
- **Regression:** inject a before-effect journal-dir sync failure during rotation, abort without simulated power loss, reopen, append, power crash, reopen; verify all acknowledged results and sequence. Repeat with a visible complete unflushed oversized record followed by rotation, and with an interrupted initial manifest root sync. Inject failures in recovery's new durability steps and verify no open store is returned.

#### R02 — BLOCKING: corrupted length can conceal a complete later record and cause truncation
- **Location:** `src/store/journal_reader.c:39–70` (`cb_journal_read`); `src/store/recovery.c:89–99`.
- **Contract:** §6: fail closed on invalid frame with evidence of a later record; only an otherwise-final checksum failure/incomplete newest EOF frame can be truncated.
- **Counterexample (locally reproduced):** newest segment contains two complete frames (sequence 1 and 2, each 2-byte payload in the framing-only probe). Change first payload length from 2 to 24 so its claimed frame ends exactly at EOF after the second frame. The first checksum now fails, but the complete-frame checksum branch sees no extra byte and returns `CB_READER_FINAL_CHECKSUM`, with valid_bytes equal to 28 (header only). The incomplete-frame branch's evidence scan is bypassed. `cb_recover_journal` would truncate both records at checkpoint 0. Real valid JSON frames have the identical failure when the damaged length is set to the total from first payload start to the final CRC. The probe demonstrates classification, not a full JSON-store run.
- **Additional same-contract flaw:** recovery truncates a newest damaged tail before comparing last valid sequence to checkpoint (89–99). If the checkpoint itself proves that a damaged record must exist, open eventually returns corrupt but has already removed evidence. Fail closed without destructive repair when frontier proves the missing record.
- **Narrow fix:** use the corruption-evidence check on the bad-checksum path when claimed frame reaches EOF as well as incomplete-length path; consider valid later framed records within the bytes already read, never resume replay. Check checkpoint evidence before truncating/recovering a torn header/tail. Keep the legitimate newest final-checksum exception.
- **Regression:** two schema-valid frames and a length change so first claimed frame ends exactly at EOF; require corrupt and byte-for-byte unchanged segment. Cover length extends past EOF (existing test), final bad CRC without later evidence (existing permitted case), sealed segment, and checkpoint-proven missing final record (no truncation).

#### R03 — BLOCKING: snapshot-ahead replay rejects permitted ID reuse across boards
- **Location:** `src/domain/planner.c:27–55` (`id_used`, `make_id`); `src/store/state.c:40–88` (`find`, `cb_state_put`, `cb_state_insert_snapshot`, `cb_state_delete`); `snapshot_load.c:45–50`; `store_open.c:54–59`.
- **Contract:** §§3,5,6: generate IDs with collision check against current entities; full-image replay by entity path; parse snapshots independently and defer cross-entity uniqueness/reference checks until replay. Deletes must be idempotent.
- **Counterexample (code trace, deterministic RNG):** create card X on board A, delete X, then generate X again for a new card on board B (no current collision; generator accepts it). Before checkpoint frontier advances, checkpoint materializes B/X. Crash. Loader finds B/X, then recovery replays the original A/X put from above checkpoint; state lookup by card ID alone finds B/X and rejects the board mismatch. Alternatively, with A/X already checkpointed, an interrupted checkpoint can leave A/X and B/X on disk simultaneously before deleting the old file; loader rejects the second as a duplicate even though replayed delete would resolve it. Acknowledged legal commands cannot be recovered. The collision is improbable with CSPRNG but explicitly testable via injected RNG; no permanent ID registry is specified.
- **Narrow fix:** use the composite physical identity (board ID, card ID) for independent snapshot load, replay puts/deletes and absent-delete semantics, deferring global card ID uniqueness to final validation/index rebuild. Keep global lookup/uniqueness in committed state. Do not add a persisted ID-history structure or prohibit permitted RNG reuse. Review the journal change-key comparator for consistency with physical identity while retaining per-transaction uniqueness and final invariants.
- **Regression:** generate X on A, delete, recreate X on B with deterministic RNG; checkpoint interrupted after writing B/X and before frontier (both with and without old A/X on disk); verify successful replay, only B/X remains, expected sequence/board counters, no orphans after checkpoint/reopen. Verify duplicate live IDs after replay still fail closed.

#### R04 — BLOCKING: checkpoint can write a valid board snapshot that its own loader refuses
- **Location:** `src/domain/planner.c:774–826` (config parsing/update); `src/domain/entity.c:61–81` (bounded-depth config validation); `src/store/plan_execute.c:35–46` (compact journal payload limit); `src/store/store_checkpoint.c:135–155` (pretty snapshot); `src/store/snapshot_load.c:29–47` (64-MiB byte cap).
- **Contract:** §§3–6,8: accepted journal payload bounded to 64 MiB, deterministic pretty JSON materialization, successful checkpoint/restart restores state.
- **Counterexample (code trace):** config is an arbitrary object/array tree (depth ≤128). A modest compact JSON array of hundreds of thousands of zeros nested around 100 levels can be well below the journal's 64-MiB payload cap, yet indentation in the pretty snapshot expands it beyond 64 MiB. It passes validation and may commit and checkpoint successfully; next open rejects its own snapshot at the raw-byte cap, before replay. A partial checkpoint writing this snapshot also prevents recovery while the journal still exists. Unrestricted pretty expansion, not journal size, causes the mismatch.
- **Narrow fix:** align writer/reader supported snapshot size with the accepted image and formatting bounds, using checked arithmetic and a defensible explicit resource limit. Do not reject an already accepted valid image on reopen; if a representation cannot be supported, reject it before the journal append under a consistent documented bound. Preserve v1 deterministic formatting and journal max. No broader format redesign.
- **Regression:** construct a compact accepted board config whose pretty representation exceeds the old loader bound; use a suitably scoped real-file or bounded test fixture, verify commit → checkpoint → reopen and partial checkpoint → replay produce identical state, or an explicitly pre-I/O size rejection if an agreed consistent size policy applies. Check just-under/over bounds.

### Findings — task 4 checkpoint-specific work

#### R05 — NON-BLOCKING: reclaim retry is not scheduled when checkpoint frontier is already durable
- **Location:** `src/store/store_checkpoint.c:193–206,219–244` (`cb_store_checkpoint`, `cb_store_poll`, `cb_store_maintenance_deadline`); `checkpoint.c:59–65`.
- **Contract:** §6: reclamation failure is safe and retriable; owner-driven idle maintenance.
- **Scenario:** manifest is durable, then segment unlink or journal-dir sync fails. The store clears dirty count/deadline and returns IO_ERROR. Subsequent idle poll has nothing to do until a new dirty threshold or explicit checkpoint/close; retained segments may indefinitely consume space. This is not acknowledged-data loss, and explicit retry is possible. At task 4 decide how to represent/schedule pending reclamation, without falsely declaring writes failed or repeatedly rewriting clean snapshots. Also review deadline/clock error/backward-clock edge handling and recovered dirty thresholds. The existing single-owner deadline API is acceptable and is not to be redesigned.
- **Regression:** fail first reclaim unlink and then journal sync, keep store idle, retry as prescribed by the maintenance contract; assert frontier remains advanced, active remains, and old segments eventually removed. Verify clean close, unknown clock and no-op do not count as transactions.

### Findings — task 3 acceptance/coverage

#### R06 — MATERIAL (coverage, not a demonstrated production failure): domain/API boundary matrix incomplete
- **Location:** `tests/unit/test_domain_plan.c` (ID collision, selected pure board/card paths), `tests/store/test_planner_{board,column,card,move,timestamp}.c`, `test_store_api.c`, `test_query.c`, `test_state_validation.c`.
- **Contract:** §§2–4,7–8. Tests cover substantial CRUD logic but not the complete typed-command/invalid-input and boundary matrix. Examples: label update, last-column refusal, optional fields unset vs null, checklist reorder/delete and duplicate/unknown IDs, every stale-revision no-op, duplicate prefix/name/label reference validation, exact size and counter boundaries (including board-number/revision and card revision exhaustion), move anchors across boards/columns, WIP lowering, full query sorting and filters, retained independent owned results after later mutations, no disk calls on rejected commands. Pure tests currently cover selected commands, not every command family.
- **Action/regression:** extend focused pure planner tests plus public store tests using deterministic IDs/timestamps; assert exact result/sequence/revisions, no allocations escaping on errors, invalid/no-op journal unchanged (idle maintenance independent), no skipped numbers, and restart round-trip. Include malformed UTF-8, NUL, date/enum, duplicate keys and max payload. Do not repeat the architectural refactor.

#### R07 — MATERIAL (coverage): fault-injection model/acceptance gaps around persistence boundaries
- **Location:** `tests/support/sim_fs.c:4–23,25–36,103–142,170–181,235–244`; `tests/store/test_store_crash.c`, `test_complex_crash.c`, `test_checkpoint.c`, `test_ambiguous_flush.c`, `test_recovery.c`, `test_process_crash.c`; `tests/fuzz/fuzz_parser.c` and CMake fuzz targets.
- **Contract:** §§6–8. Simulator meaningfully separates file bytes and directory durability, loses volatile state on power-crash, supports short writes, before-effect failure and after-effect flush failure. Existing complex command tests compare complete pre/post state; low-level checkpoint faults assert frontier/reclaim ordering. However, the simulator always rolls back *all* unsynced effects on power-crash; no process-only crash preserving the live cache or selected partial unsynced persistence. The fixed 64 KiB/file, 64 nodes/handles, non-recycled inode pool limits realistic multi-segment and repeated checkpoint fixtures. Fault loops fail at one call and then allow normal error-path cleanup before crashing: not identical to interruption at every call boundary. Process-kill test exercises a completed commit but not ambiguous rotation/checkpoint; real process kill is not power-loss proof. Existing recovery tests do not fully span sealed/newest torn headers, segment/sequence gaps before/after checkpoint, retained prefixes, repeated checkpoint/reclaim, or corrupted schema/duplicate keys across all image classes.
- **Action/regression:** task 3 add targeted process-only reopen and power-loss sequences, controlled partial persistence (within explicit FS contract), crash-boundary enumeration and repeated materialization/deletion + duplicate-number/orphan assertions. Use targeted scaled rotation fixtures or a configurable simulator capacity rather than an enormous default fixture. Cover valid full unacknowledged records, truncated header with/without evidence, short I/O and after-effect errors, lock cleanup (including real contention), symlink rejection for managed file/dir/lock, snapshot/reclaim errors, unknown format and CRC/sequence/payload corruption, fuzz-smoke with meaningful valid seeds. Distinguish external deletion tests from supported crashes. R01–R04 have specific regressions to land with their fixes, not deferred wholesale to task 3.

### Findings — task 2 non-blocking API correction

#### R08 — NON-BLOCKING: allocation errors from the final commit path are mislabeled as storage I/O
- **Location:** `src/store/commit.c:15–17`, `src/store/journal_writer.c:36–40`, `src/store/plan_execute.c:63–65`, `src/store/store.c:19–28`.
- **Contract:** §§2,7: stable meaningful error mapping, application/internal failure distinguished from I/O and uncertain durability.
- **Scenario:** payload validation allocation or frame allocation fails before any write; it yields CB_WRITER_IO → CB_PLAN_IO → CB_IO_ERROR, although analogous planner/candidate allocation failures return CB_INTERNAL. No poisoning or data loss occurs, but this is inconsistent diagnostics.
- **Fix:** retain a distinct writer allocation/internal error through mapping, preserve pre-I/O/no-mutation semantics. Also document conflict result semantics (actual revision returned; expected supplied in command) or expose both explicitly if needed to fulfill §7. Clarify error/result output guarantees without broad API redesign.
- **Regression:** injectable allocation failure at encoding/validation/frame preparation if practical; assert internal error, unchanged sequence/calls, unpoisoned store, successful next valid command. If systematic allocator injection is impractical in this PoC, document that limit and test the error mapping directly.

### Accepted simplifications and intentional gaps (not findings)

- Full-state shallow collection cloning with refcounted immutable images and index rebuilding (rather than deep copying all entity payloads) is acceptable for this small local database; no performance redesign required. Full live-image checkpointing rather than dirty-image optimization is a performance simplification as long as correctness and scheduling are met; measure before optimizing.
- Read-only domain view, explicit generated inputs, deterministic replanning and direct filesystem-free tests are established. The existing performance follow-up is in [docs/FOLLOWUPS.md](docs/FOLLOWUPS.md); do not reopen the refactor.
- Stronger cross-entity current-ID uniqueness than the minimum board-local column/label scope is acceptable. ID history is not required.
- Existing POSIX root directory is provided by caller; documented existing-empty-root API is reasonable. Managed path component no-follow checks, exclusive temp files, secure creation modes, stable flock lock and parent sync are present. No claim of safety against an external actor modifying an open root.
- A wholly absent indistinguishable journal suffix is explicitly outside the guarantee; no persisted durability frontier. Valid final CRC failure without later evidence is allowed torn-tail handling; do not make recovery reject all such tails.
- A process-only kill/reopen is useful but not equivalent to power-loss simulation. Windows filesystem/durability is explicitly deferred in [docs/FOLLOWUPS.md](docs/FOLLOWUPS.md); Windows CI is portable only. Daemon owner scheduling integration is also documented there; no daemon, CLI, MCP, HTTP or networking work in Stage 01.
- Not treating potential performance issues, hypothetical timestamp precision inputs outside generated format, or arbitrary filesystem damage without observable evidence as correctness blockers. No independent platform power-loss certification attempted.

### Handoff summary

| Severity | IDs | Count |
|---|---|---:|
| Blocking (production correctness) | R01–R04 | 4 |
| Material (coverage) | R06–R07 | 2 |
| Non-blocking | R05, R08 | 2 |
| Total | R01–R08 | 8 |

Task 2: correct R01–R04 and add their focused regressions; address narrow R08 diagnostic mapping if practical, documenting any intentionally deferred part. Task 3: complete R06–R07 coverage and validate fixes independently. Task 4: address R05 and checkpoint scheduler-specific review without reversing the accepted single-owner design. Task 5: final acceptance, CI on exact head, review/delivery. No requirement to merge or modify Dropbox. Review-only changes: this handoff document; no production or test files changed. Stage 01 remains incomplete.

## 2/5 — Correctness fixes (2026-12-28)

The original review and its findings above are retained. The fixes below preserve the existing journal format, durability boundary and domain/store separation.

- **R01 — implemented**, commit `fcdd6f68d665b5f9e576143bcb3d0f02e187f354`. `src/store/store_open.c` opens and flushes the recovered segment, synchronizes the journal and root directories, and only then positions and publishes the writer. `tests/store/test_store_open.c` exercises a visible unsynchronized rotated segment, a recovered unflushed transaction followed by rotation, interrupted initialization, and each barrier failure with a subsequent successful open. The crash cases use the simulated durable filesystem and schema-valid images.
- **R02 — implemented**, commit `723ac4181c88dcc08e431438f64e6b60321e1560`. `src/store/journal_reader.c` treats a complete decoded frame concealed inside a damaged candidate as evidence of corruption; `src/store/recovery.c` checks checkpoint evidence before removing a torn header or truncating a tail. `tests/store/test_journal_reader.c` and `tests/store/test_recovery.c` cover the exact-EOF damaged length, the existing beyond-EOF case, final-checksum recovery and checkpoint-evidence rejection with unchanged bytes. Recovery never resumes at the detected candidate.
- **R03 — implemented**, commit `e4d8559a936acc1e2023124023590823fba2b658`, with end-to-end regression in `5c76305c374410b4211bde5b2670cc9b9caa78ca`. `src/store/state.c` uses physical board/card keys for snapshot insertion and replay; `src/store/change_codec.c` uses the same keys for duplicate change detection. `tests/store/test_store_crash.c` uses deterministic ID reuse and tests both snapshot-ahead and two-snapshot recovery, checkpoint cleanup, reopening and rejection of duplicate logical IDs remaining after replay. `tests/store/test_state_validation.c` checks rejection of surviving duplicate logical IDs, duplicate physical insertion, idempotent physical deletion and global lookup after rebuilding; `tests/store/test_change_codec.c` checks distinct physical keys.
- **R04 — implemented**, commit `b8cba065116893238227f99855f4f2a6dd50ddac`, with additional boundary coverage in `591ae52ea6f715b376a1b68fc32d2696617f95fd`. `src/store/snapshot_load.c` streams bounded whitespace normalization while preserving strings and separators, using significant, normalized and raw-input limits. `tests/store/test_process_crash.c` commits a compact configuration, checks that the actual pretty snapshot exceeds 64 MiB, and verifies its recovery, revision and sequence. `tests/store/test_snapshot_load.c` covers chunk-spanning whitespace and escapes, malformed tokens, duplicate keys, empty input, read-failure cleanup and significant-byte limit rejection. Direct allocation-failure injection and an exhaustive raw-input-ceiling test are not implemented; allocator injection is not otherwise available in this PoC.
- **R08 — implemented**, commit `4b422967b56e44c4d72cab7915707fe2d3df08d6`, with mapping tests in `591ae52ea6f715b376a1b68fc32d2696617f95fd`. `src/store/commit.c`, `journal_writer.c`, `journal_writer.h` and `plan_execute.c` distinguish pre-I/O allocation failure from I/O and unknown outcomes; `include/canban/store.h` describes conflict revisions. `tests/store/test_plan_without_fs.c` checks writer-status mapping. Actual allocation-failure injection is not implemented; the failure sites occur before filesystem mutation and writer poisoning.

Local strict-warning journal-reader tests passed, including ASan/UBSan with leak detection disabled because LeakSanitizer cannot operate under the local tracing environment. CMake, CTest and yyjson are not installed locally. CI run [52251643121](https://github.com/barny-dev/canban/actions/runs/52251643121) found an invalid large-config test fixture; the object-root correction is in `5c76305c374410b4211bde5b2670cc9b9caa78ca`. Run [52252371901](https://github.com/barny-dev/canban/actions/runs/52252371901) passed all five required jobs at `d734439643f1432e89b4c64103e151698f8c7112`. Final-head CI must be checked separately.

**Outstanding:** R05 remains assigned to task 4; R06 and R07 remain assigned to task 3. Stage 01 is not complete. The untested allocation and raw-limit paths noted above remain limitations of these focused regressions.

## 2/5 — Follow-up regression coverage

- R03: `tests/store/test_store_crash.c` now interrupts the actual checkpoint before manifest replacement for the snapshot-ahead case and before removing A/X for the two-snapshot case. It verifies B/X was materialized before the fault, then power-crashes and checks replay and cleanup.
- R04: `cb_snapshot_account_raw` is the same checked accounting path used during streaming. `tests/store/test_snapshot_load.c` checks its actual raw limit immediately below, at and above the boundary and checks overflow handling without scanning 64 GiB. `tests/store/test_allocation_failure.c` repeatedly injects a snapshot-buffer allocation failure and checks its classification and handle cleanup.
- R08: `tests/store/test_allocation_failure.c` injects failure specifically at frame allocation via a test-only writer object; it checks the public CB_INTERNAL result, no filesystem calls, no state or sequence change, an unpoisoned writer, and a successful subsequent mutation. Its test-local allocator uses the requested size as the trigger, with no mutable global allocator state.

The allocation tests use test-only compiled objects, leaving the production allocator and public API unchanged. CI must pass on the commit containing this follow-up. R05 remains assigned to task 4; R06–R07 remain assigned to task 3. Stage 01 is not complete.

## 2/5 — Independent fix review and temporary CI exception (2026-12-28)

The independent re-review accepted R01–R04 and R08 at exact head
`b904cecf3a3f5dfff92d7884a749d94ea8291aa9`; no additional production
corrections were identified. The complete review is persisted in Dropbox at
`/canban/canban-01-completion-02-review-fixes.md`. Remaining narrow assertion
coverage for R03/R04 belongs with task 3. R06–R07 (test coverage), R05
(checkpoint scheduling and reclamation retry), and final acceptance remain
open.

The owner authorized temporarily treating macOS CI success as optional for
Stage 01. At `9481ee589c38645d69839f28e5ca6f8c7729b5f4`,
[CI run 52339124079](https://github.com/barny-dev/canban/actions/runs/52339124079)
passed Linux GCC, Linux Clang, Windows MSVC (portable components) and Linux
sanitizer; macOS was still queued at the time of this note. Earlier macOS retries
were cancelled before executing build steps. The timeout-only workflow change
does not alter production code or tests. See [AGENTS.md](AGENTS.md) for the
temporary acceptance criteria and [docs/FOLLOWUPS.md](docs/FOLLOWUPS.md) for
the native runner alternative. Verify mandatory jobs on the latest head;
do not claim macOS validation when the job has not run.

**Disposition:** correctness corrections accepted; continue task 3 after
mandatory exact-head CI validation. Stage 01 as a whole remains incomplete
and PR #2 is not ready to merge.

## 3/5 — Acceptance and fault-test coverage

The existing store and multi-entity crash enumerations now assert that every
configured before-effect fault actually fired. The journal framing test checks
the full golden frame and header, including the CRC bytes. These additions do
were followed by the additional tests and coverage audit below. The simulator models file and directory durability separately,
with the default power crash discarding unsynchronized effects; process-only
restart and selected partial persistence receive separate tests. CI must be checked on the final
head of the completed task.

### Coverage audit and additional work

| Obligation | Concrete test evidence | Remaining limitation |
|---|---|---|
| Board/column/label/card planning, WIP and moves | `test_domain_plan` exercises every command family without a filesystem and covers sequence, revision and card-number exhaustion. `test_planner_board`, `test_planner_column`, `test_planner_card`, `test_planner_move`, `test_planner_timestamp` and `test_store_api` cover representative integration cases, checklist reorder/delete and optional field clearing. | The complete invalid-input, checklist and counter-exhaustion cross-product remains incomplete. |
| Query filters, ordering and result ownership | `test_query` exercises board, column, label, assignee, literal search, ordering and retained results across a later update. | Does not enumerate every combination or every ties-and-boundaries case. |
| Framing, CRC and bounds | `test_journal` checks full golden bytes and CRC vector; `test_journal_writer` checks rotation and an oversized valid record. | Maximum payload is checked against an undersized destination; no full 64 MiB payload is round-tripped. |
| Card creation, rebalancing, column relocation/deletion, board deletion | `test_store_crash` and `test_complex_crash` enumerate call-boundary faults, require each fault to fire, compare whole states, and issue another acknowledged write after recovery. | These operation loops discard unsynchronized effects; selected partial file persistence is separately tested in `test_recovery`. |
| Checkpoint and reclamation | `test_store_crash` forces rotation before enumerating checkpoint boundaries, including reclaim, and repeats card materialization and deletion across crashes; `test_checkpoint` checks durable manifest/image ordering, active segment retention, and explicit retry after reclaim failure. | Automated reclamation retry and scheduling remain task 4; selective-persistence combinations are not exhaustive. |
| Ambiguous append/flush and out-of-space | `test_ambiguous_flush` checks poison, durable-but-error flush, write-after-effect error and oversized simulator failure, then a later durable write. `test_journal_writer` checks short writes and poisoning. | The simulated write-after-effect error is followed by power loss of its unflushed data; it does not enumerate every possible partial persistence pattern for that error. |
| Recovery, corruption and missing suffix | `test_recovery` checks retained prefix, sequence gaps and duplicates, invalid framing, checksum evidence, torn-tail repair/resumption, truncated highest header, invalid schema, missing intermediate segment and an externally removed suffix with no surviving evidence. `test_store_api` rejects malformed snapshot and unexpected managed journal entry. | This is not a Cartesian enumeration of every corruption position and snapshot type. External deletion of synchronized data is distinct from simulated crash loss. |
| Short I/O, initialization, locks, POSIX paths | `test_store_crash` reopens with short reads, `test_sim_fs` enumerates initialization and append faults, `test_bootstrap` and `test_posix_fs` cover locking and managed symlinks. `test_store_open` covers process-only reopen and durability barriers. | Real process kill is not a power failure; Windows filesystem support remains explicitly deferred. |
| Parser, process and sanitizers | `test_parser_smoke` mutates and truncates valid and invalid seeds with a fixed seed; `test_process_crash` uses process kill/reopen; CI runs the sanitizer target. | Fuzz smoke is not an exhaustive fuzzing campaign. |

The before-effect fault model can capture the durable image at the fault boundary
and discard later cleanup effects on power crash. `test_recovery` also persists
selected prefixes of an unsynchronized append. The simulator does not enumerate
arbitrary partial persistence of unsynchronized bytes or names. A passing test
therefore does not establish every filesystem-permitted crash image. Full
Cartesian combinations and a 64 MiB round trip would substantially increase
test cost; the focused boundary tests and deterministic fault enumeration
provide practical regression coverage without claiming exhaustive verification.

**Disposition:** task 3 coverage changes are complete with the explicit test
limits above. Automatic reclamation scheduling and its failure-state semantics
remain assigned to task 4; final Stage 01 acceptance remains task 5. Verify CI
against the final PR head before delivery. No production defects were corrected
in task 3. Windows filesystem and durability support remain deferred as agreed.

### Independent review correction round 01

The independent review of `f8a30002f2c4b302aa4a947492555df1b0e8b404`
did not accept the task 3 coverage claim above. Findings T01–T06 are recorded
in `/canban/prompts/canban-01-completion-03-test-coverage-fix-01.md`;
task 3 and R06–R07 remain open until all are addressed and re-reviewed.

The following regressions address the review findings; independent review and
exact-head CI remain necessary before accepting task 3.

| Finding | Targeted evidence |
|---|---|
| T01 | `test_store_crash:test_run` and `test_complex_crash:test_run` compare complete ordered board/card JSON with the exact sequence across fault, recovery and a subsequent acknowledged mutation. Known setup, counter, revision and card fields are checked; the complex baseline verifies effective board deletion and column relocation, and verifies a one-unit gap followed by rebalance positions, changed revisions and timestamps. Acknowledged operations require the post-state. |
| T02 | `test_store_crash:deletion_checkpoint` checkpoints two boards, deletes a card and a board with another card, rotates, and enumerates every measured checkpoint fault. The successful baseline explicitly observes card/board unlink, directory removal/sync, manifest replacement/root sync and journal unlink/sync. Every recovered image preserves sequence 7; manifest/old-segment ordering, physical cleanup, retry and later rotation are checked. `reused_card_id` inspects the durable replacement, old manifest and old path before open and compares the full recovered image. |
| T03 | `test_sim_fs` derives append and initialization bounds from successful runs, asserts each fault fired, captures the image before cleanup, tests open/create of interrupted roots, and repeats image capture/reset. `test_store_crash` mode 2 forces a real rotating append with short writes and enumerates its calls, checking durable segment headers and recovery/continuation. `test_ambiguous_flush` distinguishes capacity from after-effect errors and compares exact post-continuation images and sequences. |
| T04 | `test_recovery:contiguous_chain` writes and recovers three synchronized segments with distinct valid records; removal of the final segment permits a valid prefix and subsequent append, while missing intermediate or corrupt earlier header fails closed with surviving bytes unchanged. Tail truncation and torn highest-header removal are inspected directly after a second power crash before further recovery. |
| T05 | `test_store_api:corrupt_replay_and_version` independently validates a checksummed transaction whose valid card references a nonexistent column; store open must reject it without rewriting journal bytes, and succeeds after restoration. A persisted unsupported manifest version is similarly rejected and preserved, then restored. Existing tests retain malformed snapshot and invalid-schema cases. |
| T06 | `test_store_api:command_boundaries` checks duplicate names and labels, foreign labels, WIP admission, reordering at capacity, lowering WIP and last-column rejection, with complete state/sequence and zero filesystem calls on rejection/no-op. `optional_fields` tests priority and due-date set/clear and invalid values with revisions and restart. `test_domain_plan` inspects representative structural and card images; existing board-delete tests check cascade tombstones. |

The simulated filesystem remains bounded and does not model every possible
partial persistence combination; real process termination is not a power-loss
test. External deletion of a synchronized suffix is outside the crash model.
No production behavior or persistence format changed. R05 and automatic
reclamation scheduling remain task 4; Windows filesystem support is deferred.


### Independent review correction round 02

The second review found the remaining T02, T03 and T06 oracle gaps; T01,
T04 and T05 remain accepted. The changes below are targeted regression tests
and require independent re-review and exact-head CI before task 3 is accepted.

- T02: The deletion checkpoint fixture checks the known surviving board and
  card and preserves their pre-delete images. Across every checkpoint fault it
  retains the sequence-7 full-state image, retries, power-crashes, checks the
  durable manifest, both journal segment paths and deleted/surviving paths before
  reopening, and compares the same image again. Both reused-ID cases retain
  their sequence-5 image and check board counters, card identity, retry and
  cleanup across another power crash.
- T03: Each rotating-append failure checks writer poison, a second public
  mutation returning outcome unknown without filesystem activity, unchanged
  full state and no simulator capacity failure. The successful baseline checks
  the writer is unpoisoned. A directory-sync trace determines whether the new
  durable segment must exist at the crash boundary.
- T06: Optional-field invalid and no-op operations compare complete state and
  sequence without filesystem activity. Set and clear results are each checked
  after a journal-only power crash/reopen against the full pre-crash image and
  explicit values and revisions.

These tests retain the simulator's bounded crash model and do not enumerate all
partial-persistence combinations. Automatic reclamation scheduling remains task
4; Windows filesystem support remains deferred. No production changes were made.


### Independent review round 02 — accepted

Task 3 passed independent round-02 review at `f4780e849078350e13ffc8a20ef841f4e15bb6bf`. Findings T01–T06 and R06–R07 are accepted. All five CI jobs passed in [run 52540699350](https://github.com/barny-dev/canban/actions/runs/52540699350). Task 4 may proceed; Stage 01 final acceptance remains outstanding.

## 4/5 — Checkpoint scheduling

Reclaim-only failure now schedules an immediate retry, including when an unlink
was visible but its directory sync failed. Retry only removes segments covered
by the durable manifest, retains the active segment, and leaves later dirty work
scheduled independently. The test suite includes idle retries after both unlink
and directory-sync failures. R05 is addressed by this retry path. A retry syncs
the journal directory even when no old segment remains visible, and stops before
any segment newer than the durable manifest. Newly dirty transactions keep their
original scheduling baseline. The owner must poll on the store thread at the
reported deadline; a zero deadline requests an immediate poll, with backoff after
repeated I/O errors. No extra thread or persistent frontier is introduced.

Existing scheduling tests exercise the 100-transaction and 60-second thresholds,
no-ops, repeated writes, idle polling and close. New tests exercise both reclaim
faults, a post-commit automatic reclaim failure, recovery scheduling, clock
overflow, and uncertain manifest sync after an automatic checkpoint. The latter
verifies a successful committed result, query visibility, rejected later writes,
and recovery of the committed state. Existing checkpoint and store crash tests
enumerate materialization, manifest and reclaim interruption points. Clock
regression and failed initial clock reads cause an immediate checkpoint; an
unrepresentable deadline now does the same. Recovered dirty time starts at open.

The simulator does not prove all real filesystem failure combinations. The
Windows storage adapter remains deferred. Exact-head CI is required; Stage 01
final acceptance and independent task 4 review remain outstanding.

### Task 4 targeted corrections, round 01 (pending independent review)

Recovery propagates validated covered sealed segments to the owner as immediate
reclaim work, after the open durability barrier (R05). Scheduling tracks the
last observed monotonic time during a dirty interval; clock failures, overflow,
and observed regression attempt immediate checkpointing and leave an immediate
deadline on safe failure; the owner can retrieve a latched clock anomaly (C01).
`cb_store_health` distinguishes retryable
maintenance from reopen-required and corrupt states; terminal health suppresses
the timer without changing committed command outcomes (C02). Close and unlock
consume handles even on error, and failed rotation does not close an already
consumed old handle again (C03).

`test_store_schedule` exercises process-only and power-crash recovery of
reclaim work, clock regression, clock failure, uncertain manifest health,
same-process reopening after close errors, and a multi-segment idle retry with
newer dirty writes and crash/reopen image comparison (C04). Journal writer and
simulator tests also check consumed handles; ambiguous-append tests check the
reopen signal. Threshold recovery, due-checkpoint priority, failed close while
reclaim is pending, and a torn-header active-segment case have focused tests.
These corrections and their exact-head CI await independent
review; they do not represent Stage 01 final acceptance.


### Independent review round 01 — accepted

Task 4 passed independent round-01 review at `0571d18b2a47873a3de1639bfa402b97e443b5a6`. R05 and C01–C04 are accepted. All five CI jobs passed in [run 52958525492](https://github.com/barny-dev/canban/actions/runs/52958525492). This acceptance is for task 4; final delivery and exact-head CI remain pending.

## 5/5 — Final verification and delivery

The acceptance evidence above records R01–R04 and R08 fixed and independently
accepted, T01–T06 and R06–R07 accepted in task 3, and R05 and C01–C04 accepted
in task 4. Later changes through task 4 preserve the pure domain planner,
store orchestration and platform interfaces. The test matrix above and the
repository tests cover simulated acknowledged-prefix recovery, invalid commands
without filesystem calls, restart, framing, corruption, checkpoint scheduling,
retry and close. The durability model and indistinguishable missing-suffix
limitation are described in [docs/durability.md](docs/durability.md).

The final delivery audit identified missing explicit store-level evidence for
column move and used-label deletion. `tests/store/test_store_api.c` now executes
both through the library, checks the label cascade and column order, and compares
the complete state after a journal-only simulated power crash and reopen.
The existing coverage is bounded and does not enumerate every possible partial
persistence image or invalid-input combination. Real process termination is not
a power-loss test.

The format and whole-root backup procedure are documented in
[README.md](README.md) and [docs/format-v1.md](docs/format-v1.md). Windows
filesystem and durability support remain deferred; Windows CI tests portable
components only. Owner-driven idle maintenance and other non-blocking follow-ups
are recorded in [docs/FOLLOWUPS.md](docs/FOLLOWUPS.md). No independent
persisted commit frontier or later-stage functionality was added.

**Completion decision:** implementation and review prerequisites are addressed,
subject to final-head CI and independent delivery review. Exact-head results and
PR readiness are recorded on the PR rather than as an obsolete SHA in this file.
