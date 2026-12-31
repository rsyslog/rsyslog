# Alpine daily stable package archive

The `alpine 3.24 daily stable` workflow builds current rsyslog `main` for
Alpine Linux 3.24 on `x86_64` and `aarch64`. It starts with Alpine's official
`3.24-stable` `main/rsyslog` APKBUILD and replaces only the upstream source
and daily version. This preserves Alpine's configure choices, dependencies,
subpackage split, OpenRC integration, and default configuration.
The only current policy addition is `autoconf-archive`, required by AX macros
used by current upstream but not by Alpine's released 8.2604 source package.

Alpine's native patches are dropped when the packaged source already
contains them: either the reverse of the patch applies (exactly, or with
patch(1) fuzz when it no longer applies forward), or the patch is listed
under `integrated_baseline_patches` in the target's policy.  That list is for
backports that later upstream work reshaped so that neither check works any
more.  Each entry pins the patch's sha256 and names the upstream commits that
make up the fix (`upstream_commit`, optional `required_upstream_commits`).
Add an entry only after checking that `main` contains every commit.  The
build drops a listed patch only while its content matches the pin and every
commit is in the packaged history (the workflow writes it to
`RSYSLOG_UPSTREAM_COMMIT_INDEX`) and not reverted; a missing or reverted
commit stops the build, and a patch with changed content falls back to the
patch checks.  Patches the source does not contain stay and are applied by
`abuild`.

Alpine 3.25 uses the same procedure through `alpine325_daily_stable.yml`
and `alpine325-daily-stable-policy.yml`, starting from Alpine's `3.25-stable`
APKBUILD. It publishes to `apk/daily-stable/alpine/3.25` as the artifact
`archive-publication-alpine-3.25` and signs with the same Alpine RSA key.
Everything below that names 3.24 applies to 3.25 with the version changed.

Alpine 3.23 (`alpine323_daily_stable.yml`, `alpine323-daily-stable-policy.yml`,
`3.23-stable` APKBUILD, `apk/daily-stable/alpine/3.23`, artifact
`archive-publication-alpine-3.23`) follows the same pattern. Alpine 3.23
names the GnuTLS driver package `rsyslog-tls`; the overlay renames it to
`rsyslog-gnutls`, which provides and replaces the old name. It publishes daily
at 06:37 UTC since its first publication passed install verification on
2026-12-27. Alpine 3.22 is not a target: its support ends in May
2027.

rsyslog builds against our own libraries (libestr, libfastjson, liblognorm,
librelp, liblogging), never against Alpine's copies.  The build job pins the
newest version of every package in the library channel
`apk/libs/alpine/<version>` (`devtools/release/apk-own-libraries.py resolve`,
from the index checked with the archive key) and installs the pinned `-dev`
packages before `abuild`.  The publication carries exactly those library
packages in the rsyslog index as well, so users need only the daily-stable
repository line.  The index job fetches them, checks each against the library
index and the archive signature, and the publish job takes only the pinned
files and checks their signatures again.  Each snapshot records the pins in
`own-libraries.txt`, and the published install test checks that the installed
libraries are those versions.

Package construction does not run for pull requests. Both workflows run and
publish daily since 2026-12-25 (06:07 and 06:17 UTC), after their first
publication passed install verification on both architectures. Manual
dispatch remains available for recovery and controlled end-to-end
verification.

## Archive layout and retention

The repository URL ends in:

```text
/apk/daily-stable/alpine/3.24
```

The architecture repositories are below that path:

```text
x86_64/APKINDEX.tar.gz
x86_64/*.apk
aarch64/APKINDEX.tar.gz
aarch64/*.apk
```

Every publication also records its manifest, checksums, prepared APKBUILD,
and build log below:

```text
snapshots/YYYY-MM-DD/PACKAGE_VERSION/x86_64/
snapshots/YYYY-MM-DD/PACKAGE_VERSION/aarch64/
```

Each APK is built and installed on a native runner of the matching
architecture.

APK files and snapshots are immutable and retained for the retention period (see the retention rule in
DAILY_STABLE_PACKAGE_ARCHIVE.md).
The workflow merges the previous signed index with each new package set so
older daily versions remain installable until pruned. Only the small mutable APK index and
public signing key request a 60-second metadata cache override. DigitalOcean's
CDN currently enforces a one-hour minimum TTL, so consumers can see a newly
published index up to one hour later.
The ordered APK version contains the UTC date and GitHub run/attempt serial
(15 digits in total, as apk-tools rejects very long numeric components;
the build fails above run 99999 or attempt 99). Older 20-digit versions sort
above new ones until pruned;
the manifest records the exact rsyslog source commit.

## Signing

Alpine repositories use an RSA signing key, independently of the OpenPGP key
used by APT and RPM repositories. The protected `debian-daily-stable` GitHub
Environment is reused as the security boundary for the shared package archive.
Despite its legacy name, it is not limited to Debian packages.

Add this environment secret:

- `ALPINE_DAILY_STABLE_RSA_PRIVATE_KEY`: PEM-encoded RSA private key that
  signs the published APK packages and their APKINDEX.

The key never enters a build or a container (see "Signing jobs" in
DAILY_STABLE_PACKAGE_ARCHIVE.md).  The build job signs with a key made for
the run.  The `sign_packages` job replaces that signature with the archive
key on the runner host (`devtools/release/apk-host-sign.py sign-apk`).  The
keyless `apk_index` job merges the new packages into the published index
with `apk index`; the publish job checks that unsigned index entry by entry,
drops expired daily versions and signs it on the host.  The public half is
pinned in `packaging/scheduled-stable/keys/rsyslog-alpine-archive.rsa.pub`;
the signing jobs check it against `ALPINE_DAILY_STABLE_RSA_PUBLIC_KEY_SHA256`.
A key rotation replaces the secret, the variable and that file together.

The repository variables `ALPINE323_DAILY_STABLE_ENABLED`,
`ALPINE324_DAILY_STABLE_ENABLED` and `ALPINE325_DAILY_STABLE_ENABLED` default to `true` when unset; set one to
`false` to pause that schedule. Any other value fails preflight, so a
configuration error cannot appear successful.

Add these variables to the `debian-daily-stable` environment:

- `ALPINE324_DAILY_STABLE_REPO_URL`: public CDN URL ending in
  `/apk/daily-stable/alpine/3.24`.
- `ALPINE324_DAILY_STABLE_ORIGIN_REPO_URL`: public Spaces origin URL ending in
  `/apk/daily-stable/alpine/3.24`.
- `ALPINE_DAILY_STABLE_RSA_PUBLIC_KEY_SHA256`: SHA-256 of the PEM public key.

The existing shared Space bucket, endpoint, region, access key, and secret key
remain unchanged. A DigitalOcean account API token is not required.

## Provisioning and recovery

1. Generate and store the Alpine RSA key and its public-key SHA-256.
2. Run the workflow manually with publication disabled and inspect the APK
   artifacts.
3. Run it manually with publication enabled.
4. Confirm that the CDN key and index are reachable and that a clean
   native `alpine:3.24` containers for both architectures trust the public
   origin key, install the exact daily rsyslog version, and pass
   `rsyslogd -N1`. Exact-version validation
   uses the origin because the CDN's minimum TTL can exceed CI runtime.
5. Set `ALPINE324_DAILY_STABLE_ENABLED=true`.

The scheduled workflow opens or updates an issue if its build, publication,
or installation verification fails.
