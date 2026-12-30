# Packages of the project's own libraries

The `sister library packages` workflow
(`.github/workflows/sister_lib_packages.yml`) builds the rsyslog project's
own libraries (libestr, libfastjson, liblognorm, librelp) as separate
packages for package archive targets whose distribution lacks them or ships
versions that are too old.  These are separate packages, not bundled into
rsyslog (maintainer decision, 2026-12-22).  Third-party libraries are never
built here.

## Targets

| Target | Libraries | Package names | Archive prefix | Build |
|---|---|---|---|---|
| `el-8` | all | `libestr`, `libfastjson4`, `liblognorm5`, `librelp`, `liblogging` | `rpm/libs/el/8` | Mock |
| `el-9`, `el-10` | all | distribution names: `libestr`, `libfastjson`, `liblognorm`, `librelp`, `liblogging` | `rpm/libs/el/<9\|10>` | Mock |
| `fedora-44`, `fedora-45` | all | distribution names | `rpm/libs/fedora/<44\|45>` | target container |
| `amazonlinux-2023` | all | distribution names | `rpm/libs/amazonlinux/2023` | target container |
| `opensuse-leap-16.0`, `opensuse-leap-16.1` | all | openSUSE names: `libestr0`, `libfastjson4`, `liblognorm5`, `librelp0`, `liblogging0` (plus `-devel`) | `rpm/libs/opensuse/leap/<16.0\|16.1>` | target container (zypper) |
| `sles-15.7` | all | openSUSE names (as Leap) | `rpm/libs/sles/15.7` | SLE BCI 15 SP7 container (zypper) |

"All" is libestr, libfastjson, liblognorm, librelp and liblogging, built in
the order of the build graph.  Each package has `-devel`; liblognorm also
`-utils`.  The EL8 names are those of the old Adiscon EL repository, which
the legacy rsyslog spec requires there.  From EL9 on, our packages use the
distribution's names and replace its packages as newer versions.  Targets
are defined in `devtools/release/sister-lib-packages.sh` (`target-config`),
the specs in `packaging/rpm/archive-libs/`.  "Mock" builds in an EL
container with Mock; "target container" builds with rpmbuild in the
target's own image and installs each library before the next one builds.

Each target has its own prefix, separate from the rsyslog prefixes: the
server poller binds every prefix to one workflow, and every publication
carries the full signed index of its prefix.  The library prefix is the
source of record.  rsyslog builds add the library repository to their build
root, so rsyslog is built against our libraries, not the distribution's.

## Build graph and one repository for users

`.github/package-build-graph.yml` lists the packages we publish ourselves
and what each needs: liblognorm needs libestr and libfastjson, rsyslog needs
all libraries.  The library build order of the helper (`ALL_LIBRARIES`)
must follow it; `tests/package-build-graph.sh` checks that.

