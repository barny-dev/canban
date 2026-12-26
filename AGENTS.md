# Implementation guidance

- Consult the relevant canonical specifications under `/canban/` in Dropbox before implementation.
- Restrict changes to the assigned stage and respect existing architectural boundaries.
- Isolate platform-dependent functionality behind platform interfaces; avoid global mutable state.
- Build and run relevant tests before committing.
- Document intentionally deferred work in `docs/FOLLOWUPS.md` if necessary.
