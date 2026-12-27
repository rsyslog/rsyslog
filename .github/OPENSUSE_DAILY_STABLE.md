# openSUSE daily stable package archive

The `opensuse leap 16.0 daily stable` workflow builds current rsyslog `main`
for openSUSE Leap 16.0 on `x86_64` and `aarch64`. Every run enables Leap's official disabled
source repository and downloads its current rsyslog source RPM. That native
spec, configuration, systemd unit, feature choices, file ownership, and
subpackage split are the packaging authority. The source RPM's NEVRA and
SHA-256 are recorded with each build.

The explicit current-source deltas are recorded in
`opensuse-leap160-daily-stable-policy.yml`. Current main additionally needs
`autoconf-archive`, `libyaml-devel`, `protobuf-c-devel`, and `snappy-devel`,
and generates the core `mmleefparse.so` module which the older native spec does
not list. The workflow adds only those declared deltas. It also explicitly
installs four conditional native BuildRequires (`libnet-devel`,
`librdkafka-devel`, `net-snmp-devel`, and `qpid-proton-devel`) which Leap's
`zypper source-install` does not resolve, so the native feature set is not
silently reduced.

The feature contract's library add-on packages `rsyslog-module-mmdblookup`,
`rsyslog-module-impcap`, and `rsyslog-module-imhttp` are built from Leap's own
`libmaxminddb-devel`, `libpcap-devel`, `civetweb-devel`, and `apr-util-devel`.
For mmdblookup the policy turns on the `maxminddb` build condition that the
native spec already has, because the spec guards the configure flag with it.

rsyslog builds against our own libestr, libfastjson, liblognorm, librelp and
liblogging (`libestr0`, `libfastjson4`, `liblognorm5`, `librelp0`,
`liblogging0` and their `-devel`), published from their release tags under
`rpm/libs/opensuse/leap/<version>` (`.github/SISTER_LIB_PACKAGES.md`). The
build checks that repository's key against the pinned archive fingerprint
before the container imports it; library packages that the image or the
build dependencies brought from Leap are switched to ours. Each publication
copies the newest library packages into the rsyslog index, so users need only
the one rsyslog repository, and the install check requires that the installed
providers of the library sonames are signed with the archive key.

The overlay explicitly disables the new optional `omkinesis` module, which
current upstream auto-enables when libcurl supports it. The native Leap spec
has no package for it; keeping it disabled preserves the native feature set
and prevents unowned module and debug files from failing the RPM build.

Leap packages documentation separately. Each run therefore builds the current
main-branch HTML and source documentation and replaces the native documentation
source tarball, preserving the `rsyslog-doc` package without shipping stale
documentation. The native Leap spec has no `%check` phase; the workflow keeps
that distro definition and compensates with a signed repository check followed
by a clean exact-version install and rsyslog configuration validation. If Leap
adds a downstream patch, the build stops for review instead of silently
dropping it.

Package construction does not run for pull requests. Scheduled publishing is
enabled; manual dispatch remains available for recovery and controlled
end-to-end verification.

openSUSE Leap 16.1 uses the same procedure through
`opensuse_leap161_daily_stable.yml` and
`opensuse-leap161-daily-stable-policy.yml`, which starts as a copy of the
16.0 policy and follows Leap 16.1's own source RPM. Both callers share
`devtools/release/opensuse-daily-stable.sh`; its `OPENSUSE_LEAP_RELEASE`
variable (default `16.0`) selects the `.lp161`-style dist tag and the
changelog text. Leap 16.1 publishes to `rpm/daily-stable/opensuse/leap/16.1`
as the artifact `archive-publication-opensuse-leap-16.1` and runs daily at
05:22 UTC since 2026-12-26 (`OPENSUSE_LEAP161_DAILY_STABLE_ENABLED=false`
pauses it). Everything below that names 16.0 applies to 16.1 with the version
changed.

SUSE Linux Enterprise Server 16 shares its binaries with Leap 16, so the
Leap 16 repositories are the packages for SLES 16 as well; there is no
separate SLES build. The Leap 16.0 verification job also installs the
published core packages in the free SLE BCI 16.0 image
(`registry.suse.com/bci/bci-base:16.0`). That lane does not fail the run yet
and skips `rsyslog-full`, because the BCI repository is only a subset of
SLES and lacks some add-on dependencies such as qpid-proton.

openSUSE Tumbleweed is a build-only test target
(`opensuse_tumbleweed_daily_stable.yml`, `OPENSUSE_LEAP_RELEASE=tumbleweed`,
dist tag `.tw`). It builds against Tumbleweed's current source RPM and keeps
the packages as workflow artifacts; nothing is published to the archive.
SUSE Linux Enterprise Server 15 SP7 has its own workflow
(`sles157_daily_stable.yml`, policy `sles157-daily-stable-policy.yml`,
`OPENSUSE_LEAP_RELEASE=sles-15.7`, dist tag `.sles157`), scheduled daily at
06:47 UTC since its first publication passed the install check. It publishes to
`rpm/daily-stable/sles/15.7` as `archive-publication-sles-15.7`. SLES 15 SP7's
own libestr/libfastjson/liblognorm are too old for current rsyslog, so it
builds against our libraries from `rpm/libs/sles/15.7`. It builds in the free
SLE BCI 15.7 image. The native spec is SLES 15 SP7's own current rsyslog
source package, `SUSE:SLE-15-SP7:Update/rsyslog`, fetched from the public
OBS source API. OBS sources are not signed, so the workflow pins the
revision (`BASELINE_SOURCE_SRCMD5`) and a SHA-256 over all its files
(`BASELINE_SOURCE_SHA256`). The build keeps using that revision until the
pin and the policy review of a newer SUSE revision land on main; the source
itself is always current upstream. (The Leap 15.6 source RPM is older than
what SLES 15 SP7 ships.) Build dependencies that the BCI repository lacks
(qpid-proton, civetweb, hiredis, czmq) come from SUSE Package Hub (openSUSE
Backports for SLE 15 SP7). The add-on modules that need them therefore need
Package Hub enabled on the target system as well. The workflow pins the
signing key of Package Hub.

## Archive layout and retention

The repository URL ends in:

```text
/rpm/daily-stable/opensuse/leap/16.0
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

openSUSE Leap 16.0 targets `packages.rsyslog.com` (first publication pending) and uses the signed pull
model of the Debian archive (see DAILY_STABLE_PACKAGE_ARCHIVE.md). The publish
job no longer writes to the archive. It builds a signed publication, uploads it
as the artifact `archive-publication-opensuse-leap-16.0` (kept 7 days), and a poller on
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
variable `OPENSUSE_LEAP160_DAILY_STABLE_ENABLED` defaults to `true` when unset; set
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
   EVR from `packages.rsyslog.com` in native `opensuse/leap:16.0` containers for both architectures;
   verify all installed EVRs,
   `rsyslogd -v`, and `rsyslogd -N1`.
5. With the maintainer's go, add the `schedule:` trigger; to pause it later, set
   `OPENSUSE_LEAP160_DAILY_STABLE_ENABLED=false`.

The scheduled workflow opens or updates an issue if its build, publication,
or installation verification fails.
