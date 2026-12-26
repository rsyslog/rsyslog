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
"""Tests for daily-stable retention and host-side archive garbage collection.

What is tested:
  * daily-retention.py keeps the newest version, the last 7 days and the
    Tuesday state of every Tuesday of the last 4 months (a Tuesday without a
    build keeps the version current on that day), and never touches
    packages from other sources or non-daily versions (8.YYMM.0);
  * its APT, RPM and APK index filters drop exactly the expired rsyslog
    versions and are no-ops unless ARCHIVE_RETENTION=daily-stable;
  * archive-prune.py deletes only files no current index references, only
    after the grace period measured from the first run that saw them
    unreferenced, never metadata, never outside daily-stable prefixes, and
    deletes nothing in a prefix whose index does not match its checksums;
  * both reject repository XML that carries a DTD (entity expansion).

The oracle is the exact set of kept versions or remaining files.  Time is
injected (ARCHIVE_RETENTION_TODAY, file mtimes, --grace-hours 0 versus a
large grace), so no test waits.  The RPM filter test needs createrepo_c,
mergerepo_c and rpmbuild and is skipped without them.
"""

import datetime as dt
import gzip
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import textwrap
import time
import unittest

HERE = Path(__file__).resolve().parent
RETENTION = HERE / "daily-retention.py"
PRUNE = HERE / "archive-prune.py"


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


ret = load("daily_retention", RETENTION)
prune = load("archive_prune", PRUNE)


def run(*args, env=None, check=True):
    full_env = dict(os.environ)
    full_env.pop("ARCHIVE_RETENTION", None)
    full_env.update(env or {})
    result = subprocess.run([sys.executable, *map(str, args)], env=full_env,
                            capture_output=True, text=True)
    if check and result.returncode != 0:
        raise AssertionError(f"{args} failed ({result.returncode}):\n"
                             f"{result.stdout}{result.stderr}")
    return result


def dailies(first, last):
    day = dt.date.fromisoformat(first)
    end = dt.date.fromisoformat(last)
    result = []
    while day <= end:
        result.append(f"8.{day.year % 100:02d}{day.month:02d}.{day.day}")
        day += dt.timedelta(days=1)
    return result


class RuleTest(unittest.TestCase):
    def test_recent_tuesdays_and_newest(self):
        # Saturday 2026-12-26.  Recent window: 2026-12-20 .. 26.
        keep = ret.keep_versions(dailies("2026-07-01", "2026-12-26"), dt.date(2026, 12, 26))
        tuesdays = {"8.2612.22", "8.2612.15", "8.2612.8", "8.2612.1", "8.2611.24",
                    "8.2611.17", "8.2611.10", "8.2611.3", "8.2610.27", "8.2610.20",
                    "8.2610.13", "8.2610.6", "8.2609.29", "8.2609.22", "8.2609.15",
                    "8.2609.8", "8.2609.1"}
        self.assertEqual(keep, tuesdays | set(dailies("2026-12-20", "2026-12-26")))

    def test_tuesday_without_build_keeps_previous_state(self):
        versions = ["8.2612.10", "8.2612.14", "8.2612.17"]  # no build on Tue 15th
        keep = ret.keep_versions(versions, dt.date(2027, 1, 20))
        self.assertEqual(keep, {"8.2612.14", "8.2612.17"})

    def test_newest_kept_even_when_old(self):
        keep = ret.keep_versions(["8.2601.5", "8.2601.6"], dt.date(2027, 1, 1))
        self.assertEqual(keep, {"8.2601.6"})

    def test_non_daily_versions_are_not_subject(self):
        self.assertEqual(ret.keep_versions(["8.2612.0", "1.2609.0", "0.1.11"],
                                           dt.date(2027, 6, 1)), set())

    def test_xml_with_dtd_is_rejected(self):
        bomb = b'<?xml version="1.0"?><!DOCTYPE m [<!ENTITY a "x">]><m>&a;</m>'
        for module in (ret, prune):
            with self.assertRaises(ValueError):
                module.parse_xml(bomb)

    def test_month_arithmetic_clamps(self):
        self.assertEqual(ret.months_before(dt.date(2027, 6, 30), 4), dt.date(2027, 2, 28))


