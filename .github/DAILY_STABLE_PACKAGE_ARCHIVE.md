# Daily stable package archive program

## Purpose

The daily stable package archive delivers current rsyslog `main` through each
target distribution's native packaging system.  It is the integration testbed
for the package-release process: release packaging must reuse these policies,
package contracts, publication safeguards, and repository layouts rather than
creating a parallel packaging path.

Daily stable does **not** rebuild a distribution's historical rsyslog source.
It starts from the target distribution's current packaging baseline and
replaces its upstream source with current rsyslog `main`.  Native package
names, dependencies, service integration, configuration, file ownership, and
subpackage layout remain authoritative unless a narrowly reviewed policy
requires a current-upstream delta.

## Current targets

| Distribution | Version | Architectures | Archive prefix | Workflow |
| --- | --- | --- | --- | --- |
| Debian | 13 (trixie) | amd64, arm64 | `apt/daily-stable/debian/13` | `debian_daily_stable.yml` |
| Debian | 12 (bookworm) | amd64, arm64 | `apt/daily-stable/debian/12` | `debian12_daily_stable.yml` |
| Ubuntu | 22.04 (jammy) | amd64, arm64 | `apt/daily-stable/ubuntu/22.04` | `ubuntu2204_daily_stable.yml` |
| Ubuntu | 24.04 (noble) | amd64, arm64 | `apt/daily-stable/ubuntu/24.04` | `ubuntu2404_daily_stable.yml` |
| Ubuntu | 26.04 (resolute) | amd64, arm64 | `apt/daily-stable/ubuntu/26.04` | `ubuntu_daily_stable.yml` |
| Enterprise Linux | 10 | x86_64, aarch64 | `rpm/daily-stable/el/10` | `el10_daily_stable.yml` |
| Enterprise Linux | 9 | x86_64, aarch64 | `rpm/daily-stable/el/9` | `el9_daily_stable.yml` |
| Enterprise Linux | 8 | x86_64, aarch64 | `rpm/daily-stable/el/8` | `el8_daily_stable.yml` |
| Fedora | 44 | x86_64, aarch64 | `rpm/daily-stable/fedora/44` | `fedora44_daily_stable.yml` |
| Fedora | 45 | x86_64, aarch64 | `rpm/daily-stable/fedora/45` | `fedora45_daily_stable.yml` |
| Amazon Linux | 2023 | x86_64, aarch64 | `rpm/daily-stable/amazonlinux/2023` | `amazonlinux2023_daily_stable.yml` |
| openSUSE Leap | 16.0 | x86_64, aarch64 | `rpm/daily-stable/opensuse/leap/16.0` | `opensuse_leap160_daily_stable.yml` |
| openSUSE Leap | 16.1 | x86_64, aarch64 | `rpm/daily-stable/opensuse/leap/16.1` | `opensuse_leap161_daily_stable.yml` |
| Alpine | 3.23 | x86_64, aarch64 | `apk/daily-stable/alpine/3.23` | `alpine323_daily_stable.yml` |
| Alpine | 3.24 | x86_64, aarch64 | `apk/daily-stable/alpine/3.24` | `alpine324_daily_stable.yml` |
| Alpine | 3.25 | x86_64, aarch64 | `apk/daily-stable/alpine/3.25` | `alpine325_daily_stable.yml` |

Debian 13, Debian 12, Ubuntu 26.04, Ubuntu 22.04, Ubuntu 24.04, Fedora 44,
Fedora 45, Amazon Linux 2023, openSUSE Leap 16.0, openSUSE Leap 16.1, EL 10,
EL 9, EL 8,
Alpine 3.23, Alpine 3.24 and Alpine 3.25 are scheduled. SLES 16 uses the openSUSE Leap 16
repositories; openSUSE Tumbleweed is built as a test only
(`opensuse_tumbleweed_daily_stable.yml`) and not published. For
the targets scheduled since 2026-12-24 the schedule switch variable defaults
to `true` when unset, and `false` pauses the schedule. The
[legacy RPM migration matrix](DAILY_STABLE_RPM_MIGRATION.md) lists the separate
RHEL and EPEL candidates; the EL10, EL9 and EL8 builds (legacy Adiscon layout
on AlmaLinux + EPEL) cover only the EPEL rows.
The other workflows are disabled until each target has moved to
`packages.rsyslog.com` (see below).

