# AGENTS.md – rsyslog Repository Agent Guide

This file defines the high-level roadmap for AI assistants to understand and contribute to the rsyslog codebase. Technical workflows are now modularized into **Skills**.

## Local Overlay

Before starting work in this repository, read `AGENTS.local.md` if it exists.
That file contains machine- and workflow-specific instructions that are not
duplicated here.

## AI Agent Skills

To ensure consistency and high-quality contributions, AI agents SHOULD use the following standardized skills located in `.agent/skills/`:

| Skill | Purpose |
|-------|---------|
| [`rsyslog_build`](.agent/skills/rsyslog_build/SKILL.md) | Environment setup and incremental parallel builds. |
| [`rsyslog_test`](.agent/skills/rsyslog_test/SKILL.md) | Standardized validation and debugging via `diag.sh`. |
| [`rsyslog-security-pr-review`](.agent/skills/rsyslog-security-pr-review/SKILL.md) | Security review in the PR, optional local delta review, and authorized finding fixes. |
| [`rsyslog-security-audit`](.agent/skills/rsyslog-security-audit/SKILL.md) | Deep vulnerability audit of a component: per-surface threat model, worst-case write tracing, ASan/UBSan reproduction, chain analysis, private reporting. |
| [`rsyslog_local_container_testing`](.agent/skills/rsyslog_local_container_testing/SKILL.md) | CI-style local dev-container validation, change-gated Ubuntu 26.04 first, late prompt audits, service-skip checks, and clean-tree rules. |
| [`rsyslog_pr_babysitting`](.agent/skills/rsyslog_pr_babysitting/SKILL.md) | Post-push PR monitoring, including CI failures, reruns, and unresolved review-thread checks. |
| [`rsyslog_changelog`](.agent/skills/rsyslog_changelog/SKILL.md) | Selective ChangeLog maintenance that follows release-note style and avoids low-signal churn. |
| [`rsyslog_v8stable_patch_flow`](.agent/skills/rsyslog_v8stable_patch_flow/SKILL.md) | Post-.0 v8-stable patch updates, patch-release ChangeLog sections, and clean stable-to-main merges. |
| [`rsyslog-release`](.agent/skills/rsyslog-release/SKILL.md) | Scheduled-stable release preparation, publication, stable-to-main handoff, and next-cycle milestone rotation. |
| [`rsyslog_doc`](.agent/skills/rsyslog_doc/SKILL.md) | Structured, RAG-optimized documentation and metadata. |
| [`rsyslog_doc_dist`](.agent/skills/rsyslog_doc_dist/SKILL.md) | Syncing documentation files in `doc/Makefile.am`. |
| [`rsyslog_module`](.agent/skills/rsyslog_module/SKILL.md) | Technical patterns for concurrency and module authoring. |
| [`rsyslog_config`](.agent/skills/rsyslog_config/SKILL.md) | Dual-frontend config architecture (RainerScript + YAML) and parity rules. |
| [`rsyslog-performance`](.agent/skills/rsyslog-performance/SKILL.md) | Evidence-based, safety-preserving runtime performance optimization. |
| [`rsyslog_rejected_paths`](.agent/skills/rsyslog_rejected_paths/SKILL.md) | Dated catalog of tried-and-abandoned designs; consult before retrying. |
| [`rsyslog_issue_triage`](.agent/skills/rsyslog_issue_triage/SKILL.md) | GitHub issue backlog triage, clustering, closure comments, and local evidence boards. |
| [`rsyslog_continuous_issue_session`](.agent/skills/rsyslog_continuous_issue_session/SKILL.md) | Long-running issue-fix sessions with a rolling active PR set, validation gates, babysitting, cleanup, and automatic refill from the local issue cache. |
| [`rsyslog_commit`](.agent/skills/rsyslog_commit/SKILL.md) | Compliant commit messages and branching policies. |

## Agent Quick Start: The "Happy Path"

Follow these steps for a typical development task:

1.  **Build**: Use the `rsyslog_build` skill to set up and compile.
2.  **Validate**: Use the `rsyslog_test` skill to run relevant shell tests.
3.  **Container Validation**: Use the `rsyslog_local_container_testing` skill
    when Docker or Podman container tooling is available.
4.  **Commit**: Use the `rsyslog_commit` skill to format code and draft your message. Disclose AI use with an
    `Assisted-by: AGENT:MODEL` trailer (tool and exact model, kernel style);
    never add `Signed-off-by:` as an agent.