PKG = textwrap.dedent("""\
    Package: {name}
    {source}Version: {version}
    Architecture: amd64
    Filename: pool/main/{letter}/{src}/{name}_{version}_amd64.deb
    Size: 1
    SHA256: {sha}
    Description: test
     continued line
    """)


def packages_text(entries):
    parts = []
    for name, src, version in entries:
        source = f"Source: {src}\n" if src != name else ""
        parts.append(PKG.format(name=name, source=source, version=version, src=src,
                                letter=src[0], sha="0" * 64))
    return "\n".join(parts)


class Deb822FilterTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        self.index = self.tmp / "Packages"
        self.index.write_text(packages_text([
            ("rsyslog", "rsyslog", "8.2612.10-1adiscon1"),
            ("rsyslog-kafka", "rsyslog", "8.2612.10-1adiscon1"),
            ("rsyslog", "rsyslog", "8.2612.25-1adiscon1"),
            ("librelp0", "librelp", "2.0.1-1adiscon1"),
            ("rsyslog", "rsyslog", "8.2612.0-1"),
        ]))

    def test_disabled_without_env(self):
        before = self.index.read_text()
        run(RETENTION, "filter-deb822", "binary", self.index,
            env={"ARCHIVE_RETENTION_TODAY": "2026-12-26"})
        self.assertEqual(self.index.read_text(), before)

    def test_drops_only_expired_rsyslog(self):
        # 8.2612.25 is the newest version; 8.2612.10 is neither recent nor
        # the state of a Tuesday after 2027-02-01.
        result = run(RETENTION, "filter-deb822", "binary", self.index,
                     env={"ARCHIVE_RETENTION": "daily-stable",
                          "ARCHIVE_RETENTION_TODAY": "2027-06-01"})
        self.assertIn("drop rsyslog 8.2612.10", result.stderr)
        text = self.index.read_text()
        self.assertNotIn("8.2612.10", text)
        self.assertIn("Version: 8.2612.25-1adiscon1", text)
        self.assertIn("Package: librelp0", text)
        self.assertIn("Version: 8.2612.0-1", text)
        self.assertIn(" continued line", text)
        self.assertTrue(text.endswith("\n\n"))

    def test_unknown_mode_fails(self):
        result = run(RETENTION, "filter-deb822", "binary", self.index,
                     env={"ARCHIVE_RETENTION": "everything"}, check=False)
        self.assertNotEqual(result.returncode, 0)


def apk_tar(text):
    data = io.BytesIO()
    with tarfile.open(fileobj=data, mode="w", format=tarfile.USTAR_FORMAT) as archive:
        for name, content in (("DESCRIPTION", b"test"), ("APKINDEX", text.encode())):
            info = tarfile.TarInfo(name)
            info.size = len(content)
            archive.addfile(info, io.BytesIO(content))
    return gzip.compress(data.getvalue())


APK_STANZA = "C:Q1abc=\nP:{name}\nV:{version}\nA:x86_64\no:{origin}\n"


class ApkFilterTest(unittest.TestCase):
    def test_filter_apkindex(self):
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp)
        index = tmp / "APKINDEX.tar.gz"
        stanzas = [APK_STANZA.format(name=n, version=v, origin=o) for n, v, o in (
            ("rsyslog", "8.2612.10-r1001", "rsyslog"),
            ("rsyslog-tls", "8.2612.10-r1001", "rsyslog"),
            ("rsyslog", "8.2612.25-r3001", "rsyslog"),
            ("librelp", "2.0.1-r0", "librelp"))]
        index.write_bytes(apk_tar("\n".join(stanzas) + "\n"))
        run(RETENTION, "filter-apkindex", index,
            env={"ARCHIVE_RETENTION": "daily-stable", "ARCHIVE_RETENTION_TODAY": "2027-06-01"})
        with tarfile.open(index) as archive:
            self.assertEqual(archive.getnames(), ["DESCRIPTION", "APKINDEX"])
            text = archive.extractfile("APKINDEX").read().decode()
        self.assertNotIn("8.2612.10", text)
        self.assertIn("V:8.2612.25-r3001", text)
        self.assertIn("P:librelp", text)


