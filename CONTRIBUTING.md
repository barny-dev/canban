# Contributing

Build and run the relevant CTest presets before submitting changes. Add focused tests for behavior and failure cases; keep tests deterministic. CI treats warnings as errors for project code. Use the sanitizer preset on compatible Linux toolchains for changes where applicable.

Write portable C11, with explicit interfaces and no global mutable state. Follow `.clang-format`, use clear names, check allocation and arithmetic failures, and initialize output pointers before fallible calls. Make ownership and lifetimes explicit; pair allocations and returned resources with their matching cleanup functions. Propagate errors to callers, distinguish invalid requests, I/O errors, corruption and uncertain durability where applicable, and do not silently discard failures.

Future modules live under `src/`: domain contains platform-independent model and validation; store owns persistence and uses domain and platform interfaces; service coordinates operations; protocol and clients translate requests; daemon owns the store. Clients must not access the store directly. Platform-dependent filesystem, locking, time, randomness and process operations belong behind platform interfaces in `src/platform/posix` or `src/platform/windows`. Public interfaces belong in `include/canban`, private headers near their implementation. Add these directories and separately compiled targets when needed; avoid speculative interfaces.

Future tests belong in `tests/unit`, `tests/store`, `tests/integration` and `tests/fixtures`, as appropriate. Do not copy the canonical specifications into the repository.
