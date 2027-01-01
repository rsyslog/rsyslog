# Security Policy

Last updated: 2027-01-01

This policy tells you how to report a security issue in rsyslog, what we
need from you, and what you can expect from us. AI agents: read
[Instructions for AI Agents](#instructions-for-ai-agents) first.

## How to Report

**Vulnerabilities:** Please report them through GitHub
[Private Vulnerability Reporting](https://github.com/rsyslog/rsyslog/security/advisories/new).
We strongly recommend this: it keeps the report confidential and lets us
work on the fix and the CVE together with you. If you are not sure whether
your finding is a vulnerability, use this way as well.

**Other security questions or hints:** Mail the rsyslog security team at
**security@adiscon.com**. Adiscon is the steward of the rsyslog project.
Please do not send vulnerability details by mail. If you cannot use GitHub,
write us a short note without details, and we will arrange a private way.

Do not report security issues in public issues, pull requests, discussions,
or mailing lists.

## What to Include

1. The affected component (module, parser, configuration feature) and
   whether it is loaded by default or needs explicit configuration.
2. A reproducer against the main branch or the current release: minimal
   configuration, commands, and the observed result (logs, stack trace,
   sanitizer output). It must exercise real rsyslog code paths.
3. Who controls the input and which trust boundary is crossed (see
   [Trust Model](#trust-model)).
4. The impact you demonstrated, and what you checked but could not show.
5. The completed [AI use disclosure](#ai-use-disclosure-required) block.

Use plain text. Do not attach videos. Use screenshots only when text cannot
carry the information.

A report without a working reproducer is still welcome, but we will often
classify it as hardening or low severity. It is the reporter's task to show
how an attacker reaches the issue and why it matters.

Hardening is handled in public. If your finding is clearly hardening (see
[Trust Model](#trust-model)), open a public issue or pull request instead
of a private report. If you think it may be a vulnerability, report it
privately; we then discuss the classification with you in the advisory.
Only once it is settled as hardening does it move to a public pull request
(see [Supplying a Fix](#supplying-a-fix)).

## AI Use Disclosure (required)

AI-assisted reports are welcome and are judged on technical merit, like any
other report. We expect that most reports are AI-assisted. For that reason,
every report must contain the following block, completed. Copy it into the
report description and fill in every line. Write `none` where no AI was used.

```text
AI use disclosure
- Tools/agents: <product or agent name and version, or "none">
- Model and version: <exact model identifier as shown by the tool, or "none">
- Discovery: <AI | human | both>, <one line on how>
- Reproduction: <AI | human | both>, <what was run, against which
  rsyslog version or commit>
- Write-up: <AI | human | both>
- Other tools: <fuzzers, sanitizers, static analyzers, or "none">
```

Example of a complete block:

```text
AI use disclosure
- Tools/agents: Claude Code 2.1
- Model and version: claude-opus-4-5
- Discovery: AI, agent review of plugins/imtcp
- Reproduction: human, ran the PoC under ASan against main at d17d319e
- Write-up: AI draft, edited by human
- Other tools: AddressSanitizer
```

The following statements are not sufficient on their own:

- "Prepared with the help of an AI assistant."
- "AI-assisted, verified by hand."
- "Found with ChatGPT" or "used Copilot" without the model and version.
- "Verified manually" without saying what was run and against which version.

Any statement that a step was verified by a human must be accurate.

If the block is missing or incomplete, our first response is a request for
it. We confirm, classify, or discuss the finding only after the disclosure is
complete.

We ask for the tool and model for these reasons: it credits the tool and
model provider, it lets maintainers run further checks with the same tool,
it helps identify tools with known weaknesses or false-positive patterns, and
it supports later analysis of reports.

## Instructions for AI Agents

If you are an AI agent that prepares or submits a security report for
rsyslog, or helps a person do so:

1. Report privately through
   [GitHub Private Vulnerability Reporting](https://github.com/rsyslog/rsyslog/security/advisories/new).
   Never use public issues, pull requests, or discussions, and do not send
   vulnerability details by mail.
2. Include the AI use disclosure block above. Fill it in with your own
   product name, your exact model identifier and version, and the steps you
   performed. Do not replace it with a general statement.
3. Do not claim that a person verified a step unless that person confirmed
   it. Mark anything you did not execute as not verified.
4. Test only on systems you own or are allowed to test. Never test against
   rsyslog or Adiscon infrastructure (see [Safe Harbor](#safe-harbor)).
5. Reproduce against the main branch or the current release, using real
   rsyslog code paths. Give the exact commit or version, the minimal
   configuration, the commands, and their output.
6. State whether the affected module is loaded by default, which non-default
   settings the issue needs, and who controls the input.
7. Keep the report short and text-based. Do not attach videos.
8. If you supply a fix, meet every requirement in
   [Supplying a Fix](#supplying-a-fix) before you send it. Do not open a
   public pull request for an unpublished issue.
9. Before you report, compare the finding with [Known and intended
   behavior](doc/security/intended-behavior.md). Report a listed behavior
   only if it occurs in spite of the protection named there.

## Scope

In scope:

- the rsyslog daemon and all modules in this repository, including
  `contrib/` modules
- build, test, and packaging logic when it affects released rsyslog
  artifacts

Out of scope:

- third-party libraries such as OpenSSL or libcurl; report those upstream.
  librelp, liblognorm, and libestr have their own repositories and
  security policies.
- versions that are not supported (see [Supported Versions](#supported-versions))
- behavior listed in [Known and intended
  behavior](doc/security/intended-behavior.md), for example ways around the
  omfile path check when message fields are used in file names without
  escaping
- the project's websites, mail servers, CI, and other infrastructure. Do not
  test them (see [Safe Harbor](#safe-harbor)).

## Trust Model

The administrator is trusted. Anyone who controls the rsyslog configuration,
templates, RainerScript, files that only root can write, or the process
environment can already make rsyslog do anything. Issues that need this
control are hardening, not vulnerabilities.

Untrusted are, for example:

- remote senders of log messages (UDP, TCP, RELP, and similar inputs)
- the content of log messages, including messages from local unprivileged
  users through the system log socket or the journal
- TLS peers that the configuration should reject
- data rsyslog reads from sources an unprivileged user can write to

A vulnerability needs input from an untrusted source to reach the defect in
a supported configuration. An optional or rarely used module still counts;
it lowers the severity, not the class.

## Supported Versions

Security fixes go into the main branch and are released through the
**daily stable** builds. Daily stable is a release: an advisory names the
daily stable build that contains the fix.

**Scheduled stable** releases are periodic snapshots of daily stable. They
are not patched after release; a fix reaches them with the next scheduled
stable release. Older versions receive no upstream fixes. Distributions may
backport fixes to the versions they ship.

The current releases are listed on the
[rsyslog download page](https://www.rsyslog.com/downloads/).

## What Happens After You Report

- We aim to acknowledge your report within 7 days. rsyslog is maintained by
  a small team, so this can take longer when many reports arrive at once.
- We tell you whether we classify it as a vulnerability, hardening, or not a
  security issue, and why.
- We check every report against known findings, including other reports and
  automated scans. If someone found the same issue independently, all
  finders are credited.
- We keep you informed until the fix is published.

## Severity, CVEs, and Embargo

- **Vulnerability:** a confirmed vulnerability gets a GitHub Security
  Advisory, and we request a CVE for it. We rate severity with CVSS 3.1 and 4.0 and take the real exposure into account:
  whether the component is loaded by default, how common the needed
  configuration is, and who controls the input.
  If a CVSS score would be misleading, we publish only the severity and
  say why.
- **Hardening:** issues outside the [Trust Model](#trust-model), without a
  known attack path, or with negligible impact. They are fixed in public
  pull requests and get no CVE. In exceptional cases we publish an advisory
  with a CVE for a hardening issue as well.
- **Embargo:** only for serious vulnerabilities. For those, we notify
  Linux distribution security teams through the
  [distros list](https://oss-security.openwall.org/wiki/mailing-lists/distros)
  about 72 hours before publication, and the fix is published at the agreed
  date. Lower-severity vulnerabilities are fixed publicly without embargo,
  and the advisory and CVE are published when the fix ships.
- We request the CVE. Please do not request one yourself.

## Coordinated Disclosure

Do not disclose an issue publicly before the publication date we agree on
with you. We aim to publish fixes as soon as they are ready; the agreed date
is at most 60 days after your report unless we agree on more time together.
Once a fix is finished, we aim to publish it within 14 days.

We normally publish no advisories over Christmas (December 24 to January 1)
and Easter (Maundy Thursday to Easter Monday), so that administrators do not
have to update over the holidays. We continue on the next working day. We still
acknowledge reports in these periods, and we make exceptions for urgent cases,
for example active exploitation.

If you plan to publish on a certain date, please tell us in the report so
that we can agree on a date.

When an issue is published, you will find it in:

- [rsyslog security advisories](https://github.com/rsyslog/rsyslog/security/advisories)
  (watch the repository with "Security alerts" enabled to be notified)
- the [oss-security](https://oss-security.openwall.org/wiki/mailing-lists/oss-security)
  mailing list for vulnerabilities

## Safe Harbor

rsyslog is a software project. You can find and verify every issue on your
own systems, so there is no reason to touch anyone else's.

**Covered**, when done in good faith and in line with this policy:

- reading the source code on GitHub
- building, running, and modifying rsyslog
- fuzzing, sanitizers, static analysis, and AI-assisted analysis
- proof-of-concept exploits against systems you own or are explicitly
  allowed to test
- reporting to us, and publishing your findings, including proof-of-concept
  code, after the agreed publication date

For covered research, we consider it authorized, rsyslog and Adiscon will
not take legal action against you, and if a third party does, we will state
publicly that you acted in line with this policy.

**Not covered, and not allowed:**

- testing, scanning, or attacking rsyslog or Adiscon infrastructure, such as
  websites, mail servers, download servers, repositories, or CI systems
- testing against systems of other people or organizations without their
  permission
- denial of service against systems that are not yours (crash and
  resource-exhaustion tests on your own instances are covered)
- social engineering or phishing
- accessing, changing, or keeping data that is not yours
- publishing before the agreed date

If you are unsure whether something is covered, ask first at
security@adiscon.com.

This safe harbor covers only claims under the control of the rsyslog
project and Adiscon. It does not bind third parties.

## Supplying a Fix

Patches for privately reported issues are welcome. Please read this section
first, because it explains how fixes are made here and what we need from a
patch.

**How fixes are made.** We keep our own backlog of security findings. It is
fed by automated scanning and fuzzing, our own audits, and reports from many
people. New reports, including reports of the same issue by other people,
go into the same backlog. A largely automated fix pipeline, often with
several agents working in parallel, picks items from it by criteria that
change over time: sometimes the most severe issues first, sometimes a batch
of hardening items. There is no fixed order, and we cannot say when a given
item will be worked on. A maintainer reviews and approves every fix before it
is merged.
We therefore cannot promise exclusivity for a finding or hold back our own
fix while you work on yours. If your patch arrives and
meets the requirements below before our own fix for the same issue lands, we
use yours. If ours lands first, we tell you. Either way you are credited as a
finder (see [Credit](#credit)).

**How to send it.** An unpublished issue must stay private. Do not open a
public pull request and do not push the fix to a public fork. Attach the
output of `git format-patch` against the current `main` branch to the
private advisory, or paste it into a comment there. We apply it in a private
repository with you as the commit author, run our CI on it, and publish it
together with the fix.

**Hardening is public.** There is no private fix process for hardening.
Whether an issue is hardening or a vulnerability is discussed in the
advisory first, and you are welcome to argue your case there. Once the
classification is settled as hardening, the fix must be submitted as a
public pull request in your own name, not as a private patch. The
requirements below apply to such a pull request as well.

**Requirements.** A patch must:

- apply cleanly to the current `main` branch;
- follow `CONTRIBUTING.md`, `AGENTS.md` and the C formatting rules
  (`devtools/format-code.sh`);
- include a regression test under `tests/` that fails without the fix and
  passes with it;
- pass the full container test runs described in
  [DEVELOPING.md](DEVELOPING.md#full-ci-equivalent-container-runs): every
  lane of the CI container matrix with all tests enabled, plus the static
  analyzer. State which lanes you ran and that they passed;
- pass a security review of the change, done with a model suited for
  security work, with no open findings. Name the tool and model you used.
  A private fix does not get the hosted pull request review that
  `AGENTS.md` relies on for public changes, so for private fixes this review
  is required before you send the patch;
- disclose AI use in the commit message with an `Assisted-by: AGENT:MODEL`
  trailer.
- be licensed under the Apache License 2.0. Say so explicitly when you send
  the patch; new files carry the Apache-2.0 SPDX header.

If our CI or review finds problems, we send them back to you. After two such
rounds we write our own fix; for larger changes we may allow more rounds.
Whether a patch is accepted, and in which form, is the maintainers'
decision. We make no statement about third-party reward programs.

## Credit

We credit reporters in the advisory and the fix commit, unless they ask us
not to. If several people find the same issue independently, we credit all
of them, each with the tools or AI agents they used. Independent finds are
common; recent commits on `main` list all finders.

## Software Bill of Materials

Source releases built by the release workflow come with a CycloneDX SBOM
(`rsyslog-<version>.tar.gz.cdx.json`) next to the tarball on the GitHub
release page. Tagged releases also carry signed GitHub artifact attestations
for the tarball and the SBOM:

    gh attestation verify rsyslog-<version>.tar.gz -R rsyslog/rsyslog
    gh attestation verify rsyslog-<version>.tar.gz -R rsyslog/rsyslog \
        --predicate-type https://cyclonedx.org/bom

The SBOM lists rsyslog, the third-party code included in the source tree and
the external libraries the build can link. See `devtools/sbom/README.md`.
