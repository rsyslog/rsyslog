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
"""Host-side garbage collection for the package archive.

The publisher decides retention and expresses it in the signed indexes
(daily-retention.py).  This collector runs on the archive host from a timer
and deletes only what no current index references any more:

  APT  files under pool/ and dists/**/by-hash/ that no dists/*/InRelease
       (directly or through Packages/Sources) lists
  RPM  files under <subdir>/Packages/ and <subdir>/repodata/ that no
       <subdir>/repodata/repomd.xml (directly or through primary) lists;
       repomd.xml and repomd.xml.asc themselves are never touched
  APK  *.apk files in <arch>/ that no <arch>/APKINDEX.tar.gz lists
  all  snapshots/<date>/<version>/ whose <version> no current index of the
       prefix carries

Everything else (signed metadata, keyrings, publication-status.json, .repo
files) is never deleted.  A prefix is a directory that holds the poller's
publication-status.json.  By default only prefixes whose second path
component is "daily-stable" are collected (apt/daily-stable/..., not
rpm/libs/...); --prefix-pattern selects others.

Safety:
  * a prefix whose indexes are missing, unreadable or do not match the
    checksums of their signed parent index, or that references no package
    at all, is skipped without deleting anything;
  * a prefix whose publication-status.json changed within --settle-minutes
    is skipped (a publication may still be being applied);
  * a file is deleted only after it has been unreferenced for --grace-hours
    on consecutive runs (tracked in --state) AND its mtime is older than the
    grace period, so a client that fetched an index just before a newer
    publication can still download the files it lists;
  * symlinks are never followed or deleted.

Usage:
  archive-prune.py [--dry-run] [--state FILE] [--grace-hours N]
                   [--settle-minutes N] [--prefix-pattern REGEX] <archive-root>

--dry-run deletes nothing and writes no state; it lists every unreferenced
file with "eligible" (would be deleted now if its first sighting was more
than the grace period ago) or "young" (mtime within the grace period).
Exit status: 0 success, 1 usage or I/O error, 2 one or more prefixes were
skipped as inconsistent.
"""

import argparse
import gzip
import hashlib
import io
import json
import lzma
import os
import re
import stat
import subprocess
import sys
import tarfile
import time
import xml.etree.ElementTree as ET

RPM_COMMON = "http://linux.duke.edu/metadata/common"
RPM_REPO = "http://linux.duke.edu/metadata/repo"
STATUS_FILE = "publication-status.json"
DEFAULT_PATTERN = r"^[^/]+/daily-stable(/|$)"


class Inconsistent(Exception):
    """The prefix cannot be collected safely this run."""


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


def log(message):
    print(f"archive-prune: {message}", flush=True)


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def safe_rel(path):
    if not path or path.startswith("/") or "\\" in path:
        return False
    return all(part not in ("", ".", "..") for part in path.split("/"))


def regular_file(path):
    try:
        mode = os.lstat(path).st_mode
    except (FileNotFoundError, NotADirectoryError):
        return False
    return stat.S_ISREG(mode)


def walk_files(root):
    """Regular files below root (relative to root), symlinks skipped."""
    if not os.path.isdir(root) or os.path.islink(root):
        return
    for current, dirs, files in os.walk(root):
        dirs[:] = [d for d in dirs if not os.path.islink(os.path.join(current, d))]
        for name in files:
            full = os.path.join(current, name)
            if regular_file(full):
                yield os.path.relpath(full, root)


# --- APT ------------------------------------------------------------------------

def inrelease_sha256(path):
    with open(path, "r", encoding="utf-8") as stream:
        text = stream.read()
    if not text.startswith("-----BEGIN PGP SIGNED MESSAGE-----"):
        raise Inconsistent(f"{path} is not a clearsigned InRelease")
    body = text.split("\n\n", 1)[1].split("\n-----BEGIN PGP SIGNATURE-----", 1)[0]
    entries = {}
    in_section = False
    for line in body.splitlines():
        if not line.startswith(" "):
            in_section = line.strip() == "SHA256:"
            continue
        if in_section:
            parts = line.split()
            if len(parts) != 3 or not re.fullmatch(r"[0-9a-f]{64}", parts[0]):
                raise Inconsistent(f"{path}: malformed SHA256 line")
            entries[parts[2]] = (parts[0], int(parts[1]))
    if not entries:
        raise Inconsistent(f"{path} lists no SHA256 entries")
    return entries


def read_index(path):
    if path.endswith(".xz"):
        return lzma.open(path, "rt", encoding="utf-8").read()
    if path.endswith(".gz"):
        return gzip.open(path, "rt", encoding="utf-8").read()
    with open(path, "r", encoding="utf-8") as stream:
        return stream.read()


