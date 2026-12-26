# rsyslog container image family

This directory contains the build and packaging logic for the rsyslog
container image family:

- `rsyslog/rsyslog-minimal`
- `rsyslog/rsyslog`
- `rsyslog/rsyslog-collector`
- `rsyslog/rsyslog-dockerlogs`
- `rsyslog/rsyslog-etl`

These are the only published image variants in this subtree.
The `host/` subdirectory contains auxiliary host-side forwarding
material and is not a built or published container image target.

Docker Hub descriptions for these repos can be maintained from this
subtree with `sync_dockerhub_metadata.py` and `dockerhub_metadata.json`.
The script reads credentials from `DOCKERHUB_USERNAME` /
`DOCKERHUB_PASSWORD` or the local `~/.docker/config.json` and defaults
to a dry run.

## Inherited noise filter

The minimal image ships an empty regex lookup table at
`/etc/rsyslog/noise-drop.lkp_tbl` and a default filter snippet in
`/etc/rsyslog.d/02-noise-drop.conf`. All derived images inherit this
filter. Operators can mount or replace the lookup table with native
rsyslog lookup-table JSON:

```json
{ "version": 1, "nomatch": "", "type": "regex", "table": [
  { "regex": "healthcheck succeeded", "tag": "drop" }
] }
```

The default filter matches `$rawmsg`, which is the most robust property
for source-side filtering because it includes the full received event.
Any non-empty tag returned by the lookup table causes rsyslog to `stop`
processing that event. Replace the filter snippet if a deployment needs
to match another property such as `$msg`.

## Version and tag contract

Local builds default to a non-release tag on purpose and use the stable
Adiscon PPA by default:

```bash
make all
```

This produces images tagged with `dev-local`. The goal is to keep normal
local builds clearly separate from release artifacts.

Use an explicit version whenever you want to rehearse a release build
locally:

```bash
make all VERSION=2026-03
```

The build system treats `VERSION` as the source of truth for image tags.
Release automation must pass the intended stable version explicitly
instead of relying on the Makefile default.

To build against the daily package stream instead of stable, pass the
channel explicitly:

```bash
make all PPA_CHANNEL=daily-stable
```

### Building from the project package archive

The same image family can be built from the project's own package archive
instead of the PPA:

```bash
make all PACKAGE_SOURCE=archive
```

This uses Ubuntu 26.04 and the daily-stable packages from
`packages.rsyslog.com`, which follow the distribution-native package layout.
The images are then composed from the profile packages: the minimal image
installs `rsyslog` and `rsyslog-extras`, the standard image adds
`rsyslog-standard` and `rsyslog-imhttp`, the collector adds `rsyslog-kafka`,
and the Docker-logs image adds `rsyslog-docker`.

The archive signing key is fetched from the archive over HTTPS and checked
against a pinned fingerprint (`ARCHIVE_APT_KEY_FINGERPRINT` in the Makefile).
The build fails unless the served key file holds exactly that one key. After
a key rotation, update the Makefile default or pass the new value:

```bash
make all PACKAGE_SOURCE=archive ARCHIVE_APT_KEY_FINGERPRINT=<fingerprint>
```

This source is for local builds and CI. Release-tagged images keep using the
PPA, and the release targets refuse `PACKAGE_SOURCE=archive`.

Stable container tags are expected to follow the rsyslog release train:

- rsyslog release version `8.2602.0`
- container image tag `2026-02`

The stable-channel mapping rule is: `8.yymm.0` becomes `20yy-mm`.

## Publishing rules

Publish and `latest` tagging targets reject development-style versions:

- empty versions
- `dev-local`
- versions starting with `dev-`
- versions starting with `ci-`

This guard is intentional. It prevents accidental pushes of local or CI
validation builds.

Valid publishing examples:

```bash
make VERSION=2026-03 all_push
make VERSION=2026-03 push_latest
```

