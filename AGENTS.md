# Implementation guidance

- Consult the relevant canonical specifications under `/canban/` in Dropbox before implementation.
- Restrict changes to the assigned stage and respect existing architectural boundaries.
- Isolate platform-dependent functionality behind platform interfaces; avoid global mutable state.
- Document intentionally deferred work in `docs/FOLLOWUPS.md` if necessary.

## Build and validation

GitHub Actions is the authoritative build and validation environment for this repository.

### Local development

- Check whether CMake and CTest are available.
- When available and dependencies are accessible, use the repository's CMake presets to build and test.
- Otherwise, compile and run relevant tests directly using available compilers where practical.
- Use strict compiler warnings and sanitizers where supported.
- Do not spend time installing missing build tools, downloading toolchains or circumventing sandbox network restrictions.
- Missing local build tools are not a blocker to committing, pushing or continuing implementation.
- Direct compiler invocations provide supplementary validation and do not replace the repository's CI checks.

### Branches and pull requests

- Work on a dedicated branch based on current master, unless instructed to continue work on an existing branch.
- When continuing an existing implementation, retrieve its current branch, pull request and CI status before editing.
- Preserve existing implementation work.
- Open a draft pull request against master after the first coherent, buildable implementation increment.
- Push subsequent coherent increments to the same branch.
- Avoid unnecessary intermediate commits and CI runs.
- Do not merge pull requests unless explicitly instructed.

### Continuous integration

- Use pull request events to trigger GitHub Actions.
- Use manual workflow dispatch when appropriate and supported by the available tools.
- Continue independent implementation work while CI runs.
- Inspect CI results and relevant failure logs.
- Correct implementation-related failures and push fixes.
- Repeat until all required checks pass.
- Avoid repeatedly retrieving complete logs when targeted failure information is sufficient.
- Avoid excessive polling while waiting for CI.
- Do not stop implementation merely because CI is running when independent work remains.
- Do not request user intervention for routine CI failures that can be investigated and corrected independently.

### Implementation completeness

- Complete the entire assigned implementation scope unless explicitly instructed to implement only a subset.
- Treat intermediate milestones as development checkpoints.
- A successful CI run for a partial implementation does not constitute completion of the assigned task.
- Creating a draft pull request does not constitute completion.
- Continue implementation after pushing intermediate changes without waiting for user confirmation.
- Do not silently reduce implementation scope because of missing local tools or execution environment limitations.
- If genuinely blocked, clearly identify the blocker, completed work and remaining scope.

### Completion criteria

Before declaring an implementation task complete:

- Verify that all assigned requirements and acceptance criteria have been addressed.
- Verify that CI has run against the latest PR head SHA.
- Wait for all required jobs to complete successfully.
- Do not rely on successful runs from earlier commits.
- Do not treat skipped or cancelled runs as successful.
- Do not weaken tests, compiler warnings, sanitizer coverage or CI configuration to obtain a successful build.
- Investigate failures before classifying them as unrelated or environmental.
- If CI is genuinely unavailable, report the specific blocker and distinguish verified from unverified behavior.

#### Temporary Stage 01 macOS exception (2026-12-28)

Per the project owner's decision, a successful macOS Clang job is optional for
Stage 01 while GitHub-hosted macOS runners are unreliable. Linux GCC, Linux
Clang, Windows MSVC (portable components) and Linux sanitizer jobs remain
mandatory and must succeed on the latest PR head. Keep the macOS job enabled
and report its actual result. A queued or infrastructure-cancelled job does not
block acceptance; it is not evidence of macOS validation. Investigate actual
build or test failures rather than dismissing them as runner availability.
Revisit this exception after runner availability improves or before relying on
macOS-specific support. See [docs/FOLLOWUPS.md](docs/FOLLOWUPS.md) for an
alternative native runner option.

### Final implementation report

Include:

- Pull request URL.
- Final commit SHA.
- GitHub Actions run URL.
- CI results, including any outstanding failures.
- Relevant local validation results.
- Concise summary of implemented functionality.
- Any remaining limitations or intentionally deferred work.
- Any unimplemented requirements and their justification.
