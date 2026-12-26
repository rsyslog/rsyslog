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
"""Daily-stable retention: decide which rsyslog daily versions stay indexed.

Retention is the publisher's job (see .github/DAILY_STABLE_PACKAGE_ARCHIVE.md):
a publish job drops expired versions from the indexes it signs, and the host
garbage collector (archive-prune.py) later deletes the files no current index
references.  This helper implements the rule and the per-family index
filters.

Rule.  Only packages built from the "rsyslog" source with a daily calendar
version 8.YYMM.D (D >= 1, see daily-version.py) are subject to it; any other
package (own libraries, baseline or scheduled-stable 8.YYMM.0 versions) is
always kept.  The date of a version is the date encoded in it.  A version is
kept when it is

  * the newest version in the index (the current state), or
  * at most RECENT_DAYS old (default 7: today and the six days before), or
  * the Tuesday state of a Tuesday within the last WEEKLY_MONTHS calendar
    months (default 4).  The Tuesday state is the newest version dated on or
    before that Tuesday, so a Tuesday without a build keeps the version that
    was current on that day.

All package revisions of a kept upstream version are kept.

The filters are applied only when the environment says so:
ARCHIVE_RETENTION=daily-stable.  Anything else (unset, "off") leaves the
indexes unchanged, so scheduled-stable or library publications are never
pruned by accident.  ARCHIVE_RETENTION_TODAY (YYYY-MM-DD) overrides the UTC
date for tests and recovery runs.

Usage:
  daily-retention.py keep [--today D] <version>...
  daily-retention.py filter-deb822 <binary|source> <index-file>
  daily-retention.py filter-rpm-repodata <previous-repo> <new-repo>
  daily-retention.py filter-apkindex <APKINDEX.tar.gz>
  daily-retention.py plan [--today D] <deb822|rpm-primary|apkindex> <file>...

The filter commands rewrite their file (or the previous repository) in place
and print one "retention: drop ..." line per removed upstream version to
stderr.  "plan" only reports what the rule would drop (dry run).
"""

import argparse
import datetime as dt
import gzip
import hashlib
import io
import os
import re
import sys
import tarfile
import xml.etree.ElementTree as ET

SOURCE_NAME = "rsyslog"
RECENT_DAYS = 7
WEEKLY_MONTHS = 4
TUESDAY = 1  # datetime.date.weekday()
DAILY_RE = re.compile(r"8\.([0-9]{2})([0-9]{2})\.([1-9][0-9]?)")

RPM_COMMON = "http://linux.duke.edu/metadata/common"
RPM_REPO = "http://linux.duke.edu/metadata/repo"
RPM_RPM = "http://linux.duke.edu/metadata/rpm"
RPM_FILELISTS = "http://linux.duke.edu/metadata/filelists"
RPM_OTHER = "http://linux.duke.edu/metadata/other"


def decompress(path, data):
    """Content of a repository metadata file by its suffix."""
    if path.endswith(".gz"):
        return gzip.decompress(data)
    if path.endswith(".xz"):
        import lzma
        return lzma.decompress(data)
    if path.endswith(".bz2"):
        import bz2
        return bz2.decompress(data)
    if path.endswith(".zst"):
        try:
            from compression import zstd  # Python 3.14+
            return zstd.decompress(data)
        except ImportError:
            import subprocess
            return subprocess.run(["zstd", "-dc"], input=data, check=True,
                                  capture_output=True).stdout
    if path.endswith(".xml"):
        return data
    raise ValueError(f"unsupported metadata compression: {path}")


def parse_xml(data):
    """Parse repository XML; reject DTDs (entity expansion) outright."""
    if isinstance(data, str):
        data = data.encode("utf-8")
    if b"<!DOCTYPE" in data or b"<!ENTITY" in data:
        raise ValueError("repository XML must not contain a DTD")
    return ET.fromstring(data)  # nosec B314: DTDs rejected above


def daily_date(upstream):
    """Date of a daily calendar version, or None if it is not one."""
    match = DAILY_RE.fullmatch(upstream)
    if not match:
        return None
    year, month, day = map(int, match.groups())
    try:
        return dt.date(2000 + year, month, day)
    except ValueError:
        return None


def months_before(day, months):
    month_index = day.year * 12 + (day.month - 1) - months
    year, month = divmod(month_index, 12)
    month += 1
    for candidate in range(day.day, 0, -1):
        try:
            return dt.date(year, month, candidate)
        except ValueError:
            continue
    raise ValueError(f"cannot step {months} months back from {day}")


