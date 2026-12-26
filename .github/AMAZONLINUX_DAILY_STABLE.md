# Amazon Linux daily stable package archive

The `amazon linux 2023 daily stable` workflow builds current rsyslog `main`
for Amazon Linux 2023 on `x86_64` and `aarch64`. It downloads Amazon's current official
rsyslog source RPM from the `amazonlinux-source` repository on every run and
uses that spec, configuration, systemd unit, dependency choices, and
subpackage split as the packaging authority. The source RPM's NEVRA and
SHA-256 are recorded with each build.

The explicit current-source deltas are recorded in
`amazonlinux2023-daily-stable-policy.yml`: already-upstreamed patches are
removed, dependencies for current YAML and impstats-push support are added,
and the current `mmleefparse` module is included in Amazon's core package.
Amazon's separate versioned 8.2204 HTML documentation tarball is deliberately
omitted instead of being relabeled as current documentation; current source
licenses, README, ChangeLog, and recovery-tool documentation remain in the
core package.

The policy also enables the `rsyslog-relp` subpackage that Amazon's spec
defines but leaves off. rsyslog builds against the project's own libraries
(libestr, libfastjson, liblognorm, librelp, liblogging) from
`https://packages.rsyslog.com/rpm/libs/amazonlinux/2023`; Amazon Linux 2023
ships no librelp at all. Each publication copies the newest of those library
packages into the rsyslog index, so the published `.repo` file has one section
and users need only this repository. Amazon's own repository has `priority=10`,
which DNF prefers over any higher version elsewhere, so the build container's
library repository and the published `.repo` file use `priority=5`; without it
DNF would keep Amazon's libestr, libfastjson and liblognorm (and its rsyslog). No library is built into the rsyslog packages.

Package construction does not run for pull requests. Scheduled publishing is
enabled; manual dispatch remains available for recovery and controlled
end-to-end verification.

## Archive layout and retention

The repository URL ends in:

```text
/rpm/daily-stable/amazonlinux/2023
```

The binary and source repositories are below that path:

```text
x86_64/Packages/*.rpm
x86_64/repodata/
aarch64/Packages/*.rpm
aarch64/repodata/
SRPMS/Packages/*.src.rpm
SRPMS/repodata/
```

Every publication also records its manifest, checksums, prepared spec, and
build log below:

```text
snapshots/YYYY-MM-DD/EVR/x86_64/
snapshots/YYYY-MM-DD/EVR/aarch64/
```

Each binary package is built and installed on a native runner of the matching
architecture.

RPMs and snapshots are immutable and retained for the retention period (see the retention rule in
DAILY_STABLE_PACKAGE_ARCHIVE.md). Each
new repository generation merges prior signed metadata so old daily versions
remain installable until
pruned. The EVR contains the UTC date, GitHub run and attempt,
and source commit. Only repository metadata, the public key, and the consumer
`.repo` file are mutable.

Amazon Linux 2023 targets `packages.rsyslog.com` (first publication pending) and uses the signed pull
model of the Debian archive (see DAILY_STABLE_PACKAGE_ARCHIVE.md). The publish
job no longer writes to the archive. It builds a signed publication, uploads it
as the artifact `archive-publication-amazonlinux-2023` (kept 7 days), and a poller on
the server verifies and applies it. The verify job waits up to 30 minutes for
`publication-status.json` to name its run, attempt, and manifest hash, then
checks the published repository and installs the exact new EVR from it.

Before generating the new repository, the publish job downloads the current `repomd.xml` of
`x86_64`, `aarch64`, and `SRPMS` over HTTPS with
`rpm-daily-stable.sh fetch-verified-metadata`. Each must verify against its
`repomd.xml.asc` with the archive signing key and no other key, and every file
it lists must match its SHA-256, and its size when `repomd.xml` gives one. HTTP 404 for a `repomd.xml`
starts that repository from scratch (expected for the first publication) only if
`<prefix>/publication-status.json`, which the server-side poller writes after
each applied publication, is 404 as well. If that file exists, the prefix was
published before and the missing `repomd.xml` fails the run, so an index with
only the newest build is never signed. For manual recovery (for example a newly
added arch) the operator may set `ARCHIVE_ALLOW_EMPTY_INDEX=true` for the helper,
which logs a warning and starts from scratch; workflows do not set it. Any other
failure stops the run. RPMs,
snapshots, and the SHA-256-named `repodata` files are immutable bundle entries;
the public key, the `.repo` file, `repomd.xml` and `repomd.xml.asc` are
metadata.  Each `repomd.xml` is immediately followed by its
`repomd.xml.asc`, and the bundle ends with a `repomd.xml.asc`.

## Signing and configuration

The archive reuses the OpenPGP signing key held by the protected
`debian-daily-stable` GitHub Environment and the
`ARCHIVE_PUBLICATION_SIGNING_KEY` secret that signs the publication. Despite
its legacy name, that environment is the security boundary for the shared
package archive and is not limited to Debian.
The workflow runs and publishes daily since 2026-12-24, after its first
complete publication and install verification passed. The repository
variable `AMAZONLINUX2023_DAILY_STABLE_ENABLED` defaults to `true` when unset; set
it to `false` to pause scheduled runs. Any other value fails preflight, so a
configuration error cannot appear successful.

The verify job has no environment, so `DEBIAN_DAILY_STABLE_GPG_FINGERPRINT`
must stay a repository variable. The archive URL is fixed in the workflow.

No new private key or server credential is required.

## Provisioning and recovery

1. For a new target, keep the workflow dispatch-only (no `schedule:`).
2. Run the workflow manually with publication disabled and inspect the RPMs.
3. Run it manually with publication enabled.
4. Confirm the published metadata signature and clean-install the exact new
   EVR from `packages.rsyslog.com` in native `amazonlinux:2023` containers for both architectures;
   verify all installed EVRs,
   `rsyslogd -v`, and `rsyslogd -N1`.
5. With the maintainer's go, add the `schedule:` trigger; to pause it later, set
   `AMAZONLINUX2023_DAILY_STABLE_ENABLED=false`.

The scheduled workflow opens or updates an issue if its build, publication,
or installation verification fails.
