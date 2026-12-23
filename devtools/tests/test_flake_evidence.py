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

import contextlib
import importlib.util
import io
import json
import os
import subprocess
import tempfile
import unittest
from unittest import mock
import zipfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
PHASE = ROOT / "devtools/ci-flake-phase.sh"
PREPARE = ROOT / "devtools/prepare-flake-evidence.py"
COLLECT = ROOT / "devtools/collect-flake-evidence.py"
CHECK_COVERAGE = ROOT / "devtools/check-flake-evidence-coverage.py"


def load_collector():
    spec = importlib.util.spec_from_file_location("collect_flake_evidence", COLLECT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def load_coverage_checker():
    spec = importlib.util.spec_from_file_location("check_flake_evidence_coverage", CHECK_COVERAGE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class FlakeEvidenceTests(unittest.TestCase):
    def github_env(self):
        return {
            "GITHUB_REPOSITORY": "rsyslog/rsyslog",
            "GITHUB_WORKFLOW": "check",
            "GITHUB_RUN_ID": "123",
            "GITHUB_RUN_ATTEMPT": "2",
            "GITHUB_JOB": "ci",
            "GITHUB_SHA": "a" * 40,
            "GITHUB_EVENT_NAME": "pull_request",
            "GITHUB_SERVER_URL": "https://github.com",
        }

    def test_success_and_failure_markers(self):
        with tempfile.TemporaryDirectory() as temp:
            env = os.environ | {"RSYSLOG_FLAKE_EVIDENCE_ROOT": str(Path(temp) / "evidence")}
            success = subprocess.run(
                [str(PHASE), "run", "success-check", "automake", "--", "true"], env=env,
                text=True, capture_output=True,
            )
            failure = subprocess.run(
                [str(PHASE), "run", "failed-oracle", "custom", "--", "false"], env=env,
                text=True, capture_output=True,
            )
            self.assertEqual(0, success.returncode)
            self.assertEqual(1, failure.returncode)
            self.assertIn("status=success", (Path(temp) / "evidence/phases/success-check.phase").read_text())
            self.assertIn("status=failure", (Path(temp) / "evidence/phases/failed-oracle.phase").read_text())

    def test_logging_failure_does_not_become_test_failure(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            fake_bin = root / "bin"
            fake_bin.mkdir()
            fake_tee = fake_bin / "tee"
            fake_tee.write_text("#!/bin/sh\ncat >/dev/null\nexit 7\n")
            fake_tee.chmod(0o755)
            env = os.environ | {
                "PATH": f"{fake_bin}:{os.environ['PATH']}",
                "RSYSLOG_FLAKE_EVIDENCE_ROOT": str(root / "evidence"),
            }
            completed = subprocess.run(
                [str(PHASE), "run", "logging-fails", "automake", "--", "true"],
                env=env, text=True, capture_output=True,
            )
            self.assertEqual(7, completed.returncode)
            phase = (root / "evidence/phases/logging-fails.phase").read_text()
            self.assertIn("status=success", phase)
            self.assertIn("exit_code=0", phase)
            self.assertIn("flake evidence logging failed", completed.stderr)

    def test_phase_run_captures_custom_oracle_output(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            env = os.environ | {
                "RSYSLOG_FLAKE_EVIDENCE_ROOT": str(root / "evidence"),
            }
            completed = subprocess.run(
                [
                    str(PHASE), "run", "oracle-output", "custom", "--",
                    "sh", "-c", "echo oracle-detail; exit 1",
                ],
                env=env, text=True, capture_output=True,
            )
            self.assertEqual(1, completed.returncode)
            log = (root / "evidence/logs/oracle-output.log").read_text()
            self.assertIn("oracle-detail", log)

    def test_phase_only_does_not_attach_process_logs_or_cores(self):
        # A failed credential-bearing test may create both. Only its parsed
        # phase status should be present in the artifact, even if logs exist.
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            env = os.environ | self.github_env()
            failed = subprocess.run([str(PHASE), "run", "realm", "custom", "--",
                                     "sh", "-c", "echo private-phase-diagnostics; exit 1"],
                                    cwd=root, env=env, capture_output=True)
            self.assertEqual(1, failed.returncode)
            self.assertIn("private-phase-diagnostics", (root / ".ci/flake-evidence/logs/realm.log").read_text())
            (root / "tests").mkdir()
            (root / "tests/fixture.log").write_text("private fixture diagnostics")
            (root / "core").write_bytes(b"private memory")
            subprocess.run([str(PREPARE), "--phase-only"], cwd=root, env=env, check=True)
            bundle = root / "flake-evidence"
            manifest = bundle / "flake-evidence.json"
            entry, = json.loads(manifest.read_text())["entries"]
            self.assertEqual("failure", entry["phases"][0]["status"])
            self.assertEqual([], entry["files"])
            self.assertEqual([manifest], [path for path in bundle.rglob("*") if path.is_file()])

    def test_prepare_ignores_pre_test_failure(self):
        with tempfile.TemporaryDirectory() as temp:
            completed = subprocess.run(
                [str(PREPARE)], cwd=temp, env=os.environ | self.github_env(),
                text=True, capture_output=True,
            )
            self.assertEqual(0, completed.returncode)
            self.assertEqual("eligible=false", completed.stdout.strip())
            self.assertFalse((Path(temp) / "flake-evidence").exists())

    def test_prepare_emits_custom_failure_manifest(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            env = os.environ | self.github_env()
            subprocess.run([str(PHASE), "begin", "metrics-oracle", "custom"], cwd=temp, env=env, check=True)
            subprocess.run([str(PHASE), "end", "metrics-oracle", "custom", "1"], cwd=temp, env=env, check=True)
            completed = subprocess.run([str(PREPARE)], cwd=temp, env=env, text=True, capture_output=True)
            self.assertEqual(0, completed.returncode, completed.stderr)
            manifest = json.loads((root / "flake-evidence/flake-evidence.json").read_text())
            self.assertEqual("failure", manifest["entries"][0]["phases"][0]["status"])
            self.assertIn("eligible=true", completed.stdout)

    def test_real_automake_results_are_classified(self):
        """Actual driver statuses distinguish test failures from build-only failure.

        Each failed distcheck marker is paired with real driver output, so quiet
        statuses must not make the evidence collector mistake setup for a test
        failure. XPASS is a failure even though its test command exits zero.
        """
        driver = os.environ.get("AUTOMAKE_TEST_DRIVER")
        if not driver:
            driver = str(ROOT / "test-driver")
        if not Path(driver).is_file() and not os.environ.get("AUTOMAKE_TEST_DRIVER"):
            libdir = subprocess.check_output(["automake", "--print-libdir"], text=True).strip()
            driver = str(Path(libdir) / "test-driver")
        self.assertTrue(Path(driver).is_file(), "a real Automake test-driver is required")
        collector = load_collector()
        cases = [("FAIL", 1, "no", True), ("ERROR", 99, "no", True),
                 ("XPASS", 0, "yes", True), ("PASS", 0, "no", False),
                 ("SKIP", 77, "no", False), ("XFAIL", 1, "yes", False)]
        for status, exit_code, expect_failure, eligible in cases:
            with self.subTest(status=status), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                (root / "tests").mkdir()
                driven = subprocess.run(
                    ["sh", driver, "--test-name", "oracle.sh", "--log-file", "tests/oracle.log",
                     "--trs-file", "tests/oracle.trs", "--expect-failure", expect_failure,
                     "--color-tests", "no", "--", "sh", "-c", "echo real-driver-detail; exit " + str(exit_code)],
                    cwd=temp, text=True, capture_output=True,
                )
                self.assertIn(":test-result: " + status + "\n", (root / "tests/oracle.trs").read_text())
                self.assertIn(status + ": oracle.sh", driven.stdout)
                env = os.environ | self.github_env() | {"RSYSLOG_FLAKE_EVIDENCE_ROOT": str(root / "evidence")}
                subprocess.run([str(PHASE), "begin", "distcheck", "distcheck"], cwd=temp, env=env, check=True)
                # The phase runner captures actual driver console output with tee.
                (root / "evidence/logs/distcheck.log").write_text(driven.stdout)
                subprocess.run([str(PHASE), "end", "distcheck", "distcheck", "2"], cwd=temp, env=env, check=True)
                for option in ([], ["--phase-only"]):
                    with self.subTest(collector="in-job", option=option):
                        prepared = subprocess.run([str(PREPARE), *option], cwd=temp, env=env,
                                                  text=True, capture_output=True)
                        self.assertEqual(0, prepared.returncode, prepared.stderr)
                        self.assertIn("eligible=" + str(eligible).lower(), prepared.stdout)
                        manifest = root / "flake-evidence/flake-evidence.json"
                        self.assertEqual(eligible, manifest.is_file())
                        if option and eligible:
                            self.assertEqual([], json.loads(manifest.read_text())["entries"][0]["files"])
                            self.assertEqual([manifest], [p for p in manifest.parent.rglob("*") if p.is_file()])
                with self.subTest(collector="legacy-fallback"):
                    self.assertEqual(eligible, bool(collector.phases_from_log(driven.stdout, "legacy-job")))

    def test_prepare_rejects_distcheck_build_failure(self):
        with tempfile.TemporaryDirectory() as temp:
            env = os.environ | self.github_env()
            subprocess.run([str(PHASE), "begin", "distcheck", "distcheck"], cwd=temp, env=env, check=True)
            subprocess.run([str(PHASE), "end", "distcheck", "distcheck", "2"], cwd=temp, env=env, check=True)
            completed = subprocess.run([str(PREPARE)], cwd=temp, env=env, text=True, capture_output=True)
            self.assertEqual("eligible=false", completed.stdout.strip())

    def test_fallback_parser(self):
        collector = load_collector()
        custom = collector.phases_from_log(
            "RSYSLOG_FLAKE_PHASE_BEGIN name=oracle type=custom\n"
            "RSYSLOG_FLAKE_PHASE_END name=oracle type=custom status=failure exit_code=1\n",
            "job",
        )
        interrupted = collector.phases_from_log(
            "RSYSLOG_FLAKE_PHASE_BEGIN name=check type=automake\n", "job"
        )
        success_then_late_failure = collector.phases_from_log(
            "RSYSLOG_FLAKE_PHASE_BEGIN name=check type=automake\n"
            "RSYSLOG_FLAKE_PHASE_END name=check type=automake status=success exit_code=0\n"
            "# FAIL: 0\ncoverage failed\n",
            "job",
        )
        legacy_log = collector.normalize_log(
            "2026-07-22T00:00:00.123Z # FAIL: 1\n"
            "2026-07-22T00:00:00.124Z FAIL: old-test.sh\n"
        )
        legacy = collector.phases_from_log(legacy_log, "old job")
        self.assertEqual("failure", custom[0]["status"])
        self.assertEqual("interrupted", interrupted[0]["status"])
        self.assertEqual([], success_then_late_failure)
        self.assertEqual("legacy-old-job", legacy[0]["name"])

    def test_fallback_retention_follows_source_workflow(self):
        # Both event-driven and manual harvests look up the source run. Its
        # identity controls whether the artifact may contain a job log.
        collector = load_collector()
        begin = "RSYSLOG_FLAKE_PHASE_BEGIN name=gssapi-interop type=custom"
        end = "RSYSLOG_FLAKE_PHASE_END name=gssapi-interop type=custom"
        path = ".github/workflows/gssapi_interop.yml"
        cases = [
            ("GSSAPI interoperability", path, begin, "interrupted", False),
            ("renamed workflow", path, begin + "\n" + end + " status=failure exit_code=2", "failure", False),
            ("GSSAPI interoperability", "renamed.yml", "FAIL: setup", None, False),
            ("GSSAPI interoperability", path, begin + "\n" + end + " status=success exit_code=0", None, False),
            ("GSSAPI interoperability", path, "RSYSLOG_FLAKE_PHASE_BEGIN name=other type=custom", None, False),
            ("ordinary workflow", "ordinary.yml", begin, "interrupted", True),
        ]
        for workflow, source_path, marker, status, attach_log in cases:
            with self.subTest(workflow=workflow, marker=marker), tempfile.TemporaryDirectory() as temp:
                output = Path(temp) / "bundle"
                run = dict(name=workflow, path=source_path, head_sha="a" * 40, event="pull_request", html_url="run")
                job = dict(id=45, name="job", conclusion="timed_out")
                client = mock.Mock()
                client.json.side_effect = [run, {"jobs": [job]}]
                client.get.return_value = ("private-job-detail\n" + marker + "\n").encode()
                argv = [str(COLLECT), "--repo", "rsyslog/rsyslog", "--run-id", "123", "--attempt", "2",
                        "--output", str(output)]
                with mock.patch.object(collector, "GitHub", return_value=client), mock.patch("sys.argv", argv), \
                        mock.patch.dict(os.environ, {"GITHUB_TOKEN": "fixture"}), \
                        contextlib.redirect_stdout(io.StringIO()):
                    self.assertEqual(0, collector.main())
                manifest = output / "flake-evidence.json"
                self.assertEqual(status is not None, manifest.exists())
                if status is not None:
                    entry, = json.loads(manifest.read_text())["entries"]
                    self.assertEqual(status, entry["phases"][0]["status"])
                    self.assertEqual(["jobs/45/job.log"] if attach_log else [], entry["files"])
                files = [p for p in output.rglob("*") if p.is_file()]
                if attach_log:
                    self.assertIn("private-job-detail", (output / "jobs/45/job.log").read_text())
                else:
                    self.assertEqual([manifest] if status else [], files)
                    self.assertFalse(any("private-job-detail" in p.read_text() for p in files))

    def test_fallback_decodes_job_log_zip(self):
        collector = load_collector()
        raw = io.BytesIO()
        with zipfile.ZipFile(raw, "w") as archive:
            archive.writestr(
                "1_test.txt",
                "RSYSLOG_FLAKE_PHASE_BEGIN name=check type=automake\n"
                "RSYSLOG_FLAKE_PHASE_END name=check type=automake "
                "status=failure exit_code=1\n",
            )
        text = collector.decode_job_logs(raw.getvalue())
        self.assertEqual("failure", collector.phases_from_log(text, "job")[0]["status"])

    def test_fallback_allows_actions_log_redirect_host(self):
        collector = load_collector()
        self.assertTrue(
            collector.redirect_host_is_allowed("pipelines.actions.githubusercontent.com")
        )
        self.assertFalse(
            collector.redirect_host_is_allowed(
                "pipelines.actions.githubusercontent.com.attacker.example"
            )
        )

    def test_coverage_checker_requires_documentation_oracle_evidence(self):
        # Doc samples execute the built daemon's configuration validator. A
        # workflow with that oracle must fail the audit without evidence and
        # harvester registration; mere successful YAML parsing is insufficient.
        checker = load_coverage_checker()
        with tempfile.TemporaryDirectory() as temp:
            workflows = Path(temp)
            harvester = workflows / "collect_flake_evidence.yml"
            harvester.write_text("name: collect\n    workflows:\n      - unrelated tests\n")
            (workflows / "doc_build.yml").write_text(
                "name: documentation build\njobs:\n  build_docs:\n    steps:\n"
                "      - name: Validate documentation config samples\n"
                "        run: |\n"
                "          cd doc-builder\n"
                "          python3 doc/tools/validate-doc-samples.py \\\n"
                "            --source-dir doc/source --build-dir .\n"
            )
            errors = io.StringIO()
            with mock.patch.multiple(checker, WORKFLOWS=workflows,
                                     HARVESTER=harvester, EXPECTED_UPLOADS={}):
                with contextlib.redirect_stderr(errors):
                    result = checker.main()
            self.assertEqual(1, result, errors.getvalue())
            self.assertIn("without an evidence upload", errors.getvalue())
            self.assertIn("missing from the harvester", errors.getvalue())

    def test_coverage_checker_ignores_commented_uploads(self):
        checker = load_coverage_checker()
        text = "      # uses: ./.github/actions/upload-flake-evidence\n"
        self.assertEqual([], checker.UPLOAD_RE.findall(text))

    def test_coverage_checker_ignores_shell_text_upload(self):
        checker = load_coverage_checker()
        text = "          uses: ./.github/actions/upload-flake-evidence\n"
        self.assertEqual([], checker.UPLOAD_RE.findall(text))

    def test_coverage_checker_requires_failure_aware_condition(self):
        checker = load_coverage_checker()
        disabled = (
            "      - name: upload\n"
            "        if: false\n"
            "        uses: ./.github/actions/upload-flake-evidence\n"
        )
        enabled = disabled.replace("if: false", "if: failure()")
        self.assertFalse(checker.upload_step_is_failure_aware(disabled))
        self.assertTrue(checker.upload_step_is_failure_aware(enabled))

    def test_coverage_checker_only_inspects_if_condition(self):
        checker = load_coverage_checker()
        step = (
            "      - name: upload\n"
            "        if: always()\n"
            "        uses: ./.github/actions/upload-flake-evidence\n"
            "        with:\n"
            "          source: steps.run_tests.outputs.status\n"
        )
        self.assertFalse(checker.upload_step_is_failure_aware(step))

    def test_coverage_checker_rejects_negated_failure(self):
        checker = load_coverage_checker()
        step = (
            "      - name: upload\n"
            "        if: ${{ ! failure() }}\n"
            "        uses: ./.github/actions/upload-flake-evidence\n"
        )
        self.assertFalse(checker.upload_step_is_failure_aware(step))

    def test_coverage_checker_accepts_list_item_if(self):
        checker = load_coverage_checker()
        step = (
            "      - if: failure()\n"
            "        uses: ./.github/actions/upload-flake-evidence\n"
        )
        self.assertTrue(checker.upload_step_is_failure_aware(step))

    def test_coverage_checker_accepts_multiline_failure_condition(self):
        checker = load_coverage_checker()
        step = (
            "      - name: upload\n"
            "        if: >-\n"
            "          ${{ failure() &&\n"
            "              env.RSYSLOG_UPLOAD_FAILURE_ARTIFACTS == '1' }}\n"
            "        uses: ./.github/actions/upload-flake-evidence\n"
        )
        self.assertTrue(checker.upload_step_is_failure_aware(step))

    def test_coverage_checker_requires_failed_step_status(self):
        checker = load_coverage_checker()
        template = (
            "      - name: upload\n"
            "        if: {}\n"
            "        uses: ./.github/actions/upload-flake-evidence\n"
        )
        self.assertTrue(
            checker.upload_step_is_failure_aware(
                template.format("steps.run_tests.outputs.status == 'failure'")
            )
        )
        self.assertTrue(
            checker.upload_step_is_failure_aware(
                template.format("steps.run_tests.outputs.status != 'success'")
            )
        )
        self.assertFalse(
            checker.upload_step_is_failure_aware(
                template.format("steps.run_tests.outputs.status != ''")
            )
        )

    def test_coverage_checker_includes_id_first_steps(self):
        checker = load_coverage_checker()
        job = (
            "  test:\n"
            "    steps:\n"
            "      - id: run_tests\n"
            "        run: make check\n"
            "      - if: failure()\n"
            "        uses: ./.github/actions/upload-flake-evidence\n"
        )
        steps = list(checker.step_blocks(job))
        self.assertEqual(2, len(steps))
        self.assertIn("make check", steps[0])
        self.assertIn("upload-flake-evidence", steps[1])

    def test_coverage_checker_parses_harvester_names(self):
        checker = load_coverage_checker()
        text = "    workflows:\n      - check\n      - daily focused tests\n    types: [completed]\n"
        self.assertEqual(
            {"check", "daily focused tests"}, checker.registered_workflow_names(text),
        )


if __name__ == "__main__":
    unittest.main()