def keep_versions(upstreams, today, recent_days=RECENT_DAYS, weekly_months=WEEKLY_MONTHS):
    """Return the subset of daily upstream versions the rule keeps."""
    dated = {}
    for upstream in upstreams:
        day = daily_date(upstream)
        if day is not None:
            dated[upstream] = day
    if not dated:
        return set()

    def order(version):
        return (dated[version], int(DAILY_RE.fullmatch(version).group(3)))

    by_age = sorted(dated, key=order)
    keep = {by_age[-1]}
    recent_from = today - dt.timedelta(days=recent_days - 1)
    keep.update(v for v, day in dated.items() if day >= recent_from)

    weekly_from = months_before(today, weekly_months)
    tuesday = today - dt.timedelta(days=(today.weekday() - TUESDAY) % 7)
    while tuesday > weekly_from:
        current = [v for v in by_age if dated[v] <= tuesday]
        if current:
            keep.add(current[-1])
        tuesday -= dt.timedelta(days=7)
    return keep


def retention_today(value=None):
    value = value or os.environ.get("ARCHIVE_RETENTION_TODAY", "")
    if value:
        day = dt.date.fromisoformat(value)
        if value != day.isoformat():
            raise SystemExit("ARCHIVE_RETENTION_TODAY must be YYYY-MM-DD")
        return day
    return dt.datetime.now(dt.timezone.utc).date()


def retention_enabled():
    mode = os.environ.get("ARCHIVE_RETENTION", "")
    if mode not in ("", "off", "daily-stable"):
        raise SystemExit(f"unknown ARCHIVE_RETENTION mode: {mode}")
    return mode == "daily-stable"


def report(dropped, what):
    for upstream in sorted(dropped, key=daily_date):
        print(f"retention: drop {SOURCE_NAME} {upstream} from {what}", file=sys.stderr)


# --- Debian deb822 indexes (Packages, Sources) ------------------------------

def deb822_paragraphs(text):
    text = text.strip("\n")
    return [] if not text else re.split(r"\n\n+", text)


def deb822_fields(paragraph):
    parsed = {}
    for line in paragraph.splitlines():
        if line.startswith((" ", "\t")) or ":" not in line:
            continue
        name, value = line.split(":", 1)
        parsed[name] = value.strip()
    return parsed


def deb_upstream(version):
    version = version.split(":", 1)[-1]
    return version.rsplit("-", 1)[0] if "-" in version else version


def deb822_subject(paragraph, kind):
    """Upstream version if the paragraph is subject to retention, else None."""
    data = deb822_fields(paragraph)
    if kind == "binary":
        source = data.get("Source", data.get("Package", "")).split(" ", 1)[0]
    else:
        source = data.get("Package", "")
    if source != SOURCE_NAME:
        return None
    upstream = deb_upstream(data.get("Version", ""))
    return upstream if daily_date(upstream) else None


def filter_deb822_text(text, kind, today):
    paragraphs = deb822_paragraphs(text)
    subjects = [deb822_subject(p, kind) for p in paragraphs]
    present = {s for s in subjects if s}
    keep = keep_versions(present, today)
    kept = [p for p, s in zip(paragraphs, subjects) if s is None or s in keep]
    output = "".join(p.rstrip("\n") + "\n\n" for p in kept)
    return output, present - keep


# --- RPM repodata -------------------------------------------------------------

def rpm_read_repomd(repo):
    path = os.path.join(repo, "repodata", "repomd.xml")
    with open(path, "rb") as stream:
        root = parse_xml(stream.read())
    locations = {}
    for data in root.findall(f"{{{RPM_REPO}}}data"):
        location = data.find(f"{{{RPM_REPO}}}location")
        if location is not None:
            locations[data.get("type")] = location.get("href")
    return locations


def rpm_load(repo, kind):
    href = rpm_read_repomd(repo).get(kind)
    if not href:
        raise SystemExit(f"{repo}: repomd.xml has no {kind} metadata")
    if href.startswith("/") or ".." in href.split("/"):
        raise SystemExit(f"{repo}: unsafe {kind} location {href}")
    with open(os.path.join(repo, href), "rb") as stream:
        return decompress(href, stream.read())


def rpm_package_subject(package):
    """(pkgid, upstream or None) for a <package> of primary.xml."""
    name = package.findtext(f"{{{RPM_COMMON}}}name", "")
    version = package.find(f"{{{RPM_COMMON}}}version")
    checksum = package.find(f"{{{RPM_COMMON}}}checksum")
    pkgid = checksum.text.strip() if checksum is not None and checksum.text else ""
    upstream = version.get("ver", "") if version is not None else ""
    fmt = package.find(f"{{{RPM_COMMON}}}format")
    sourcerpm = ""
    if fmt is not None:
        sourcerpm = fmt.findtext(f"{{{RPM_RPM}}}sourcerpm", "") or ""
    if sourcerpm:
        # <name>-<version>-<release>.src.rpm
        source = sourcerpm.rsplit("-", 2)[0]
    else:
        source = name
    if source != SOURCE_NAME or not daily_date(upstream):
        return pkgid, None
    return pkgid, upstream