def deb822(text):
    for paragraph in re.split(r"\n\n+", text.strip("\n")):
        if not paragraph.strip():
            continue
        fields, current = {}, None
        for line in paragraph.splitlines():
            if line.startswith((" ", "\t")) and current:
                fields[current] += "\n" + line.strip()
            elif ":" in line:
                current, value = line.split(":", 1)
                fields[current] = value.strip()
        yield fields


def collect_apt(prefix):
    referenced, versions, packages = set(), set(), 0
    dists = os.path.join(prefix, "dists")
    suites = sorted(d for d in os.listdir(dists)) if os.path.isdir(dists) else []
    inreleases = [s for s in suites if regular_file(os.path.join(dists, s, "InRelease"))]
    if not inreleases:
        raise Inconsistent("no dists/*/InRelease")
    for suite in inreleases:
        suite_rel = f"dists/{suite}"
        entries = inrelease_sha256(os.path.join(prefix, suite_rel, "InRelease"))
        # Group the listed index files per directory and parse one existing,
        # checksum-verified variant of each Packages/Sources index.
        chosen, listed = {}, set()
        for rel, (sha, size) in entries.items():
            if not safe_rel(rel):
                raise Inconsistent(f"{suite_rel}/InRelease lists unsafe path {rel}")
            directory = os.path.dirname(rel)
            referenced.add(f"{suite_rel}/{directory}/by-hash/SHA256/{sha}" if directory
                           else f"{suite_rel}/by-hash/SHA256/{sha}")
            full = os.path.join(prefix, suite_rel, rel)
            if regular_file(full):
                referenced.add(f"{suite_rel}/{rel}")
            base = os.path.basename(rel)
            stem = re.sub(r"\.(xz|gz)$", "", base)
            if stem in ("Packages", "Sources"):
                listed.add((directory, stem))
            if stem in ("Packages", "Sources") and regular_file(full):
                key = (directory, stem)
                rank = 2 if base.endswith(".gz") else 1 if base.endswith(".xz") else 0
                if key not in chosen or rank < chosen[key][0]:
                    chosen[key] = (rank, full, sha, size)
        if not listed:
            raise Inconsistent(f"{suite_rel}/InRelease lists no Packages/Sources")
        # Every index the signed InRelease lists must be readable; otherwise
        # the packages it references would look unreferenced.
        missing = sorted(f"{suite_rel}/{d}/{stem}" for d, stem in listed - set(chosen))
        if missing:
            raise Inconsistent(f"listed index missing: {', '.join(missing)}")
        for (directory, stem), (_, full, sha, size) in sorted(chosen.items()):
            if os.path.getsize(full) != size or sha256_file(full) != sha:
                raise Inconsistent(f"{os.path.relpath(full, prefix)} does not match InRelease")
            for fields in deb822(read_index(full)):
                version = fields.get("Version", "")
                if version:
                    versions.add(version.split(":", 1)[-1])
                if stem == "Packages":
                    filename = fields.get("Filename", "")
                    if not safe_rel(filename):
                        raise Inconsistent(f"unsafe Filename {filename!r}")
                    referenced.add(filename)
                    packages += 1
                else:
                    directory_field = fields.get("Directory", "")
                    if not safe_rel(directory_field):
                        raise Inconsistent(f"unsafe Directory {directory_field!r}")
                    listing = fields.get("Checksums-Sha256") or fields.get("Files", "")
                    for line in listing.splitlines():
                        parts = line.split()
                        if len(parts) == 3:
                            if not safe_rel(parts[2]):
                                raise Inconsistent(f"unsafe source file {parts[2]!r}")
                            referenced.add(f"{directory_field}/{parts[2]}")
                    packages += 1
    candidates = {f"pool/{rel}" for rel in walk_files(os.path.join(prefix, "pool"))}
    for suite in suites:
        for rel in walk_files(os.path.join(dists, suite)):
            if "/by-hash/" in f"/{rel}":
                candidates.add(f"dists/{suite}/{rel}")
    return referenced, candidates, versions, packages


# --- RPM ------------------------------------------------------------------------

