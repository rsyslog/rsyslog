---
name: rsyslog-release
description: Prepare and publish scheduled-stable rsyslog releases, then hand main off to the next release cycle. Use for release metadata, source artifacts, signed tags, announcements, stable-to-main merges, milestone rotation, OBS packaging, and package-backed Docker releases.
---

# Rsyslog Release

Use this skill for the complete scheduled-stable `.0` release workflow. Use
`rsyslog_v8stable_patch_flow` for post-release `.1`, `.2`, or later patch work.
Use `rsyslog_changelog`, `rsyslog_doc`, and `rsyslog_commit` alongside this
skill when their narrower rules apply.

## Release variables

Confirm these values before editing anything:

- `STABLE_VERSION`: `8.yymm.0`, for example `8.2610.0`
- `RELEASE_DATE`: the actual scheduled release date
- `NEXT_VERSION`: the next bi-monthly cycle, for example `8.2612.0`
- `NEXT_DATE`: the next scheduled release date
- `ACTIVE_MILESTONE`: normally `v8.yymm`, for example `v8.2612`

Do not infer the next cycle from a stale generated file. Check the current
release schedule, existing ChangeLog sections, and GitHub milestones. A
milestone due date is only a tentative estimate; the actual release day is
authoritative. Releases are normally on a Tuesday. If a proposed release day
is not Tuesday, ask the maintainer to confirm it rather than silently changing
it.

Ideally prepare the release and build its candidate tarball on the Friday
before release day. Record the exact source commit and artifact checksum. If
additional changes are accepted afterwards, refresh the approved snapshot and
rebuild and revalidate the tarball before release; a Friday candidate does not
establish the contents of a later release automatically. Preparation does not
implicitly authorize publication.

## Publication approvals

Prepare each next externally consequential release action to a reviewable
state, explain exactly what it will publish or change, and request explicit
approval for that action before executing it. Approval for one step does not
implicitly authorize later steps. In particular, distinguish the tag push
(which triggers the draft-release workflow), GitHub release publication,
stable-to-main push, package promotion, and container publication. Honor any
scope the maintainer has already explicitly authorized; do not ask twice for
that same action. Complete independent read-only checks and local preparation
before requesting approval.

## 1. Prepare the stable release

1. Read `AGENTS.local.md` if present. For package archives, read
   `.github/DAILY_STABLE_PACKAGE_ARCHIVE.md` before building or publishing.
   Before any public branch update, tag push, or GitHub release containing
   embargoed fixes, verify the agreed disclosure time has arrived and the
   maintainer has separately authorized disclosure. Approval to prepare or
   publish a source release alone does not authorize early disclosure.
2. Fetch `main` and `v8-stable`, and start from the fetched `v8-stable` in
   a dedicated worktree. Preserve unrelated work and do not rewrite released
   history. Verify the maintainer-approved final `main` is a descendant of
   `v8-stable`, then fast-forward `v8-stable` to that exact commit. If the
   fast-forward fails, stop and investigate rather than making a merge commit.
3. Update only the release metadata needed for the stable snapshot:
   - top `ChangeLog` scheduled-release header with `STABLE_VERSION` and
     `RELEASE_DATE`;
   - `configure.ac` package version and `VERSION_MONTH`;
   - `doc/source/conf.py` scheduled-stable `version` and `release` values.
4. Build the rendered documentation with the repository docs command when
   docs metadata or rendered documentation is involved. Treat existing
   nonfatal warnings as evidence to report, not as silent failures.
5. Run `make dist` and validate the source archive:
   - `gzip -t` and `tar -tzf` succeed;
   - `.tarball-version`, configure metadata, and ChangeLog identify the
     stable release;
   - the archive has a SHA256 checksum and no unexpected generated files.

For a local handoff, retain the tarball and checksum together and provide
both paths and the source commit to the maintainer. The tag-triggered GitHub
workflow builds its own assets; compare the published archive's file list,
embedded version, and checksum rather than assuming byte-identical output.
If publication is not yet authorized, keep the branch, tag, and assets local.