The APT targets share one pipeline, `apt_daily_stable.yml` (a reusable
workflow).  `debian_daily_stable.yml` and `ubuntu_daily_stable.yml` hold only
the target's parameters (suite, image, policy, schedule switch variable,
failure-issue labels), its schedule, manual inputs and concurrency group.
Artifact names, archive prefixes and run names are unchanged by this split.
A further APT target is a new caller file plus its policy.

A new target starts dispatch-only: its caller has no `schedule:` trigger and
no schedule switch variable until the maintainer approves the schedule.
Debian 12 (`debian12_daily_stable.yml`, native bookworm packaging as baseline,
`apt/daily-stable/debian/12`), Ubuntu 24.04 (`ubuntu2404_daily_stable.yml`,
`apt/daily-stable/ubuntu/24.04`) and Ubuntu 22.04
(`ubuntu2204_daily_stable.yml`, `apt/daily-stable/ubuntu/22.04`) are in this
state.  Each new prefix also
needs its publication artifact in the server poller configuration before a
publishing dispatch can be applied.

Existing Ubuntu releases keep the package names and split of the legacy
Adiscon PPA, so their users can switch channels without renames.  Their
policy names that packaging instead of the distribution's source package:
`packaging_baseline` (`git` repository under `https://github.com/rsyslog/`,
branch `ref`, `path` of the debian directory, `reason`).  The build fetches
the branch's current commit, and the change detection records it as the
baseline version (`git:<repo>@<commit>`), so a packaging change there
triggers a rebuild like a new distribution source package does.
`packaging_replacements` (`file` in debian/, regex `pattern`,
`replacement`, `reason`) adapts such a baseline to the target; a pattern
that no longer matches fails the build for review.  Ubuntu 24.04 uses it to
move the systemd unit to `/usr/lib/systemd/system`, because noble's
debhelper installs it there as well and dpkg rejects the doubled file on
merged-/usr systems.

The agreed target direction for all packaging, including building on
private builders and the version scheme `8.YYMM.D`, is described in
[PACKAGING_DIRECTION.md](PACKAGING_DIRECTION.md).

Extend support to further non-EOL versions and distributions by adding a
target-specific policy and a conservative workflow overlay.  Do not replace
the target's packaging layout with a one-size-fits-all package definition.

## Archive architecture

GitHub Actions builds, signs and verifies packages.  The archive is served
from `packages.rsyslog.com` (see below); publish jobs never write to a
server.  They upload a signed publication bundle as an Actions artifact, and
a poller on the web server pulls, verifies and applies it.  The shared
`debian-daily-stable` GitHub Environment holds the archive signing material
and the publication signing key.

The former DigitalOcean Spaces bucket `rsyslog-packages` (fra1) was deleted
on 2026-11-21, when the DigitalOcean sponsorship ended.  Workflows of
targets that have not moved yet are dispatch-only until their switch is
merged; while they still contain Spaces upload code they may run only
build-only dispatches (`publish_to_archive=false`).

The APT and RPM targets share one archive signing key; Alpine uses its own
RSA key.  Every APT and RPM publish job runs
`devtools/release/check-signing-key-expiry.sh` right after importing the key.
The job fails with a clear error when no usable signing key or subkey is left.
It warns when the key expires within 60 days.  Extend the key or replace it
before that, then update the private key secret and, for a new key, the
`DEBIAN_DAILY_STABLE_GPG_FINGERPRINT` variable.

## Move to packages.rsyslog.com

The archive lives on `packages.rsyslog.com`, a read-only nginx tenant on
the shared Docker edge of vserverweb5.adiscon.com.  The hosting side is
maintained in the private `Adiscon/infrastructure` repository
(`deploy/vserverweb5/`, runbook
`docs/runbooks/rsyslog-packages-onboarding.md`).

Debian 13 (`apt/daily-stable/debian/13`) and Ubuntu 26.04
(`apt/daily-stable/ubuntu/26.04`) are live.  Fedora 44's pull-model switch is
merged (see [FEDORA_DAILY_STABLE.md](FEDORA_DAILY_STABLE.md)) and its
prefix is in the poller configuration; it is live and scheduled daily
since 2026-12-24.  EL 10 (legacy Adiscon layout) is scheduled daily
since 2026-12-24 as well.  Fedora 45,
Amazon Linux 2023 and openSUSE Leap 16.0 publish through the same pull
model and are scheduled daily since 2026-12-24.  Alpine 3.24 and 3.25 publish
the same way and are scheduled daily since 2026-12-25.  A
further target moves by a reviewed PR that also adds its artifact to the
poller configuration in `Adiscon/infrastructure`.  Each
target starts from an empty prefix; history from Spaces is not carried
over.