The plain Makefile push targets above are single-platform compatibility
targets. The manual release push and publish targets use Docker Buildx and
publish multi-platform manifests by default for:

- `linux/amd64`
- `linux/arm64`

Override the release platform list only when needed:

```bash
./release-images.sh publish --rsyslog-version 8.2604.0 --platforms linux/amd64,linux/arm64
```

## PPA readiness comes first

Release-tagged container images must only be built and pushed after the
matching rsyslog packages are already available in the correct Adiscon
PPA.

This is a hard prerequisite because the image build installs rsyslog
packages from the PPA at build time. A release-like container tag is
incorrect if the requested rsyslog release series is not yet present
there.

By default, the manual release flow uses the stable channel:

- `RELEASE_CHANNEL=stable`
- PPA: `ppa:adiscon/v8-stable`
- tag mapping: `8.yymm.0` -> `20yy-mm`

Warning: this workflow assumes the selected PPA still publishes the
requested rsyslog release series. In practice, PPAs commonly expose only
the currently published package versions for a given Ubuntu series. Once
the PPA advances, older stable container sets may no longer be
rebuildable from it.

For the daily channel:

- `RELEASE_CHANNEL=daily-stable`
- PPA: `ppa:adiscon/daily-stable`
- image tag: `daily-stable`

Manual release targets therefore require:

- `RSYSLOG_VERSION` for the stable channel
- `RELEASE_CHANNEL=daily-stable` for the daily channel

The release readiness check resolves the newest matching `rsyslog`
package for the selected channel. The real image build remains the source
of truth for package completeness and will fail if required packages are
still missing.

The readiness check runs in a disposable Ubuntu container and does not
modify the host system's apt sources.

## Manual release flow

For release-tagged builds and pushes, prefer the wrapper script in this
directory. It uses the stable channel by default and exposes explicit
long options for channel selection.

1. Determine the container tag from the rsyslog release tag.
   Example: `8.2602.0` and `v.26-02.0` both map to `2026-02`.
2. Verify PPA readiness:

```bash
./release-images.sh check --rsyslog-version 8.2602.0
```

This looks up the newest `8.2602.0-*` package published in the Adiscon
PPA. If the PPA is not ready for that release series, the check fails
early. If subpackages are still missing, the actual image build fails.

3. Build the release-tagged image family:

```bash
./release-images.sh build --rsyslog-version 8.2602.0
```

4. Push the release-tagged images as multi-platform manifests:

```bash
./release-images.sh push --rsyslog-version 8.2602.0
```

This publishes the five image variants for `linux/amd64,linux/arm64`
by default. Derived images are pushed after their base images so Buildx
can resolve the correct platform-specific base layers from Docker Hub.

5. Update `latest` only when that is intended:

```bash
./release-images.sh publish --rsyslog-version 8.2602.0 --latest
```

If `PUSH_LATEST` is not set to `yes`, `release_publish` pushes only the
versioned images and leaves `latest` unchanged. When `latest` is enabled,
the manifest tags are created from the already-pushed versioned manifests
instead of retagging local single-platform images.

To override the default release platforms:

```bash
./release-images.sh publish --rsyslog-version 8.2604.0 --platforms linux/amd64,linux/arm64
```

For the daily channel:

```bash
./release-images.sh check --daily
./release-images.sh build --daily
./release-images.sh push --daily
```

The underlying Makefile targets remain available when needed:

```bash
make check_ppa_release_ready RSYSLOG_VERSION=8.2602.0
make release_build RSYSLOG_VERSION=8.2602.0
make release_push RSYSLOG_VERSION=8.2602.0
make all PPA_CHANNEL=daily-stable VERSION=ci-example
```

## CI guidance

CI validation jobs should use non-release tags such as `ci-<sha>`.
Release publishing jobs should inject the stable release version
explicitly, for example `VERSION=2026-03`.

Container CI should validate Dockerfile buildability without publishing.
Release publishing remains a manual PPA-gated operation.