def have(*tools):
    return all(shutil.which(tool) for tool in tools)


@unittest.skipUnless(have("createrepo_c", "mergerepo_c", "rpmbuild"), "RPM tools missing")
class RpmFilterTest(unittest.TestCase):
    def build(self, top, name, version):
        top.mkdir(parents=True, exist_ok=True)
        spec = top / f"{name}.spec"
        spec.write_text(textwrap.dedent(f"""\
            Name: {name}
            Version: {version}
            Release: 1
            Summary: t
            License: Apache-2.0
            BuildArch: noarch
            %description
            t
            %files
            """))
        subprocess.run(["rpmbuild", "--define", f"_topdir {top}", "-bb", str(spec)],
                       check=True, capture_output=True)

    def test_filter_previous_generation(self):
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp)
        top = tmp / "top"
        for name, version in (("rsyslog", "8.2612.10"), ("rsyslog", "8.2612.25"),
                              ("rsyslog", "8.2612.26"), ("libestr", "0.1.11")):
            self.build(top, name, version)
        previous, new, merged = tmp / "previous", tmp / "new", tmp / "merged"
        for repo in (previous, new):
            (repo / "Packages").mkdir(parents=True)
        for rpm in (top / "RPMS" / "noarch").glob("*.rpm"):
            target = new if "8.2612.26" in rpm.name else previous
            shutil.copy(rpm, target / "Packages")
        for repo in (previous, new):
            subprocess.run(["createrepo_c", "--quiet", str(repo)], check=True)
        # The new build 8.2612.26 is the newest version; the previous
        # generation's 8.2612.10 and 8.2612.25 have expired by then.
        run(RETENTION, "filter-rpm-repodata", previous, new,
            env={"ARCHIVE_RETENTION": "daily-stable", "ARCHIVE_RETENTION_TODAY": "2027-06-01"})
        subprocess.run(["mergerepo_c", "--all", "--omit-baseurl",
                        "--repo", f"file://{previous}", "--repo", f"file://{new}",
                        "--outputdir", str(merged)], check=True, capture_output=True)
        primary = next((merged / "repodata").glob("*-primary.xml*"))
        text = ret.decompress(primary.name, primary.read_bytes()).decode()
        self.assertNotIn('ver="8.2612.10"', text)
        self.assertNotIn('ver="8.2612.25"', text)
        self.assertIn('ver="8.2612.26"', text)
        self.assertIn("<name>libestr</name>", text)
        for kind in ("filelists", "other"):
            path = next((merged / "repodata").glob(f"*-{kind}.xml*"))
            self.assertIn('packages="2"', ret.decompress(path.name, path.read_bytes()).decode())


def sha(data):
    return hashlib.sha256(data).hexdigest()