Users need only the rsyslog daily-stable repository.  Each rsyslog
publication copies the newest package of every library name from the
target's library prefix into its own index (`rpm-daily-stable.sh
import-packages`): the downloads must match the signed library index, the
packages keep their bytes and signatures, and a package the index already
lists is skipped.  The rsyslog verification installs from that one
repository and checks that the installed providers of libestr, libfastjson,
liblognorm and librelp are signed by the archive key, so rsyslog does not
run on the distribution's libraries.  EL8 is the first target that works
this way (pilot); the other targets follow.

## Versions and sources

Libraries have releases only, no dailies.  A build packages a release tag
`vX.Y.Z`: the release asset `<library>-X.Y.Z.tar.gz` after checking it
against its `.sha256` asset, or, when the release has no checksummed asset
(libestr), a `make dist` tarball generated from the tag.  Package release is
`1`; a library version that is already in the target's signed index is not
built again (package files are immutable).  To rebuild a published version,
request it with a higher package release, for example `libestr=0.1.11-2`.
On targets whose distribution ships the libraries, the release gets the
prefix `100.` (`libestr-0.1.11-100.1.el9`): distribution and our package
often have the same upstream version (libestr 0.1.11), and ours must sort
higher.  Distribution releases there are far below 100.
Leap releases are `160000.<n>` (16.0) and `160100.<n>` (16.1), SLES 15 SP7
releases `150700.<n>`, so the SUSE targets use the prefix `200000.` (`libestr0-0.1.11-200000.1.lp160`); their
specs are in `packaging/rpm/archive-libs/suse/` (openSUSE has no
`liblognorm-utils`: `lognormalizer` is in `liblognorm5`, as in openSUSE).
The source checksums, specs and build log are kept in the run's snapshot
below
`snapshots/<date>/run-<id>-<attempt>/`.

## Triggers

- Manual: `workflow_dispatch` with `target`, optional `libraries`
  (`librelp`, `librelp=2.0.1` or `librelp=2.0.1-2`, space separated; empty
  means the latest
  release of every target library) and `publish_to_archive`.  Publication
  needs the workflow from `main`.  `verify_only` re-runs only the install
  test of the published libraries (no build, no publication).
  `source_ref` (build-only, refused with `publish_to_archive`) builds the
  libraries named in `libraries` (required with it) from a git branch or
  tag of their repository with `make dist`, e.g.
  `libraries=librelp=2.0.1-9 source_ref=main` to try unreleased changes
  on a target before tagging.
- Release check, hourly at :47 plus the full daily check at 03:17 UTC:
  for each RPM target (`SCHEDULED_TARGETS`), compare the newest release
  of each library with the target's signed index and dispatch a
  publishing run when one is missing.  A tag counts as released only once
  its GitHub release carries the tarball and its `.sha256` (libestr and
  liblogging are released as tags only and are built from the tag); a
  publication never builds a library other than those two from a tag.
  A target that had a publishing run of this workflow in the last three
  hours gets no new one (it is still building, waiting for the archive,
  or failed and reported it); "within the hour" therefore holds for the
  first attempt, and a failed run is retried after the window.  Build-only
  runs are titled "... build-only" and do not count.  Alpine, Debian and
  Ubuntu targets get a publishing run at the daily check, and at an hourly check only when an RPM target
  found a new release; their plan jobs make the same comparison against
  their own signed index and publish nothing when every library is
  current.  The repository variable `SISTER_LIB_PACKAGES_ENABLED`
  defaults to `true`; `false` pauses the check.
- Release trigger from the library repositories: a dispatch with
  `target=release-check` runs the same release check at once (only on
  `main`; dispatched on another branch, it runs nothing).  librelp,
  libfastjson and liblognorm send it when a release is published (their
  workflow `package_archive.yml` waits up to an hour for the `.sha256`
  asset first); libestr and liblogging, released as tags only, send it
  when a `v*` tag is pushed.  Without the token the library workflow
  only logs a notice and the hourly check picks the release up.
- Pull requests that change the workflow, the helper or the specs run a
  build-only check of every library.

The server poller accepts only `schedule` and `workflow_dispatch` runs.

### Dispatch token for the library repositories

The library repositories need one credential that may start workflows in
`rsyslog/rsyslog`:

1. As a member of the `rsyslog` organization, create a fine-grained
   personal access token (Settings, Developer settings, Personal access
   tokens, Fine-grained tokens): resource owner `rsyslog`, repository
   access "Only select repositories" with `rsyslog/rsyslog` alone,
   repository permission "Actions: Read and write" (GitHub adds
   "Metadata: Read-only"), no other permission, an expiry of at most one
   year.  If the organization requires approval for fine-grained tokens,
   approve it under the organization's settings.
2. In each of libestr, libfastjson, liblognorm, librelp and liblogging,
   create the environment `package-archive` (Settings, Environments)
   with the deployment rule "Selected branches and tags" and the single
   tag rule `v*`, and store the token there as the environment secret
   `RSYSLOG_PACKAGES_DISPATCH_TOKEN`.  The trigger job runs in that
   environment, so only runs for a `v*` tag can read the token; a
   workflow on a branch or a pull request cannot.
3. The tag rule alone does not say who may use the token: anyone who can
   push a `v*` tag runs that tag's workflow code with the secret.  So in
   each of the five repositories also add a tag ruleset (Settings,
   Rules, Rulesets, New tag ruleset): enforcement "Active", target tags
   matching `v*`, rules "Restrict creations", "Restrict updates" and
   "Restrict deletions", and in the bypass list only the people or team
   who make releases.  Then only they can create the tag runs that read
   the token.
4. Before the token expires, create a new one and replace the secrets.

"Actions: write" is the narrowest permission GitHub offers for starting
a workflow, but it is broader than that: the holder can also re-run,
cancel and delete runs of `rsyslog/rsyslog` and disable or enable its
workflows.  It grants no write access to code, releases or secrets, and
a run it starts is an ordinary `workflow_dispatch` of code already on
`main`.  The environment and the tag ruleset above limit who can use
the token; if it leaks anyway, revoke it, check the repository's workflow list for
disabled workflows and the Actions log for cancelled runs.

A GitHub App with the same single permission would avoid a personal
token; it is the better long-term option if more automation needs it.

## Alpine targets

The Alpine targets `alpine-3.23`, `alpine-3.24` and `alpine-3.25` carry
all five libraries and publish to `apk/libs/alpine/<version>` as the artifact
`archive-publication-libs-alpine-<version>`.  The dispatch inputs are the
same as for the RPM targets; the APK work runs in the reusable workflow
`.github/workflows/sister_lib_apk.yml` with the helper
`devtools/release/sister-lib-apk.sh`.

- Layout: native.  Each library starts from Alpine's own `main/<library>`
  APKBUILD of the target's aports branch (`<version>-stable`); only the
  source (our release tarball), `pkgver` and `pkgrel` change, so package
  names, subpackages and configure options stay Alpine's and our packages
  replace the distribution's in place.  Alpine's patches are kept only when
  Alpine packages the same upstream version; for an older Alpine version
  our release already contains or supersedes them.  The aports commit,
  prepared APKBUILDs, source checksums and build log are kept in the run's
  snapshot.
- Versions: the upstream version, with `_p1` appended when Alpine packages
  the same upstream version (`0.1.11_p1-r0` sorts above Alpine's
  `0.1.11-r4`).  A package release `N` becomes `pkgrel=N-1`.  A later
  Alpine update to a newer upstream version would win, which is acceptable
  because the sonames stay the same.
- Dependency order: one container builds the libraries of a run in graph
  order, each against the ones built before it; publishing runs also use
  the target's published library prefix for libraries not rebuilt.
  Build-only runs always build the whole set.
- ABI: every build compares each shared object with the one of the same
  soname in Alpine's package (`abidiff` and the exported symbol list).  A
  changed soname, a removed symbol or an incompatible change fails the
  build.
- Signing: the build jobs never have the archive key.  abuild signs with
  a key made for the run.  The `sign_packages` job checks each package
  against that run key and replaces its signature with the archive key on
  the runner host (`devtools/release/apk-host-sign.py sign-apk`; control
  and data stay byte for byte the same).  The keyless `apk_index` job
  merges the packages into the published index with `apk index`; the
  publish job checks that unsigned index entry by entry and signs it on
  the host.  The jobs that read the key run no container and no build
  recipe, and only from `main` (see "Signing jobs" in
  DAILY_STABLE_PACKAGE_ARCHIVE.md).
  Pull requests that change the APK packaging run a build-only check of
  all three targets.
- Install test: before publication in a clean container with the built
  APK files, and after publication from the archive, the packages and
  their `-dev` packages are installed, then Alpine's own `rsyslog`, `rsyslog-relp`
  and `rsyslog-mmnormalize` must keep our versions installed and pass
  `rsyslogd -N1` with imrelp, omrelp and mmnormalize loaded; `lognormalizer`
  must normalize a sample line.
- rsyslog: the Alpine daily stable builds install these libraries'
  `-dev` packages before building rsyslog and carry the library packages
  in their own index (ALPINE_DAILY_STABLE.md).  A library release reaches
  rsyslog's index with the next daily build.

## Follow-up work

Building candidate packages before the release, and rebuilding rsyslog
when a library release needs it, are tracked in the packaging follow-up issue
https://github.com/rsyslog/rsyslog/issues/8349.

## Debian and Ubuntu targets

The targets `debian-12`, `debian-13`, `ubuntu-22.04`, `ubuntu-24.04` and
`ubuntu-26.04` get all five libraries (libestr, libfastjson, librelp,
liblogging, liblognorm) as `.deb` packages below `apt/libs/<distro>/<version>`
(suite = the distribution's codename, component `main`).  The dispatch of
`sister_lib_packages.yml` hands these targets to the reusable workflow
`.github/workflows/sister_lib_deb.yml`; its helper is
`devtools/release/sister-lib-deb.sh`.  Pull requests that change the deb
packaging run a build-only check of every target
(`sister_lib_deb_check.yml`).

Packaging follows the rsyslog layout rule of each target:

| Target | Packaging taken from |
|---|---|
| Debian 12, 13, Ubuntu 26.04 | the distribution's own source package (`apt-get source`), with our release tarball |
| Ubuntu 22.04, 24.04 | the old Adiscon PPA packaging, `rsyslog-pkg-ubuntu` `<library>/<series>/v8-stable` (read only) |
| liblogging, all targets | `packaging/deb/archive-libs/liblogging` (no distribution ships liblogging any more) |

So the binary package names stay the ones users have installed
(`libestr0`, `libfastjson4`, `librelp0`, `liblognorm5`, ... and their
`-dev` packages), and an upgrade replaces the distribution's package in
place.  Distribution patches that the release already contains are dropped,
the others are kept; a patch that neither applies nor is contained fails the
build.  The few known adjustments of reused packaging to newer releases are
in `adjust_packaging` of the helper.

Versions always sort above the distribution's (and above the old PPA's):

- newer upstream than the distribution: `<upstream>-0+rsyslog<N>~<tag>`,
  for example `2.0.1-0+rsyslog1~deb13`
- same upstream: the distribution's version plus `+rsyslog<N>~<tag>`, for
  example `0.1.11-1build1+rsyslog1~ubuntu24.04`
- older upstream than the distribution: refused

`<tag>` is `deb12`, `deb13`, `ubuntu22.04`, `ubuntu24.04` or `ubuntu26.04`.
`<N>` is the package revision: 1 for a new release, the next free one for a
rebuild (`libraries: liblognorm=2.1.1-2` requests one explicitly).  A library
that needs a rebuilt library (liblognorm needs libestr and libfastjson,
`.github/package-build-graph.yml`) is rebuilt in the same run.

Each build, in a container of the target, builds the libraries in graph
order and installs each one before the next, so liblognorm builds against
our libestr and libfastjson.  It then checks that

- every shared library has the distribution's soname and `abidiff` finds no
  removed or incompatibly changed symbols against the distribution's
  package of the same name (added symbols are fine),
- every library of ours that a package links against comes from our
  packages, not from the distribution.

Publication and the install test work like the RPM targets: the signed
bundle is the artifact `archive-publication-libs-<target>`, and the verify
job installs every binary package at the published version from
`rsyslog-libs-<target>.sources` and compiles and runs a program against all
of them.  The library test suites run during the build, except for those
listed in `SISTER_LIB_DEB_NOCHECK`.