Generated files such as `configure` may be ignored by Git and stale in a
developer checkout. Do not commit them merely to make the worktree look
current; regenerate them when a local build needs them. If a locally built
archive differs from the GitHub Actions archive, compare file lists and
embedded versions before deciding whether the difference is harmless.

6. Create a signed release-preparation commit and verify its signature. If
   release preparation goes through a pull request, wait for the merge and
   fetch `v8-stable` again. Verify the merge destination and exact commit;
   compare its tree with the validated preparation commit so that local
   tarball and validation evidence remain attributable to the merged tree.
   Investigate any differences before tagging. Fast-forward the local stable
   branch to the verified merged commit.
7. Inspect the preceding stable tag's target, annotation, and signature.
   Create a signed annotated tag named `vSTABLE_VERSION` on the verified
   stable commit, normally with the annotation
   `scheduled stable release vSTABLE_VERSION`. If a local preparatory tag
   already exists, first check whether it was published; never rewrite a
   published tag. Preserve the old local tag object before replacing an
   unpublished tag, then verify the new tag's target and signature.
8. Push the stable branch and tag only with explicit authorization. If the
   repository's local validation exception is used, record the exact skipped
   gate in the handoff.

## 2. Verify and publish GitHub release output

After the tag workflow completes:

- verify the workflow conclusion is successful;
- verify the draft release has the expected tag, source tarball, and `.sha256`
  asset;
- verify the published asset passes its uploaded checksum;
- compare the release body with recent scheduled-stable announcements;
- include notable changes, compatibility notes, overall hardening, and
  security/robustness fixes accumulated from daily-stable since the previous
  scheduled stable release;
- keep contributor attribution accurate, naming external contributors and
  using the repository's established Adiscon attribution convention;
- before publication, recheck any applicable embargo and separate disclosure
  authorization; publish only when the body and assets are ready.

Before the OBS packaging handoff or the external build handoff to Florian,
verify that the release and its relevant GitHub Security Advisories are
published. Check the advisories against the shipped fixes, fixed versions,
known limitations, and assigned CVEs; if no advisories apply, record that.
Keep security disclosure authorization and any embargo separate from source
release approval.

Once the advisories and GitHub release are public and the source tarball and
checksum are verified, OBS staging and the Florian handoff can proceed in
parallel. When the email handoff is explicitly authorized, give Florian the
release link, identify the source artifacts,
ask him to build and to confirm by email when complete. Do not equate his
build confirmation with independently verified package publication.

Create a condensed GitHub Discussion in the `Announcements` category after
publication. Put the direct release link in the first paragraph and include
short highlights, compatibility notes, hardening/security maintenance, and a
brief contributor/community thanks. Do not create a local Markdown file just
to hold the announcement unless the user explicitly requests one.

## 3. Merge stable history back to main

After the stable release is published:

1. Refresh `main` from the remote.
2. Verify the current `main` is an ancestor of the published `v8-stable`,
   then fast-forward `main` to that exact stable commit. If a fast-forward is
   impossible, stop and investigate; do not create a merge commit instead.
3. Verify `main` equals the intended `v8-stable` commit and obtain explicit
   authorization before pushing the fast-forward.
4. Do not regenerate the already-published stable tag or source assets merely
   because main is moving to the next cycle.

## 4. Start the next cycle on main

On `main`, make a separate signed commit that:

- adds a pending `NEXT_VERSION` ChangeLog header dated `NEXT_DATE`;
- changes `configure.ac` to `NEXT_VERSION.daily` and updates
  `AC_DEFINE(VERSION_MONTH, ...)`;
- changes docs to `version = '8.yymm'`, comments the stable `release` value,
  and enables `release = version + ' daily stable'`;
- leaves historical stable-release entries unchanged.

Then build the docs, run `git diff --check`, verify the signed commit, and push
`main` with the authorized validation policy.

## 5. Rotate the active PR milestone

Treat GitHub milestones as operational state and refresh them before changes:

1. Confirm the previous release milestone and the open milestone for
   `NEXT_VERSION` (normally titled `v8.yymm`).
2. Move every **open** issue and pull request from the previous milestone to
   the next milestone, including automated maintenance items. Do not move
   closed issues or pull requests: their original milestone records what
   happened in the completed release.