### Pull model

GitHub Actions never writes to the web server.  A migrated publish job
builds one signed *publication* and uploads it as a GitHub Actions artifact
(`archive-publication-<distro>-<version>`, kept 7 days).  A poller on the
server, owned by the infrastructure project, downloads it, verifies it and
applies it; afterwards it writes `<prefix>/publication-status.json`
(`run`, `attempt`, `created`, `manifest_sha256`).  The verify job polls that
file for up to 30 minutes until it names its own run, attempt and manifest
hash, then runs the usual public-metadata, install and smoke-test checks.

Publication format v1, built and checked by
`devtools/release/archive-publication.sh` (`init`, `add`, `sign`,
`verify`; `verify` is the reference for the poller):

- `manifest` (UTF-8, LF): `rsyslog-archive-publication v1`,
  `prefix <prefix>`, `run <run_id> <run_attempt>`,
  `created <YYYY-MM-DDTHH:MM:SSZ>`, then one
  `immutable|metadata <sha256> <size> <path>` line per file.  Paths are
  relative to the archive root, start with `<prefix>/` and follow the path
  rules of `archive-store-server.sh`.  Immutable entries come first (pool,
  snapshots, by-hash), then metadata, with `Release`, `Release.gpg` and
  `InRelease` last and `InRelease` the very last entry.
- `manifest.sig`: `ssh-keygen -Y sign -n rsyslog-archive-publication`.
  The server trusts principal `rsyslog-archive-publication` for namespace
  `rsyslog-archive-publication` with the public key
  `ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAICavKojThGK0MaNgezhI6qnU8dlrjC9d+Pqv8nQ60QnB`.
  The private key is the `ARCHIVE_PUBLICATION_SIGNING_KEY` secret in the
  `debian-daily-stable` environment; the job writes it to a 0600 file only
  for signing. This publication key is a proof-of-concept key. Before
  declaring the archive production, replace the secret, the workflow's
  public key, and the server poller's trusted key in coordination with
  infrastructure.
- `files/<path>`: one file per manifest line.

A publication contains only what its run produced: new pool files, the
snapshot, new by-hash files and all current metadata.  To merge, the
publisher reads the current indexes over HTTPS from the public URL.  It
first verifies `InRelease` with `gpgv` against the archive key from its
own keyring, then checks every downloaded index against the SHA-256 and
size in that verified `InRelease`.  Any failure stops the run; only an
`InRelease` answered with HTTP 404 (first publication into an empty
prefix) starts from empty indexes.  APT metadata of migrated targets
carries `Valid-Until` (7 days), so clients reject metadata that is not
refreshed.

A 404 for `InRelease` is believed only if `<prefix>/publication-status.json`
(written by the server-side poller after each applied publication) is 404
too.  If that file exists, the prefix was published before and the missing
index is an error, so the run fails instead of signing an index that holds
only the newest build.  For manual recovery the operator may set
`ARCHIVE_ALLOW_EMPTY_INDEX=true` for the helper; it logs a warning and
starts from empty indexes.  Reading `publication-status.json` must still
succeed or return HTTP 404.  Workflows do not set the override.

The ssh push backend of `devtools/release/archive-store.sh` and its
server-side `archive-store-server.sh` remain in the tree but are not used
by the pull model.  The server script needs bash, coreutils and awk.  Its
installed copy is pinned at rsyslog commit
`3969e63d080bcdd7cc7a7fd9ccb95cb64c3831a1` (SHA-256
`98230496b1265b453ac3b8f97cbb666d02aaf58424f8c282e910e147ec5ed1f1`); a
change to the script needs a new pin on the infrastructure side.

### Host-side garbage collection

The host only collects garbage.  `devtools/release/archive-prune.py
<archive-root>` runs from a host timer and is pinned like the server-side
tooling.  It treats every directory holding a `publication-status.json` as
a prefix and, by default, collects only `<family>/daily-stable/...`
prefixes; `rpm/libs/...` (library releases) is left alone.  It deletes:

- APT: files under `pool/` and `dists/**/by-hash/` that no
  `dists/*/InRelease`, directly or through its checksum-verified
  `Packages`/`Sources`, references;
- RPM: files under `<subdir>/Packages/` and old generations under
  `<subdir>/repodata/` that no `repomd.xml`, directly or through its
  checksum-verified primary, references;