def rpm_primary_subjects(data):
    root = parse_xml(data)
    return [rpm_package_subject(p) for p in root.findall(f"{{{RPM_COMMON}}}package")]


def rpm_filter_xml(data, namespace, drop_ids):
    ET.register_namespace("", namespace)
    if namespace == RPM_COMMON:
        ET.register_namespace("rpm", RPM_RPM)
    root = parse_xml(data)
    for package in list(root.findall(f"{{{namespace}}}package")):
        if namespace == RPM_COMMON:
            pkgid, _ = rpm_package_subject(package)
        else:
            pkgid = package.get("pkgid", "")
        if pkgid in drop_ids:
            root.remove(package)
    root.set("packages", str(len(root.findall(f"{{{namespace}}}package"))))
    return ET.tostring(root, encoding="UTF-8", xml_declaration=True)


def rpm_write_repo(repo, documents):
    """Replace <repo>/repodata with plain primary/filelists/other.

    The result is only an input for mergerepo_c, which writes the published
    metadata (including the sqlite databases) itself.
    """
    repodata = os.path.join(repo, "repodata")
    for name in os.listdir(repodata):
        os.unlink(os.path.join(repodata, name))
    ET.register_namespace("", RPM_REPO)
    ET.register_namespace("rpm", RPM_RPM)
    root = ET.Element(f"{{{RPM_REPO}}}repomd")
    for kind, content in documents.items():
        compressed = gzip.compress(content, mtime=0)
        digest = hashlib.sha256(compressed).hexdigest()
        href = f"repodata/{digest}-{kind}.xml.gz"
        with open(os.path.join(repo, href), "wb") as stream:
            stream.write(compressed)
        data = ET.SubElement(root, f"{{{RPM_REPO}}}data", type=kind)
        ET.SubElement(data, f"{{{RPM_REPO}}}checksum", type="sha256").text = digest
        ET.SubElement(data, f"{{{RPM_REPO}}}open-checksum", type="sha256").text = \
            hashlib.sha256(content).hexdigest()
        ET.SubElement(data, f"{{{RPM_REPO}}}location", href=href)
        ET.SubElement(data, f"{{{RPM_REPO}}}size").text = str(len(compressed))
        ET.SubElement(data, f"{{{RPM_REPO}}}open-size").text = str(len(content))
    with open(os.path.join(repodata, "repomd.xml"), "wb") as stream:
        stream.write(ET.tostring(root, encoding="UTF-8", xml_declaration=True))


def filter_rpm_repodata(previous, new, today):
    previous_subjects = rpm_primary_subjects(rpm_load(previous, "primary"))
    present = {u for _, u in previous_subjects if u}
    if new and os.path.exists(os.path.join(new, "repodata", "repomd.xml")):
        present |= {u for _, u in rpm_primary_subjects(rpm_load(new, "primary")) if u}
    keep = keep_versions(present, today)
    drop_ids = {pkgid for pkgid, u in previous_subjects if u and u not in keep}
    dropped = {u for _, u in previous_subjects if u and u not in keep}
    if not drop_ids:
        return dropped
    if "" in drop_ids:
        raise SystemExit(f"{previous}: package without checksum in primary.xml")
    documents = {
        "primary": rpm_filter_xml(rpm_load(previous, "primary"), RPM_COMMON, drop_ids),
        "filelists": rpm_filter_xml(rpm_load(previous, "filelists"), RPM_FILELISTS, drop_ids),
        "other": rpm_filter_xml(rpm_load(previous, "other"), RPM_OTHER, drop_ids),
    }
    rpm_write_repo(previous, documents)
    return dropped


# --- Alpine APKINDEX ----------------------------------------------------------

def apk_upstream(version):
    return version.rsplit("-r", 1)[0]


def apk_subject(stanza):
    data = {}
    for line in stanza.splitlines():
        if len(line) > 2 and line[1] == ":":
            data.setdefault(line[0], line[2:])
    origin = data.get("o", data.get("P", ""))
    upstream = apk_upstream(data.get("V", ""))
    if origin != SOURCE_NAME or not daily_date(upstream):
        return None
    return upstream


def filter_apkindex_text(text, today):
    stanzas = [s for s in text.split("\n\n") if s.strip()]
    subjects = [apk_subject(s) for s in stanzas]
    present = {s for s in subjects if s}
    keep = keep_versions(present, today)
    kept = [s for s, u in zip(stanzas, subjects) if u is None or u in keep]
    output = "".join(s.strip("\n") + "\n\n" for s in kept)
    return output, present - keep


