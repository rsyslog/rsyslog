#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Tests for the daily stable change detection (daily-build-inputs.py).

Intent: a scheduled Debian/Ubuntu daily stable run must skip build and
publication only when its build inputs equal those of the package that is
actually published for the same target.  The oracle is the decision that the
preflight computes from a real signed APT archive fixture, built with the
same debian-daily-stable.sh commands (generate-repo, manifest) the workflows
use and served over loopback HTTP, then read back with published-state:

- unchanged inputs                      -> skip
- unchanged inputs, signed metadata
  expiring within two days              -> build (metadata refresh)
- changed source, packaging or native   -> build, naming the changed part
- a newer run that failed / never got   -> build again (published record is
  published                                still the old one)
- empty archive prefix (all HTTP 404)   -> build as first publication
- archive unreachable, HTTP 500, wrong
  signing key, or index missing after a
  previous publication                  -> exit 3 (state unavailable), never
                                           "first publication"
- package without a build-input record,
  or a manifest that does not match the
  signed index                          -> build

A workflow coverage check makes sure every devtools/ or .github/ file the
shared APT workflow uses is either a recorded packaging input or explicitly
classified as not affecting the packages, and that the per-target callers
only pass parameters.
"""

import functools
import http.server
import json
import os
from pathlib import Path
import re
import shutil
import socketserver
import subprocess
import sys
import tempfile
import threading
import unittest

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
HELPER = HERE / "daily-build-inputs.py"
ARCHIVE = HERE / "debian-daily-stable.sh"
SUITE = "trixie"
TARGET = "debian/13"
BUILDER = "debian:trixie"
ARCHES = ("amd64", "arm64")
# The shared pipeline; the per-target callers only pass parameters.
WORKFLOWS = (".github/workflows/apt_daily_stable.yml",)
CALLERS = (".github/workflows/debian_daily_stable.yml",
           ".github/workflows/debian12_daily_stable.yml",
           ".github/workflows/ubuntu_daily_stable.yml",
           ".github/workflows/ubuntu2404_daily_stable.yml",
           ".github/workflows/ubuntu2204_daily_stable.yml")
POLICY = ".github/debian-daily-stable-13-policy.yml"

# Files used by the workflows that cannot change the built packages: test,
# publication, verification and reporting helpers.
NOT_PACKAGE_INPUTS = {
    ".github/actions/upload-flake-evidence",
    ".github/scripts",  # sparse checkout of the failure reporter
    ".github/scripts/report-daily-stable-failure.js",
    "devtools/ci-flake-phase.sh",
    "devtools/release/archive-publication.sh",
    "devtools/release/check-signing-key-expiry.sh",
    "devtools/release/daily-retention.py",  # filters indexes, not packages
    "devtools/release/package-feature-smoke.sh",
}

sys.path.insert(0, str(HERE))
import importlib.util  # noqa: E402

_spec = importlib.util.spec_from_file_location("daily_build_inputs", HELPER)
dbi = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(dbi)


def run(*args, env=None, check=True, cwd=None):
    result = subprocess.run([str(a) for a in args], capture_output=True, text=True,
                            env=env, cwd=cwd)
    if check and result.returncode:
        raise AssertionError(f"{args} failed ({result.returncode}):\n"
                             f"{result.stdout}\n{result.stderr}")
    return result


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, fault, **kwargs):
        self.fault = fault
        super().__init__(*args, **kwargs)

    def do_GET(self):
        if self.fault.get("status"):
            self.send_error(self.fault["status"])
            return
        super().do_GET()

    def log_message(self, *args):
        pass


class ArchiveFixture:
    """A signed APT archive with snapshot manifests, served over HTTP."""

    def __init__(self, root):
        self.root = Path(root)
        self.www = self.root / "www"
        self.www.mkdir(parents=True)
        self.gnupg = self.root / "gnupg"
        self.gnupg.mkdir(mode=0o700)
        self.env = dict(os.environ, GNUPGHOME=str(self.gnupg),
                        ARCHIVE_FETCH_ALLOW_HTTP="true", ARCHIVE_FETCH_RETRIES="0",
                        PACKAGE_REPOSITORY_ARCHITECTURES=" ".join(ARCHES))
        run("gpg", "--batch", "--pinentry-mode", "loopback", "--passphrase", "",
            "--quick-generate-key", "daily inputs test <test@example.invalid>",
            "rsa2048", "sign", "0", env=self.env)
        self.fingerprint = run("gpg", "--batch", "--list-secret-keys", "--with-colons",
                               env=self.env).stdout.split("fpr:::::::::")[1].split(":")[0]
        self.fault = {}
        handler = functools.partial(Handler, directory=str(self.www), fault=self.fault)
        self.server = socketserver.TCPServer(("127.0.0.1", 0), handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.url = f"http://127.0.0.1:{self.server.server_address[1]}"

    def close(self):
        self.server.shutdown()
        self.server.server_close()

    def publish(self, version, build_inputs, arches=ARCHES, manifest_hook=None,
                valid_seconds="604800"):
        """Publish rsyslog <version> like the publish job does."""
        upstream = version.split("-")[0]
        day = dbi.load_daily_version().version_date(upstream).isoformat()
        for arch in arches:
            artifacts = self.root / f"artifacts-{version}-{arch}"
            pkg = artifacts / "pkg"
            (pkg / "DEBIAN").mkdir(parents=True)
            (pkg / "DEBIAN" / "control").write_text(
                f"Package: rsyslog\nVersion: {version}\nArchitecture: {arch}\n"
                "Maintainer: rsyslog test <test@example.invalid>\n"
                "Description: synthetic daily inputs test package\n")
            run("dpkg-deb", "--build", pkg, artifacts / f"rsyslog_{version}_{arch}.deb")
            shutil.rmtree(pkg)
            env = dict(self.env, ARCHIVE_RELEASE_VALID_SECONDS=valid_seconds)
            if build_inputs is not None:
                inputs_file = self.root / "inputs.json"
                inputs_file.write_text(json.dumps(build_inputs))
                env["BUILD_INPUTS_FILE"] = str(inputs_file)
            run(ARCHIVE, "manifest", artifacts, version, SUITE, arch, "daily-stable",
                "debian", "13", env=env)
            run(ARCHIVE, "generate-repo", artifacts, self.www, SUITE, "main", arch, env=env)
            snapshot = self.www / "snapshots" / day / version / arch
            snapshot.mkdir(parents=True)
            manifest = json.loads((artifacts / "manifest.json").read_text())
            if manifest_hook:
                manifest_hook(manifest)
            (snapshot / "manifest.json").write_text(json.dumps(manifest))
        (self.www / "publication-status.json").write_text('{"run": 1}')

    def published_state(self, out, url=None):
        work = self.root / "work"
        return run(ARCHIVE, "published-state", url or self.url, work, SUITE, "main",
                   self.fingerprint, TARGET, out, *ARCHES, env=self.env, check=False)


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        self.source = self.tmp / "source"
        self.source.mkdir()
        run("git", "init", "-q", self.source)
        for rel, text in (("configure.ac", "AC_INIT([rsyslog],[8.2702.0.daily])\n"),
                          ("runtime/msg.c", "int x;\n"),
                          (".github/workflows/ci.yml", "a\n"),
                          ("AGENTS.md", "agents\n"),
                          ("doc/ai/notes.md", "notes\n"),
                          ("doc/AGENTS.md", "shipped in the dist tarball\n")):
            path = self.source / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        self.commit("initial")
        self.automation = self.tmp / "automation"
        for rel in (*dbi.PACKAGING_INPUTS, POLICY, WORKFLOWS[0],
                    *dbi.referenced_files(REPO, POLICY)):
            (self.automation / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(REPO / rel, self.automation / rel)

    def commit(self, message):
        run("git", "-C", self.source, "add", "-A")
        run("git", "-C", self.source, "-c", "user.name=t", "-c", "user.email=t@invalid",
            "commit", "-q", "-m", message)

    def change_source(self, rel, text="changed\n"):
        path = self.source / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        self.commit(f"change {rel}")

    def record(self, native="8.2510.0-2"):
        out = self.tmp / "current.json"
        run(sys.executable, HELPER, "record", "--target", TARGET, "--builder", BUILDER,
            "--source-dir", self.source, "--automation-dir", self.automation,
            "--packaging-file", POLICY, "--packaging-file", WORKFLOWS[0],
            "--native-version", native, "--output", out)
        return json.loads(out.read_text())


class RecordTest(Base):
    def test_record_is_stable_and_ignores_agent_and_ci_metadata(self):
        first = self.record()
        self.assertEqual(first, self.record())
        for rel in (".github/workflows/ci.yml", "AGENTS.md", "doc/ai/notes.md",
                    ".agent/skills/x/SKILL.md"):
            self.change_source(rel)
        second = self.record()
        self.assertEqual(first["fingerprint"], second["fingerprint"])
        self.assertNotEqual(first["source"]["commit"], second["source"]["commit"])

    def test_relevant_changes_change_the_fingerprint(self):
        base = self.record()
        self.change_source("doc/AGENTS.md")  # distributed, so relevant
        after_doc = self.record()
        self.assertNotEqual(base["fingerprint"], after_doc["fingerprint"])
        self.assertEqual(dbi.changed_components(after_doc, base), ["source"])

        (self.automation / POLICY).write_text("{}\n")
        after_policy = self.record()
        self.assertEqual(dbi.changed_components(after_policy, after_doc), ["packaging"])

        after_native = self.record(native="8.2510.0-2+deb13u1")
        self.assertEqual(dbi.changed_components(after_native, after_policy),
                         ["native_baseline"])

    def test_policy_referenced_patches_are_inputs(self):
        referenced = dbi.referenced_files(self.automation, POLICY)
        self.assertIn(".github/debian-patch-refreshes/dont-create-database.patch", referenced)
        base = self.record()
        patch = self.automation / ".github/debian-patch-refreshes/dont-create-database.patch"
        patch.write_text(patch.read_text() + "\n")
        self.assertEqual(dbi.changed_components(self.record(), base), ["packaging"])

    def test_epoch_is_not_part_of_the_native_version(self):
        self.assertEqual(self.record("1:8.2510.0-2")["fingerprint"],
                         self.record("8.2510.0-2")["fingerprint"])


class PublishedStateTest(Base):
    def setUp(self):
        super().setUp()
        self.archive = ArchiveFixture(self.tmp / "archive")
        self.addCleanup(self.archive.close)

    def decide(self, current):
        published = self.tmp / "published.json"
        result = self.archive.published_state(published)
        self.assertEqual(result.returncode, 0, result.stderr)
        current_file = self.tmp / "current-for-decide.json"
        current_file.write_text(json.dumps(current))
        out = run(sys.executable, HELPER, "decide", "--current", current_file,
                  "--published", published).stdout
        return json.loads(out)

    def test_unchanged_inputs_skip_build_and_publication(self):
        inputs = self.record()
        self.archive.publish("8.2612.21-1adiscon1", inputs)
        decision = self.decide(self.record())
        self.assertEqual(decision["decision"], "skip")
        self.assertEqual(decision["change_state"], "unchanged")
        self.assertIn("8.2612.21-1adiscon1", decision["reason"])

    def test_expiring_metadata_is_refreshed_with_unchanged_inputs(self):
        inputs = self.record()
        # Valid for one more hour only: within the two-day refresh window.
        self.archive.publish("8.2612.21-1adiscon1", inputs, valid_seconds="3600")
        decision = self.decide(inputs)
        self.assertEqual(decision["decision"], "build")
        self.assertEqual(decision["change_state"], "metadata-refresh")

    def test_refresh_window_boundary(self):
        published = {"state": "published", "valid_until": "2026-12-28T12:00:00+00:00",
                     "architectures": {"amd64": {"state": "recorded", "version": "v",
                                                 "build_inputs": {"fingerprint": "f"}}}}
        current = {"fingerprint": "f"}
        day = dbi.dt.datetime.fromisoformat
        self.assertEqual(dbi.decide(current, published, day("2026-12-26T11:59:00+00:00"))
                         ["change_state"], "unchanged")
        self.assertEqual(dbi.decide(current, published, day("2026-12-26T12:01:00+00:00"))
                         ["change_state"], "metadata-refresh")

    def test_newest_published_package_is_the_reference(self):
        old = self.record()
        self.archive.publish("8.2612.20-1adiscon1", old)
        self.change_source("runtime/msg.c")
        new = self.record()
        self.archive.publish("8.2612.21-1adiscon1", new)
        self.assertEqual(self.decide(new)["decision"], "skip")
        self.assertEqual(self.decide(old)["decision"], "build")

    def test_each_relevant_change_builds(self):
        inputs = self.record()
        self.archive.publish("8.2612.21-1adiscon1", inputs)
        self.change_source("runtime/msg.c")
        decision = self.decide(self.record())
        self.assertEqual(decision["decision"], "build")
        self.assertEqual(decision["change_state"], "changed")
        self.assertIn("source changed since 8.2612.21-1adiscon1", decision["reason"])
        decision = self.decide(self.record(native="8.2510.0-3"))
        self.assertIn("native_baseline", decision["reason"])

    def test_failed_or_unpublished_run_does_not_lose_the_change(self):
        published = self.record()
        self.archive.publish("8.2612.20-1adiscon1", published)
        self.change_source("runtime/msg.c")
        # Day 21: the run with the change fails before publication, so the
        # archive is untouched.  Day 22 sees the same inputs and must build.
        changed = self.record()
        self.assertEqual(self.decide(changed)["decision"], "build")
        self.assertEqual(self.decide(changed)["decision"], "build")

    def test_partial_publication_builds(self):
        self.archive.publish("8.2612.20-1adiscon1", self.record())
        self.change_source("runtime/msg.c")
        inputs = self.record()
        # Only amd64 reached the archive for the change; arm64 still serves
        # the old package, so the target as a whole is not up to date.
        self.archive.publish("8.2612.21-1adiscon1", inputs, arches=("amd64",))
        decision = self.decide(inputs)
        self.assertEqual(decision["decision"], "build")
        self.assertIn("arm64: source changed since 8.2612.20-1adiscon1", decision["reason"])
        self.assertNotIn("amd64", decision["reason"])

    def test_package_without_record_builds(self):
        self.archive.publish("8.2612.21-1adiscon1", None)
        decision = self.decide(self.record())
        self.assertEqual(decision["decision"], "build")
        self.assertEqual(decision["change_state"], "no-comparable-record")

    def test_manifest_not_matching_signed_index_is_not_trusted(self):
        inputs = self.record()

        def tamper(manifest):
            for entry in manifest["files"]:
                entry["sha256"] = "0" * 64
        self.archive.publish("8.2612.21-1adiscon1", inputs, manifest_hook=tamper)
        decision = self.decide(inputs)
        self.assertEqual(decision["decision"], "build")
        self.assertIn("does not match the signed index", decision["reason"])

    def test_first_publication_is_distinct_from_unavailable(self):
        decision = self.decide(self.record())
        self.assertEqual(decision["decision"], "build")
        self.assertEqual(decision["change_state"], "first-publication")

    def assert_unavailable(self, result):
        self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
        self.assertIn("published archive state unavailable", result.stderr)

    def test_server_error_is_unavailable(self):
        self.archive.publish("8.2612.21-1adiscon1", self.record())
        self.archive.fault["status"] = 500
        self.assert_unavailable(self.archive.published_state(self.tmp / "p.json"))
        # An empty prefix that answers 500 must not look like a first run.
        (self.archive.www / "publication-status.json").unlink()
        self.assert_unavailable(self.archive.published_state(self.tmp / "p.json"))

    def test_unreachable_archive_is_unavailable(self):
        self.archive.close()
        self.assert_unavailable(self.archive.published_state(self.tmp / "p.json"))

    def test_missing_index_after_publication_is_unavailable(self):
        self.archive.publish("8.2612.21-1adiscon1", self.record())
        shutil.rmtree(self.archive.www / "dists")
        self.assert_unavailable(self.archive.published_state(self.tmp / "p.json"))
        (self.archive.www / "rsyslog-archive-keyring.asc").unlink()
        self.assert_unavailable(self.archive.published_state(self.tmp / "p.json"))

    def test_wrong_signing_key_is_unavailable(self):
        self.archive.publish("8.2612.21-1adiscon1", self.record())
        self.archive.fingerprint = "0" * 40
        self.assert_unavailable(self.archive.published_state(self.tmp / "p.json"))

    def test_manifest_server_error_is_unavailable(self):
        self.archive.publish("8.2612.21-1adiscon1", self.record())
        published = self.tmp / "p.json"
        work = self.tmp / "work"
        # Indexes readable, snapshot manifest answers 500.
        run(ARCHIVE, "published-state", self.archive.url, work, SUITE, "main",
            self.archive.fingerprint, TARGET, published, *ARCHES, env=self.archive.env)
        self.archive.fault["status"] = 500
        result = run(sys.executable, HELPER, "published", "--indexes-dir",
                     work / "repo" / "dists" / SUITE, "--repo-url", self.archive.url,
                     "--component", "main", "--target", TARGET, "--arch", "amd64",
                     "--arch", "arm64", "--output", published,
                     env=self.archive.env, check=False)
        self.assertEqual(result.returncode, 3, result.stderr)


class WorkflowCoverageTest(unittest.TestCase):
    def test_workflow_files_are_classified(self):
        packaging = set(dbi.PACKAGING_INPUTS)
        for workflow in WORKFLOWS:
            text = (REPO / workflow).read_text()
            used = set(re.findall(r"(?<![\w/])((?:devtools|\.github)/[A-Za-z0-9_./-]+)", text))
            env = dict(re.findall(r"^  ([A-Z_]+): (.+)$", text, re.MULTILINE))
            used |= {value for value in env.values()
                     if value.startswith((".github/", "devtools/"))}
            used.discard(workflow)
            unclassified = used - packaging - NOT_PACKAGE_INPUTS
            self.assertFalse(unclassified, f"{workflow}: classify {sorted(unclassified)}")
            self.assertEqual(env.get("PACKAGE_WORKFLOW_FILE"), workflow)
            self.assertEqual(env.get("DEBIAN_CI_POLICY_FILE"), "${{ inputs.policy_file }}")
            # The recorded builder must be the image preflight and build use.
            images = {image.split(" #")[0].strip()
                      for image in re.findall(r"^      image: (.+)$", text, re.MULTILINE)}
            self.assertEqual(images, {env.get("PACKAGE_BUILDER_IMAGE")}, workflow)
        for caller in CALLERS:
            text = (REPO / caller).read_text()
            # A caller only passes parameters: it must not run its own steps,
            # which would escape the recorded packaging inputs.
            self.assertNotIn("steps:", text, caller)
            self.assertIn("uses: ./.github/workflows/apt_daily_stable.yml", text, caller)
            image = re.search(r"^      builder_image: '([^']+)'$", text, re.MULTILINE)
            self.assertIsNotNone(image, caller)
            self.assertRegex(image.group(1), r"^[a-z0-9./-]+:[A-Za-z0-9._-]+$", caller)
            policy = re.search(r"^      policy_file: (\S+)$", text, re.MULTILINE)
            self.assertIsNotNone(policy, caller)
            self.assertTrue((REPO / policy.group(1)).is_file(), caller)
        for policy in (POLICY, ".github/debian-daily-stable-12-policy.yml",
                       ".github/ubuntu-daily-stable-26.04-policy.yml",
                       ".github/ubuntu-daily-stable-24.04-policy.yml",
                       ".github/ubuntu-daily-stable-22.04-policy.yml"):
            data = json.loads((REPO / policy).read_text())
            for entry in data.get("patch_refreshes", []):
                rel = (Path(policy).parent / entry["replacement"]).as_posix()
                self.assertIn(rel, dbi.referenced_files(REPO, policy))
        helper = (REPO / ".github/scripts/debian_package_build.sh").read_text()
        for rel in re.findall(r"devtools/release/[A-Za-z0-9_.-]+", helper):
            self.assertIn(rel, packaging)


if __name__ == "__main__":
    unittest.main()
