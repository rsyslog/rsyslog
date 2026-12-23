<!--
Thanks for your PR!

Commit Assistant (recommended for the commit message):
- Web (humans): https://www.rsyslog.com/tool_rsyslog-commit-assistant
- Base prompt (canonical): https://github.com/rsyslog/rsyslog/blob/main/ai/rsyslog_commit_assistant/base_prompt.txt

Important: put the substance into the **commit message** (not only here).
If needed, amend first (`git commit --amend`) and then open the PR.
-->

### Summary (non-technical, complete)
<!-- Why this change matters: modernization, maintainability, perf/security,
     Docker/CI readiness, or user value. This text should mirror the commit’s
     non-technical intro. -->

### References
<!-- Full GitHub URLs; use Fixes: only if conclusively fixed. -->
Refs: https://github.com/rsyslog/rsyslog/issues/<id>

### Notes (optional)
<!-- Mention tests/docs updates or planned follow-ups. If behavior changed,
     ensure the commit body says so in prose. -->

---

#### Quick check (optional)
- Commit message follows rules (title ≤72, aim 50-60; body ≤72; `<component>:`).
- Commit message is plain prose that leads with the problem and why it
  matters, and names the covering test; credits are one trailer per person (`Found-by:`, `Reported-by:`, `Analyzed-by:`).
- Used the Commit Assistant or mirrored its structure.
- If AI tools helped: commit has `Assisted-by: AGENT:MODEL` (tool and model).
- No private session/chat links in the commit message.
- Security/hardening: this PR does not describe or hint at an unpublished
  vulnerability; for hardening, chain analysis shows no link to a private
  finding (see `SECURITY.md`, skill `rsyslog_commit` section 2b).

---

#### Git workflow tips (optional, but helps reviews)
- Start by crafting the commit message locally (use the Assistant).
- If you already committed, improve it with:
  ```
  git commit --amend
  ```
- Squash related commits before PR where appropriate.
- Push your branch and then open the PR.
- If key info is only in the PR text, maintainers may ask you to move it
  into the commit message for a clean history.

