# Packaging direction (agreed, mostly not yet implemented)

This document records where rsyslog packaging is heading, as discussed and
decided by the maintainers (status: 2026-12-08).  The current, operational
state is described in
[DAILY_STABLE_PACKAGE_ARCHIVE.md](DAILY_STABLE_PACKAGE_ARCHIVE.md).  Where the
two differ, the archive program describes what runs today and this document
describes the target.  Do not implement an item here without a maintainer's
go-ahead for that step; several details are still open (see the end).

## Goal

One automated, understandable packaging pipeline that replaces the legacy
channels:

- the Launchpad PPAs `ppa:adiscon/v8-stable` and `ppa:adiscon/daily-stable`
  (packaging in `rsyslog/rsyslog-pkg-ubuntu`, built by a cron job on Adiscon
  infrastructure and uploaded with `dput`);
- the yum repositories on `rpms.adiscon.com` (packaging in
  `rsyslog/rsyslog-pkg-rhel-centos`, built nightly with `mock`);
- the manual openSUSE OBS project `home:rgerhards`;
- the drifted copies under `packaging/` in this repository.

The pipeline builds daily stable and scheduled stable, for several releases
per distribution, and distributions and releases can be added or dropped.
Ubuntu packages will no longer be built on Launchpad.  Libraries closely tied
to rsyslog (for example librelp) are expected to use the same pipeline later.

What users should get from it (maintainer statement, 2026-12-23): a
best-practice rsyslog distribution that stays close to each distribution's
own packaging and can still cover unusual needs through add-on packages.  A
secondary goal is that the project's container images
(`packaging/docker/rsyslog`) can be built from this archive more easily.
How add-on modules are grouped into packages and what the
`rsyslog-standard` and `rsyslog-full` profiles contain is described in
[`DAILY_STABLE_PACKAGE_FEATURES.md`](DAILY_STABLE_PACKAGE_FEATURES.md); it
applies to Debian and Ubuntu first.

## Packaging model

- **Native rebase everywhere.**  Each target starts from the distribution's
  current packaging and replaces only the upstream source (decision D1:
  follow the distribution packaging continuously, no pinning; accept
  upstream-merged patches automatically as described in the archive program).
- **No self-built or bundled dependencies.**  The pipeline must not build or
  bundle third-party libraries (for example librdkafka or qpid-proton), and
  must not download sources during the build.  A module whose dependency the
  distribution does not ship is not built for that target.
- **Adiscon extras as add-on packages.**  Modules the distribution does not
  package are offered as additional packages through the feature catalogue
  (`.github/daily-stable-package-features.yml`), never by changing the native
  package split.

## Channels and existing users

- **Decision D7:** the new archive on `packages.rsyslog.com` replaces the
  PPA as the user channel.  It must keep old versions (the PPA drops them).
  Retention: daily stable 7 days during the proof of concept, 90 days in
  production; scheduled stable forever.
- **Existing Ubuntu releases** (focal, jammy, noble) keep the package names
  and split of the PPA, so `apt upgrade` keeps working for current users.
- **New Ubuntu releases** (from 26.04) use the native split.  Packages that
  the PPA split out differently get transitional packages with
  `Breaks`/`Replaces` for one cycle, covered by an automated upgrade test.
- **Debian** has no existing Adiscon users and uses the native split
  directly.
- The RPM side follows the same principles; its detailed analysis is still
  to be done.

## Versions

- **Scheme `8.YYMM.D`**, where `D` is the real day of the month **without a
  leading zero**, for example `8.2612.8` for 8 December 2026.  It applies to
  dailies and scheduled stable alike, and to the package version, the
  tarball, `AC_INIT` and `rsyslogd -v`.  Leading zeros are forbidden because
  some tools read them as octal; generate the day with `date -u +%-d` or
  `$((10#$d))`.  Tests must cover every single-digit day (1-9) as well as 10,
  31, and month and year rollover.
- `8.2612.1` sorts above all current dailies (`8.2612.0-...` in the PPA,
  `8.2612.0.daily` in the yum repository, `8.2612.0+daily...` in the new
  archive) for both dpkg and rpm, so dailies can switch to the new scheme on
  or after the first day of a release month.
