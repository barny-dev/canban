# canban — 07: Distribution and release readiness

Status: proposed implementation specification · 2026-12-26
Source: [design.md](design.md), sections 12–14. Depends on stages [01](01-database.md)–[06](06-http.md); CI scaffolding and portability tests should begin in stage 01, not wait until release.


> Planned stage: commands, examples, interfaces and acceptance scenarios describe future behavior, not a currently available product.

## 1. Scope

Provide reproducible C11 builds, automated tests on Linux/macOS/Windows, installable paired executables canban and canband, upgrade/backup instructions and minimal release process. Aim for small local-first distribution without service account signup, cloud dependency, telemetry or always-running system service installer. Do not promise platform variants until actually verified.

## 2. Build contract

Top-level CMakeLists targets cb_domain, cb_platform, cb_store, cb_service, cb_protocol, cb_client, cb_cli, cb_tui, cb_mcp, cb_http (optional), executables canban/canband, unit/integration targets. Library dependency direction follows prior specs; no store linked into client. C11 without compiler extensions where avoidable; target-specific defines for POSIX/Windows. CMake presets dev/debug, release, sanitizer, tests; options CANBAN_BUILD_TESTS (on development), CANBAN_ENABLE_HTTP (default ON in full distribution, runtime disabled), CANBAN_USE_SYSTEM_DEPS (default OFF for reproducible builds). Pin audited exact dependency revisions and checksums (libuv, yyjson, chosen HTTP parser, Unicode library if chosen) with FetchContent or vendored sources; provide offline source build via vendored cache/tarball, document license and security update process. No network downloads at application runtime. Prefer static linking of dependencies where license and platform support permit; avoid claiming fully static libc on macOS/Windows. Standard CMake install both binaries, docs, licenses. Compiler warnings high; project warnings as errors in CI, not third-party source warnings. Record versions at configure time: canban --version and canband --version show release version, protocol major/minor, database format and feature flags.

## 3. Target matrix

Initial required targets (proposal): Linux x86_64 glibc (GCC, Clang), macOS arm64 (Apple Clang), Windows x86_64 (MSVC). Add Linux arm64 and macOS x86_64 if runners/native validation available. Specify minimum OS versions based on actual libuv, compiler and real smoke tests before publishing; do not infer compatibility solely from compiler success. Build release packages with appropriate oldest supported Linux baseline and macOS deployment target. Windows uses native UTF-16 paths and named pipes; test filesystem replace, path length, DACL, daemon spawning, console input/resize and stdio binary behavior. POSIX Unix socket path lengths, permissions, symlink checks, signals and terminal modes tested on both Linux and macOS.

CI pipeline .github/workflows/ci.yml:
- PR/push on supported OS/compiler matrix: configure, build, ctest --output-on-failure; cache dependencies keyed by exact lock and toolchain; no secrets to untrusted PR builds.
- Linux address/undefined sanitizer jobs, compiler static analysis and journal/protocol/parser fuzz smoke; optional ThreadSanitizer for worker/loop where dependencies support.
- Integration suite spawns daemon per test with unique temp root and endpoint, bounded timeouts, reliable process cleanup, no use of developer default config. Include CLI/TUI PTY on POSIX, Windows console smoke, actual MCP host tests, HTTP opt-in/disabled test, lock contention, graceful/abrupt restart, multi-client concurrency. Keep filesystem simulated crash tests deterministic; run broader fault sweep nightly or release gate.
- Cross-platform golden fixtures for JSON/journal bytes and protocol, read a database fixture produced on another OS (copy offline) to prove endianness and path independence. Test unsupported older/newer format error and no modification.
- Collect failing logs/test reports with no user data or tokens; check packaging and execute binaries from extracted package. Publish artifacts only from authorized tag workflow after all gates pass.

## 4. Durability release gate