3. Re-query the previous milestone and verify no open entries remain. Only
   then close it, and verify its closed entries remain assigned. Account for
   concurrent changes and repeat the check if new open items appear.
4. Update the active PR milestone in the tracked `AGENTS.md` to the new
   milestone through the repository's normal review workflow. Also check local
   overlays for an explicitly maintained default and update it when authorized,
   preserving other local instructions. New worktrees may not inherit the base
   checkout's untracked `AGENTS.local.md`.
5. Check for any release-related automation that still assigns the old
   milestone; report missing or stale automation rather than inventing a new
   one during release publication.

## 6. Stage and promote OBS release packages

Start after the GitHub release and applicable GitHub Security Advisories are
published and the release assets are verified; this can run alongside the
main-branch and Florian handoffs. Keep the source release and package-publication
statuses separate when manual package actions are still pending.

1. Always review distro/version and architecture coverage for the release.
   Compare vendor support status with the actual OBS native baselines, propose
   additions/removals, and preserve explicit maintainer overrides. Skip versions
   OBS does not genuinely support; a project name alone is insufficient if its
   download configuration still points at a different release. Test approved
   coverage changes in staging first. Source submit requests do not transfer
   project `_meta` or `_config`; promote those settings separately with approval.
2. Use `home:rainergerhards:branches:home:rgerhards` as the reusable staging
   project and `home:rgerhards` as the official destination. Read local guidance
   for separate OSC credential profiles and verify the authenticated identity
   before mutations. Never print credentials or replace one account's profile
   with the other account's settings.
3. Download the published GitHub source tarball and its checksum asset; verify
   the checksum and embedded release version. Update staging RPM specs and
   changelogs plus the active Debian `.dsc` files and packaging archives.
   Keep `.dsc` build dependencies consistent with `debian/control`, increment
   packaging revisions when changing already-published packages, and regenerate
   archive filenames, sizes, and checksums. Preserve the upstream release asset.
4. Commit to staging and babysit the complete enabled repository/architecture
   matrix, including the dependency libraries, not just one RPM and one DEB.
   Inspect actual logs before fixing failures; resolve native dependency names
   before dropping a supported feature. Record intentional feature omissions
   and test skips. Follow dependency waits, native-baseline-triggered rebuilds,
   signing, and result processing through to their final states. Do not require
   the maintainer to report routine failures before investigating them.
5. Submit the tested source revision to the official project when authorized.
   Always use `osc submitrequest --no-cleanup --revision "$SRCMD5"` with the
   tested source checksum and verify the request XML has
   `<sourceupdate>update</sourceupdate>`, not `cleanup`. Never delete the staging
   fork on acceptance: it is reused for subsequent changes. Record the request
   URL and verify its source, destination, and revision through the API.
6. Before acceptance, every enabled official target must be covered by the
   tested staging matrix or an approved build-disable change. Retain published
   repositories when retiring builds. Accept only with maintainer authorization,
   then check official builds and publication. Reconcile staging with accepted
   official sources while keeping unpromoted staging changes. Verify public
   repository signatures and install
   and smoke-test the exact published version on matching targets before calling
   those packages operational. Follow the package archive program's validation
   rules; a green build alone does not establish publication or installability.

Keep this release step focused on delivering the release. Unrelated OBS
cleanup, account repair, and packaging enhancements are separate work.

## 7. Build and publish the Docker image family

Read `packaging/docker/rsyslog/README.md`, its Makefile and
`release-images.sh` before starting. The five variants are minimal, standard
(`rsyslog/rsyslog`), collector, dockerlogs and ETL; do not include auxiliary
directories as release images.

1. Check the stable Adiscon PPA independently of OBS. Successful OBS publication
   does not satisfy the container prerequisite. Run:

   ```sh
   packaging/docker/rsyslog/release-images.sh check --rsyslog-version "$STABLE_VERSION"
   ```

   Stop if the expected release is unavailable; never bypass the PPA gate.
2. Pass the release version explicitly; do not edit per-release Dockerfile or
   Makefile defaults. `8.yymm.0` derives the image tag `20yy-mm`, passed as
   `RSYSLOG_IMG_VERSION` to version labels. `BASE_IMAGE_TAG` identifies the
   matching parent image; `VCS_REF` and `BUILD_DATE` supply source revision and
   creation labels. Keep the local default `dev-local`. Packages themselves
   come from `ppa:adiscon/v8-stable`, not from the tag or a source-tree build.