class PruneTest(unittest.TestCase):
    """Fixture archive with one APT, one RPM, one APK and one libs prefix."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        old = time.time() - 30 * 86400
        self.old = old

        apt = self.root / "apt/daily-stable/debian/13"
        self.apt = apt
        pool = apt / "pool/main/r/rsyslog"
        pool.mkdir(parents=True)
        for version in ("8.2612.10-1adiscon1", "8.2612.25-1adiscon1"):
            (pool / f"rsyslog_{version}_amd64.deb").write_bytes(b"deb")
        packages = packages_text([("rsyslog", "rsyslog", "8.2612.25-1adiscon1")]).encode()
        binary = apt / "dists/trixie/main/binary-amd64"
        (binary / "by-hash/SHA256").mkdir(parents=True)
        (binary / "Packages").write_bytes(packages)
        (binary / "by-hash/SHA256" / sha(packages)).write_bytes(packages)
        (binary / "by-hash/SHA256" / ("1" * 64)).write_bytes(b"old index")
        (apt / "dists/trixie/InRelease").write_text(
            "-----BEGIN PGP SIGNED MESSAGE-----\nHash: SHA512\n\n"
            "Suite: trixie\nSHA256:\n"
            f" {sha(packages)} {len(packages)} main/binary-amd64/Packages\n"
            "\n-----BEGIN PGP SIGNATURE-----\nx\n-----END PGP SIGNATURE-----\n")
        for version in ("8.2612.10-1adiscon1", "8.2612.25-1adiscon1"):
            snap = apt / f"snapshots/2026-12-{version.split('.')[2].split('-')[0]}/{version}/amd64"
            snap.mkdir(parents=True)
            (snap / "manifest.json").write_text("{}")
        (apt / "rsyslog-archive-keyring.asc").write_text("key")
        (apt / "publication-status.json").write_text("{}")

        rpm = self.root / "rpm/daily-stable/el/10"
        self.rpm = rpm
        sub = rpm / "x86_64"
        (sub / "Packages").mkdir(parents=True)
        (sub / "repodata").mkdir()
        for version in ("8.2612.10-1.el10", "8.2612.25-1.el10"):
            (sub / f"Packages/rsyslog-{version}.x86_64.rpm").write_bytes(b"rpm")
        primary = gzip.compress(textwrap.dedent("""\
            <?xml version="1.0" encoding="UTF-8"?>
            <metadata xmlns="http://linux.duke.edu/metadata/common" packages="1">
            <package type="rpm"><name>rsyslog</name>
            <version epoch="0" ver="8.2612.25" rel="1.el10"/>
            <location href="Packages/rsyslog-8.2612.25-1.el10.x86_64.rpm"/></package>
            </metadata>
            """).encode(), mtime=0)
        primary_name = f"repodata/{sha(primary)}-primary.xml.gz"
        (sub / primary_name).write_bytes(primary)
        (sub / f"repodata/{'2' * 64}-primary.xml.gz").write_bytes(b"old generation")
        (sub / "repodata/repomd.xml").write_text(textwrap.dedent(f"""\
            <?xml version="1.0" encoding="UTF-8"?>
            <repomd xmlns="http://linux.duke.edu/metadata/repo">
            <data type="primary"><checksum type="sha256">{sha(primary)}</checksum>
            <location href="{primary_name}"/></data></repomd>
            """))
        (sub / "repodata/repomd.xml.asc").write_text("sig")
        (rpm / "publication-status.json").write_text("{}")

        apk = self.root / "apk/daily-stable/alpine/3.25"
        self.apk = apk
        (apk / "x86_64").mkdir(parents=True)
        for version in ("8.2612.10-r1", "8.2612.25-r3"):
            (apk / f"x86_64/rsyslog-{version}.apk").write_bytes(b"apk")
        (apk / "x86_64/APKINDEX.tar.gz").write_bytes(apk_tar(APK_STANZA.format(
            name="rsyslog", version="8.2612.25-r3", origin="rsyslog")))
        (apk / "publication-status.json").write_text("{}")

        libs = self.root / "rpm/libs/el/8"
        (libs / "x86_64/Packages").mkdir(parents=True)
        (libs / "x86_64/Packages/orphan.rpm").write_bytes(b"x")
        (libs / "publication-status.json").write_text("{}")

        for path in self.root.rglob("*"):
            os.utime(path, (old, old))
        self.state = self.root.parent / f"{self.root.name}.state.json"
        self.addCleanup(lambda: self.state.unlink(missing_ok=True))

    def prune(self, *extra):
        return run(PRUNE, "--state", self.state, "--settle-minutes", "0", *extra, self.root,
                   check=False)

    def garbage(self):
        return [
            self.apt / "pool/main/r/rsyslog/rsyslog_8.2612.10-1adiscon1_amd64.deb",
            self.apt / f"dists/trixie/main/binary-amd64/by-hash/SHA256/{'1' * 64}",
            self.apt / "snapshots/2026-12-10",
            self.rpm / "x86_64/Packages/rsyslog-8.2612.10-1.el10.x86_64.rpm",
            self.rpm / f"x86_64/repodata/{'2' * 64}-primary.xml.gz",
            self.apk / "x86_64/rsyslog-8.2612.10-r1.apk",
        ]

    def kept(self):
        return [
            self.apt / "pool/main/r/rsyslog/rsyslog_8.2612.25-1adiscon1_amd64.deb",
            self.apt / "dists/trixie/InRelease",
            self.apt / "dists/trixie/main/binary-amd64/Packages",
            self.apt / "snapshots/2026-12-25/8.2612.25-1adiscon1/amd64/manifest.json",
            self.apt / "rsyslog-archive-keyring.asc",
            self.rpm / "x86_64/Packages/rsyslog-8.2612.25-1.el10.x86_64.rpm",
            self.rpm / "x86_64/repodata/repomd.xml.asc",
            self.apk / "x86_64/rsyslog-8.2612.25-r3.apk",
            self.apk / "x86_64/APKINDEX.tar.gz",
            self.root / "rpm/libs/el/8/x86_64/Packages/orphan.rpm",
        ]

    def test_dry_run_lists_and_deletes_nothing(self):
        result = run(PRUNE, "--dry-run", "--settle-minutes", "0", self.root)
        self.assertIn("would delete snapshots/2026-12-10/8.2612.10-1adiscon1", result.stdout)
        self.assertNotIn("libs", result.stdout)
        for path in self.garbage() + self.kept():
            self.assertTrue(path.exists(), path)
        self.assertFalse(self.state.exists())

    def test_grace_is_counted_from_first_sighting(self):
        first = self.prune("--grace-hours", "1")
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        for path in self.garbage():
            self.assertTrue(path.exists(), path)
        recorded = json.loads(self.state.read_text())
        self.assertEqual(len(recorded), len(self.garbage()))
        # Pretend the first sighting was two hours ago.
        self.state.write_text(json.dumps({k: v - 7200 for k, v in recorded.items()}))
        second = self.prune("--grace-hours", "1")
        self.assertEqual(second.returncode, 0, second.stdout + second.stderr)
        for path in self.garbage():
            self.assertFalse(path.exists(), path)
        for path in self.kept():
            self.assertTrue(path.exists(), path)
        self.assertEqual(json.loads(self.state.read_text()), {})

    def test_young_files_are_kept(self):
        young = self.apk / "x86_64/rsyslog-8.2612.26-r4.apk"
        young.write_bytes(b"being published")  # mtime: now
        self.prune("--grace-hours", "1")
        recorded = json.loads(self.state.read_text())
        self.state.write_text(json.dumps({k: v - 7200 for k, v in recorded.items()}))
        self.prune("--grace-hours", "1")
        self.assertTrue(young.exists())
        self.assertFalse(self.garbage()[-1].exists())

    def test_inconsistent_prefix_is_skipped(self):
        packages = self.apt / "dists/trixie/main/binary-amd64/Packages"
        packages.write_text(packages.read_text() + "\n")
        result = self.prune("--grace-hours", "0")
        self.assertEqual(result.returncode, 2)
        self.assertIn("apt/daily-stable/debian/13: SKIPPED", result.stdout)
        self.assertTrue(self.garbage()[0].exists())
        self.assertFalse(self.garbage()[3].exists())  # other prefixes still collected

    def test_missing_listed_index_skips_prefix(self):
        # InRelease also lists an arm64 index that is not on disk: the arm64
        # packages must not be treated as unreferenced.
        inrelease = self.apt / "dists/trixie/InRelease"
        text = inrelease.read_text().replace(
            "\n\n-----BEGIN PGP SIGNATURE",
            f"\n {'3' * 64} 10 main/binary-arm64/Packages.xz\n\n-----BEGIN PGP SIGNATURE")
        inrelease.write_text(text)
        result = self.prune("--grace-hours", "0")
        self.assertEqual(result.returncode, 2, result.stdout)
        self.assertIn("listed index missing", result.stdout)
        self.assertTrue(self.garbage()[0].exists())

    def test_recent_publication_is_skipped(self):
        os.utime(self.rpm / "publication-status.json")
        run(PRUNE, "--state", self.state, "--grace-hours", "0", self.root)
        self.assertTrue(self.garbage()[3].exists())


if __name__ == "__main__":
    unittest.main()
