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
"""Check that package-archive signing jobs run only trusted code.

The package archive signing keys live in the protected GitHub environment
``debian-daily-stable`` (see .github/DAILY_STABLE_PACKAGE_ARCHIVE.md,
"Signing jobs").  A job that can read them must not run code that we did not
review in this repository: no containers, no ``docker run``, no build, no
third-party actions.  This checker enforces the rules that can be checked
statically on every workflow file:

* A signing secret is referenced only as step-level ``env`` of a job in the
  protected environment, or passed on to a reusable workflow of this
  repository (``jobs.<id>.secrets``).  Job- or workflow-level ``env`` would
  hand it to every step and action of the job.
* A job in the protected environment has no ``container`` or ``services``,
  no step whose ``run`` script calls a container engine, and only the
  allowed actions, pinned to a full commit SHA.
* Its ``actions/checkout`` steps check out the workflow's own commit (no
  ``ref``, ``repository`` or ``path``) and do not persist credentials.
* Its effective ``permissions`` grant no write access.

Run without arguments to check .github/workflows; pass workflow files to
check only those.  Exit status 1 lists every violation.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

import yaml


ROOT = Path(__file__).resolve().parents[1]
WORKFLOWS = ROOT / ".github/workflows"
PROTECTED_ENVIRONMENTS = {"debian-daily-stable"}
SIGNING_SECRETS = {
    "ALPINE_DAILY_STABLE_RSA_PRIVATE_KEY",
    "ARCHIVE_PUBLICATION_SIGNING_KEY",
    "DEBIAN_DAILY_STABLE_GPG_PASSPHRASE",
    "DEBIAN_DAILY_STABLE_GPG_PRIVATE_KEY",
}
ALLOWED_ACTIONS = {
    "actions/checkout",
    "actions/download-artifact",
    "actions/upload-artifact",
}
CONTAINER_ENGINE = re.compile(
    r"(^|[\s;&|(`$])(sudo\s+)?(docker|podman|nerdctl|buildah|ctr)(\s|$)",
    re.MULTILINE,
)
SECRET_REF = re.compile(r"secrets\.([A-Za-z_][A-Za-z0-9_]*)")
PINNED = re.compile(r"^[^@\s]+@[0-9a-f]{40}$")


def environment_name(job: dict) -> str | None:
    env = job.get("environment")
    if isinstance(env, dict):
        env = env.get("name")
    return env if isinstance(env, str) else None


def signing_refs(value: object) -> set[str]:
    """Return the signing secrets that an expression tree references."""
    if isinstance(value, dict):
        found: set[str] = set()
        for key, item in value.items():
            found |= signing_refs(key)
            found |= signing_refs(item)
        return found
    if isinstance(value, list):
        found = set()
        for item in value:
            found |= signing_refs(item)
        return found
    if isinstance(value, str):
        return {name for name in SECRET_REF.findall(value) if name in SIGNING_SECRETS}
    return set()


def has_write(permissions: object) -> bool:
    if permissions is None:
        # GitHub's default token may have write scopes.
        return True
    if isinstance(permissions, str):
        return permissions != "read-all" and permissions != "{}"
    if isinstance(permissions, dict):
        return any(str(level) == "write" for level in permissions.values())
    return True


def check_workflow(path: Path) -> list[str]:
    errors: list[str] = []
    name = path.relative_to(ROOT) if path.is_relative_to(ROOT) else path
    # safe_load reads the key "on" as True (YAML 1.1); the checker
    # does not look at triggers, so that does not matter.
    doc = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(doc, dict):
        return errors

    def err(where: str, message: str) -> None:
        errors.append(f"{name}: {where}: {message}")

    leaked = signing_refs(doc.get("env"))
    if leaked:
        err("env", f"workflow-level env references {sorted(leaked)}")

    jobs = doc.get("jobs") or {}
    for job_id, job in jobs.items():
        if not isinstance(job, dict):
            continue
        where = f"jobs.{job_id}"
        # An expression that may select the environment counts as it.
        env_name = environment_name(job) or ""
        protected = any(name in env_name for name in PROTECTED_ENVIRONMENTS)

        # Reusable-workflow callers may pass secrets on; the called workflow
        # of this repository is checked on its own.
        uses = job.get("uses")
        if isinstance(uses, str):
            if signing_refs(job.get("secrets")) and not uses.startswith("./.github/workflows/"):
                err(where, f"passes signing secrets to external workflow {uses}")
            continue

        leaked = signing_refs({k: v for k, v in job.items() if k != "steps"})
        if leaked:
            err(where, f"references {sorted(leaked)} outside step env")

        steps = job.get("steps") or []
        for index, step in enumerate(steps):
            if not isinstance(step, dict):
                continue
            step_where = f"{where}.steps[{index}] ({step.get('name') or step.get('uses') or 'run'})"
            leaked = signing_refs({k: v for k, v in step.items() if k != "env"})
            if leaked:
                err(step_where, f"references {sorted(leaked)} outside step env")
            if signing_refs(step.get("env")) and not protected:
                err(step_where, "uses signing secrets in a job outside the protected environment")

            if not protected:
                continue
            run = step.get("run")
            if isinstance(run, str) and CONTAINER_ENGINE.search(run):
                err(step_where, "starts a container in a job that can read signing keys")
            action = step.get("uses")
            if isinstance(action, str):
                base = action.split("@", 1)[0]
                if base not in ALLOWED_ACTIONS:
                    err(step_where, f"action {action} is not allowed in a signing job")
                elif not PINNED.match(action):
                    err(step_where, f"action {action} is not pinned to a commit SHA")
                if base == "actions/checkout":
                    with_ = step.get("with") or {}
                    for key in ("ref", "repository", "path"):
                        if key in with_:
                            err(step_where, f"checkout sets '{key}': signing jobs use only the workflow's own commit")
                    if str(with_.get("persist-credentials", "true")).lower() != "false":
                        err(step_where, "checkout must set persist-credentials: false")

        if not protected:
            continue
        for key in ("container", "services"):
            if key in job:
                err(where, f"'{key}' is not allowed in a job that can read signing keys")
        permissions = job.get("permissions", doc.get("permissions"))
        if has_write(permissions):
            err(where, "signing job must declare read-only permissions")
    return errors


def main(argv: list[str]) -> int:
    paths = [Path(arg).resolve() for arg in argv] or sorted(
        list(WORKFLOWS.glob("*.yml")) + list(WORKFLOWS.glob("*.yaml"))
    )
    errors: list[str] = []
    for path in paths:
        errors.extend(check_workflow(path))
    for line in errors:
        print(f"::error::{line}")
    if errors:
        print(f"{len(errors)} signing-isolation violation(s)", file=sys.stderr)
        return 1
    print(f"signing isolation: {len(paths)} workflow file(s) OK")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
