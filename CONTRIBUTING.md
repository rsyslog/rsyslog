# Rsyslog Contribution Guide

Rsyslog is a real open source project, welcoming contributions of all kinds—from code to documentation to community engagement. Whether you're an experienced developer or a first-time contributor, there are many ways to get involved.

Quick start for newcomers: pick a small task from our curated board:
https://www.rsyslog.com/tool_good-first-issues

> Community expectations: please read our [Code of Conduct](CODE_OF_CONDUCT.md).

---

## Ways to Contribute

- **Be an ambassador**: Spread the word about rsyslog and how to best use it.
- **Offer support**:
  - On GitHub: [rsyslog repository](https://github.com/rsyslog/rsyslog)
  - On the mailing list: [mailing list signup](http://lists.adiscon.net/mailman/listinfo/rsyslog)
- **Improve documentation**:
  - Contributions to documentation should be made to the `doc/` directory of this repository.
  - Help maintain [rsyslog.com/doc](http://rsyslog.com/doc)
- **Maintain infrastructure**: Help with project websites, CI, or packaging.
- **Develop code**: Implement new features, improve existing ones, or fix bugs.
- the rsyslog project welcomes AI generated patches, we have no friction with them. Qualitiy is ensured by CI and maitainer guidance and review.
- AI-assisted contributions should follow [AGENTS.md](AGENTS.md) and use the standardized skills in [.agent/skills/](.agent/skills/).

---

## Pull Requests

### Drafts and Experiments
- You may submit early PRs for CI testing. Mark them clearly as `WiP:`.
- For experiments, use **draft pull requests**. Close them after testing.

### Target Branch
- All PRs must target the `main` branch.

---

## AI-Based Code Review (Experimental)

We are currently testing AI-based code review for pull requests. At this time, we use **Google Gemini** to automatically analyze code and provide comments on new PRs.

- These reviews are **informational only**.
- Every contribution is still **manually reviewed** by human experts.
- The goal is to evaluate how AI can support contributor feedback and code quality assurance.

Please report any issues, false positives, or suggestions about the AI review process.

---

## Commit Guidelines for AI Agents

If an AI tool (e.g. GitHub Copilot, ChatGPT, Codex, Claude Code) helped write
code, tests, documentation, or the commit message, disclose it with an
`Assisted-by:` trailer in the commit message that names the tool and the model:

```
Assisted-by: AGENT:MODEL [TOOL ...]
```

Examples:

```
Assisted-by: Claude Code:claude-opus-5-5
Assisted-by: Codex:gpt-6.2-sol
```

This follows the Linux kernel's `Assisted-by: AGENT_NAME:MODEL_VERSION`
trailer. Rules:

- `AGENT` is the tool or agent product; `MODEL` is the exact model identifier
  as the tool reports it. Use `unknown` for the model only if it truly cannot
  be determined. Use one trailer per tool.
- Ordinary development tools (git, compilers, editors, formatters) and
  routine linters are not listed. Specialized analysis tools (for example
  `clang-tidy` used for a targeted analysis) may be appended after the
  model.
- AI tools must not add `Signed-off-by:`. The human submitter is responsible
  for the contribution, has reviewed it, and must be able to answer for it,
  including its license status (Apache-2.0 for new and changed files).
- Disclosure is required for AI help on the change itself. Plain spell
  checking or autocomplete of single identifiers does not need it.

The older `With the help of AI-Agents: ...` and `AI-Agent: ...` footers are
no longer used for new commits.

This helps us track and evaluate contributions and agent capabilities.

---

## Commit Messages & Commit Assistant

To speed up reviews and keep history consistent, please follow these rules for commit messages. You can use our assistant to generate compliant messages.

- **Commit Assistant (web, for humans):**
  https://www.rsyslog.com/tool_rsyslog-commit-assistant
- **Base prompt (canonical, in-repo; for agents/offline):**
  `ai/rsyslog_commit_assistant/base_prompt.txt`

**Rules (must)** (canonical text: `.agent/skills/rsyslog_commit/SKILL.md`):
- Plain ASCII prose; UTF-8 is fine in people's names. No emoji.
- Title: `<component>: <imperative action>`, aim for 50-60 characters,
  at most **72**; body lines <= **72** characters.
  Examples: `omhttp: migrate to OMODTX`, `docs: clarify imfile wildcards`.
- Body: plain prose, no section headers. Say what the problem is and why it
  matters, what the change does, what does not change, and which test covers
  it. Short changes need only a few sentences.
- Trailer block at the end (no blank lines inside it): full-URL reference,
  credits, then the AI trailer:
  - `Closes: https://github.com/rsyslog/rsyslog/issues/<id>` (only if conclusively fixed)
  - otherwise `Refs: https://github.com/rsyslog/rsyslog/issues/<id>`
  - credits, one trailer per person: `Found-by:` (finder), `Reported-by:`
    (reported without finding), `Analyzed-by:` (analyst); see the skill
  - `Assisted-by: AGENT:MODEL` when AI helped (see above)
- Do not put private session or chat links into commits.
- Security and hardening fixes have extra rules (neutral wording for hardening,
  advisory fields for published fixes, never a public commit for an
  unpublished vulnerability); see section 2b of the skill and `SECURITY.md`.

Do **not** include secrets/tokens or paste sensitive data from diffs.

---

## Patch Requirements

All submissions must:

- Use RainerScript (no legacy `$...` config statements).
- Compile cleanly with **no warnings** on both `gcc` and `clang`.
- Pass `clang` static analysis with no findings.
- Pass **all CI test jobs** (see below).
- Include:
  - Tests (for new features or bugfixes)
  - Documentation updates (for new features)
  - Squashed commits ([why it matters](https://rainer.gerhards.net/2019/03/squash-your-pull-requests.html))

### Testbench Tips

- Write small, focused tests.
- Use similar existing tests as templates.
- Test driver is `make check`, backed by `tests/diag.sh`.
- Test concurrency is limited due to resource load.

### Compiler Warnings

False positives must be resolved, not ignored. Only in extreme cases use:

```c
#pragma diagnostic push
#pragma GCC diagnostic ignored "..."
/* ... function ... */
#pragma diagnostic pop
```

Apply to **single functions only**.

See: [Why static analysis matters](https://rainer.gerhards.net/2018/06/why-static-code-analysis.html)

---

## Continuous Integration (CI)

All PRs are tested via:
- GitHub Actions workflows (including multi-platform docker-based tests)
- Additional off-GitHub runners (Solaris, exotic distros)

Build durations: 10–40 min per matrix job.
Some known flaky tests exist; we re-run these manually if needed.

---

## GDPR and Privacy

By contributing, your name, email, commit hash, and timestamp become part of the git history.
This is fundamental to git and public open source contribution. If you have privacy concerns, you may commit anonymously:

```bash
git commit --author "anonymous <gdpr@example.com>"
```

Avoid `--gpg-sign` in that case.

If you use your real identity, note:
- We cannot delete commits retroactively without damaging project history.
- Identity data is used only to maintain copyright tracking and audit trails.
- Public commits may be copied by third parties and redistributed without control.

