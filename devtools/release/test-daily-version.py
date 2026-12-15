#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


HELPER = Path(__file__).with_name("daily-version.py")
AC = """AC_INIT([rsyslog],[8.2702.0.daily],[rsyslog@lists.adiscon.com])
AC_DEFINE(VERSION_YEAR,  27, [year])   # UPDATE on release
AC_DEFINE(VERSION_MONTH,  2, [month])  # UPDATE on release
"""


class DailyVersionTest(unittest.TestCase):
    def cli(self, *args, succeeds=True):
        result = subprocess.run(
            [sys.executable, str(HELPER), *map(str, args)],
            capture_output=True, text=True,
        )
        self.assertEqual(result.returncode == 0, succeeds, result.stderr)
        return result.stdout.strip()

    def test_calendar_versions(self):
        for day in (*range(1, 11), 24, 31):
            with self.subTest(day=day):
                self.assertEqual(self.cli("version", f"2026-12-{day:02d}"), f"8.2612.{day}")
        for date, expected in (
            ("2027-01-01", "8.2701.1"),
            ("2028-02-29", "8.2802.29"),
            ("2009-01-01", "8.0901.1"),
        ):
            self.assertEqual(self.cli("version", date), expected)

    def test_same_day_revisions_are_ordered_and_distinct(self):
        revisions = [
            int(self.cli("revision", run, attempt))
            for run, attempt in ((1, 1), (1, 999), (2, 1), (2, 2), (999999, 999))
        ]
        self.assertEqual(revisions, sorted(set(revisions)))
        self.assertEqual(revisions[-1], 999999999)
        for run, attempt in (("01", 1), (0, 1), (1000000, 1), (1, 0), (1, 1000), (1, "x")):
            self.cli("revision", run, attempt, succeeds=False)

    def test_invalid_dates(self):
        for date in ("2026-12-1", "20261201", "2026-02-29", "2026-04-31",
                     "2026-12-00", "2100-01-01"):
            self.cli("version", date, succeeds=False)

    def test_stamp_is_atomic_and_idempotent(self):
        with tempfile.TemporaryDirectory() as directory:
            p = Path(directory) / "configure.ac"
            p.write_bytes(AC.replace("\n", "\r\n").encode())
            self.cli("stamp-configure", "8.2612.24", p)
            stamped = p.read_bytes()
            self.assertEqual(stamped.count(b"\r\n"), 3)
            self.assertIn(b"AC_INIT([rsyslog],[8.2612.24]", stamped)
            self.assertIn(b"VERSION_YEAR,  26,", stamped)
            self.assertIn(b"VERSION_MONTH,  12,", stamped)
            self.cli("stamp-configure", "8.2612.24", p)
            self.assertEqual(p.read_bytes(), stamped)
            for version in ("8.2612.01", "v8.2612.1", "8.2602.29"):
                self.cli("stamp-configure", version, p, succeeds=False)
                self.assertEqual(p.read_bytes(), stamped)
            for incomplete in (AC + AC, AC.splitlines()[0]):
                p.write_text(incomplete)
                self.cli("stamp-configure", "8.2612.24", p, succeeds=False)
                self.assertEqual(p.read_text(), incomplete)

    def test_real_debian_order_and_conflicts(self):
        dec7 = "8.2612.0+daily20261207.140.1+gitba288a7d677b-1adiscon1"
        dec8 = "8.2612.1+daily20261208.154.1+gite5572218e97e-1adiscon1"
        ppa = "8.2612.0-20261202230302-0adiscon1noble"
        self.cli("check-deb-upgrade", "8.2612.8-1adiscon1", dec7, dec8, ppa)
        self.cli("check-deb-upgrade", "8.2701.1-1adiscon1", "8.2612.31-1adiscon1")
        self.cli("check-deb-upgrade", "8.2612.9-1adiscon1", "8.2612.09-1adiscon1",
                 succeeds=False)
        self.cli("check-deb-upgrade", "8.2612.24-1adiscon1",
                 "8.2702.0+daily20261209.1.1+git478da0ef263a-1adiscon1", succeeds=False)


if __name__ == "__main__":
    unittest.main()
