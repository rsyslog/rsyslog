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
"""Audit CI test workflows for the flake-evidence contract."""

from __future__ import annotations

import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORKFLOWS = ROOT / ".github/workflows"
HARVESTER = WORKFLOWS / "collect_flake_evidence.yml"
EXPECTED_UPLOADS = {
    "run_checks.yml": 7,
    "daily_focused_tests.yml": 1,
    "run_distro_daily.yml": 1,
    "run_cross_arch_weekly.yml": 1,
    "run_macos_weekly.yml": 1,
    "imbeats.yml": 1,
    "gssapi_interop.yml": 1,
    "doc_build.yml": 1,
    "actionlint.yml": 1,
    "imhttp_prometheus_scrape.yml": 1,
    "impstats_push_victoriametrics.yml": 1,
    "apt_daily_stable.yml": 2,
    "el10_daily_stable.yml": 2,
    "el8_daily_stable.yml": 2,
    "el9_daily_stable.yml": 2,
}
TEST_COMMAND_RE = re.compile(
    r"run-ci\.sh|make\s+[^\n]*\b(?:check|distcheck)\b|devtools/test-[^\s]+\.sh"
    r"|(?:node|python3)\s+tests/pr-coverage-(?:source\.cjs|artifact\.py)"
    r"|python3\s+devtools/test-gssapi-interop\.py\b"
    r"|python3\s+doc/tools/validate-doc-samples\.py\b"
    r"|python3\s+devtools/release/test-daily-build-inputs\.py\b"
)
UPLOAD_RE = re.compile(
    r"^(?:      - |        )uses:\s+"
    r"(?:\./|\$/)\.github/actions/upload-flake-evidence\s*(?:#.*)?$",
    re.MULTILINE,
)
STEP_IF_RE = re.compile(r"^(?:      - |        )if:\s*(.*)$", re.MULTILINE)
BLOCK_SCALAR_RE = re.compile(r"^[>|][+-]?$")
FAILURE_CALL_RE = re.compile(r"\bfailure\(\)")
NEGATED_FAILURE_RE = re.compile(r"!\s*failure\(\)")
FAILED_STEP_RE = re.compile(
    r"steps\.[A-Za-z0-9_-]+\."
    r"(?:outputs\.[A-Za-z0-9_-]+\s*(?:==\s*['\"]failure['\"]|!=\s*['\"]success['\"])|"
    r"(?:outcome|conclusion)\s*==\s*['\"]failure['\"])",
)


def workflow_name(text: str) -> str | None:
    match = re.search(r"^name:\s*(.+?)\s*$", text, re.MULTILINE)
    return match.group(1) if match else None


def job_blocks(text: str):
    jobs = text.partition("\njobs:")[2]
    matches = list(re.finditer(r"^  ([A-Za-z0-9_-]+):\s*$", jobs, re.MULTILINE))
    for index, match in enumerate(matches):
        end = matches[index + 1].start() if index + 1 < len(matches) else len(jobs)
        yield match.group(1), jobs[match.start():end]


def step_blocks(job: str):
    steps = job.partition("\n    steps:")[2]
    matches = list(re.finditer(r"^      - ", steps, re.MULTILINE))
    for index, match in enumerate(matches):
        end = matches[index + 1].start() if index + 1 < len(matches) else len(steps)
        yield steps[match.start():end]


def step_if_condition(step: str) -> str | None:
    match = STEP_IF_RE.search(step)
    if not match:
        return None
    value = match.group(1).strip()
    if not BLOCK_SCALAR_RE.fullmatch(value):
        return value
    continuation = []
    for line in step[match.end():].splitlines():
        if not line.strip():
            continuation.append("")
            continue
        if len(line) - len(line.lstrip()) <= 8:
            break
        continuation.append(line.strip())
    return "\n".join(continuation)


def upload_step_is_failure_aware(step: str) -> bool:
    condition = step_if_condition(step)
    if not condition:
        return False
    positive_failure_calls = NEGATED_FAILURE_RE.sub("", condition)
    return bool(
        FAILURE_CALL_RE.search(positive_failure_calls) or
        FAILED_STEP_RE.search(condition)
    )


def workflow_paths():
    return sorted((*WORKFLOWS.glob("*.yml"), *WORKFLOWS.glob("*.yaml")))


def registered_workflow_names(text: str) -> set[str]:
    match = re.search(
        r"^    workflows:\s*$\n(?P<items>(?:^      - .+\n)+)", text, re.MULTILINE,
    )
    if not match:
        return set()
    return {
        line.removeprefix("      - ").strip()
        for line in match.group("items").splitlines()
    }


def run_names(filename: str, text: str) -> list[str]:
    """Return the workflow-run names under which a workflow's jobs appear.

    A reusable workflow (``on: workflow_call``) never runs under its own
    name: its jobs run inside each caller's run, so the callers' names are
    the ones the harvester must know.
    """
    if not re.search(r"^  workflow_call:\s*$", text, re.MULTILINE):
        name = workflow_name(text)
        return [name] if name else []
    names = []
    reference = re.compile(rf"^\s+uses:\s+(?:\./|\$/)\.github/workflows/{re.escape(filename)}\s*(?:#.*)?$",
                           re.MULTILINE)
    for path in workflow_paths():
        caller = path.read_text(encoding="utf-8")
        if reference.search(caller):
            name = workflow_name(caller)
            if name:
                names.append(name)
    return names


def names_registered(names: list[str], registered: set[str]) -> bool:
    return bool(names) and all(name in registered for name in names)


def main() -> int:
    errors = []
    harvester = HARVESTER.read_text(encoding="utf-8")
    registered = registered_workflow_names(harvester)
    if not registered:
        errors.append("collect_flake_evidence.yml: could not parse workflow_run registration")
    for filename, minimum in EXPECTED_UPLOADS.items():
        path = WORKFLOWS / filename
        text = path.read_text(encoding="utf-8")
        count = len(UPLOAD_RE.findall(text))
        if count < minimum:
            errors.append(f"{filename}: expected at least {minimum} evidence uploads, found {count}")
        if not names_registered(run_names(filename, text), registered):
            errors.append(f"{filename}: workflow name is missing from collect_flake_evidence.yml")

    for path in workflow_paths():
        if path == HARVESTER:
            continue
        text = path.read_text(encoding="utf-8")
        likely_test_workflow = bool(TEST_COMMAND_RE.search(text) or UPLOAD_RE.search(text))
        if likely_test_workflow and not names_registered(run_names(path.name, text), registered):
            errors.append(f"{path.name}: likely test workflow is missing from the harvester")
        for job_name, job in job_blocks(text):
            steps = list(step_blocks(job))
            test_indexes = [
                index for index, step in enumerate(steps) if TEST_COMMAND_RE.search(step)
            ]
            upload_indexes = [
                index for index, step in enumerate(steps) if UPLOAD_RE.search(step)
            ]
            for index in upload_indexes:
                if not upload_step_is_failure_aware(steps[index]):
                    errors.append(
                        f"{path.name}:{job_name}: evidence upload lacks a failure-aware if condition"
                    )
            if test_indexes and not upload_indexes:
                errors.append(f"{path.name}:{job_name}: likely test commands found without an evidence upload")
            elif test_indexes and max(upload_indexes) < max(test_indexes):
                errors.append(f"{path.name}:{job_name}: evidence upload precedes the likely test step")

    if errors:
        for error in errors:
            print(f"flake-evidence coverage error: {error}", file=sys.stderr)
        return 1
    print("Flake-evidence workflow coverage is complete.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
