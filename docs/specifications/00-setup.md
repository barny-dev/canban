# canban — Stage 00: Repository initialization

> Completed milestone. Constraints below describe the Stage 00 delivery, not a prohibition on subsequent stages.

## Objective

Initialize the canban repository and establish the development infrastructure required for Stage 01 (Standalone database).

Repository: https://github.com/barny-dev/canban

Default branch: `master`

canban is a cross-platform, local-first, filesystem-backed Kanban application written in C11, with a daemon and TUI, CLI, MCP and HTTP interfaces.

This task is exclusively about repository initialization, build infrastructure and development tooling. Do not implement application functionality.

## 1. Context

Consult the [design](design.md), [database](01-database.md), and [distribution](07-distribution.md) specifications for architectural context.

## 2. Repository structure

Establish the following intended structure:

```text
canban/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── CONTRIBUTING.md
├── AGENTS.md
├── .gitignore
├── .editorconfig
├── .clang-format
├── cmake/
├── include/
│   └── canban/
├── src/
│   ├── domain/
│   ├── store/
│   ├── service/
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
│   ├── unit/
│   ├── store/
│   ├── integration/
│   └── fixtures/
├── docs/
└── .github/
    └── workflows/
        └── ci.yml
```

This is the intended eventual layout. Do not populate future modules with unnecessary placeholder source files or speculative interfaces. Document directories that are not yet needed rather than manufacturing code to occupy them.

## 3. Build system

Use CMake and C11.

Requirements:

- Require C11 and disable compiler-specific language extensions where possible.
- Support GCC, Clang, Apple Clang and MSVC.
- Enable appropriate compiler warnings for project-owned code.
- Enable warnings-as-errors in CI for project-owned code.
- Keep compiler-specific flags isolated in CMake configuration.
- Support out-of-source builds.
- Provide CMake presets for debug, release and sanitizer builds.
- Provide `CANBAN_BUILD_TESTS` and `CANBAN_USE_SYSTEM_DEPS` options, consistent with the distribution specification.
- Avoid unnecessary custom build scripts or additional build systems.

Ensure that the build configuration can accommodate future separately compiled libraries, including `cb_domain`, `cb_store` and `cb_platform`.

Do not implement those libraries or define speculative public APIs during Stage 00.

## 4. Dependencies

Set up reproducible dependency management using CMake FetchContent or vendored sources.

Integrate **yyjson**, which is required by Stage 01.

- Select a stable version compatible with the supported platforms.
- Pin the exact dependency version or immutable revision.
- Verify source integrity where applicable.
- Keep third-party compiler settings separate from project settings.
- Support using a system-provided dependency when explicitly configured.
- Document the dependency acquisition and offline build strategy.

Do not integrate libuv, HTTP parsers or terminal libraries yet. These belong to subsequent stages.

Do not introduce a C package manager unless genuinely required.

## 5. Executables

Create minimal buildable entry points for the two eventual executables:

- `canban`
- `canband`

Both should support `--version` and print their configured application version.

For all other invocations, explicitly report that functionality has not yet been implemented and return an unsuccessful exit status.

These are build-validation entry points, not functioning applications.

Do not implement argument dispatch, daemon spawning, configuration discovery, IPC or database access.

## 6. Testing infrastructure

Use CTest and a minimal C testing approach.

Establish:

- A native C test executable.
- A simple assertion mechanism that works in both debug and release builds.
- A meaningful smoke test verifying yyjson compilation, linking and basic parsing.
- Tests verifying the behavior of both executable entry points.
- Integration with CMake presets and CI.

Do not introduce a heavyweight test framework.

Do not implement database tests, a simulated filesystem or domain fixtures yet.

Support AddressSanitizer and UndefinedBehaviorSanitizer on compatible Linux toolchains.

## 7. Continuous integration

Create a GitHub Actions workflow triggered by pushes to `master` and pull requests.

Use the following build matrix:

| OS | Compiler |
|---|---|
| Linux | GCC |
| Linux | Clang |
| macOS | Apple Clang |
| Windows | MSVC |

Each job must:

1. Configure the project.
2. Build the project.
3. Run CTest with failure output enabled.

Additionally, provide a Linux sanitizer job.

Use bounded job timeouts and minimal workflow permissions. Do not introduce deployment, release publishing, signing, external services or paid infrastructure.

Use supported native GitHub Actions runners. Do not claim that a platform has been verified unless its build and tests have actually succeeded.

## 8. Repository documentation

Create a concise README covering:

- Project purpose and current implementation status.
- Supported development toolchains.
- Dependency acquisition.
- Build and test commands.
- The two executable names.
- The implementation roadmap, including Stage 00.

Create `CONTRIBUTING.md` covering:

- Module organization and dependency direction.
- C coding conventions.
- Memory ownership and error-handling conventions.
- Platform abstraction requirements.
- Testing expectations.

Maintain repository guidance in [AGENTS.md](../../AGENTS.md), including the current build, validation and delivery policy.

Preserve any existing license. If none exists, leave license selection to the repository owner rather than choosing one independently.

## 9. Explicitly out of scope

Do not implement:

- Domain structures or CRUD operations.
- Database files, journal, checkpointing or recovery.
- Filesystem abstraction or platform-specific filesystem operations.
- ID generation or clocks.
- Daemon functionality.
- IPC or HTTP.
- CLI commands beyond the executable smoke-test interface.
- TUI or MCP.
- Release packaging.

Do not expand this task into general architectural design.

## 10. Acceptance criteria

Stage 00 is complete when:

- A fresh checkout can be configured, built and tested using the documented commands.
- Both executables compile and provide version information.
- yyjson is reproducibly acquired and successfully exercised by a test.
- The test infrastructure is ready for Stage 01.
- Cross-platform CI is configured.
- Required CI jobs have succeeded against the latest PR head, with local validation results and any genuinely unavailable checks clearly reported.
- The repository contains no application functionality or unnecessary scaffolding.
