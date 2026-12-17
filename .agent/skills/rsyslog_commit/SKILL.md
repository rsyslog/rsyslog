---
name: rsyslog_commit
description: Ensures compliance with rsyslog's strict commit message and branching policies.
---

# rsyslog_commit

This skill standardizes the final step of the development workflow: committing and contributing.

## Quick Start

1.  **Format First**: For C/H changes, agents MUST run
    `devtools/format-code.sh --git-changed` to rewrite formatting when needed.
2.  **Commit Message**: Follow the 72-column rule and the structure in section 2;
    security and hardening commits also follow section 2b.
3.  **Attribution**: Include an `Assisted-by: AGENT:MODEL` trailer naming the
    tool and the exact model whenever AI tools helped.

## Detailed Instructions

### 1. Pre-Commit Checklist
- **Code Style**: Agents MUST run `devtools/format-code.sh --git-changed` if
  any `.c` or `.h` files were modified and formatting may need to be applied.
  This is mandatory for C source changes before commit. For a read-only local
  validation gate, agents MUST run
  `devtools/format-code.sh --git-changed --check --check-if-available`; this
  skips with a warning if the exact configured `clang-format` executable is not
  installed. CI will not pass with improperly formatted C/H code; a missing
  local formatter is only a local tooling limitation, not permission to skip
  formatting.
- **Python Style**: If Python files changed and `pycodestyle` is installed, run `devtools/format-python.sh <changed-python-files>`. Use `devtools/format-python.sh --fix <changed-python-files>` only when you intentionally want `autopep8` rewrites. If the tools are missing, suggest installing them (`sudo apt-get install -y pycodestyle python3-autopep8` on Debian/Ubuntu) but do not block unrelated build or test validation. The shared 120-column style configuration lives in `setup.cfg`; review `autopep8` output carefully for legacy Python-2-style scripts.
- **Local Preflight Linters**: Before heavier validation or opening/updating a
  PR, run useful diff-scoped linters when installed: `shellcheck` for changed
  `*.sh`, `checkbashisms -p` for changed scripts that claim POSIX `sh`
  portability, `devtools/format-python.sh --check-if-available` for changed
  Python, `actionlint` and pinned `zizmor` for changed workflows, `hadolint`
  for changed Dockerfiles, `trivy config` for changed infrastructure/config
  files, and `jscpd` for larger changed source/test sets. Guard optional
  commands with `command -v`; if a tool is missing, suggest installing it but
  do not block unrelated build or test validation. On Debian/Ubuntu,
  `checkbashisms` is provided by `devscripts`. Do not run `cppcheck` routinely
  unless requested; it is too noisy for the rsyslog tree.
- **Security Review**: Security review belongs in the PR through the available
  hosted and maintainer review process. Local AI review is optional; no local
  reviewer model, security receipt, or pass status is a commit/push prerequisite.
  Address actionable PR findings and report the actual review status.
- **Validation**: Ensure the relevant build/test path passed. For PR-ready
  implementation work, prefer the local container-testing skill's change-gated
  validation over unconditional full-suite local runs.
  - **Late Prompt Audits**: For non-trivial C/H, concurrency, or test/build
    plumbing changes, follow the local container-testing skill's late
    prompt-audit stage. Read and apply the project's canned prompts directly;
    do not launch another AI CLI from repository scripts.
  - **Optional AI Review**: Local Cubic review may provide useful additional
    feedback when `cubic` is installed and reachable, especially for
    non-trivial code, test, workflow, build, or tooling changes. It is not a
    required validation gate. Hosted Cubic/Gemini PR comments likewise provide
    supplemental review feedback and must be considered when present.
  - **Container Gate**: For implementation changes, run the
    `rsyslog_local_container_testing` skill's PR-ready change-gated local
    container sequence when container tooling is available. Focused
    `run-ci.sh TEST=...` commands are targeted container tests, not PR-ready
    local container validation unless that skill explicitly permits the reduced
    lane.
  - **Mock Smoke Check**: If you added or renamed test files, run `make distcheck TEST_RUN_TYPE=MOCK-OK -j$(nproc)` as a final distribution check.
  - **Note**: If you already successfully built and tested your changes immediately *before* formatting, you do NOT need to re-run the build/test cycle. Formatting is a normalization step and does not affect functionality. A read-only formatting check is already part of the deterministic local validation helper for changed C/H files.

