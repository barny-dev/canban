# canban — Initial design

A local-first, filesystem-backed Kanban system written in C, with a terminal UI and interfaces for humans, scripts and AI agents.

canban is a standalone task management service, with the TUI as one of several clients. This document captures the initial architectural proposal; implementation details and dependency choices remain subject to validation.

> Project direction and illustrative design examples. The [stage specifications](README.md) refine this overview and take precedence where more specific. Only the standalone database is currently implemented; commands and interfaces below describe planned behavior. In particular, the journal-flush durability clarification in [Stage 01](01-database.md#6-commit-checkpoint-and-recovery) governs recovery, and [Stage 02](02-daemon-cli.md#2-modules-and-concurrency) refines daemon concurrency.

## 1. User experience

```text
canban / ConventDB                                     ● connected
───────────────────────────────────────────────────────────────────
 BACKLOG                  IN PROGRESS              DONE
 ┌─────────────────────┐  ┌─────────────────────┐  ┌───────────────┐
 │ C-12                │  │ C-8                 │  │ C-1           │
 │ Catalog compaction  │  │ WAL implementation  │  │ FS interface  │
 └─────────────────────┘  └─────────────────────┘  └───────────────┘
 ┌─────────────────────┐  ┌─────────────────────┐  ┌───────────────┐
 │ C-15                │  │ C-11                │  │ C-4           │
 │ Recovery benchmarks │  │ Durability metadata │  │ Simulated FS  │
 └─────────────────────┘  └─────────────────────┘  └───────────────┘
 ┌─────────────────────┐
 │ C-19                │
 │ Windows FS support  │
 └─────────────────────┘
───────────────────────────────────────────────────────────────────
 h/l Column · j/k Card · n New · m Move · / Search · Enter Open
```

The TUI should be fast, minimalist and keyboard-oriented.

Core interactions:

- Navigate between columns and cards.
- Create, edit, move and reorder cards.
- Open a card's detailed view.
- Switch between boards.
- Filter by labels, assignees or text.
- Edit Markdown descriptions using an external editor (`$EDITOR`).
- Receive live updates from other clients.

Vim-style bindings should supplement standard arrow-key navigation.

## 2. System architecture

```text
 TUI       CLI       MCP adapter       HTTP client
  └─────────┴─────────────┘                  │
       Local IPC                         HTTP
            │                               │
 ┌──────────┴───────────────────────────────┴───────────┐
 │ canband                                              │
 │                                                      │
 │ Request dispatch / command handling                  │
 │ Domain logic                 Event subscriptions     │
 │ In-memory state + persistence engine                 │
 └──────────────────────────┬───────────────────────────┘
                            │
                   Filesystem database
```

There are two executables:

| Executable | Responsibility |
|---|---|
| `canban` | TUI, CLI and MCP server adapter |
| `canband` | Daemon, database ownership, command execution, HTTP server |

All reads and writes go through the daemon. Clients never modify database files directly. This provides a single source of truth, makes concurrency straightforward and ensures that changes made by an AI agent immediately appear in the TUI.

## 3. Domain model

A database contains independent boards. A board contains an ordered set of columns, label definitions, configuration and cards. Every card belongs to a column.

### Board

- Immutable unique ID
- Human-readable name
- Description
- Ordered columns
- Label definitions
- Card ID sequence
- Configuration
- Revision

### Column

- Immutable unique ID
- Name
- Optional work-in-progress limit

Columns are entirely user-defined. There is no hardcoded workflow or status enumeration.

### Card

- Immutable unique ID
- Human-readable board-local reference, e.g. `CDB-42`
- Title
- Markdown description
- Column
- Labels
- Optional assignee, priority and due date
- Creation and modification dates
- Revision
- Optional checklist

Accounts, permissions, custom fields, subtasks and complex dependency graphs are outside the initial version.

## 4. Filesystem database

Use an actual filesystem-based database, rather than wrapping SQLite. The files should be human-readable, inspectable and easy to back up, while persistence has explicit crash-recovery semantics.

### Directory structure

```text
canban-data/
├── database.json
├── database.lock
├── journal/
│   ├── 000000000001.log
│   └── 000000000002.log
└── boards/
    └── 01JQ8E7M.../
        ├── board.json
        └── cards/
            ├── 01JQ8F1A....json
            ├── 01JQ8F2B....json
            └── 01JQ8F3C....json
```

IDs are independent of titles, board names and card references. Renaming a board does not involve renaming directories.

### board.json

```json
{
  "id": "01JQ8E7M",
  "name": "ConventDB",
  "prefix": "CDB",
  "revision": 24,
  "next_card_number": 43,
  "columns": [
    {"id": "backlog", "name": "Backlog"},
    {"id": "doing", "name": "In progress", "wip_limit": 3},
    {"id": "done", "name": "Done"}
  ]
}
```

### Card file

```json
{
  "id": "01JQ8F1A",
  "number": 42,
  "revision": 7,
  "title": "Implement WAL recovery",
  "description": "Recover the durable WAL prefix.\n\n## Requirements\n...",
  "column_id": "doing",
  "position": 2048,
  "labels": ["storage", "recovery"],
  "created_at": "2026-12-26T12:00:00Z",
  "updated_at": "2026-12-26T12:30:00Z"
}
```

Use JSON throughout the persistence layer, including Markdown descriptions encoded as strings. Separate Markdown files could be offered as an export format rather than introducing additional files that must be updated atomically.

### Card ordering

Use integer positions with gaps:

| Card | Before insertion | After insertion |
|---|---:|---:|
| A | 1024 | 1024 |
| New card | — | 1536 |
| B | 2048 | 2048 |
| C | 3072 | 3072 |

This normally makes moving a card an update to a single file. When the gap is exhausted, the daemon rebalances the positions within that column as one transaction.

## 5. Persistence and durability

Given the expected workload of a Kanban application, the database does not need a sophisticated concurrent storage engine.

- Load the database into memory at daemon startup.
- Maintain in-memory indexes by board, card ID, column and card reference.
- Serialize all mutations through a single writer.
- Use an append-only, checksummed transaction journal for durability.
- Materialize the committed state into individual JSON files.
- Periodically checkpoint and reclaim the journal.

### Write flow

1. Receive command: validate request and expected revision.
2. Prepare transaction: construct all resulting entity changes.
3. Append journal record: write a complete checksummed transaction.
4. Flush journal: establish the durability boundary.
5. Apply to memory: publish the new committed state.
6. Respond and notify: acknowledge the client and emit change events.
7. Checkpoint: materialize files and advance the checkpoint frontier.

The journal is useful because even this relatively simple database has multi-entity operations:

- Creating a card and advancing the board's card sequence.
- Removing a column and relocating its cards.
- Rebalancing card positions.
- Deleting a board.

A journal record could contain full resulting entity images rather than low-level changes, simplifying idempotent replay.

### Recovery

1. Acquire exclusive ownership of the database.
2. Load materialized entities and checkpoint metadata.
3. Validate journal records.
4. Replay committed changes newer than the checkpoint, including partially materialized transactions.
5. Start serving requests.

File materialization should use temporary files, replacement and the appropriate platform-specific durability mechanisms. Journal entries cannot be reclaimed until the corresponding files and checkpoint are durable.

This is deliberately much less sophisticated than ConventDB: one writer, one commit sequence, no storage units, and no need for independently advancing durability frontiers.

## 6. Daemon

`canband` is responsible for:

- Database lifecycle and exclusive ownership.
- Request handling.
- Domain validation.
- Transaction execution.
- Client connections.
- Event subscriptions.
- Persistence and checkpointing.
- HTTP serving, when enabled.

### Concurrency model

```text
             IPC / HTTP event loop
                   /        \
         Queries              Commands
         Read memory          Serialized mutations
                                    |
                              Persistence worker
```

Use an event loop for networking and connections, with a dedicated persistence worker for blocking filesystem operations.

There is no need for a thread per connection, a general-purpose scheduler or per-board locking.

### Daemon management

```sh
canban daemon start
canban daemon stop
canban daemon status
canban daemon logs
```

For convenience, the CLI and TUI can automatically start the daemon when no daemon is running locally.

It should also be possible to run it in the foreground:

```sh
canband --data-dir ./project-tasks --foreground
```

This allows integration with systemd, launchd, Windows process supervisors and containers.

## 7. CLI

The CLI should be a fully functional interface, not just a companion to the TUI.

### Boards

```sh
canban board create "ConventDB" --prefix CDB
canban board list
canban board show CDB
canban board use CDB
```

### Columns

```sh
canban column add "In review"
canban column move "In review" --after "In progress"
canban column rename "Doing" "In progress"
```

### Cards

```sh
canban card create "Implement WAL recovery"
canban card show CDB-42
canban card edit CDB-42
canban card move CDB-42 "In progress"
canban card move CDB-42 --before CDB-38
canban card label CDB-42 storage
canban card delete CDB-42
```

### Queries and scripting

```sh
canban card list --column "In progress"
canban card list --label storage
canban card list --search "recovery"
canban card list --json
canban card list --tsv
canban card watch --json
```

All structured commands should provide machine-readable output, stable exit codes and clear separation between stdout and stderr.

### Shortcuts

Frequently used operations deserve shorter forms:

```sh
canban add "Implement HTTP server"
canban list
canban show CDB-42
canban move CDB-42 done
canban tui
```

Running `canban` without arguments opens the TUI.

## 8. Communication protocol

Use a versioned, length-prefixed JSON protocol over platform-appropriate local IPC:

- Linux and macOS: Unix-domain sockets.
- Windows: named pipes.

All interfaces should translate requests into the same internal command and query representation.

Example request:

```json
{
  "id": 123,
  "method": "card.move",
  "params": {
    "card": "CDB-42",
    "column": "done",
    "expected_revision": 7
  }
}
```

Response:

```json
{
  "id": 123,
  "result": {
    "card": "CDB-42",
    "revision": 8,
    "sequence": 1249
  }
}
```

Clients can subscribe to changes:

```json
{
  "event": "card.updated",
  "sequence": 1249,
  "board": "CDB",
  "data": {
    "card": "CDB-42",
    "column": "done",
    "revision": 8
  }
}
```

Revisions prevent silent overwriting of concurrent edits. Sequence numbers allow clients to detect missing changes and refresh their state.

## 9. MCP integration

The same `canban` executable can expose an MCP server over standard input and output:

```sh
canban mcp
```

```text
AI agent <── MCP stdio ──> canban mcp <── local IPC ──> canband
```

### MCP tools

| Tool | Purpose |
|---|---|
| `list_boards` | Discover boards |
| `get_board` | Retrieve board configuration and columns |
| `list_cards` | Filter and search cards |
| `get_card` | Retrieve detailed card information |
| `create_card` | Register new work |
| `update_card` | Modify card properties |
| `move_card` | Change status or position |
| `delete_card` | Remove a card |

Example configuration for an MCP client:

```json
{
  "mcpServers": {
    "canban": {
      "command": "canban",
      "args": ["mcp"]
    }
  }
}
```

An agent could discover outstanding work, move a card into progress, execute its task, update its description and move it into review. A human observing the TUI sees those changes live.

Introduce an optional `--read-only` MCP mode and board allowlists.

## 10. HTTP API

HTTP is an optional additional daemon transport.

```sh
canband --http 127.0.0.1:7654
```

A straightforward REST API:

| Method | Path |
|---|---|
| GET | /v1/boards |
| POST | /v1/boards |
| GET | /v1/boards/{id} |
| GET | /v1/boards/{id}/cards |
| POST | /v1/boards/{id}/cards |
| GET | /v1/cards/{id} |
| PATCH | /v1/cards/{id} |
| DELETE | /v1/cards/{id} |
| POST | /v1/cards/{id}/move |
| GET | /v1/events |

The events endpoint uses Server-Sent Events.

```sh
curl -X POST http://localhost:7654/v1/cards/CDB-42/move \
  -H 'Content-Type: application/json' \
  -d '{"column":"done","expected_revision":7}'
```

HTTP should be disabled by default, bind to loopback by default when enabled, and require authentication for non-loopback access. Remote deployment should use TLS, typically through a reverse proxy.

This allows a web UI, mobile application or integration to be developed later without changing the core service.

## 11. TUI views

- **Board view:** navigate, reorder and move cards within horizontally arranged columns.
- **Card view:** open a card and read or edit its Markdown description and metadata.
- **Board switcher:** quick navigation between projects.
- **Search view:** search or filter across cards or boards, presenting a navigable list of matches.

Board rendering should support horizontal scrolling, so the number of columns is not limited by terminal width.

The TUI should also gracefully handle small terminal windows, monochrome terminals and Unicode character width.

## 12. C implementation and dependencies

Target **C11**, with a small number of established dependencies and CMake as the build system.

| Component | Proposed technology |
|---|---|
| Language | C11 |
| Build system | CMake |
| Networking, IPC and event loop | libuv |
| JSON | yyjson |
| HTTP | llhttp or a small embedded HTTP server library |
| TUI | Portable custom rendering layer |
| Testing | CTest and a lightweight C test framework |

Consider implementing a small terminal-rendering abstraction rather than maintaining separate ncurses and Windows implementations. This is feasible because the application does not need complex graphical widgets.

The choice needs validation against Windows console behavior, Unicode handling and terminal resizing before committing to it.

### Cross-platform abstraction

Isolate platform-dependent code in a thin layer covering:

- Filesystem durability and file replacement.
- Exclusive database locking.
- Application configuration and data directories.
- Daemon spawning.
- Terminal modes and input.
- External editor invocation.
- Time and random ID generation.

Everything else should be platform-independent C.

### Repository structure

```text
canban/
├── CMakeLists.txt
├── include/
│   └── canban/
├── src/
│   ├── domain/
│   ├── store/
│   │   ├── journal.c
│   │   ├── snapshot.c
│   │   ├── recovery.c
│   │   └── index.c
│   ├── service/
│   │   ├── command.c
│   │   ├── query.c
│   │   └── events.c
│   ├── protocol/
│   ├── daemon/
│   ├── client/
│   ├── cli/
│   ├── tui/
│   ├── mcp/
│   ├── http/
│   └── platform/
│       ├── posix/
│       └── windows/
├── apps/
│   ├── canban.c
│   └── canband.c
├── tests/
├── docs/
└── .github/workflows/
```

### Internal architecture

The internal modules should depend on explicit C interfaces rather than global singleton state.

For example, the filesystem interface could look like:

```c
typedef struct cb_fs {
    void *ctx;

    cb_status (*read)(
        void *ctx,
        const char *path,
        cb_buffer *out
    );

    cb_status (*atomic_replace)(
        void *ctx,
        const char *path,
        const void *data,
        size_t size
    );

    cb_status (*remove)(
        void *ctx,
        const char *path
    );
} cb_fs;
```

The complete interface would additionally cover journal append, synchronization, directory operations and locking.

Much like ConventDB, this enables testing persistence logic against simulated filesystem failures without coupling domain logic to OS-specific behavior.

## 13. Implementation roadmap

1. **Standalone database:** domain structures, CRUD, journal, materialization, recovery, locking and tests.
2. **Daemon and CLI:** local IPC, daemon lifecycle, command dispatch, client library and structured CLI output.
3. **Terminal UI:** rendering, keyboard navigation, card and board operations, external editor integration.
4. **Live updates:** subscriptions, event sequencing, concurrent-edit detection and client resynchronization.
5. **MCP:** stdio transport, tool definitions and integration tests.
6. **HTTP:** REST API, SSE, authentication and optional remote access.
7. **Distribution:** Linux, macOS and Windows CI, release binaries, installation and documentation.

## 14. Design principles

- **Local-first.** No external service is required.
- **Filesystem-native.** Data is stored in inspectable files under the user's control.
- **Daemon-owned.** Mutations always go through one consistent execution model.
- **Interface-agnostic.** The TUI, CLI, MCP and HTTP are peers.
- **Agent-friendly.** Machine-readable interfaces are first-class features.
- **Small and portable.** Native executables, few dependencies, low resource usage.

The principal design assumptions are that the database is single-owner, that filesystem files are human-readable but not intended for direct modification while the daemon is running, and that multi-user collaboration is outside the initial scope.

These assumptions keep canban small enough to be an achievable C project while still making it useful for managing personal and agent-driven software development.