5.  **PR Review**: Follow `rsyslog-security-pr-review` for security review in
    the PR and address actionable findings alongside the normal PR review.

Tip: You do NOT need to re-run your build, test, or container validation cycle
after formatting if you already validated the code immediately before.

## Active PR Milestone

Use `v8.2702` as the default milestone for new pull requests unless the
maintainer specifies another milestone. During each scheduled release, rotate
this default to the next active milestone as described in `rsyslog-release`.

## Security Review Policy

Security review belongs in the PR, using the available hosted review and
maintainer review process. Local AI security review is optional. Do not require
a local reviewer model, input package, receipt, or pass status before pushing,
opening a PR, running validation, or finishing local work.

Codex execution and approval restrictions can block local security-review
completion and leave sessions stuck, including when using Daybreak Blue.
Choosing a security-focused model does not guarantee execution permission.
Report an unavailable optional review plainly and continue to PR review; do not
repeatedly retry it or treat its absence as a local completion blocker.

This policy does not waive deterministic checks, tests, container validation,
CI, or actionable security findings. Report the actual PR review status; an
opened PR or unavailable reviewer is not evidence of a security-review pass.
Follow `SECURITY.md` for confidential vulnerability handling.
Agents that prepare or submit a vulnerability report must follow the
"Instructions for AI Agents" section of `SECURITY.md`, including the
required AI use disclosure.

## Repository Overview

- **Primary Language**: C (v8 worker model)
- **Architecture**: Microkernel core (`runtime/`) + Loadable Plugins (`plugins/`)
- **Metadata**: Every module directory contains `MODULE_METADATA.yaml`.
- **Knowledge Base**: `doc/ai/` contains canonical patterns for RAG ingestion.
- **Rejected paths**: [`doc/ai/rejected_engineering_paths.md`](./doc/ai/rejected_engineering_paths.md)
  records what was tried, the result, and why it was not pursued, with
  `recorded` / `last_reviewed` / `stale_after` dates. Use the
  [`rsyslog_rejected_paths`](.agent/skills/rsyslog_rejected_paths/SKILL.md)
  skill before repeating a familiar optimization or locking experiment.
- **Security Triage**: [`doc/ai/security_triage_rubric.md`](./doc/ai/security_triage_rubric.md)
  defines how AI agents must distinguish confirmed issues from potential
  issues, hardening, and invalid findings before using security severity or CWE
  language.

