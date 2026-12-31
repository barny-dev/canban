# Platform and integration follow-ups

- Implement native Windows filesystem and system adapters with appropriate path handling, exclusive locking, same-volume replacement and file and directory durability. Portable Windows tests do not establish native storage support.
- The future store owner must integrate its maintenance deadline into its event loop, including idle periods, handle backoff and recovery, and reconcile ambiguous outcomes. The current contract is in [database.md](database.md#owning-a-store).
- Planning may repeat when another generated ID or timestamp is needed. Measure commands that create many IDs before deciding whether to optimize.
- The simulator samples persistence states and failures rather than enumerating all images. Process-kill testing is not a power-loss test; parser smoke is not exhaustive fuzzing. Some snapshot allocation and raw input ceiling paths lack exhaustive fault injection. See the [test map](database.md#test-evidence-and-limits).

## macOS CI capacity

On 2026-12-28 GitHub-hosted macOS jobs had repeatedly queued or been cancelled before executing. The 45-minute job timeout does not guarantee runner allocation. The historical Stage 01 exception applied only to that stage; current required checks need current explicit authorization for any waiver.

If scarcity persists, evaluate [Namespace](https://namespace.so/pricing) as a managed native Apple Silicon GitHub Actions runner. Verify availability, labels, compiler/CMake prerequisites, cost controls and filesystem test semantics before changing CI. Indicative Developer pay-as-you-go pricing checked 2026-12-28 was $0.06 per minute for 4 vCPU / 7 GB (about $0.30 per five-minute run, or $30 per 100), excluding other fees and taxes; verify current pricing before adoption. This note authorizes no purchase, account creation or migration. Fly.io Sprites may help Linux development but do not replace native macOS filesystem testing.
