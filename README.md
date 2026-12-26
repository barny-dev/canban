# canban

canban is a planned local-first, filesystem-backed Kanban application in C11, with a daemon and TUI, CLI, MCP and HTTP interfaces. Stage 00 provides build and test infrastructure only. `canban` and `canband` currently accept only `--version`; all other invocations fail with a message.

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

- 00: Repository initialization and development infrastructure (current).
- 01: Standalone database.
- 02: Daemon and CLI.
- 03: Terminal UI.
- 04: Live updates.
- 05: MCP.
- 06: HTTP.
- 07: Distribution and release readiness.