- APK: `*.apk` files that no `APKINDEX.tar.gz` lists;
- `snapshots/<date>/<version>/` whose version no current index carries.

Signed metadata, keyrings, `.repo` files and `publication-status.json` are
never deleted.  A prefix whose indexes are missing or do not match their
checksums, that lists no package, or whose `publication-status.json`
changed within the last 15 minutes is skipped without deleting anything.  A
file is deleted only after it has been unreferenced on consecutive runs for
the grace period (default 72 hours, recorded in the `--state` file) and its
mtime is older than that, so a client that read an older index can still
fetch what it lists.  `--dry-run` lists candidates and changes nothing.
Every deletion is logged.

Verification per target stays with this project: signed metadata from a
clean container, exact-version install and smoke test against
`https://packages.rsyslog.com/<prefix>`, reported in issue 17.

## Publication invariants

- Build artifacts, package-pool objects, and dated snapshots are immutable.
  A collision with different content is a publication failure.
- Repository indexes and signed metadata are the only mutable objects.
  Upload immutable objects first and `InRelease` or signed RPM/APK metadata
  last.
- Metadata receives a short cache lifetime; immutable packages and snapshots
  receive a long lifetime.  CDN metadata refresh is expected and must not be
  blocked by an object policy that prevents required updates or deletes.
- Retention is the publisher's job and is expressed in the signed indexes:
  daily-stable package versions and snapshots are kept for 7 days while the
  archive is a proof of concept and for 90 days once it is declared
  production (which also requires replacing the PoC signing key);
  scheduled-stable releases are kept indefinitely (see
  [SCHEDULED_STABLE_ARCHIVE.md](SCHEDULED_STABLE_ARCHIVE.md)).  The per-target documents
  refer to this rule instead of repeating a period.  In addition, the
  Tuesday state (the newest daily dated on or before a Tuesday, so a
  Tuesday without a build keeps the version current that day) is kept for
  4 months, and the newest version is always kept.  Publish workflows set
  `ARCHIVE_RETENTION=daily-stable`; `devtools/release/daily-retention.py`
  then drops expired versions from the indexes the run signs.  Only
  packages built from the `rsyslog` source with a daily calendar version
  (`8.YYMM.D`, D >= 1) are subject to it; own libraries and `8.YYMM.0`
  releases are never dropped.  Dropping happens at the next publication of
  a target (at the latest with the metadata refresh before `Valid-Until`);
  the host-side garbage collection removes the files afterwards.  A
  scheduled-stable or library publication must not set the variable.
  `devtools/release/test-daily-retention.py` tests both parts.  GitHub Actions artifacts are only a
  short-lived transport between jobs, not the archive of record.
- A package build alone is not success.  Every published target must verify
  public signed metadata from a clean matching environment, install the exact
  published package, and run the target's rsyslog smoke test.
- Scheduled failures create or update a distribution-specific GitHub issue.
  The report quotes the likely cause from the failed job logs.  A repeat
  failure with the same cause updates the existing report's "still failing"
  line; a new cause adds a comment.  The reporter is
  `.github/scripts/report-daily-stable-failure.js`.  Manual recovery runs
  report through their Actions run and should be reviewed before enabling or
  changing a schedule.

## Signing jobs

Only jobs that run in the protected `debian-daily-stable` environment can
read the archive signing keys (the OpenPGP key and its passphrase, the
Alpine RSA key and the publication key).  The environment accepts
deployments from `main` only, and every publish workflow additionally
requires the workflow and the packaged source to come from `main` before it
starts a signing job.

A signing job must not run code that this repository did not review:

- No build.  Packages are built in keyless jobs.  Alpine builds sign with a
  key made for the run; the `sign_packages` job replaces that signature
  with the archive key.
- No container, no `docker run`, no package tooling of the target
  distribution and no package scripts.  A signing job runs only
  `actions/checkout` (its own commit, `persist-credentials: false`),
  `actions/download-artifact`, `actions/upload-artifact`, our scripts from
  that checkout, and host tools of the GitHub runner (gpg, openssl,
  ssh-keygen, apt-ftparchive, rpm, createrepo_c, python3).
- Output of target-distribution tools is made in a keyless job and checked
  on the host before it is signed.  For Alpine, the `apk_index` job builds
  the unsigned `APKINDEX.tar.gz`; the publish job checks every entry with
  `devtools/release/apk-host-sign.py check-index` against the signed
  packages and the published index, which it fetches and verifies itself,
  applies retention and signs with `apk-host-sign.py sign`.