3. Check free space on Docker's actual filesystem and inspect available builder
   platforms. Refresh the configured Ubuntu base and build the family:

   ```sh
   packaging/docker/rsyslog/release-images.sh build --rsyslog-version "$STABLE_VERSION" --rebuild
   ```

   Retain all variants when space permits; otherwise build in dependency order
   and coordinate retention/publication with the maintainer. Do not prune
   unrelated images or volumes. Check existing registry manifests rather than
   assuming ARM64 is already published. A local native build is not evidence of
   a multi-platform release; agree on the intended platforms before publication.
4. Verify the exact installed core and rsyslog-module package versions, image
   architecture, version/base/source labels, and shipped entrypoint/config for
   every variant. Use `.github/workflows/container_build.yml` for role-specific
   smoke commands and the container-testing skill for applicable validation.
   Exercise real collector TCP delivery as well. Record image IDs, commands,
   results and any external Docker/Vespa integration coverage limits.
5. Build approval is not push approval. Obtain explicit authorization before
   pushing. For the newest scheduled-stable release, propose publishing both
   version tags and `latest` together; ask for that scope up front rather than
   silently leave `latest` pointing to the previous stable release. Older
   release rebuilds and daily-stable publications must not move stable `latest`.
   `release_push`/`release_publish` rebuild and push multi-platform images;
   do not use them merely to upload already-tested local images. For an
   approved native-only publication, recheck PPA readiness, confirm each local
   tag still has its validated image ID, then `docker push` those exact version
   tags. Reject conflicting existing release tags rather than overwrite them.
   For an approved multi-platform flow, use the release wrapper and validate
   the published platforms. Move `latest` only with explicit authorization.
6. Verify each remote manifest's platform and config digest against the tested
   image for native pushes. For multi-platform releases verify each platform
   manifest, not just the index. Record remote digests and confirm `latest`
   remained unchanged when it was not part of the authorization.
7. After all five versioned variants are verified, promote their already
   published manifests to `latest` when approved; do not rebuild merely to
   move tags. Check existing platform coverage first and do not drop a
   published architecture without approval. Pin each source by its verified
   digest. For a single-platform carbon copy, use
   `docker buildx imagetools create --prefer-index=false --tag "$IMAGE_REPOSITORY:latest" "$IMAGE_REPOSITORY@$PUBLISHED_DIGEST"`.
   For a multi-platform release, preserve the complete published index.
   Record the previous `latest` digests, then verify all five new `latest`
   digests match the intended release manifests and version tags are unchanged.
   Update the GitHub release's `latest` statement only after this verification.

## 8. Update release availability after publication

Once package and container publication is verified, update the existing GitHub
release body with the actual availability; building alone is insufficient.
Include package-channel links, the explicit Docker release tag and the five
variant links, supported image architectures, and whether `latest` was moved.
Replace obsolete pending-publication language and draft wording on a published
release. Preserve the highlights, compatibility notes, security maintenance and
contributor attribution. Edit the real GitHub release through the API/CLI; do
not create a repository Markdown announcement instead. Read the body back to
verify the update, and keep any genuinely pending channels clearly qualified.

## Completion evidence

A release handoff is complete only when the report includes:

- signed stable commit and tag identifiers;
- docs-build result and any known warnings;
- published release URL, workflow run, asset names, and checksum result;
- applicable advisory URLs and disclosure status, or that none apply;
- Florian build handoff and confirmation status, or that it remains pending;
- announcement Discussion URL;
- stable-to-main merge commit and remote refs;
- signed next-cycle main commit and active milestone status;
- OBS coverage review, staging build matrix, submit-request URL/revision,
  fork-preservation check, and official publication/install verification, or
  the explicit outstanding manual package handoff;
- PPA readiness, container tags/platforms, validated image IDs and published
  digests (or pending push approval), plus `latest` status;
- the GitHub release availability update after verified package/container
  publication, or the explicit channels still pending;
- any skipped container or hosted validation gates.
