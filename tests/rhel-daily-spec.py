#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Unit coverage for changes to native RHEL spec ownership."""
import runpy
import unittest
from pathlib import Path


LOADER = Path(__file__).resolve().parents[1] / "devtools/release/rhel-daily-spec.py"
rewrite = runpy.run_path(str(LOADER))["rewrite"]
SPEC = """Name: rsyslog
Version: 8.2412.0
Release: 5%{?dist}
Source0: https://example.invalid/src/%{name}-%{version}.tar.gz
Source1: vendor.service
Patch1: vendor.patch
BuildRequires: autoconf
%description
Base.
%package gssapi
Summary: native GSSAPI support
%description gssapi
GSSAPI support.
%files
%{_sbindir}/rsyslogd
%files gssapi
%defattr(-,root,root)
# Native manifest
%{_libdir}/rsyslog/imgssapi.so
%changelog
"""
MODULE = "%{_libdir}/rsyslog/lmnsd_gssapi.so"


class NativeSpecTests(unittest.TestCase):
    def test_calendar_version_keeps_native_policy(self):
        for major in [8, 9, 10]:
            with self.subTest(major=major):
                spec = SPEC.replace("5%{?dist}", f"5.el{major}")
                result = rewrite(spec, "8.2612.9", "1001")
                self.assertIn("Version: 8.2612.9\nRelease: 1001%{?dist}", result)
                self.assertIn("Source0: %{name}-%{version}.tar.gz", result)
                self.assertIn("Source1: vendor.service\nPatch1: vendor.patch", result)
                self.assertIn("BuildRequires: autoconf", result)
                self.assertIn(f"%defattr(-,root,root)\n# Native manifest\n{MODULE}", result)
                self.assertEqual(rewrite(result, "8.2612.9", "1001"), result)

    def test_no_new_gssapi_subpackage_if_not_native(self):
        spec = SPEC.replace("%files gssapi", "%files unrelated")
        self.assertNotIn(MODULE, rewrite(spec, "8.2612.9", "1001"))

    def test_wrong_owner_rejected(self):
        spec = SPEC.replace("%files\n", f"%files\n{MODULE}\n")
        with self.assertRaisesRegex(ValueError, "assigned outside"):
            rewrite(spec, "8.2612.9", "1001")

    def test_duplicate_version_rejected(self):
        with self.assertRaisesRegex(ValueError, "exactly one Version"):
            rewrite(SPEC + "\nVersion: 1\n", "8.2612.9", "1001")

    def test_missing_source_rejected(self):
        with self.assertRaisesRegex(ValueError, "exactly one upstream source"):
            rewrite(SPEC.replace("Source0:", "Source2:"), "8.2612.9", "1001")

    def test_noncalendar_version_rejected(self):
        with self.assertRaisesRegex(ValueError, "invalid Daily Stable version"):
            rewrite(SPEC, "8.2612.09", "1001")


if __name__ == "__main__":
    unittest.main()