- Secrets are set only as `env` of the step that uses them, never on the
  job or workflow.  Key material is read from stdin or a 0600 file that is
  removed after use, never from a command line argument.
- Signing jobs declare read-only `permissions`.

`devtools/check-signing-isolation.py` checks these rules for every workflow
in the Workflow Lint job.  A change that needs an exception changes the
checker in the same reviewed pull request.

## Own libraries

The project's own libraries (libestr, libfastjson, liblognorm, librelp) are
published as separate packages in their own prefixes `rpm/libs/<distro>/<version>`
for targets whose distribution lacks them.  rsyslog builds against them, and
on EL8 (pilot) each rsyslog publication also copies the newest of them into
its own index, so users need one repository only.  The build order comes
from `.github/package-build-graph.yml`; see
[SISTER_LIB_PACKAGES.md](SISTER_LIB_PACKAGES.md).  Follow-up and improvement
work for the archive is collected in
https://github.com/rsyslog/rsyslog/issues/8349.

## Package policy and feature contract

Target-specific policy files live in `.github/*daily-stable-policy.yml`.
They document every deviation from the native baseline, including additional
build dependencies, newly produced core files, and baseline-patch decisions.

RPM downstream patches require particular care.  A patch may only be removed
when it is explicitly reviewed as integrated or superseded in current `main`,
with its SHA-256 and rationale recorded in policy, or when the build proves it
integrated (below).  The generic validator is
`devtools/release/validate-rpm-baseline-patches.py`; do not restore broad patch
skip lists.

Distributions mostly carry backports of upstream commits, often several at
once after a security release.  To keep such routine backports from stopping
every nightly build, each build job writes an index of the packaged source
history (`RSYSLOG_UPSTREAM_COMMIT_INDEX`).  A patch that is not reviewed, or
whose reviewed content changed, is removed only when
`devtools/release/upstream_patch_detect.py` finds proof in its header: a
`git format-patch` origin, a cherry-pick or backport note, or a DEP-3 origin
naming a commit the packaged source contains, or else a subject identical to
an upstream commit subject.  Free-text commit mentions are not proof.  The
Debian and Ubuntu quilt loop applies the same rule to failing patches that are
not in `allowed_patch_skips`.  Every such removal emits a GitHub warning
annotation; fold it into the policy after review.  A patch without proof still
fails the build, as before.  A reviewed RPM entry that the baseline no longer
carries only warns, so the policy can be pruned later.

Current upstream may auto-enable an optional module (configure default
`optional`) that a native baseline predates; its files would then be
unpackaged.  RPM policies list such modules in `disabled_optional_modules`,
and Debian policies list their files in `not_installed_paths`.
`devtools/release/check-optional-module-policy.py` runs in the regular
testbench and fails the pull request that adds an auto-enabled module
without that policy.

The cross-distribution feature contract is
`.github/daily-stable-package-features.yml`; its human-facing explanation is
[DAILY_STABLE_PACKAGE_FEATURES.md](DAILY_STABLE_PACKAGE_FEATURES.md).  Current
requirements include YAML support in the base package and separately
installable OpenSSL, GnuTLS, `omotel`, and `omazuredce` packages.  The
`rsyslog-standard` and `rsyslog-full` profiles express the common rsyslog
product offering while retaining native package names and layouts.

## Change detection (Debian 13 and Ubuntu 26.04)

A scheduled APT run builds and publishes only when its build inputs differ
from those of the package that is published for the same target.  The
reference is the archive, not the last started or green CI run: a run that
failed or never reached the archive leaves the old record in place, so its
changes are built again by the next run.

- **Inputs** (`devtools/release/daily-build-inputs.py record`): the tracked
  rsyslog source tree without agent and CI metadata (`.github/`, `.agent/`,
  `.claude/`, `.codex/`, `doc/ai/`, top-level `AGENTS.md`,
  `AGENTS.local.md`, `CLAUDE.md`; none of them reaches the dist tarball),
  the content of the target's packaging files (workflow, target policy and
  the files it references such as refreshed patches, feature contract and
  the Debian packaging helpers), the native rsyslog
  source package version that `apt-get source` selects in the build image,
  and the build image name.  Updates of other distribution packages, such
  as libraries or the toolchain, do not trigger a build.  A changed native
  rsyslog source package does.