The database promise in 01 depends on actual OS/filesystem semantics. Document supported local filesystems and precise guarantees, especially Windows directory metadata durability and replacement. Inspect platform-specific code against OS contracts; test native hard termination during writes/checkpoint and recovery, lock exclusion, stale sockets, full disk/permission denied, file replacement, temp cleanup, moved root. Simulated power-loss tests verify durable/volatile state model; kill tests alone are not power-loss proof. If Windows cannot meet full metadata durability contract on supported filesystem, explicitly mark that platform experimental with limited guarantees or block its stable release until fixed; do not quietly degrade acknowledged-write guarantee. Network filesystems and synchronizing a running live database directory via a cloud synchronization service are out of scope. Use offline backups.

## 5. Release packaging and installations

Use SemVer, initial prerelease v0.1.0-alpha.1 until feature and durability gates, then choose stable tag. Separate app, IPC and format versions; incompatible disk format requires explicit migration plan, never automatic destructive conversion. A protocol major mismatch gives upgrade instruction, not crash. Install/update canban and canband as matched pair; stop prior daemon before replacing files; don't auto-kill another workspace daemon.

Release workflow on protected version tag: build tested release binaries per OS/arch; strip where appropriate (retain separate debug symbols optional), package executable pair, README, LICENSE/THIRD_PARTY_NOTICES, docs, SHA256SUMS. Linux .tar.gz, macOS .tar.gz (sign/notarize when signing infrastructure available; otherwise disclose unsigned), Windows .zip (AuthentiCode only if available). Name canban-vX.Y.Z-<os>-<arch>.<ext>. Include SBOM or dependency manifest pinned versions and licenses. Generate checksums in CI from actual packages. Upload GitHub Release only with trusted tag permission; prerelease marked as such. Credentials isolated from PR workflow; signing secrets optional and never bundled. Package managers (Homebrew/Scoop/winget/deb/rpm) deferred until demand; first release manual PATH install.

Examples: CMake source build and ctest; extract pair to ~/.local/bin, macOS user bin, on Windows user tools dir in PATH; no admin required. Start via canban daemon start or first command; systemd user unit and launchd example, Windows foreground/supervisor example, no automatic persistent registration. Uninstall stop daemon then remove binaries; preserve user data by default; document explicit data/config removal separately with backup warning.

## 6. Documentation set in repo

- README: purpose, screenshots/terminal text, 5-minute quickstart (board create/use, add, move, list, tui), supported OS, install, local daemon management.
- docs/cli.md: all flags, output JSON/TSV, exit codes, revision guard, timeout/ambiguity, config defaults.
- docs/tui.md: keymap, editor, resize/Unicode fallback, drafts, conflict and reconnect.
- docs/storage.md: inspectable layout, version, journal/checkpoint semantics, lock, guarantees/limits; backup/restore: stop daemon cleanly, copy entire data root (excluding runtime socket), verify copied db opens in isolation, retain prior backup before replacing; never edit live JSON or copy just board files.
- docs/protocol.md: version and frames, methods/error schema, subscription snapshot algorithm.
- docs/mcp.md: host config, tool list, revision requirements, allowlist/read-only, no stdout contamination.
- docs/http.md + OpenAPI: disabled default, token file handling, curl, SSE resync, loopback/TLS proxy, remote threat boundary.
- CONTRIBUTING.md: C style/ownership, modules, build/test/fault model, how to add command once and expose adapters, no direct disk writes from client; SECURITY.md for reporting issues; changelog and known limitations.

## 7. Upgrade and validation

v1 format remains stable across compatible releases; open verifies manifest and protocol before mutation; unsupported version read fails without repair or accidental init. Migration beyond initial release requires separate offline migrator with backup, crash safety and validation; no automatic migration tool in v0.1. On upgrade, stop daemon, back up entire root, update both binaries, start and smoke board list; rollback only to compatible format, never discard journal. Document config changes and release notes. Default zero telemetry/no background network. Test clean machine install and upgrade from previous same-format prerelease preserving data and event sequence.

Exit checklist: all required native CI jobs pass, release packages extracted and exercised, hashes match, license/manifest/docs complete, known platform/durability gaps disclosed, clean install/upgrade/uninstall works and user data preserved. Release candidate includes all roadmap features or explicitly labels incomplete ones; no distribution sign-off based on build-only success.
