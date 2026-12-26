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
- Daily check (03:17 UTC): for each target, compare the newest release tag
  of each library with the target's signed index and dispatch a publishing
  run when one is missing.  The repository variable
  `SISTER_LIB_PACKAGES_ENABLED` defaults to `true`; `false` pauses it.
- Pull requests that change the workflow, the helper or the specs run a
  build-only check of every library.

The server poller accepts only `schedule` and `workflow_dispatch` runs.

## Follow-up work

Starting the build right when a release tag is pushed, building candidate
packages before the release, and rebuilding rsyslog when a library release
needs it are tracked in the packaging follow-up issue
https://github.com/rsyslog/rsyslog/issues/8349.
