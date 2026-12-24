#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     https://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
"""Verify and remove reviewed downstream RPM baseline patches.

Daily-stable packages replace a distribution's source archive with current
upstream.  Every downstream patch must therefore be explicitly reviewed,
content-pinned, and removed before the RPM spec is reused.

When RSYSLOG_UPSTREAM_COMMIT_INDEX names a ``git log --format='%H %s'`` index
of the packaged source, a patch that is not reviewed (or whose reviewed
content changed) is also removed if upstream_patch_detect proves the packaged
source already contains it.  Such removals are reported as GitHub warning
annotations so they can be folded into the policy later; patches that cannot
be proven integrated still stop the build.

A patch listed under ``retained_baseline_patches`` (name, sha256, reason) is
kept in the spec instead: it is for downstream patches that do not touch the
rsyslog sources, for example one applied to a third-party source tarball the
native spec bundles.  Its content is pinned the same way, and a changed
retained patch stops the build for review.
"""

import hashlib
import json
import os
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import upstream_patch_detect  # noqa: E402


def fail(message):
    raise SystemExit(message)


def warn(title, message):
    print(f"::warning title={title}::{message}", flush=True)


def main():
    if len(sys.argv) != 4:
        fail("usage: validate-rpm-baseline-patches.py <spec> <policy> <distro>")

    spec_path = pathlib.Path(sys.argv[1])
    policy_path = pathlib.Path(sys.argv[2])
    distro = sys.argv[3]
    spec = spec_path.read_text(encoding="utf-8")
    policy = json.loads(policy_path.read_text(encoding="utf-8"))

    if "allowed_patch_skips" in policy:
        fail(f"{distro} policy must use integrated_baseline_patches")
    reviewed = policy.get("integrated_baseline_patches", [])
    if not isinstance(reviewed, list):
        fail("integrated_baseline_patches must be a list")

    reviewed_hashes = {}
    required_commits = {}
    for entry in reviewed:
        if not isinstance(entry, dict):
            fail("integrated baseline patch entry must be an object")
        name = entry.get("name", "").strip()
        digest = entry.get("sha256", "").lower()
        reason = entry.get("reason", "").strip()
        if not name or not re.fullmatch(r"[A-Za-z0-9._+-]+", name):
            fail("integrated baseline patch has an invalid name")
        if not re.fullmatch(r"[0-9a-f]{64}", digest):
            fail(f"integrated baseline patch {name} has an invalid SHA-256")
        if not reason:
            fail(f"integrated baseline patch {name} has no reason")
        if name in reviewed_hashes:
            fail(f"integrated baseline patch {name} is listed more than once")
        reviewed_hashes[name] = digest
        commits = entry.get("required_upstream_commits", [])
        if "upstream_commit" in entry:
            commits = [entry["upstream_commit"], *commits] if isinstance(commits, list) else commits
        if not isinstance(commits, list) or any(
                not isinstance(sha, str) or not re.fullmatch(r"[0-9a-f]{40}", sha) for sha in commits):
            fail(f"integrated baseline patch {name} has invalid required upstream commits")
        required_commits[name] = commits

    retained = policy.get("retained_baseline_patches", [])
    if not isinstance(retained, list):
        fail("retained_baseline_patches must be a list")
    retained_hashes = {}
    for entry in retained:
        if not isinstance(entry, dict):
            fail("retained baseline patch entry must be an object")
        name = entry.get("name", "").strip()
        digest = entry.get("sha256", "").lower()
        reason = entry.get("reason", "").strip()
        if not name or not re.fullmatch(r"[A-Za-z0-9._+-]+", name):
            fail("retained baseline patch has an invalid name")
        if not re.fullmatch(r"[0-9a-f]{64}", digest):
            fail(f"retained baseline patch {name} has an invalid SHA-256")
        if not reason:
            fail(f"retained baseline patch {name} has no reason")
        if name in retained_hashes or name in reviewed_hashes:
            fail(f"baseline patch {name} is listed more than once")
        retained_hashes[name] = digest

    declarations = re.findall(r"(?m)^Patch(\d*):\s*(\S+)\s*$", spec)
    numbers = [number for number, _ in declarations]
    names = [name for _, name in declarations]
    normalized_numbers = [int(number or "0") for number in numbers]
    duplicate_numbers = sorted(
        str(number)
        for number in set(normalized_numbers)
        if normalized_numbers.count(number) > 1
    )
    duplicate_names = sorted(name for name in set(names) if names.count(name) > 1)
    if duplicate_numbers or duplicate_names:
        details = []
        if duplicate_numbers:
            details.append("numbers: " + ", ".join(duplicate_numbers))
        if duplicate_names:
            details.append("names: " + ", ".join(duplicate_names))
        fail(f"duplicate {distro} baseline patch declaration (" + "; ".join(details) + ")")

    sources_dir = spec_path.parent.parent / "SOURCES"
    index_path = os.environ.get("RSYSLOG_UPSTREAM_COMMIT_INDEX", "")
    commit_index = upstream_patch_detect.load_commit_index(index_path) if index_path else None

    baseline_names = set(names)
    missing = sorted((set(reviewed_hashes) | set(retained_hashes)) - baseline_names)
    if missing:
        warn(
            f"{distro} stale patch policy",
            f"reviewed baseline patches are absent from {distro} baseline and can be "
            "dropped from the policy: " + ", ".join(missing),
        )

    unreviewed = []
    changed = []
    auto_detected = []
    for name in names:
        patch_path = sources_dir / name
        if not patch_path.is_file():
            fail(f"baseline patch is missing: {name}")
        if name in retained_hashes:
            if hashlib.sha256(patch_path.read_bytes()).hexdigest() != retained_hashes[name]:
                changed.append(f"{name} (retained patch content changed)")
            continue
        if name in required_commits:
            for sha in required_commits[name]:
                if commit_index is None or sha not in commit_index[0]:
                    fail(f"reviewed baseline patch {name} requires upstream commit {sha} in packaged history")
                if upstream_patch_detect.is_reverted(commit_index[0][sha], commit_index[1]):
                    fail(f"reviewed baseline patch {name} requires reverted upstream commit {sha}")
        if name in reviewed_hashes and \
                hashlib.sha256(patch_path.read_bytes()).hexdigest() == reviewed_hashes[name]:
            continue
        evidence = "no upstream commit index provided"
        if commit_index is not None:
            integrated, evidence = upstream_patch_detect.detect(
                patch_path.read_text(encoding="utf-8", errors="replace"), *commit_index
            )
            if integrated:
                auto_detected.append((name, evidence))
                continue
        (changed if name in reviewed_hashes else unreviewed).append(f"{name} ({evidence})")
    if unreviewed:
        fail(
            f"{distro} baseline gained unreviewed patches; review them before packaging main: "
            + ", ".join(unreviewed)
        )
    if changed:
        fail("reviewed baseline patch changed: " + ", ".join(changed))
    for name, evidence in auto_detected:
        warn(
            f"{distro} baseline patch already upstream",
            f"removed {name}: {evidence}; add it to integrated_baseline_patches after review",
        )

    patch_paths = []
    for number, name in declarations:
        if name in retained_hashes:
            continue
        patch_paths.append(sources_dir / name)

        spec, declaration_count = re.subn(
            rf"(?m)^Patch{re.escape(number)}:\s*{re.escape(name)}\s*\n", "", spec
        )
        if number:
            application_pattern = (
                rf"(?m)^%patch(?:{re.escape(number)}(?=\s|$)|"
                rf"\s+-P\s*{re.escape(number)}|\s+-P{re.escape(number)}|"
                rf"\s+{re.escape(number)})(?:\s+[^\n]*)?\s*\n"
            )
        else:
            application_pattern = (
                r"(?m)^%patch(?:0(?=\s|$)|\s+-P\s*0(?=\s|$)|"
                r"\s+-P0(?=\s|$)|\s+0(?=\s|$)|"
                r"(?!\s+(?:-P\s*[1-9]\d*|-P[1-9]\d*|[1-9]\d*)(?:\s|$)))"
                r"(?:\s+[^\n]*)?\s*\n"
            )
        spec, application_count = re.subn(application_pattern, "", spec)
        if declaration_count != 1:
            fail(f"could not remove exactly one declaration for {name}")
        if application_count == 0 and not re.search(r"(?m)^%autosetup(?:\s|$)", spec):
            fail(f"could not find an application for {name}")
        if application_count > 1:
            fail(f"could not remove exactly one application for {name}")

    spec_path.write_text(spec, encoding="utf-8")
    for patch_path in patch_paths:
        patch_path.unlink()


if __name__ == "__main__":
    main()