### 2. Commit Message Structure
This skill is the canonical source for commit message rules; `CONTRIBUTING.md`,
the commit assistant prompt and the PR template only summarize it.
Prose is plain ASCII; names of people in credits and trailers may use
UTF-8. No emoji or decorative symbols.
- **Title**: `<component>: <imperative action>`, no trailing period, e.g.
  `imudp: enforce hostname-based sender ACLs`. Aim for 50-60 characters; the
  hard limit is 72.
- **Body**: wrap at 72 characters per line. Separate it from the title by a
  blank line.
- **GitHub Issues**: Use **full URLs** (e.g.,
  `https://github.com/rsyslog/rsyslog/issues/883`) instead of shorthand `#883`.
- **Body content**: write plain prose, no section headers. Cover, in this
  order and only as far as the change needs:
  1. the problem and why it matters, including any user-visible effect
     ("no user-visible change" is a fine answer);
  2. what the change does, conceptually, not line by line;
  3. limits: what does not change, compatibility, defaults;
  4. the test that covers the change (file name) or why there is none.
  A one-line `Impact:` or `Behavior-change:` trailer is welcome where a
  configuration, default or behavior changes; do not add it as filler.
  Short changes (docs, tests, CI, refactors) need only a few sentences.
  Security and hardening commits additionally follow section 2b.
- **Trailer block** (last lines, no blank lines inside it, so that
  `git interpret-trailers` parses it): `Closes:`/`Refs:` with a full issue
  URL, optional `Fixes: <12-char sha> ("subject")` for the commit that
  introduced the bug, credits (see 2a), then `Assisted-by:` and
  `Co-Authored-By:`. `Closes:` only when the issue is conclusively fixed;
  otherwise `Refs:`. The older `Fixes: <issue URL>` form stays valid in
  history; do not rewrite it.
- **AI Trailer**: `Assisted-by: AGENT:MODEL [TOOL ...]`, modeled on the Linux
  kernel (e.g. `Assisted-by: Claude Code:claude-opus-5-5` or
  `Assisted-by: Codex:gpt-6.2-sol`). Name the agent product and the exact
  model id it reports; use `unknown` for the model only if it cannot be
  determined. It is required whenever AI helped with the change, also when a
  `Co-Authored-By:` trailer is present: the `Co-Authored-By:` line carries a
  display name, `Assisted-by:` the exact model id. Do not list ordinary tools
  (git, compiler, formatter). This replaces the older
  `With the help of AI-Agents: <agent-name>` footer; do not rewrite history.
- **Authorship**: A human is responsible for every commit. The commit author
  is that human; an agent appears only in `Assisted-by:` and, where its
  harness adds it, `Co-Authored-By:`. Agents MUST NOT add `Signed-off-by:`.
- **No private URLs**: Do not put session, chat or tool-internal links
  (for example `Claude-Session:` trailers) into commits on public branches;
  strip them before pushing.

### 2a. Finder and Reporter Credits
Every commit that fixes a reported or discovered problem (security fix,
hardening, bug found by a scanner, fuzzer, audit or person) MUST credit
everyone who found it, including independent finders of the same issue.
The only exception: a reporter who asked not to be credited (see the Credit
section of `SECURITY.md`) is left out.
- Write one trailer per contributor, never running text and never a list
  under a heading (a heading plus `- name` lines is not a valid trailer).
  Use `Found-by:` for finders, `Reported-by:` for a person who reported
  without finding, and `Analyzed-by:` for the analyst. When several people
  or tools found the issue independently, give each their own `Found-by:`
  line and say "found independently" in the body.
- Each entry names the contributor as they asked to be credited. A person
  who used no AI tool is listed by name only (`Found-by: <name>`); when an
  AI tool or agent was used, add it with model and version, e.g.
  `Found-by: <name> using Claude Code (Claude Opus 5.5)`.
- Scanner findings name the scanner and its finding id, e.g.
  `Found-by: Anthropic (Claude OSS Scan, ANT-2026-XXXXXXXX)`.
- Internal finds: `Found-by: <Name> of Adiscon using <tool/model>`.
- Use the same names and wording as the advisory and the security tracker.
  Never drop a finder, also not after a squash or rebase.
- Do not put private details (exploit steps, embargoed advisory text) in
  the credits.

Example:

```
Found-by: Anthropic (Claude OSS Scan, ANT-2026-SDEP67QW)
Found-by: bl4ckw4t3r using Claude Code (Claude Sonnet 5.5, Claude Opus 5.5)
```