def apkindex_members(path):
    with tarfile.open(path, "r:gz") as archive:
        members = []
        for member in archive.getmembers():
            if not member.isfile():
                raise SystemExit(f"{path}: unexpected tar member {member.name}")
            members.append((member, archive.extractfile(member).read()))
    return members


def filter_apkindex(path, today):
    """Filter an UNSIGNED APKINDEX.tar.gz as written by "apk index"."""
    members = apkindex_members(path)
    names = [m.name for m, _ in members]
    if "APKINDEX" not in names or any(n.startswith(".SIGN.") for n in names):
        raise SystemExit(f"{path}: expected an unsigned APKINDEX archive")
    dropped = set()
    output = io.BytesIO()
    with tarfile.open(fileobj=output, mode="w", format=tarfile.USTAR_FORMAT) as archive:
        for member, content in members:
            if member.name == "APKINDEX":
                text, dropped = filter_apkindex_text(content.decode("utf-8"), today)
                content = text.encode("utf-8")
                member.size = len(content)
            archive.addfile(member, io.BytesIO(content))
    if dropped:
        with open(path, "wb") as stream:
            stream.write(gzip.compress(output.getvalue(), compresslevel=9, mtime=0))
    return dropped


def apkindex_text(path):
    for member, content in apkindex_members(path):
        if member.name == "APKINDEX":
            return content.decode("utf-8")
    raise SystemExit(f"{path}: no APKINDEX member")


# --- command line -------------------------------------------------------------

def read_text(path):
    opener = gzip.open if path.endswith(".gz") else open
    if path.endswith(".xz"):
        import lzma
        opener = lzma.open
    with opener(path, "rt", encoding="utf-8") as stream:
        return stream.read()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    keep = commands.add_parser("keep", help="print the kept daily versions")
    keep.add_argument("--today")
    keep.add_argument("versions", nargs="*")
    deb = commands.add_parser("filter-deb822", help="filter a Packages or Sources file")
    deb.add_argument("kind", choices=("binary", "source"))
    deb.add_argument("index")
    rpm = commands.add_parser("filter-rpm-repodata", help="filter the previous RPM repository")
    rpm.add_argument("previous")
    rpm.add_argument("new")
    apk = commands.add_parser("filter-apkindex", help="filter an unsigned APKINDEX.tar.gz")
    apk.add_argument("index")
    plan = commands.add_parser("plan", help="report what the rule would drop")
    plan.add_argument("--today")
    plan.add_argument("format", choices=("deb822", "rpm-primary", "apkindex"))
    plan.add_argument("files", nargs="+")
    args = parser.parse_args(argv)

    if args.command == "keep":
        today = retention_today(args.today)
        for version in sorted(keep_versions(args.versions, today), key=daily_date):
            print(version)
        return 0
    if args.command == "plan":
        today = retention_today(args.today)
        for path in args.files:
            if args.format == "deb822":
                text = read_text(path)
                kind = "source" if re.search(r"(^|/)Sources(\.[gx]z)?$", path) else "binary"
                _, dropped = filter_deb822_text(text, kind, today)
                present = {s for s in (deb822_subject(p, kind)
                                       for p in deb822_paragraphs(text)) if s}
            elif args.format == "rpm-primary":
                with open(path, "rb") as stream:
                    data = stream.read()
                if path.endswith(".gz"):
                    data = gzip.decompress(data)
                present = {u for _, u in rpm_primary_subjects(data) if u}
                dropped = present - keep_versions(present, today)
            else:
                _, dropped = filter_apkindex_text(apkindex_text(path), today)
                present = {apk_subject(s) for s in apkindex_text(path).split("\n\n")} - {None}
            kept = sorted(present - dropped, key=daily_date)
            print(f"{path}: keep {' '.join(kept) or '-'}")
            print(f"{path}: drop {' '.join(sorted(dropped, key=daily_date)) or '-'}")
        return 0

    if not retention_enabled():
        return 0
    today = retention_today()
    if args.command == "filter-deb822":
        with open(args.index, "r", encoding="utf-8") as stream:
            text = stream.read()
        output, dropped = filter_deb822_text(text, args.kind, today)
        if dropped:
            with open(args.index, "w", encoding="utf-8") as stream:
                stream.write(output)
        report(dropped, args.index)
    elif args.command == "filter-rpm-repodata":
        if not os.path.exists(os.path.join(args.previous, "repodata", "repomd.xml")):
            return 0
        report(filter_rpm_repodata(args.previous, args.new, today), args.previous)
    elif args.command == "filter-apkindex":
        report(filter_apkindex(args.index, today), args.index)
    return 0


if __name__ == "__main__":
    sys.exit(main())
