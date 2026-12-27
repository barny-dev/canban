# Platform and integration follow-ups

- Planning is replayed when another generated ID or timestamp is needed.
  This preserves deterministic planning and avoids requesting unused inputs,
  but commands creating many IDs may repeat work; measure and optimize if it
  becomes significant.

- The filesystem adapter currently supports POSIX only. A Windows adapter
  using native UTF-16 paths, exclusive locking, same-volume replacement, and
  explicit file and directory durability remains to be implemented. Passing
  portable tests on Windows does not imply Windows storage support.
- The store is single-thread-affine and does not create its own timer thread.
  Its owner must use `cb_store_maintenance_deadline` and call `cb_store_poll`
  on the owning thread when that deadline expires, including while idle.
  Mutating calls also check the deadline and
  trigger a checkpoint after 100 effective transactions. A post-commit
  maintenance failure is reported in `maintenance_status`; it does not turn
  an acknowledged commit into a failed command.
