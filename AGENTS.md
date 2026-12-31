# Implementation guidance

- Consult the relevant canonical specifications supplied through owner-provided task context before implementation; do not expose private source locations in tracked files.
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

#### Native CI checks

The Stage 01 macOS exception was limited to that stage. Keep macOS enabled; waiving a required native check requires current explicit owner authorization. See [docs/FOLLOWUPS.md](docs/FOLLOWUPS.md) for a runner alternative.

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


## Documentation maintenance

Keep README status and roadmap, public implementation and interface/format contracts, limits and follow-ups consistent with changed code and accepted design. Distinguish planned work from shipped behavior. Check links and examples and substantiate claims against the implementation and tests. Archive dated work notes as history rather than treating them as current status. Do not copy canonical specifications into the repository.
