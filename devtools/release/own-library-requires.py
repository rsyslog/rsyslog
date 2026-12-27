#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Make the rsyslog RPM require the library builds it was built against.

rsyslog daily stable RPMs are built against the project's own libestr and
libfastjson (packages.rsyslog.com/rpm/libs/...).  RPM's automatic soname
dependencies are satisfied by the distribution's packages too, so on a
system that already has the distribution's rsyslog (Oracle Linux images
ship it), installing ours would keep the distribution's libraries.

This overlay adds, after the main package's Release: header, one Requires
per library that names the package providing the soname in the build root
and requires at least the version-release found there.  The %() shell
expansion runs when the binary package is built, inside the build root
where our libraries are installed; elsewhere (for example rpmspec in the
preparation container) it falls back to the plain soname requirement,
which the main package has anyway.

Usage: own-library-requires.py <spec>
"""

import pathlib
import re
import sys

# The main rsyslog package links these two on every target; the optional
# libraries (liblognorm, librelp) belong to module subpackages whose names
# differ between the native specs.
SONAMES = ("libestr.so.0", "libfastjson.so.4")
MARKER = "# own-library-requires overlay"


def requirement(soname):
    capability = f"{soname}()(64bit)"
    query = (
        "rpm -q --qf '%%{NAME} >= %%{VERSION}-%%{RELEASE}\\n' "
        f"--whatprovides '{capability}' 2>/dev/null | head -n 1 | "
        "grep -E '^[A-Za-z0-9._+-]+ >= [A-Za-z0-9._+~^-]+$' || "
        f"echo '{capability}'"
    )
    return f"Requires: %({query})"


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: own-library-requires.py <spec>")
    path = pathlib.Path(sys.argv[1])
    spec = path.read_text(encoding="utf-8")
    if MARKER in spec:
        return
    lines = [MARKER] + [requirement(soname) for soname in SONAMES]
    spec, count = re.subn(
        r"(?m)^(Release:[^\n]*)$",
        lambda match: match.group(1) + "\n" + "\n".join(lines),
        spec,
        count=1,
    )
    if count != 1:
        raise SystemExit(f"{path}: no Release: header for the library requirements")
    path.write_text(spec, encoding="utf-8")


if __name__ == "__main__":
    main()