def collect_rpm(prefix):
    referenced, versions, packages, candidates = set(), set(), 0, set()
    subdirs = sorted(d for d in os.listdir(prefix)
                     if regular_file(os.path.join(prefix, d, "repodata", "repomd.xml")))
    if not subdirs:
        raise Inconsistent("no */repodata/repomd.xml")
    for subdir in subdirs:
        repomd = os.path.join(prefix, subdir, "repodata", "repomd.xml")
        if not regular_file(repomd + ".asc"):
            raise Inconsistent(f"{subdir}/repodata/repomd.xml has no .asc")
        referenced.update({f"{subdir}/repodata/repomd.xml", f"{subdir}/repodata/repomd.xml.asc"})
        try:
            with open(repomd, "rb") as stream:
                root = parse_xml(stream.read())
        except (ET.ParseError, ValueError) as exc:
            raise Inconsistent(f"{subdir}/repodata/repomd.xml: {exc}") from exc
        primary = None
        for data in root.findall(f"{{{RPM_REPO}}}data"):
            location = data.find(f"{{{RPM_REPO}}}location")
            checksum = data.find(f"{{{RPM_REPO}}}checksum")
            href = location.get("href", "") if location is not None else ""
            if not safe_rel(href):
                raise Inconsistent(f"{subdir}: unsafe repodata href {href!r}")
            full = os.path.join(prefix, subdir, href)
            if not regular_file(full):
                raise Inconsistent(f"{subdir}/{href} is missing")
            if checksum is None or checksum.get("type") != "sha256" or \
                    sha256_file(full) != (checksum.text or "").strip():
                raise Inconsistent(f"{subdir}/{href} does not match repomd.xml")
            referenced.add(f"{subdir}/{href}")
            if data.get("type") == "primary":
                primary = full
        if primary is None:
            raise Inconsistent(f"{subdir}: repomd.xml has no primary")
        content = read_bytes(primary)
        for package in parse_xml(content).findall(f"{{{RPM_COMMON}}}package"):
            location = package.find(f"{{{RPM_COMMON}}}location")
            href = location.get("href", "") if location is not None else ""
            if not safe_rel(href):
                raise Inconsistent(f"{subdir}: unsafe package href {href!r}")
            referenced.add(f"{subdir}/{href}")
            version = package.find(f"{{{RPM_COMMON}}}version")
            if version is not None:
                versions.add(f"{version.get('ver')}-{version.get('rel')}")
            packages += 1
        for area in ("Packages", "repodata"):
            candidates.update(f"{subdir}/{area}/{rel}"
                              for rel in walk_files(os.path.join(prefix, subdir, area)))
    signed = ("/repodata/repomd.xml", "/repodata/repomd.xml.asc")
    candidates -= {c for c in candidates if c.endswith(signed)}
    return referenced, candidates, versions, packages


def read_bytes(path):
    with open(path, "rb") as stream:
        return decompress(path, stream.read())


# --- APK ------------------------------------------------------------------------

def apkindex_text(path):
    with open(path, "rb") as stream:
        data = gzip.decompress(stream.read())
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:") as archive:
        for member in archive:
            if member.name == "APKINDEX" and member.isfile():
                return archive.extractfile(member).read().decode("utf-8")
    raise Inconsistent(f"{path} has no APKINDEX")


def collect_apk(prefix):
    referenced, versions, packages, candidates = set(), set(), 0, set()
    arches = sorted(d for d in os.listdir(prefix)
                    if regular_file(os.path.join(prefix, d, "APKINDEX.tar.gz")))
    if not arches:
        raise Inconsistent("no */APKINDEX.tar.gz")
    for arch in arches:
        try:
            text = apkindex_text(os.path.join(prefix, arch, "APKINDEX.tar.gz"))
        except (OSError, EOFError, tarfile.TarError) as exc:
            raise Inconsistent(f"{arch}/APKINDEX.tar.gz: {exc}") from exc
        for stanza in text.split("\n\n"):
            fields = {}
            for line in stanza.splitlines():
                if len(line) > 2 and line[1] == ":":
                    fields.setdefault(line[0], line[2:])
            if "P" not in fields or "V" not in fields:
                continue
            name = f"{fields['P']}-{fields['V']}.apk"
            if not safe_rel(name) or "/" in name:
                raise Inconsistent(f"unsafe APK name {name!r}")
            referenced.add(f"{arch}/{name}")
            versions.add(fields["V"])
            packages += 1
        candidates.update(f"{arch}/{n}" for n in os.listdir(os.path.join(prefix, arch))
                          if n.endswith(".apk") and regular_file(os.path.join(prefix, arch, n)))
    return referenced, candidates, versions, packages


# --- driver -----------------------------------------------------------------------

COLLECTORS = {"apt": collect_apt, "rpm": collect_rpm, "apk": collect_apk}


def find_prefixes(root, pattern):
    for current, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not os.path.islink(os.path.join(current, d))
                         and d != "snapshots")
        if STATUS_FILE in files:
            rel = os.path.relpath(current, root).replace(os.sep, "/")
            dirs[:] = []
            if re.search(pattern, rel):
                yield rel


def snapshot_candidates(prefix, versions):
    """Unreferenced snapshots/<date>/<version> dirs -> their files."""
    result = {}
    snapshots = os.path.join(prefix, "snapshots")
    if not os.path.isdir(snapshots) or os.path.islink(snapshots):
        return result
    for date in sorted(os.listdir(snapshots)):
        date_dir = os.path.join(snapshots, date)
        if not re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2}", date) or os.path.islink(date_dir) \
                or not os.path.isdir(date_dir):
            continue
        for version in sorted(os.listdir(date_dir)):
            full = os.path.join(date_dir, version)
            if version in versions or os.path.islink(full) or not os.path.isdir(full):
                continue
            result[f"snapshots/{date}/{version}"] = [
                f"snapshots/{date}/{version}/{rel}" for rel in walk_files(full)]
    return result


