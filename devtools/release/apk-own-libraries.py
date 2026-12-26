#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Others
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
"""Pick and fetch our own library packages for an Alpine rsyslog build.

The library channel (apk/libs/alpine/<version>, .github/SISTER_LIB_PACKAGES.md)
holds libestr, libfastjson, liblognorm, librelp and liblogging.  rsyslog's
Alpine daily build installs their -dev packages from there, and the
publication carries the same packages in rsyslog's own index, so users need
one repository line.

Commands:
  resolve <index-dir> <arch>...
      Print one "name=version" line per package of the newest version of
      every origin in <index-dir>/<arch>/APKINDEX.tar.gz (indexes fetched and
      verified with apk-previous-index.sh).  Every architecture must list
      the same packages.
  fetch <channel-url> <index-dir> <public-key> <out-dir> <arch> <name=version>...
      Download those packages of <arch> into <out-dir>, checking size and
      control checksum against the index and the signature against
      <public-key>.
"""

import importlib.util
import os
import re
import sys
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("apk_host_sign", os.path.join(HERE, "apk-host-sign.py"))
apk = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(apk)

NAME = re.compile(r"^[a-z0-9][a-z0-9._+-]*$")
VERSION = re.compile(r"^(\d+(?:\.\d+)*)((?:_(?:alpha|beta|pre|rc|cvs|svn|git|hg|p)\d*)*)-r(\d+)$")
SUFFIX_ORDER = {"alpha": -4, "beta": -3, "pre": -2, "rc": -1, "cvs": 1, "svn": 2, "git": 3, "hg": 4, "p": 5}


def die(message):
    print(f"apk-own-libraries: {message}", file=sys.stderr)
    sys.exit(1)


def version_key(version):
    """Order versions as apk does for the forms our packages use."""
    match = VERSION.match(version)
    if not match:
        die(f"cannot compare version {version!r}")
    numbers = tuple(int(part) for part in match.group(1).split("."))
    suffixes = tuple((SUFFIX_ORDER[name], int(number or 0))
                     for name, number in re.findall(r"_([a-z]+)(\d*)", match.group(2)))
    # A release without suffix sorts between pre-release and post-release
    # suffixes (1.0_rc1 < 1.0 < 1.0_p1).
    return numbers, suffixes + ((0, 0),), int(match.group(3))


def read_index(index_dir, arch):
    path = os.path.join(index_dir, arch, "APKINDEX.tar.gz")
    if not os.path.isfile(path):
        die(f"{path} is missing: is the library channel published?")
    segments = apk.gzip_segments(apk.read_file(path), path)
    if not apk.is_signature_segment(segments[0], path):
        die(f"{path} is not signed")
    entries, _ = apk.index_contents(segments[1], path)
    return [fields for _, fields in entries]


def newest(entries):
    by_origin = {}
    for fields in entries:
        name, version = fields["P"], fields["V"]
        if not NAME.match(name):
            die(f"unexpected package name {name!r}")
        origin = fields.get("o", name)
        by_origin.setdefault(origin, {}).setdefault(version, set()).add(name)
    pins = set()
    for versions in by_origin.values():
        best = max(versions, key=version_key)
        pins.update(f"{name}={best}" for name in versions[best])
    return pins


def cmd_resolve(index_dir, arches):
    result = None
    for arch in arches:
        pins = newest(read_index(index_dir, arch))
        if result is not None and pins != result:
            die(f"{arch} lists other packages than {arches[0]}: {sorted(pins ^ result)}")
        result = pins
    if not result:
        die("the library channel lists no packages")
    for pin in sorted(result):
        print(pin)


def cmd_fetch(url, index_dir, public_key, out_dir, arch, pins):
    if not url.startswith("https://"):
        die("HTTPS is required")
    if not re.match(r"^[a-z0-9_]+$", arch):
        die(f"invalid architecture {arch}")
    entries = {(fields["P"], fields["V"]): fields for fields in read_index(index_dir, arch)}
    os.makedirs(out_dir, exist_ok=True)
    for pin in pins:
        name, _, version = pin.partition("=")
        if not NAME.match(name) or not VERSION.match(version):
            die(f"invalid pin {pin!r}")
        fields = entries.get((name, version))
        if fields is None:
            die(f"{pin} is not in the {arch} library index")
        file_name = f"{name}-{version}.apk"
        path = os.path.join(out_dir, file_name)
        with urllib.request.urlopen(f"{url}/{arch}/{file_name}", timeout=120) as response:  # nosec B310
            data = response.read(apk.MAX_FILE + 1)
        if len(data) != int(fields["S"]):
            die(f"{file_name}: size {len(data)} does not match the index ({fields['S']})")
        with open(path, "wb") as output:
            output.write(data)
        apk.verify(public_key, path)
        described = apk.describe_apk(path)
        for field in "PVAC":
            if described[field] != fields[field]:
                die(f"{file_name}: {field}: {described[field]!r} does not match the index")
        print(f"{arch}: {file_name}")


def main(argv):
    if len(argv) >= 3 and argv[0] == "resolve":
        cmd_resolve(argv[1], argv[2:])
        return 0
    if len(argv) >= 7 and argv[0] == "fetch":
        cmd_fetch(argv[1], argv[2], argv[3], argv[4], argv[5], argv[6:])
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
