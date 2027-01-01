# Specifications

These repository-versioned design and stage documents are the single canonical specification source. Earlier external copies are historical migration inputs, not a separately maintained authority.

These documents record the intended and accepted project contracts. Changes to them are reviewed in Git alongside the affected implementation where practical. The [design](design.md) describes the project direction; the stage documents specify detailed requirements. Approved narrower stage refinements take precedence over general illustrative sketches. Examples for planned stages are designs, not runnable features.

| Document | Purpose | Status |
| --- | --- | --- |
| [Design](design.md) | Overall product and architecture | Direction, refined by stages |
| [00: Repository setup](00-setup.md) | Build, test and CI infrastructure | Completed milestone |
| [01: Database](01-database.md) | Domain, storage and durability | Completed milestone; see current implementation below |
| [02: Daemon and CLI](02-daemon-cli.md) | Single store owner, local protocol and commands | Next stage, planned |
| [03: TUI](03-tui.md) | Interactive terminal client | Planned |
| [04: Live updates](04-live-updates.md) | Events, subscriptions and concurrent edits | Planned |
| [05: MCP](05-mcp.md) | Agent-facing protocol adapter | Planned |
| [06: HTTP](06-http.md) | Optional HTTP transport | Planned |
| [07: Distribution](07-distribution.md) | Release readiness and packaging | Planned |

For delivered behavior and current limitations, see the [database reference](../database.md), [format](../format-v1.md), [durability](../durability.md), and [follow-ups](../FOLLOWUPS.md). The [Stage 01 retrospective](../history/stage-01.md) records historical evidence, not current requirements. Task-specific instructions do not supersede accepted specifications without an explicit owner-approved decision; resolve conflicts through the owner-approved change process.