Maintainer background tasks can run on the separate `rsyslog-background-tasks`
VM. Its first use is the time-gated public PR handoff for coordinated security
disclosures. The private GHSA Desk and Adiscon infrastructure repositories own
the case workflow, scheduling, and host details; keep case data and credentials
out of this public repository. The VM is not a CI runner. Authorized agents
should start in the private
[`rgerhards/rsyslog-security-ops`](https://github.com/rgerhards/rsyslog-security-ops)
repository at `AGENTS.md` and `DISCLOSURE_RUNBOOK.md`; its exact-SHA PR handoff
procedure is in `SCHEDULED_PUBLIC_PR.md`. Verify access before handling a case.

## Package Archive Automation

For any daily-stable, scheduled-release packaging, package archive, or
distribution-extension work, first read the
[`Daily Stable Package Archive Program`](.github/DAILY_STABLE_PACKAGE_ARCHIVE.md).
It defines the current-main/native-baseline model, the `packages.rsyslog.com`
archive (pull model), retention (dailies 7 days during the PoC, 90 days in
production; releases indefinitely), publication verification, and common
feature-contract rules.  The agreed target direction (private builders,
version scheme `8.YYMM.D`, promotion of the release-day daily to scheduled
stable, replacement of the PPA and yum channels) is in
[`PACKAGING_DIRECTION.md`](.github/PACKAGING_DIRECTION.md); discuss with a
maintainer before implementing any of it.  Treat a package build as incomplete until the public archive has been
signature-verified and the exact published package has been installed and
smoke-tested on the matching target.

## Container Images

- Runtime container definitions live in `packaging/docker/rsyslog`.
- Local GitHub Actions-style validation commands for the Ubuntu 26.04 dev
  container, local concurrency knobs, clang static analyzer, disabled external
  services, and Docker storage cleanup are documented in the
  [`rsyslog_local_container_testing`](.agent/skills/rsyslog_local_container_testing/SKILL.md)
  skill. AI agents should use that skill when running or planning this
  validation.
- The container Makefile default version must stay clearly non-release.
  Use explicit `VERSION=...` values for release-like local rehearsals and for
  any publish automation.
- Release-tagged container images are downstream of package publishing.
  AI agents must not add or use release container flows that bypass the
  Adiscon PPA readiness check.
- Manual release flows use two fixed channels:
  `stable` maps `8.yymm.0` to `20yy-mm` via `ppa:adiscon/v8-stable`,
  and `daily-stable` uses `ppa:adiscon/daily-stable` with the fixed tag
  `daily-stable`. These PPA references govern the legacy container-image
  release flow only; multi-distribution package archive work uses the
  package archive program above.
- AI agents must not introduce release-looking fallback tags such as
  `2026-03` as the default local container build version.

## Required Final Validation Gate

For implementation tasks, AI agents MUST treat PR-ready local container
validation as the final validation gate when container tooling is available.

- Start by running `devtools/local-validation-plan.sh` to classify the local
  diff. Use `devtools/local-validation-plan.sh --run` when you want the helper
  to execute the selected validation path and fail on the first required error.
  The helper includes committed branch changes, staged/unstaged tracked changes,
  and untracked files, so it is safer than manually inspecting only
  `origin/main...HEAD` during active local work.
- Agent-documentation and skill-only edits, limited to files such as
  `AGENTS.md`, `AGENTS.local.md`, `.agent/skills/**`, `.codex/skills/**`,
  do not require a full local CI container run or static analyzer. Validate
  them with text review, targeted command-snippet checks when useful, and the
  relevant documentation/style checks. If the same change also touches code,
  tests, workflows, build files, or scripts, validate those touched areas via
  the container-testing skill.
- Internal `doc/ai/**` catalogs that are not Sphinx inputs share this exception
  because they affect agent guidance only, not runtime behavior, tests,
  workflows, build files, or rendered documentation. Validate them with text,
  link, and YAML checks; use the full validation path when a change also
  touches an in-scope runtime or documentation input.
- User-facing documentation edits that affect rendered Sphinx docs under
  `doc/source/**`, or Sphinx support files for that tree, should run a
  high-concurrency docs build instead of local runtime CI:
  `./doc/tools/build-doc-linux.sh --clean --format html --jobs "${RSYSLOG_LOCAL_DOC_JOBS:-$(nproc)}"`.
  Internal agent, skill, and AI-maintenance docs that are not rendered into the
  user manual do not require this docs build unless they also change rendered
  Sphinx inputs.
- If Docker or Podman is available and usable, run the
  [`rsyslog_local_container_testing`](.agent/skills/rsyslog_local_container_testing/SKILL.md)
  skill's PR-ready local validation before reporting the task complete.
- PR-ready local container validation means the skill's ordered
  change-gated sequence: the Ubuntu 26.04 `run-ci.sh` check run using the same
  relevance gates as regular PR CI, the Ubuntu 26.04 static analyzer where
  applicable, and late prompt-based audit passes where applicable. Focused container tests are useful targeted evidence, but
  they are not the final gate unless the skill explicitly allows the reduced
  lane for the touched area.
- Use the skill's configured CI-equivalent dev image, including Docker Hub dev
  images when appropriate. Use a locally built image only when validating that
  local image or the runtime container produced by the task.
- Agents should honor local machine capacity knobs when running broad local
  checks: `RSYSLOG_LOCAL_CHECK_JOBS` for `make check` concurrency and
  `RSYSLOG_LOCAL_BUILD_JOBS` for build concurrency, both defaulting to `10`
  when unset. Deflake or overload experiments must use explicit prompt-provided
  `-jN` values instead of changing these defaults.
- Relax expensive or service-backed lanes only for the narrow touched-area
  cases documented in the container-testing skill, and record the rationale.
- If Docker or Podman is not installed, not running, lacks required
  permissions, or the required image cannot be obtained, state that exact
  blocker in the final response.
- If PR-ready local container validation is skipped or blocked, list the
  targeted validation that was run instead and explicitly mark the work as
  **not fully container-validated**.
- Do not describe implementation work as fully validated or complete unless
  PR-ready local container validation passed, or the user explicitly accepted
  the reduced validation scope after the blocker was reported.
- Session ledgers and final summaries for PR work must distinguish fully
  PR-ready container-validated work from targeted container-tested-only work.
  Include hosted AI review status, image tag and ID,
  exact commands, local concurrency values, lane relaxations, and pass/fail
  results.

## Context Discovery (Subtree Guides)

Each major subtree contains a specialized `AGENTS.md` that points to area-specific context and requirements:

- **Documentation**: [`doc/AGENTS.md`](./doc/AGENTS.md)
- **Core Plugins**: [`plugins/AGENTS.md`](./plugins/AGENTS.md)
- **Contrib Modules**: [`contrib/AGENTS.md`](./contrib/AGENTS.md)
- **Runtime Core**: [`runtime/AGENTS.md`](./runtime/AGENTS.md)
- **Testbench**: [`tests/AGENTS.md`](./tests/AGENTS.md)
- **Built-in Tools**: [`tools/AGENTS.md`](./tools/AGENTS.md)

## Test Structure Rule

- For this recursive Automake tree, keep `tests/` as the single recursive
  test-owning subtree.
- New and changed tests must include inline intent documentation that says what
  behavior, regression, or invariant they test. If an existing test lacks that
  context, add it while touching the test.

  For timing, retry, sampling, concurrency, or negative-path tests, also explain
  the oracle: what proves success or failure, and why any wait or threshold
  exists.

  When changing a test, verify that the head comment still matches the actual
  setup, stimulus, oracle, and pass/fail conditions after the edit; update it in
  the same commit if it does not.
- It is fine to organize sources under `tests/unit/`, `tests/helpers/`, or
  similar folders, but register and run those tests from `tests/Makefile.am`.
- Do not introduce additional recursive `tests/.../Makefile.am` test harnesses.
  Top-level `make check TESTS=...` propagates into every subdirectory, and
  multiple test-owning subdirs make targeted selection fragile.


## Python Style Validation

- Python style is governed by `setup.cfg` with `pycodestyle` line length set
  to 120 columns.
- For Python edits, run `devtools/format-python.sh <changed-python-files>`
  when `pycodestyle` is installed. Use `devtools/format-python.sh --fix
  <changed-python-files>` to run `autopep8` first.
- If `pycodestyle` or `autopep8` is not installed in a local agent environment,
  suggest installing it (`sudo apt-get install -y pycodestyle
  python3-autopep8` on Debian/Ubuntu) but do not block unrelated build or
  test validation. Agents may use `devtools/format-python.sh --check-if-available ...` for
  optional local checks.
- The GitHub Actions `python_style.yml` workflow installs `pycodestyle` and
  checks only changed Python files in pull requests. It does not run `autopep8`.
  Do not introduce full-tree Python style gates unless the baseline is
  intentionally refreshed in the same change.
- Be cautious with legacy Python-2-style helper scripts: review any `autopep8`
  changes that touch print statements, exception syntax, imports, or line
  continuations.

## C Formatting Validation

- C style is governed by `.clang-format` and the exact formatter configured in
  `devtools/format-code.sh` (`clang-format-18` at the time of writing).
- For C or header edits, agents MUST run
  `devtools/format-code.sh --git-changed` before committing when local files
  may need formatting.
- For deterministic local validation, agents MUST use the read-only gate:
  `devtools/format-code.sh --git-changed --check --check-if-available`.
  This runs `clang-format` in dry-run mode and fails if changed C/H files would
  be rewritten. If the exact formatter is missing, it warns and leaves hosted CI
  or a fuller local environment to cover the gap.
- CI will not pass with improperly formatted C/H code. A missing local
  formatter is only a local tooling limitation, not permission to skip
  formatting.
- `devtools/local-validation-plan.sh --run` executes this read-only C format
  check automatically for changed C/H files before heavier validation.

## Local Preflight Linters

CodeFactor and CI provide centralized lint feedback, but agents SHOULD run
useful local linters on the PR diff before heavier validation when the tools are
already installed. These checks are advisory local validation: if a tool is
missing, suggest installing it and continue with the normal build/test flow.

Use a freshly fetched upstream base when computing changed files:

```bash
git fetch upstream main --prune
```

- For changed shell scripts, run `shellcheck` when installed:
  `command -v shellcheck >/dev/null && git diff -z --name-only
  --diff-filter=ACMR upstream/main...HEAD -- '*.sh' | xargs -0 -r
  shellcheck -S warning`
- For changed scripts with a POSIX `sh` shebang, run `checkbashisms` when
  installed. On Debian/Ubuntu it is provided by `devscripts`
  (`sudo apt-get install -y devscripts`). Do not use full-tree
  `checkbashisms` as a routine gate for the testbench; many tests intentionally
  use Bash-oriented testbench conventions. Prefer checking changed files that
  claim `/bin/sh` portability so runtime stays proportional to the PR delta:
  `command -v checkbashisms >/dev/null && git diff --name-only
  --diff-filter=ACMR upstream/main...HEAD -- '*.sh' | while IFS= read -r f;
  do case "$(head -n1 "$f")" in '#!/bin/sh'|'#!/usr/bin/sh'|'#!/usr/bin/env sh')
  checkbashisms -p "$f";; esac; done`
- For changed Dockerfiles, run `hadolint` when installed:
  `command -v hadolint >/dev/null && git diff -z --name-only
  --diff-filter=ACMR upstream/main...HEAD -- '*Dockerfile*' 'Dockerfile' |
  xargs -0 -r hadolint`
- For changed infrastructure/config files, run `trivy config` when installed.
  Prefer changed paths or the smallest relevant directory over a full-repo scan.
- For larger PRs, run `jscpd` on changed source/test files when installed to
  catch accidental copy/paste duplication. Treat findings as review prompts,
  not automatic blockers.

Do not add `cppcheck` to the routine local PR checklist for this repository
unless a maintainer explicitly asks for it; it has historically produced too
much low-value noise on the rsyslog code base.

## Limited Local Environments

Agents, workstations, and external contributor environments without Docker or
Podman access, including Web Agents, must still do the best deterministic
validation available in their current configuration. We must support those
environments: missing local tools are coverage gaps, not local workflow
blockers. Run every applicable diff-scoped linter, syntax check, static check,
documentation build, host build, or focused host-side test that is available
and relevant to the change. Inspect the CI configuration and changed files, and
identify the hosted or local-container lanes that should cover anything the
current environment cannot run. Do not claim PR-ready container validation when
containers are unavailable; state the limitation and the exact lane a
container-capable agent or hosted CI should run next.

`devtools/local-validation-plan.sh` is still useful in these environments when
the repository checkout and basic shell tools are available: run it in default
plan mode to classify the change. Use `--run` only for classifications whose
selected checks can actually run without containers, such as agent-doc-only,
internal-doc-only, local-validation-tooling, or rendered-docs when the docs
toolchain is available. For code, testbench, workflow, or focused container
test classifications, a no-container agent should report the recommended lanes
instead of trying to replace them with weaker local evidence.

Missing optional tools such as `shellcheck`, `checkbashisms`, `actionlint`,
`zizmor`, `hadolint`, `trivy`, `jscpd`, `pycodestyle`, Docker, or
Podman are not fatal by themselves. Record which checks could not run, run the
available applicable subset, and name the missing checks or container lanes
that still need coverage.

## GitHub Actions Validation

- When editing files under `.github/workflows/`, validate locally with
  `actionlint .github/workflows/<file>.yml` and the pinned zizmor version:
  `python3 -m venv .zizmor-venv && .zizmor-venv/bin/python -m pip install -r .github/requirements-zizmor.txt && .zizmor-venv/bin/zizmor --strict-collection .github/workflows`.
- Avoid direct `${{ ... }}` template expansion inside shell `run:` scripts.
  Pass expression values through `env:` variables and expand those variables in
  the shell script instead.
- Every CI job that runs tests or a custom test oracle must bracket that phase
  with `devtools/ci-flake-phase.sh` and invoke
  `./.github/actions/upload-flake-evidence` with an explicit failure-aware
  `if:` condition after failure.  Configure, build, dependency setup, and
  service-readiness failures occur before the marker and must not create flake
  evidence.  A successful marked phase followed by a coverage, packaging, or
  cleanup failure is likewise not a flake.
- When adding or renaming a test workflow, add its top-level workflow `name` to
  `.github/workflows/collect_flake_evidence.yml`.  The default-branch fallback
  harvester captures failed-job logs after timeouts; it must remain read-only
  and must never check out or execute source-run/PR content.
- Run `python3 devtools/check-flake-evidence-coverage.py` for workflow changes.
  The checker discovers both `.yml` and `.yaml` test workflows, verifies their
  active upload steps, failure-aware conditions, placement after recognized
  test commands, and harvester registration, and retains explicit minimum
  counts for known jobs.  Update its test-command heuristics and explicit
  inventory when a new custom test-oracle pattern is added.

## PR Test Relevance Policy

- Regular pull-request CI may use approximate relevance gates to avoid
  scheduling expensive service-backed test families that cannot reasonably be
  affected by the change. The goal is to omit irrelevant tests from the
  configured Automake `TESTS` set, not merely to start those tests and skip
  them late after service setup.
- Relevance gates must be conservative. Direct module changes, related tests,
  testbench/build plumbing, workflow files, configure inputs, and shared runtime
  paths that can plausibly affect the service family must keep that family
  enabled.
- Isolated helper areas may be excluded from a heavy family only when there is a
  clear rationale that the family cannot use that code path. Current examples
  include keeping Kafka, imfile, and Elasticsearch tests disabled for unrelated
  helper-only changes such as lookup tables or dynstats.
- Agents changing relevance rules must validate both levels:
  `tests/diag.sh module-needs-testing <family>` with representative changed-file
  sets, and a container/mock CI run that confirms the generated test list omits
  irrelevant heavy-family tests before execution.
- Full coverage must remain forceable. Daily, weekly, release, flake-campaign,
  and maintainer-requested runs must be able to bypass relevance gates via
  `RSYSLOG_TESTBENCH_FORCE_SERVICE_TESTS=1`,
  `RSYSLOG_TESTBENCH_FORCE_<FAMILY>_TESTS=1`, or
  `RSYSLOG_TESTBENCH_SKIP_SERVICE_RELEVANCE=1`.
- Do not present a relevance-filtered PR run as equivalent to an unconditional
  full-suite run. Report which families were disabled and why when that matters
  for the validation claim.

## Cursor Cloud specific instructions

This section captures durable, non-obvious notes for Cursor Cloud agents. The
VM startup update script already runs `devtools/codex-setup.sh` plus a few extra
apt packages, so dependencies are present on session start. Standard build/test
commands live in the `rsyslog_build` and `rsyslog_test` skills; use those rather
than duplicating them.

- **Toolchain gotcha (`cannot find -lstdc++`)**: The base VM's
  `update-alternatives` points `cc`/`c++` at **Clang 18**, and Clang selects the
  newest GCC toolchain (`gcc-14`) for its C++ stdlib. `codex-setup.sh` installs
  `gcc-14` but not the matching `libstdc++-14-dev`, so CMake-based dependency
  builds (e.g. `faup`) fail at the compiler check. The update script installs
  `libstdc++-14-dev` to fix this; if you ever re-run `codex-setup.sh` on a fresh
  environment, ensure `libstdc++-14-dev` is present first.
- **Lint tools not in `codex-setup.sh`**: `clang-format-18` (the exact formatter
  required by `devtools/format-code.sh`) and `shellcheck` are installed by the
  update script, not by `codex-setup.sh`. `pycodestyle` comes from
  `codex-setup.sh`.
- **Running `rsyslogd` from the build tree**: pass in-tree module dirs via `-M`,
  e.g. `-M"$(pwd)/plugins/imtcp/.libs:$(pwd)/runtime/.libs:$(pwd)/tools/.libs:$(pwd)/tools"`.
  Validate config with `./tools/rsyslogd -N1 -f <conf> -M...`; plain-TCP inputs
  emit expected `streamdriver.mode="0"` insecure-default warnings.
- **`ss`/`netstat` cannot see listeners** in this VM (restricted `/proc/net`
  access), even with `sudo`. To confirm a listener is up, connect to the port
  directly (e.g. bash `/dev/tcp`, or the `tests/tcpflood` helper) instead of
  relying on socket-listing tools.
- **No container tooling**: Docker/Podman are not installed in the base VM, so
  the PR-ready `rsyslog_local_container_testing` gate cannot run here. Host-side
  build + focused `make check TESTS=...` are the available validation; report
  container validation as not run unless Docker is installed first (see the
  Docker-in-Docker setup notes).

## Agent Chat Keywords

- `SETUP`: Triggers the `rsyslog_build` setup workflow.
- `BUILD`: Triggers the `rsyslog_build` incremental build workflow.
- `TEST`: Triggers the `rsyslog_test` validation workflow.
- `CHANGELOG`: Triggers the `rsyslog_changelog` release-note maintenance workflow.
- `SUMMARIZE`: Generates PR and commit summaries using `rsyslog_commit` templates.
- `SECURITY REVIEW`: Reviews the current PR delta for security findings; a
  local pass is optional and does not replace review in the PR.
- `SECURITY RESOLVE <candidate-id>`: Starts the separately authorized fix loop for one independently confirmed candidate.
- `FINISH`: Final review of code, style, required validation, and actual PR
  checks/review status before conclusion. A local AI security-review receipt
  is not required; report pending or unavailable PR security review honestly.

---
*For human-facing guidelines, see [CONTRIBUTING.md](CONTRIBUTING.md) and [DEVELOPING.md](DEVELOPING.md).*
