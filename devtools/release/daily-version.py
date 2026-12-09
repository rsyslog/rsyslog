#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Derive the calendar version and stamp an explicit rsyslog source tree."""

import argparse
import datetime as dt
import os
from pathlib import Path
import re
import subprocess
import tempfile


def parse_date(value):
    day = dt.date.fromisoformat(value)
    if value != day.isoformat() or not 2000 <= day.year <= 2099:
        raise ValueError("build date must be YYYY-MM-DD in 2000–2099")
    return day


def version_for(day):
    return f"8.{day.year % 100:02d}{day.month:02d}.{day.day}"


def version_date(version):
    match = re.fullmatch(r"8\.([0-9]{2})([0-9]{2})\.([1-9][0-9]?)", version)
    if not match:
        raise ValueError("expected canonical 8.YYMM.D (no leading zero on the day)")
    year, month, day = map(int, match.groups())
    return dt.date(2000 + year, month, day)


def replace_once(text, pattern, replacement, field):
    result, count = re.subn(pattern, replacement, text, flags=re.MULTILINE)
    if count != 1:
        raise ValueError(f"expected exactly one {field} in configure.ac, found {count}")
    return result


def stamp_configure(path, version):
    day = version_date(version)
    if path.is_symlink() or not path.is_file():
        raise ValueError("configure.ac must be a regular file")
    original = path.read_bytes().decode("utf-8")
    fields = (
        (r"^(AC_INIT\(\[rsyslog\],\[)[^\]\r\n]+(\],)", version, "rsyslog AC_INIT"),
        (r"^(AC_DEFINE\(VERSION_YEAR,\s*)[0-9]+(,)", day.year % 100, "VERSION_YEAR"),
        (r"^(AC_DEFINE\(VERSION_MONTH,\s*)[0-9]+(,)", day.month, "VERSION_MONTH"),
    )
    result = original
    for pattern, value, field in fields:
        result = replace_once(
            result, pattern, lambda m: f"{m[1]}{value}{m[2]}", field
        )
    if result == original:
        return
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        target = Path(tmp.name)
        try:
            tmp.write(result.encode("utf-8"))
            tmp.close()
            target.chmod(path.stat().st_mode & 0o777)
            os.replace(target, path)
        finally:
            target.unlink(missing_ok=True)


def package_revision(run, attempt):
    # The source version stays calendar-based. Package-manager revisions
    # distinguish builds and reruns on the same day without overwriting artifacts.
    if not re.fullmatch(r"[1-9][0-9]{0,5}", run):
        raise ValueError("expected a workflow run number between 1 and 999999")
    if not re.fullmatch(r"[1-9][0-9]{0,2}", attempt):
        raise ValueError("expected a workflow attempt between 1 and 999")
    return int(run) * 1000 + int(attempt)


def check_deb_upgrade(candidate, installed):
    for baseline in installed:
        for version in (candidate, baseline):
            subprocess.run(["dpkg", "--validate-version", version], check=True)
        result = subprocess.run(["dpkg", "--compare-versions", candidate, "gt", baseline])
        if result.returncode:
            raise ValueError(f"{candidate} is not strictly newer than {baseline}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    date = commands.add_parser("version", help="print the upstream version for a build date")
    date.add_argument("build_date")
    revision = commands.add_parser("revision", help="print a same-day package revision")
    revision.add_argument("run_number")
    revision.add_argument("run_attempt")
    stamp = commands.add_parser("stamp-configure", help="update only the specified configure.ac")
    stamp.add_argument("version", help="canonical upstream version (without a Git tag's v)")
    stamp.add_argument("configure_ac", type=Path)
    upgrade = commands.add_parser("check-deb-upgrade", help="require strict dpkg version increase")
    upgrade.add_argument("candidate")
    upgrade.add_argument("installed", nargs="+")
    args = parser.parse_args()
    try:
        if args.command == "version":
            print(version_for(parse_date(args.build_date)))
        elif args.command == "revision":
            print(package_revision(args.run_number, args.run_attempt))
        elif args.command == "stamp-configure":
            stamp_configure(args.configure_ac, args.version)
        else:
            check_deb_upgrade(args.candidate, args.installed)
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        parser.exit(1, f"ERROR: {error}\n")


if __name__ == "__main__":
    main()