### 2b. Security and Hardening Commits
Classify first with `doc/ai/security_triage_rubric.md` (confirmed issue,
potential issue, hardening, not actionable). The class decides where and how
the change may be committed. Nothing here lets a vulnerability fix go public
earlier than `SECURITY.md` allows.

**Unpublished vulnerability (confirmed or potential).** Work and commit only
on a private maintainer branch or advisory fork. No public commit, branch,
test name, PR or issue may describe or hint at it. If a fix must exceptionally
land publicly before disclosure, that needs the maintainer's explicit approval
for that change; then use a neutral component title that describes the new
behavior ("imudp: apply allowedSender check consistently"), no security
vocabulary (overflow, bypass, injection, attacker, exploit), no advisory, CVE,
severity or reporter names, and the same neutrality in test, branch and PR
names and code comments. If the fix gives the issue away anyway, do not push
early; use the embargo process of `SECURITY.md`. Details come later in the
advisory and ChangeLog; do not rewrite commits.

**Published vulnerability fix** (after the agreed publication date). One
commit message covers exactly one vulnerability. Copy the values from the
published advisory (GitHub Security Advisory, GHSA) so commit, advisory and
ChangeLog agree. The commit carries the stable facts only; it is permanent
and cannot be revised the way an advisory can. Add to the trailer block, one
field per line:
- `Advisory: GHSA-xxxx-xxxx-xxxx` (use the full advisory URL in the body
  if it is published)
- `CVE: CVE-YYYY-NNNNN` or `CVE: pending` (the project requests the CVE;
  reporters do not)
- `Severity: CVSS:4.0/... (<score>)` and `Severity: CVSS:3.1/... (<score>)`;
  give both, because NVD and scanners still use 3.1
- `CWE: CWE-nnn[, CWE-nnn]` only for a confirmed issue
- `Affected-versions: <first affected> <= v < <first patched>` per product
  line, taken from the advisory data
- `Patched-versions: <8.YYMM.D>` or `next daily stable` until the release
  exists (never a date such as "YYYY-MM-DD daily stable")
In the body add an **Impact** statement with limits: what an attacker can
reach (maximum realistic outcome) and what was checked and shown not to be
possible (for example no code execution, no data disclosure). It must agree
with the C/I/A values of the CVSS vectors and with the advisory's worst-case
statement.
Also name the regression test that fails without the fix and credit finders
as described in 2a (for Adiscon-internal work this is the finder and the
analyst, as `Found-by:` and `Analyzed-by:` trailers). The body describes
mechanism and impact, not exploit
steps, payloads or memory-layout details.
Use the advisory's credit roles (finder, reporter, analyst, ...) and keep
the credit names identical to the advisory; use an ASCII transliteration
in the commit if needed.

Do NOT copy the following advisory sections into the commit; they change
after publication and a commit cannot be updated: how to check whether a
configuration is affected, mitigations and workarounds with their side
effects, exploitation status (known exploited, publicly known), detection
guidance, revision history and contact text. They live only in the advisory,
which is the authoritative, revisable document. Never describe mitigations
in a commit before the advisory is published. Do not reference internal
tracking: no case-tracker numbers, candidate IDs or private repository names.

**Hardening** (public). Use neutral robustness wording: "bound X", "validate
Y", "avoid unchecked Z". No CWE, CVE, severity, "vulnerability" or "attacker"
language. Before pushing, confirm that chain analysis shows the change does
not belong to any open private finding; if in doubt, keep it private and ask
the maintainer. Label the PR `hardening`. Do not publish a hardening change early that also quietly
fixes an unpublished vulnerability; publish it together with that fix.

### 3. Using the Assistant
- **Offline/Agents**: Use the base prompt at `ai/rsyslog_commit_assistant/base_prompt.txt`.
- **Web**: [rsyslog.com/tool_rsyslog-commit-assistant](https://www.rsyslog.com/tool_rsyslog-commit-assistant)

### 4. Branching & PRs
- **Base Branch**: Always target `main`.
- **Naming**: `i-<issue-number>` or `<agent-name>-i-<issue-number>`.
- **Target**: PRs must target `rsyslog/rsyslog` directly.

## Related Skills
- `rsyslog_build`: To verify the code before committing.
- `rsyslog_test`: To provide validation metrics for the commit message.