- **Record**: the build job writes the inputs it actually used into
  `build_inputs` of each architecture's `manifest.json`.  Publication copies
  it to `snapshots/<date>/<version>/<arch>/manifest.json`.
- **Reference**: the preflight verifies `InRelease` with the archive key
  (`published-state`), takes the newest `rsyslog` binary per architecture
  from the signed index, and accepts that snapshot manifest only when its
  `.deb` checksum matches the index.  All architectures must match the
  current inputs to skip.
- **States**: `unchanged` skips build and publication.  `metadata-refresh`
  builds and publishes although the inputs are unchanged, because the
  signed `Release` (7-day `Valid-Until`) expires within two days; in a quiet
  period this means a new calendar version about every five days.  `changed`,
  `no-comparable-record` (package without a record, or a record that does
  not match the signed index) and `first-publication` (keyring, `InRelease`
  and `publication-status.json` all answer HTTP 404) build.  If the archive
  cannot be read or verified, the preflight fails with "published archive
  state unavailable" and the scheduled failure report opens an issue; this
  is never treated as a first publication.
- **Manual runs** always build and publish only with `publish_to_archive`.
  With `skip_unchanged: true` they apply the same comparison, which tests
  the detection without publishing.
- **Version**: unchanged.  The calendar version `8.YYMM.D` comes from the
  date of the run that builds, the day without a leading zero.
  `configure.ac` is stamped only in the build checkout.

Tests: `devtools/release/test-daily-build-inputs.py` (run by the Workflow
Lint job, with flake-evidence phase markers) builds a signed archive fixture with the same commands and checks
each state, including failed runs and unavailable archives.

## CI and release rules

Ordinary pull requests do not run expensive daily package builds.  They retain
workflow linting and security checks; daily and release workflows are the
package-build lanes.  Daily stable is the testbed for future scheduled release
automation: release additions must consume this common policy and verification
framework.

When modifying a target, validate end to end where publication credentials and
the target environment are available:

```text
build -> artifact checksum verification -> signed archive publication
      -> public metadata verification -> exact-version installation -> smoke test
```

Do not claim a target is operational from a local or build-only result.  Check
both configured architectures, investigate current workflow failures from their
logs, and treat a changed native package baseline as a review event.

## Approval rules during development

While the archive is in development and not announced for production use,
the maintainer has given the packaging agent a standing approval to merge its
own packaging pull requests and to publish to packages.rsyslog.com without
asking per step.  Schedule changes, host changes, signing keys and the legacy
channels (Launchpad PPAs, Adiscon RPM repositories) are not covered and still
need an explicit maintainer go.

This standing approval ends automatically when the archive is declared
production-ready (production signing key in place, users pointed at it).
From then on every merge and publication needs an explicit maintainer
approval again, and the agent must remind the maintainer of that switch.

## Package inventory

`package_inventory.yml` is a manual, read-only probe.  For each planned target
and architecture it runs `devtools/release/package-inventory.sh` in a pristine
distribution container and reports which versions of rsyslog's own sister
libraries and of the third-party libraries used by optional modules the
distribution offers (EL targets include EPEL and CRB/PowerTools), and the
native rsyslog source package.  The rollout uses it to decide per target which
modules can be built from distribution packages alone: third-party libraries
are not built by this program, so a module whose library is missing or too
old on a target is left out there.

## Detailed operational references

- [Debian 13](DEBIAN_DAILY_STABLE.md)
- Ubuntu 26.04: same pull-model design as Debian 13, with
  `ubuntu_daily_stable.yml`, prefix `apt/daily-stable/ubuntu/26.04` and the
  artifact `archive-publication-ubuntu-26.04`, which must be listed in the
  poller configuration in `Adiscon/infrastructure`.  Its verify job has no
  environment, so `DEBIAN_DAILY_STABLE_GPG_FINGERPRINT` must stay a
  repository variable.  Scheduled runs need the repository variable
  `UBUNTU_DAILY_STABLE_ENABLED=true`; a manual dispatch with
  `publish_to_archive: true` publishes and verifies once.
- [Fedora 44](FEDORA_DAILY_STABLE.md)
- [Amazon Linux 2023](AMAZONLINUX_DAILY_STABLE.md)
- [openSUSE Leap 16.0](OPENSUSE_DAILY_STABLE.md)
- [Alpine 3.24](ALPINE_DAILY_STABLE.md)
- Enterprise Linux follows its named workflow and policy files;
  add comparable operational documents when introducing material new setup or
  recovery requirements.
