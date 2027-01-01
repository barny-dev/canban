# Contributing

Start with the [README](README.md) and [database reference](docs/database.md). Build and run relevant CTest presets before submitting changes. Add focused, deterministic tests for behavior and failure cases. GitHub Actions is authoritative; CI treats warnings as errors for project code.

## Building and testing

CMake 3.21 or newer and a C11 compiler are required. The `debug`, `release` and `sanitizer` configure, build and test presets work with single- and multi-configuration generators. The sanitizer preset enables ASan/UBSan on compatible Linux toolchains.

```sh
cmake --preset debug -DCANBAN_WARNINGS_AS_ERRORS=ON
cmake --build --preset debug
ctest --preset debug
```

Set `CANBAN_BUILD_TESTS=OFF` to omit tests. By default CMake fetches yyjson 0.10.0 and verifies the SHA-256 pinned in `CMakeLists.txt`. For offline builds, obtain and verify that exact archive, extract it, and configure with `-DFETCHCONTENT_SOURCE_DIR_YYJSON=/absolute/path/to/yyjson-0.10.0`. Alternatively install yyjson headers and library and use `-DCANBAN_USE_SYSTEM_DEPS=ON`, setting `CMAKE_PREFIX_PATH` if needed. System versions are managed by the user. Review upstream releases, security advisories and license on dependency updates, pin the archive and checksum, and run CI. Nothing is downloaded at application runtime.

With Clang and libFuzzer available, build the parser fuzz target separately:

```sh
cmake -S . -B build/fuzz -DCMAKE_C_COMPILER=clang -DCANBAN_BUILD_TESTS=OFF -DCANBAN_BUILD_FUZZERS=ON
cmake --build build/fuzz --target fuzz_parser
build/fuzz/fuzz_parser -max_total_time=60
```

## Code and tests

`src/domain` contains platform-independent model, validation and planning; `src/store` owns persistence and coordinates domain and platform interfaces; `src/platform` isolates filesystem, locking, time and randomness. POSIX adapters exist; Windows native storage does not. Public interfaces are in `include/canban`, private headers near implementation. Tests live under `tests/unit`, `tests/store`, `tests/support` and `tests/fuzz`. The application entry points are placeholders. Service, protocol and clients are planned; clients must not access the store directly. Add directories and separately compiled targets when needed, avoiding speculative interfaces.

Write portable C11 with explicit interfaces and no global mutable state. Follow `.clang-format`, use clear names, check allocation and arithmetic failures, and initialize output pointers before fallible calls. Make ownership and lifetimes explicit; pair allocations and returned resources with their matching cleanup functions. Propagate errors, distinguish invalid requests, I/O errors, corruption and uncertain durability, and do not silently discard failures.


## Specifications and documentation

Read the relevant [specifications](docs/specifications/README.md) at the appropriate revision and affected implementation references before changing behavior. The repository-versioned design and stage documents are the single canonical specification source; earlier external copies are historical migration inputs, not a separately maintained authority. Specifications describe accepted intent; implementation references describe delivered behavior; retrospectives are historical. Task instructions do not override accepted specifications without an explicit owner-approved decision. Resolve conflicts through the owner-approved change process and include approved specification changes in the same PR where practical.

Keep private source locations, task prompts, credentials, personal or secret material and internal work logs out of tracked documentation, public PR descriptions and reports intended for publication.

For each PR assess README status and roadmap, specifications, examples, interfaces, format and durability contracts, build and platform support, limitations and follow-ups. Update affected pages with the code or explain why none need changes. Identify deferred documentation and justify its scope. A sub-PR does not automatically complete a stage. Verify links and anchors, source and test references, runnable examples and claims against code, tests and relevant CI; distinguish portable coverage from native durability and tests from guarantees. Implementation reports and independent reviews should address documentation impact, any relevant divergence, status accuracy, navigation and test/CI evidence. Incorrect or missing affected documentation is actionable.
