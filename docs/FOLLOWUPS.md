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
  A reclaim-only failure leaves an immediate maintenance deadline; the owner
  should retry with backoff on persistent errors. The durable checkpoint stays
  valid and the retry does not rewrite snapshots. A materialization or uncertain
  manifest failure requires closing and reopening before further writes. Check
  `cb_store_health` after an error: `CB_REOPEN_REQUIRED` requests close and
  reopen, `CB_CORRUPT` reports corruption, and `CB_OK` allows retry with
  backoff. The deadline API returns the health status without a timer when the
  store cannot safely retry. Never transparently retry an ambiguous command.
  Deadlines use absolute monotonic seconds, with zero meaning immediately due.
  A clock read failure, overflow or observed regression causes an immediate
  checkpoint attempt; a safe failure leaves it immediately due. Clock changes
  between observations and elapsed time while closed cannot be reconstructed.
  The owner can retrieve and clear observed failures, regressions or deadline
  overflow using `cb_store_take_clock_anomaly`, even after a successful poll.
  Recovery schedules reclaim for validated, covered sealed segments after its
  durability barrier. A successful no-op may service already-due maintenance;
  it does not itself mutate data or advance the transaction count or sequence.

## macOS CI capacity (2026-12-28)

GitHub-hosted macOS jobs have repeatedly remained queued or been cancelled
before any build steps execute. The macOS job execution timeout is now 45
minutes; a longer execution timeout does not guarantee runner allocation.
For Stage 01, macOS success is temporarily optional under the exception in
[AGENTS.md](../AGENTS.md). Keep the native job enabled and report its status.

If runner scarcity persists, evaluate [Namespace](https://namespace.so/pricing)
as a managed, on-demand Apple Silicon GitHub Actions runner. It can provide
native macOS coverage without operating a physical Mac. Verify availability,
runner labels, compiler/CMake prerequisites, cost controls and filesystem test
semantics before changing CI. Indicative Developer pay-as-you-go pricing
checked 2026-12-28: 4 vCPU / 7 GB at $0.06 per minute (about $0.30 for a
five-minute run, or $30 per 100 such runs), excluding any other fees or taxes;
confirm current pricing before adoption. No purchase, account creation or CI
migration is authorized by this note.

Fly.io Sprites are another option for persistent Linux development/build
environments, but cannot substitute for native macOS filesystem testing.

