# canban

canban is a local-first Kanban project in C11, intended for people, scripts and AI agents. It keeps data in a filesystem-owned store with readable snapshots and crash-aware persistence. The planned `canband` daemon will own one store; `canban` will provide terminal and command-line clients and an MCP adapter, with optional HTTP access planned. Clients will share a command/query model through the daemon. The single owner is essential: snapshots are not an invitation to edit live files or use a synchronized multiwriter directory.

## Status

Repository infrastructure (Stage 00) and the standalone database (Stage 01) are complete and merged. The library implements boards, custom columns, labels, cards, revisions, WIP admission, filtering and ordering, journal recovery and checkpointing. The `canban` and `canband` executables currently only accept `--version`. There is no usable Kanban UI or CLI, daemon, IPC, subscriptions, HTTP, MCP or distribution yet.

Daemon and CLI are next; the TUI, live updates, MCP, HTTP and distribution are planned. This repository is not yet a usable application.

## Build and explore

You need CMake 3.21 or newer and a C11 compiler. By default CMake fetches the pinned yyjson 0.10.0 source archive and verifies its checksum. Offline and system dependency options, strict warnings, sanitizers and parser fuzzing are in [CONTRIBUTING.md](CONTRIBUTING.md).

```sh
cmake --preset debug -DCANBAN_WARNINGS_AS_ERRORS=ON
cmake --build --preset debug
ctest --preset debug
```

This produces libraries, test executables and the two placeholder executables. On POSIX, the following selects API, simulated crash and real process-crash tests:

```sh
ctest --preset debug -R '^(store_api|process_crash|complex_crash)$'
```

Use `release` for optimized builds and `sanitizer` for ASan/UBSan on supported Linux compilers. GitHub Actions validates Linux GCC and Clang, macOS Clang, Windows MSVC portable components and Linux sanitizers. Windows currently has no native filesystem/time/random adapter or database durability support; its tests use portable components and a simulated filesystem.

## Explore the implementation

- [Database implementation and integration](docs/database.md), [format v1](docs/format-v1.md), [durability](docs/durability.md), and [follow-ups](docs/FOLLOWUPS.md).
- [Store API](include/canban/store.h), [domain](src/domain), [store](src/store), [platform](src/platform), and [tests](tests).
- [Contributing and build options](CONTRIBUTING.md).

Licensed under the [MIT license](LICENSE).
