# Database format v1

The database root is owned by one open store. `database.lock` is a stable
OS-held lock file and is never removed as stale-PID cleanup. `database.json`
contains `format_version: 1`, a 32-character lowercase hexadecimal
`database_id`, and `checkpoint_sequence`. Persisted counters and positions are
integers no greater than 2^53−1.

Snapshots are UTF-8 JSON with a trailing newline:

- `boards/<board-id>/board.json` contains the board ID, prefix, name,
  description, revision, next card number, ordered columns, label definitions,
  and optional configuration. Columns and labels are stored inline.
- `boards/<board-id>/cards/<card-id>.json` contains the card and board IDs,
  board-local number, title, description, column, position, label IDs, nullable
  assignee/priority/due date, timestamps, revision, and checklist.

IDs in managed paths are validated 128-bit IDs encoded as lowercase hex. The
`.canban-tmp-<32-hex-id>` pattern is reserved for same-directory snapshot
writes. `.database.json.init.tmp` and `.database.json.checkpoint.tmp` are
reserved in the root. Other unexpected files in managed snapshot directories
cause an error and are not deleted.

The journal uses `journal/<12-digit-segment-number>.log`. Each segment starts
with `CBJNL001`, little-endian u64 segment number and first sequence, and a
little-endian CRC32C of those preceding 24 bytes. Each transaction is `CBTX`,
LE u32 JSON payload length, LE u64 commit sequence, the UTF-8 JSON payload, and
LE u32 CRC32C of all preceding bytes of the frame. The CRC32C check vector
`123456789` is `e3069283`. Payloads are limited to 64 MiB. A transaction's
`changes` array contains full board/card images for puts and explicit keys for
deletes. Segment rotation does not split a transaction.

A flushed journal record establishes commit durability. Snapshot files may be
partly ahead of `checkpoint_sequence` after a crash. Recovery loads individual
images, replays complete transactions above the checkpoint, then validates the
whole state. Earlier journal segments are removed only after snapshot effects
and the new manifest are durable; the active segment is retained. The precise
crash and observable-gap contract is described in [durability.md](durability.md).

Checkpoint and close the store where possible, check errors, then copy the entire
closed root, including the journal and manifest. A daemon is not implemented yet. Do not copy selected snapshots as an
independent backup and do not modify files while the store is open.

