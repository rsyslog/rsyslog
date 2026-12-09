#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Retarget the native RHEL rsyslog spec without borrowing an EPEL spec."""
import argparse
import re
from pathlib import Path


def replace_one(spec, pattern, replacement, label):
    result, count = re.subn(pattern, replacement, spec, flags=re.MULTILINE)
    if count != 1:
        raise ValueError(f"expected exactly one {label}; found {count}")
    return result


def rewrite(spec, version, revision):
    if not re.fullmatch(r"8\.[0-9]{4}\.[1-9][0-9]?", version):
        raise ValueError("invalid Daily Stable version")
    if not re.fullmatch(r"[1-9][0-9]{0,8}", revision):
        raise ValueError("invalid Daily Stable release")
    spec = replace_one(spec, r"^Version:[ \t]*[^\n]+$", f"Version: {version}", "Version")
    spec = replace_one(spec, r"^Release:[ \t]*[^\n]+$", f"Release: {revision}%{{?dist}}", "Release")
    spec = replace_one(
        spec, r"^Source0?:[ \t]*[^\n]+$", "Source0: %{name}-%{version}.tar.gz", "upstream source"
    )

    # Keep module ownership in the native split. Do not implicitly enable GSSAPI
    # or add a new subpackage if the native source did not define one.
    module = "%{_libdir}/rsyslog/lmnsd_gssapi.so"
    headings = list(re.finditer(
        r"(?m)^%(?:files|package|description|prep|build|install|check|"
        r"clean|changelog|pre|post|preun|postun|pretrans|posttrans|"
        r"[a-z]*trigger[a-z]*)(?:[ \t][^\n]*)?$", spec
    ))
    gssapi = [
        i for i, heading in enumerate(headings)
        if re.fullmatch(r"%files[ \t]+(?:gssapi|-n[ \t]+rsyslog-gssapi)"
                        r"(?:[ \t]+-f[ \t]+\S+)*[ \t]*", heading.group())
    ]
    owners = list(re.finditer(
        r"(?m)^[ \t]*(?!%exclude(?:[ \t]|$))(?:%[^\n]*[ \t]+)?"
        + re.escape(module) + r"[ \t]*$", spec
    ))
    if len(gssapi) > 1:
        raise ValueError("multiple native %files gssapi sections; review conditions explicitly")
    if not gssapi:
        if owners:
            raise ValueError("GSSAPI module belongs to a non-GSSAPI native manifest")
        return spec
    index = gssapi[0]
    start = headings[index].end() + 1
    end = headings[index + 1].start() if index + 1 < len(headings) else len(spec)
    if len(owners) > 1 or any(not start <= owner.start() < end for owner in owners):
        raise ValueError("GSSAPI module assigned outside its unique native package section")
    if not owners:
        defaults = re.match(r"(?:[ \t]*(?:#[^\n]*|%defattr\([^\n]*\))?\n)*", spec[start:end])
        insertion = start + defaults.end()
        spec = spec[:insertion] + module + "\n" + spec[insertion:]
    return spec


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("spec", type=Path)
    parser.add_argument("version")
    parser.add_argument("revision")
    args = parser.parse_args()
    try:
        rewritten = rewrite(args.spec.read_text(encoding="utf-8"), args.version, args.revision)
        args.spec.write_text(rewritten, encoding="utf-8")
    except (OSError, ValueError) as error:
        parser.exit(1, f"ERROR: {error}\n")


if __name__ == "__main__":
    main()