def remove_snapshot_dir(prefix, unit):
    """Remove the emptied snapshots/<date>/<version> tree and an empty <date>."""
    path = os.path.join(prefix, unit)
    for current, dirs, _ in os.walk(path, topdown=False):
        for name in dirs:
            try:
                os.rmdir(os.path.join(current, name))
            except OSError:
                pass  # not empty (a file could not be removed): leave it
    for directory in (path, os.path.dirname(path)):
        try:
            os.rmdir(directory)
        except OSError:
            return


def prune_prefix(root, rel, state, now, args):
    prefix = os.path.join(root, rel)
    family = rel.split("/", 1)[0]
    collector = COLLECTORS.get(family)
    if collector is None:
        log(f"{rel}: unknown repository family, skipped")
        return 0, 0, 0
    status = os.path.join(prefix, STATUS_FILE)
    if now - os.lstat(status).st_mtime < args.settle_minutes * 60:
        log(f"{rel}: publication applied less than {args.settle_minutes} minutes ago, skipped")
        return 0, 0, 0
    try:
        referenced, candidates, versions, packages = collector(prefix)
        if packages == 0:
            raise Inconsistent("indexes list no packages")
    except (Inconsistent, OSError, ValueError, UnicodeDecodeError, ET.ParseError, EOFError,
            subprocess.CalledProcessError,
            lzma.LZMAError) as exc:
        log(f"{rel}: SKIPPED, nothing deleted: {exc}")
        return 0, 0, 1

    units = {path: [path] for path in sorted(candidates - referenced)}
    units.update(snapshot_candidates(prefix, versions))
    grace = args.grace_hours * 3600
    deleted = freed = 0
    seen = set()
    for unit, files in sorted(units.items()):
        key = f"{rel}/{unit}"
        seen.add(key)
        first = state.setdefault(key, now)
        size = sum(os.lstat(os.path.join(prefix, f)).st_size for f in files)
        newest = max((os.lstat(os.path.join(prefix, f)).st_mtime for f in files), default=0)
        old_enough = now - newest >= grace
        if args.dry_run:
            log(f"{rel}: would delete {unit} ({size} bytes, "
                f"{'eligible' if old_enough else 'young'})")
            deleted += 1
            freed += size
            continue
        if not old_enough or now - first < grace:
            continue
        for path in files:
            full = os.path.join(prefix, path)
            if regular_file(full):
                os.unlink(full)
        log(f"{rel}: deleted {unit} ({size} bytes)")
        if unit.startswith("snapshots/"):
            remove_snapshot_dir(prefix, unit)
        state.pop(key, None)
        deleted += 1
        freed += size
    for key in [k for k in state if k.startswith(f"{rel}/") and k not in seen]:
        del state[key]
    pending = sum(1 for k in seen if k in state)
    log(f"{rel}: {packages} indexed packages, {len(units)} unreferenced, "
        f"{deleted} {'listed' if args.dry_run else 'deleted'} ({freed} bytes)"
        + ("" if args.dry_run else f", {pending} waiting for the grace period"))
    return deleted, freed, 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--state", help="JSON file that remembers first sightings")
    parser.add_argument("--grace-hours", type=float, default=72)
    parser.add_argument("--settle-minutes", type=float, default=15)
    parser.add_argument("--prefix-pattern", default=DEFAULT_PATTERN)
    parser.add_argument("root")
    args = parser.parse_args(argv)
    if not args.dry_run and not args.state:
        parser.error("--state is required unless --dry-run is given")

    state = {}
    if args.state and os.path.exists(args.state):
        with open(args.state, "r", encoding="utf-8") as stream:
            state = json.load(stream)
    now = time.time()
    total_deleted = total_freed = skipped = 0
    root = os.path.abspath(args.root)
    for rel in find_prefixes(root, args.prefix_pattern):
        deleted, freed, failed = prune_prefix(root, rel, state, now, args)
        total_deleted += deleted
        total_freed += freed
        skipped += failed
    if not args.dry_run:
        tmp = f"{args.state}.tmp"
        with open(tmp, "w", encoding="utf-8") as stream:
            json.dump(state, stream, indent=1, sort_keys=True)
        os.replace(tmp, args.state)
    log(f"total: {total_deleted} {'listed' if args.dry_run else 'deleted'}, "
        f"{total_freed} bytes, {skipped} prefixes skipped")
    return 2 if skipped else 0


if __name__ == "__main__":
    sys.exit(main())
