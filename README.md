# canban

canban is a planned local-first, filesystem-backed Kanban application in C11, with a daemon and TUI, CLI, MCP and HTTP interfaces. The standalone database library is in development. `canban` and `canband` currently accept only `--version`; all other invocations fail with a message.

## Build and test

CMake 3.21 or newer and a C11 compiler are required. The intended development toolchains are GCC and Clang on Linux, Apple Clang on macOS, and MSVC on Windows. The CI workflow tests these toolchains; platform support and durability guarantees remain to be established by later stages.

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

Replace `debug` with `release` for an optimized build. On Linux with GCC or Clang, use `sanitizer` for ASan and UBSan. Presets support both single- and multi-configuration generators. Set `CANBAN_BUILD_TESTS=OFF` to omit tests; set `CANBAN_WARNINGS_AS_ERRORS=ON` for strict project warnings.

By default CMake downloads yyjson 0.10.0 from its upstream source archive and verifies its SHA-256 digest. yyjson is MIT licensed; its license is included in the source archive. For offline builds, pre-download that exact archive, verify the SHA-256 in `CMakeLists.txt`, extract it, and configure with `-DFETCHCONTENT_SOURCE_DIR_YYJSON=/absolute/path/to/yyjson-0.10.0`. Alternatively, install yyjson headers and library and pass `-DCANBAN_USE_SYSTEM_DEPS=ON`; set `CMAKE_PREFIX_PATH` if needed. System dependency versions are managed by the user. Review upstream releases, security advisories and license on dependency updates, pin the new archive and checksum, and run CI. Nothing is downloaded at application runtime.

## Roadmap

- 00: Repository initialization and development infrastructure.
- 01: Standalone database (in progress).
- 02: Daemon and CLI.
- 03: Terminal UI.
- 04: Live updates.
- 05: MCP.
- 06: HTTP.
- 07: Distribution and release readiness.

## Database library

The Stage 01 draft exposes typed requests and owned query results through
`include/canban/store.h`. On POSIX, `include/canban/posix.h` supplies the
filesystem, secure random, UTC clock and monotonic clock adapters. The root
must be an existing empty directory when creating a database. Keep the
filesystem adapter alive until the store closes; free query and commit results
with their matching functions. The API is single-thread-affine.

The single-threaded owner must query `cb_store_maintenance_deadline` and call
`cb_store_poll` on the owning thread when the deadline expires, including when
no requests arrive. The eventual daemon must integrate this deadline into its
event loop. A zero deadline means maintenance is due immediately. Mutations also check the
deadline and initiate a checkpoint after 100 effective transactions. A commit
remains successful if later maintenance fails; inspect `maintenance_status`.
Check `cb_store_health` after an error: retry maintenance with backoff when it
returns `CB_OK`, or close and reopen when it returns `CB_REOPEN_REQUIRED`.
`CB_CORRUPT` reports corruption. The deadline API returns these terminal health
statuses without scheduling another timer.
A commit returning `CB_OUTCOME_UNKNOWN` may have taken effect: do not retry it
blindly; close and reopen to recover.

## Format and backups

The data root contains `database.json`, the stable `database.lock`, numbered
files in `journal/`, and JSON snapshots under `boards/<id>/`. Journal records
are checksummed binary frames with JSON payloads; the other data files are
UTF-8 JSON. Snapshots can temporarily lag or be ahead of the checkpoint, so
individual files are not an independent backup.

Stop the daemon or checkpoint and close the store before copying the **entire**
data root. Do not edit the live files or put the live database on a network or
cloud-synchronized filesystem. The [v1 format](docs/format-v1.md) and [durability contract](docs/durability.md)
describe the on-disk representation and its limits; platform limitations are tracked in
[docs/FOLLOWUPS.md](docs/FOLLOWUPS.md).

With Clang and libFuzzer available, build the parser fuzz target separately:

```sh
cmake -S . -B build/fuzz -DCMAKE_C_COMPILER=clang -DCANBAN_BUILD_TESTS=OFF -DCANBAN_BUILD_FUZZERS=ON
cmake --build build/fuzz --target fuzz_parser
build/fuzz/fuzz_parser -max_total_time=60
```