- **Proposed, not decided:** patch releases add a fourth component,
  `8.YYMM.D.N` (for example `8.2612.8.1`), which sorts between `8.2612.8`
  and `8.2612.9`.
- **Proposed, not decided:** private pre-release builds (see below) use a
  version above the public daily of the same day, for example
  `8.2612.5+sec1`, and below the next day's daily `8.2612.6`.
- Touchpoints: `configure.ac` (`AC_INIT`, `VERSION_YEAR`, `VERSION_MONTH`),
  `daily_version()` in `devtools/release/*-daily-stable.sh`, the tag regex in
  `.github/workflows/draft_release.yml`, the `8.yymm.0` mapping in
  `packaging/docker/rsyslog/Makefile` and `release-images.sh`, and the
  legacy PPA and RPM build scripts.  Planned order: a shared, tested
  `devtools/release/daily-version.sh` first, then release tooling and docs,
  then the legacy scripts.

## Scheduled stable

Scheduled stable releases are communicated as snapshots of the daily stable
of the release day.  The release-day daily, built from the release tag, is
**promoted** into the stable channel (copied and re-signed with the stable
key) instead of being rebuilt.  This replaces the earlier plan of a separate
fresh build.  Daily stable is the recommended channel: scheduled stable
receives security fixes only with the next release or a patch release, so it
is discouraged from a security point of view.

## Where packages are built

**Target:** all package builds (public daily stable, scheduled stable and
private pre-release builds) run on Adiscon-operated private builders instead
of GitHub-hosted runners, because hosted capacity will not keep up with the
number of targets.

Security model (proposal, details open):

- Builds are **triggered only**: `workflow_dispatch` from a cron job on the
  builder through the GitHub API, or by a maintainer.  No `pull_request`,
  fork push or comment triggers.
- Self-hosted runners are registered only for private repositories and are
  never attached to this public repository.
- Public daily builds check out a fixed commit of this repository's `main`;
  the release-day build that is later promoted to scheduled stable checks
  out the release tag.  Both use the build tooling from that same commit, so
  only merged or tagged code runs.
- Public and private builds use separate runner labels and never run at the
  same time on one builder; the workspace and container state are cleaned
  between jobs.
- Signing keys live on the builder under a dedicated account, not in GitHub
  secrets; build jobs sign only through a fixed signing helper.  Public and
  private packages use different keys.
- Public output keeps the signed pull-bundle model of the archive program;
  the transport may change from Actions artifacts to a restricted upload.

**Private pre-release builds:** fixes under embargo must be buildable as
binaries before public disclosure, without exposing them through public CI
logs, artifacts or a public PPA.  These builds run from the private
repository on the private builder and are delivered through a private
channel.  On disclosure day the fix lands in `main`.  Because a private
version such as `8.2612.5+sec1` sorts above the public daily of the same
day (`8.2612.5`), only the first public daily of a later day (for example
`8.2612.6`) supersedes it; until then the private channel keeps serving the
private build.  The exact rule is still open (see Versions).

Until the private builders take over, the GitHub-hosted workflows described
in the archive program remain the operational path.

## Before the archive is declared production

- Replace the proof-of-concept archive signing key (APT/RPM) with a
  production key, and the proof-of-concept publication signing key in
  coordination with the infrastructure side.
- Switch daily retention from 7 to 90 days and implement pruning.
- Migrate the remaining targets one at a time.

## Open questions

1. One private builder for public and private builds (sequential), or two
   separate builders?
2. Which private repository holds the build workflows?
3. Private output channel: protected area on `packages.rsyslog.com`, or
   manual hand-over?
4. arm64 builders: rent, buy, or keep arm64 on GitHub-hosted runners for now?
5. Keep the GitHub-hosted workflows as a fallback path?
6. Patch-release and private-build version formats (see Versions).
7. Exact migration path from the PPA and yum repositories, including
   coordination with the maintainer of the legacy packaging.
