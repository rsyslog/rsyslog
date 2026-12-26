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
"""Tests for devtools/check-signing-isolation.py.

Intent: a job that can read the package-archive signing keys must run only
reviewed code.  Each negative case below is a workflow that breaks exactly
one rule of the checker; the oracle is that the checker reports a violation
naming that rule.  The positive case is the shape the publish jobs use, and
the last test runs the checker on the repository's real workflows.
"""

import importlib.util
import tempfile
import textwrap
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "check_signing_isolation", ROOT / "devtools/check-signing-isolation.py")
checker = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(checker)

CHECKOUT = "actions/checkout@3d3c42e5aac5ba805825da76410c181273ba90b1"
GOOD = f"""
name: good
'on':
  workflow_dispatch:
permissions:
  contents: read
jobs:
  build:
    runs-on: ubuntu-24.04
    container: alpine:3.24
    steps:
      - run: docker run --rm alpine:3.24 true
  publish:
    runs-on: ubuntu-24.04
    environment: debian-daily-stable
    permissions:
      contents: read
    steps:
      - uses: {CHECKOUT}
        with:
          persist-credentials: false
      - name: Import key
        env:
          KEY: ${{{{ secrets.DEBIAN_DAILY_STABLE_GPG_PRIVATE_KEY }}}}
        run: printf '%s\\n' "$KEY" | gpg --batch --import
"""


def check(text):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "workflow.yml"
        path.write_text(textwrap.dedent(text), encoding="utf-8")
        return checker.check_workflow(path)


class SigningIsolationTest(unittest.TestCase):
    def assertViolation(self, text, fragment):
        errors = check(text)
        self.assertTrue(any(fragment in error for error in errors),
                        f"expected {fragment!r} in {errors}")

    def test_good_workflow_passes(self):
        self.assertEqual(check(GOOD), [])

    def test_job_env_secret(self):
        bad = GOOD.replace("    permissions:\n      contents: read\n    steps:",
                           "    permissions:\n      contents: read\n    env:\n"
                           "      KEY: ${{ secrets.ARCHIVE_PUBLICATION_SIGNING_KEY }}\n    steps:")
        self.assertViolation(bad, "outside step env")

    def test_workflow_env_secret(self):
        bad = GOOD.replace("permissions:\n  contents: read\njobs:",
                           "permissions:\n  contents: read\nenv:\n"
                           "  KEY: ${{ secrets.ALPINE_DAILY_STABLE_RSA_PRIVATE_KEY }}\njobs:")
        self.assertViolation(bad, "workflow-level env")

    def test_secret_outside_environment(self):
        bad = GOOD.replace("      - run: docker run --rm alpine:3.24 true",
                           "      - env:\n"
                           "          KEY: ${{ secrets.ALPINE_DAILY_STABLE_RSA_PRIVATE_KEY }}\n"
                           "        run: true")
        self.assertViolation(bad, "outside the protected environment")

    def test_secret_in_run_text(self):
        bad = GOOD.replace("run: printf '%s\\n' \"$KEY\"",
                           "run: printf '%s\\n' \"${{ secrets.DEBIAN_DAILY_STABLE_GPG_PASSPHRASE }}\"")
        self.assertViolation(bad, "outside step env")

    def test_container_engine_in_signing_job(self):
        bad = GOOD.replace("| gpg --batch --import", "| gpg --batch --import\n"
                           "      - run: |\n          sudo docker run --rm alpine:3.24 apk index")
        self.assertViolation(bad, "starts a container")

    def test_job_container(self):
        bad = GOOD.replace("    environment: debian-daily-stable\n",
                           "    environment: debian-daily-stable\n    container: alpine:3.24\n")
        self.assertViolation(bad, "'container' is not allowed")

    def test_third_party_action(self):
        bad = GOOD.replace("      - name: Import key",
                           "      - uses: someone/sign@0123456789012345678901234567890123456789\n"
                           "      - name: Import key")
        self.assertViolation(bad, "is not allowed in a signing job")

    def test_unpinned_action(self):
        bad = GOOD.replace(CHECKOUT, "actions/checkout@v6")
        self.assertViolation(bad, "not pinned")

    def test_checkout_of_other_ref(self):
        bad = GOOD.replace("          persist-credentials: false",
                           "          persist-credentials: false\n          ref: ${{ inputs.source_ref }}")
        self.assertViolation(bad, "checkout sets 'ref'")

    def test_persisted_credentials(self):
        bad = GOOD.replace("        with:\n          persist-credentials: false\n", "")
        self.assertViolation(bad, "persist-credentials")

    def test_conditional_environment_counts(self):
        bad = GOOD.replace("    environment: debian-daily-stable\n",
                           "    environment: >-\n"
                           "      ${{ inputs.publish && 'debian-daily-stable' || '' }}\n"
                           "    container: alpine:3.24\n")
        self.assertViolation(bad, "'container' is not allowed")

    def test_write_permissions(self):
        bad = GOOD.replace("    permissions:\n      contents: read\n    steps:",
                           "    permissions:\n      contents: write\n    steps:")
        self.assertViolation(bad, "read-only permissions")

    def test_repository_workflows_pass(self):
        self.assertEqual(checker.main([]), 0)


if __name__ == "__main__":
    unittest.main()
