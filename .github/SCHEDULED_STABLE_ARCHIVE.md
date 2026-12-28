<!-- SPDX-License-Identifier: Apache-2.0 -->
# Scheduled Stable in the Package Archive

Scheduled stable is the release channel of `packages.rsyslog.com`.  It sits
beside the daily-stable channel of the same archive (see
[DAILY_STABLE_PACKAGE_ARCHIVE.md](DAILY_STABLE_PACKAGE_ARCHIVE.md)) and is
filled by `.github/workflows/scheduled_stable_import.yml`.

## Rules

- A scheduled-stable release is a tested daily, promoted unchanged.  It is
  never rebuilt: package files, their signatures and their versions are the
  daily's, byte for byte.
- The release number is the daily's version (for example `8.2612.26`);
  there is no separate `.0` build.
- An urgent single fix is released the same way: the current tested daily
  is promoted, including any functional changes it already carries.
- Every promotion needs the maintainer's go.  The workflow is manual only
  and runs only from `main`.
- Scheduled-stable releases are kept indefinitely.  The publish job never
  sets `ARCHIVE_RETENTION`, and the prefixes are outside `*/daily-stable/`,
  so neither the index retention nor the host garbage collection of the
  daily channel touches them.
- Release indexes carry no `Valid-Until`: they change only with a release,
  like the Debian stable archive itself.  They are signed with the same
  archive key as the daily channel.

## Layout

| Family | Prefix | Client configuration |
|--------|--------|----------------------|
| APT | `apt/scheduled-stable/<distro>/<version>` | `deb [signed-by=…] https://packages.rsyslog.com/apt/scheduled-stable/<distro>/<version> <suite> main` |
| RPM | `rpm/scheduled-stable/<distro>/<version>` | `rsyslog-scheduled-stable-<name>.repo` in the prefix |
| APK | `apk/scheduled-stable/alpine/<version>` | `https://packages.rsyslog.com/apk/scheduled-stable/alpine/<version>` in `/etc/apk/repositories`, key `rsyslog-alpine-archive.rsa.pub` in `/etc/apk/keys` |

Each prefix also holds `rsyslog-archive-keyring.asc` and, per promotion and
architecture, `imports/<origin>-<version>/<arch>/import.json`: which signed
index each package came from, the signing key that verified it, and the
SHA-256 of every copied file.

Targets, their source repositories and the pinned keys are listed in
`packaging/scheduled-stable/sources.json` (keys in
`packaging/scheduled-stable/keys/`).  When the archive signing key changes,
replace `rsyslog-archive-poc.asc` and the fingerprints there in the same
change as the `DEBIAN_DAILY_STABLE_GPG_FINGERPRINT` variable; for Alpine,
replace `rsyslog-alpine-archive.rsa.pub` and its `key_sha256`.

Targets: Debian 12/13, Ubuntu 22.04/24.04/26.04, EL8/9/10 (built on AlmaLinux,
as in the daily channel), Fedora 44/45, Amazon Linux 2023,
openSUSE Leap 16.0/16.1 and Alpine 3.23/3.24/3.25, each for x86_64/amd64
and aarch64/arm64.

## Promoting a daily

1. Pick a daily version whose scheduled daily-stable run, including its
   install verification, is green on every target.  Use the same version
   for all targets.
2. Dispatch `scheduled stable import` once per target with origin `daily`
   and that version.  The run:
   - `collect`: `devtools/release/scheduled-stable-import.py fetch` (APK:
     `apk-scheduled-stable-fetch.sh` in an Alpine container) reads the
     daily index of each architecture, verifies `InRelease`,
     `repomd.xml.asc` or `APKINDEX.tar.gz` against the pinned key, every
     index against the signed checksums, every package against its index
     entry and, for RPM and APK, every package signature.  It copies the `rsyslog` source package of
     that version and the newest packages of our own libraries the daily
     repository holds (`library_sources`).  If the daily rebuilt that version
     (same upstream version, higher release), the newest build is taken, the
     one the daily channel serves.  Any mismatch stops the run.
   - `apk_index` (APK only, no keys): builds the unsigned `APKINDEX.tar.gz`
     per architecture with the Alpine tooling, merged with the published
     index.
   - `publish`: merges the packages into the verified current release
     indexes, signs them and builds the publication
     `archive-publication-scheduled-stable-<target>` for the server poller.
     This job holds the signing keys and runs no container.  For APK it
     fetches and verifies the published index itself, checks every entry
     of the unsigned index against the verified packages and that index
     (`devtools/release/apk-host-sign.py check-index`), and signs with the
     host openssl (`apk-host-sign.py sign`).
   - `verify`: waits until the poller applied that publication, then
     installs the exact `rsyslog` version from the public channel in a clean
     container.  If the channel already holds an older release, it installs
     that one first and upgrades from it.  It ends with `rsyslogd -v` and
     a config check.
3. Each prefix needs its publication artifact in the poller configuration
   in `Adiscon/infrastructure` before its first promotion.

For RPM targets all architectures share one `SRPMS` repository; the
source RPMs are copied with the first architecture only.  Daily RPM
publications before rsyslog PR #8386 can carry a source RPM that does not
match its index entry; the import refuses them, so promote a daily built
after that fix.

## Status

Until the archive is declared production (final signing key, cleared test
archive, planned after the January 2027 patch day), every scheduled-stable
publication is a rehearsal and will be discarded with the rest of the test
archive.  The first real release is then the first tested daily after that
restart, promoted for all targets at once.
