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
"""Collect the packages of one scheduled-stable release, unchanged.

A scheduled-stable release is never rebuilt.  Its packages are copied
byte for byte from a signed source repository, normally a tested daily
from the daily-stable channel of packages.rsyslog.com.  The sources and their
pinned signing keys are listed in packaging/scheduled-stable/sources.json.

Usage:
  scheduled-stable-import.py list-targets [--family apt|rpm]
  scheduled-stable-import.py show <target> <origin>
  scheduled-stable-import.py plan <target> <origin> <version>
  scheduled-stable-import.py apk-args <target> <origin> <version> <arch>
  scheduled-stable-import.py fetch [--no-source-packages] <target> <origin> <version> <arch> <out-dir>

<origin> is "daily" (promote a tested daily of packages.rsyslog.com); the
format also allows other signed origins, such as an old release channel.  <version> is the upstream
rsyslog version, e.g. 8.2612.1; the package revision is taken from the
source.  "fetch" writes, for APT, the .deb files to <out-dir>, and for RPM
the binary RPMs to <out-dir>/rpms and source RPMs to <out-dir>/srpm
(skipped with --no-source-packages, used for every architecture but the
first, since all architectures share one SRPMS repository).  It
also writes <out-dir>/import.json, which records what was copied from
where.

Trust chain: the signed index (InRelease, Release + Release.gpg, or
repomd.xml + repomd.xml.asc) must verify with gpgv against the pinned key
file and fingerprint; every index file must match the checksum in that
signed index; every package must match the SHA-256 in the index.  For RPM
sources with a package_key, each RPM's own signature must verify with that
key as well.  Any mismatch stops the run.
"""

import bz2
import functools
import gzip
import hashlib
import json
import lzma
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ET
from xml.parsers import expat

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOURCES_FILE = os.path.join(REPO_ROOT, "packaging", "scheduled-stable", "sources.json")
KEY_DIR = os.path.join(REPO_ROOT, "packaging", "scheduled-stable", "keys")
MAX_INDEX = 256 * 1024 * 1024
RPM_NS = "{http://linux.duke.edu/metadata/common}"
RPM_RPM_NS = "{http://linux.duke.edu/metadata/rpm}"
REPO_NS = "{http://linux.duke.edu/metadata/repo}"
SAFE_NAME = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._+~-]*$")


def die(message):
    print(f"scheduled-stable-import: {message}", file=sys.stderr)
    sys.exit(1)


def load_sources():
    with open(SOURCES_FILE, encoding="utf-8") as stream:
        return json.load(stream)


def target_config(sources, target):
    try:
        return sources["targets"][target]
    except KeyError:
        die(f"unknown target {target!r}")


def origin_config(sources, target, origin, arch):
    config = target_config(sources, target)
    origins = config.get("origins", {})
    if origin not in origins:
        die(f"target {target} has no origin {origin!r}")
    entry = origins[origin]
    if arch not in entry.get("architectures", []):
        die(f"target {target} origin {origin} does not offer {arch}")
    repos = []
    for repo_name in entry["repositories"]:
        try:
            repos.append((repo_name, sources["repositories"][repo_name]))
        except KeyError:
            die(f"unknown repository {repo_name!r}")
    return config, entry, repos


def fetch(url, limit=MAX_INDEX):
    parsed = urllib.parse.urlsplit(url)
    if parsed.scheme != "https":
        die(f"refusing non-HTTPS URL {url}")
    request = urllib.request.Request(url, headers={"Cache-Control": "no-cache"})
    last_error = None
    for _attempt in range(4):
        try:
            with urllib.request.urlopen(request, timeout=120) as response:  # nosec B310 - HTTPS checked above
                if urllib.parse.urlsplit(response.geturl()).scheme != "https":
                    die(f"{url} redirected to a non-HTTPS URL")
                data = response.read(limit + 1)
                if len(data) > limit:
                    die(f"{url} is larger than {limit} bytes")
                return data
        except urllib.error.HTTPError as error:
            if error.code == 404:
                die(f"{url} answered HTTP 404")
            last_error = error
        except (urllib.error.URLError, TimeoutError, ConnectionError) as error:
            last_error = error
    raise SystemExit(f"scheduled-stable-import: download of {url} failed: {last_error}")


def download(url, path, sha256, size=None):
    if os.path.exists(path):
        die(f"refusing to overwrite {path}")
    digest = hashlib.sha256()
    total = 0
    tmp = path + ".part"
    parsed = urllib.parse.urlsplit(url)
    if parsed.scheme != "https":
        die(f"refusing non-HTTPS URL {url}")
    for attempt in range(4):
        digest = hashlib.sha256()
        total = 0
        try:
            with urllib.request.urlopen(url, timeout=300) as response, open(tmp, "wb") as out:  # nosec B310
                if urllib.parse.urlsplit(response.geturl()).scheme != "https":
                    die(f"{url} redirected to a non-HTTPS URL")
                while True:
                    chunk = response.read(1024 * 1024)
                    if not chunk:
                        break
                    total += len(chunk)
                    digest.update(chunk)
                    out.write(chunk)
            break
        except (urllib.error.URLError, TimeoutError, ConnectionError) as error:
            if attempt == 3:
                die(f"download of {url} failed: {error}")
    if digest.hexdigest() != sha256.lower():
        os.unlink(tmp)
        die(f"{url}: SHA-256 {digest.hexdigest()} does not match the signed index ({sha256})")
    if size is not None and total != int(size):
        os.unlink(tmp)
        die(f"{url}: size {total} does not match the signed index ({size})")
    os.rename(tmp, path)


class Keyring:
    """A pinned public key, dearmored into a gpgv keyring."""

    def __init__(self, workdir, key_file, fingerprint):
        self.fingerprint = fingerprint.upper()
        self.path = os.path.join(workdir, f"{self.fingerprint}.gpg")
        source = os.path.join(KEY_DIR, key_file)
        with open(source, "rb") as stream:
            armored = stream.read()
        listing = subprocess.run(
            ["gpg", "--batch", "--show-keys", "--with-colons"],
            input=armored, capture_output=True, check=True,
        ).stdout.decode()
        fprs = [line.split(":")[9].upper() for line in listing.splitlines()
                if line.startswith("fpr:")]
        if self.fingerprint not in fprs:
            die(f"key file {key_file} does not contain {self.fingerprint}")
        export_home = tempfile.mkdtemp(dir=workdir)
        os.chmod(export_home, 0o700)
        subprocess.run(["gpg", "--batch", "--quiet", "--homedir", export_home, "--import"],
                       input=armored, capture_output=True, check=True)
        exported = subprocess.run(
            ["gpg", "--batch", "--homedir", export_home, "--export", self.fingerprint],
            capture_output=True, check=True).stdout
        if not exported:
            die(f"cannot export {self.fingerprint} from {key_file}")
        with open(self.path, "wb") as stream:
            stream.write(exported)
        self.armored_path = source

    def verify(self, signed_path, data_path=None, output_path=None):
        """Verify with gpgv; return the fingerprint of the signing key."""
        cmd = ["gpgv", "--status-fd", "1", "--keyring", self.path]
        if output_path:
            cmd += ["--output", output_path]
        cmd.append(signed_path)
        if data_path:
            cmd.append(data_path)
        result = subprocess.run(cmd, capture_output=True, check=False)
        status = result.stdout.decode(errors="replace")
        valid = [line.split()[2].upper() for line in status.splitlines()
                 if line.startswith("[GNUPG:] VALIDSIG ")]
        primary = [line.split()[-1].upper() for line in status.splitlines()
                   if line.startswith("[GNUPG:] VALIDSIG ")]
        if result.returncode != 0 or not valid:
            die(f"signature check of {signed_path} failed:\n{result.stderr.decode(errors='replace')}")
        if self.fingerprint not in valid + primary:
            die(f"{signed_path} is signed by {valid}, not by the pinned key {self.fingerprint}")
        return valid[0]


def decompress(name, data):
    if name.endswith(".xz"):
        return lzma.decompress(data)
    if name.endswith(".gz"):
        return gzip.decompress(data)
    if name.endswith(".bz2"):
        return bz2.decompress(data)
    return data


# --- APT ------------------------------------------------------------------

def deb822(text):
    for paragraph in text.strip().split("\n\n"):
        fields = {}
        current = None
        for line in paragraph.splitlines():
            if line[:1] in (" ", "\t") and current:
                fields[current] += "\n" + line.strip()
                continue
            if ":" not in line:
                continue
            current, value = line.split(":", 1)
            fields[current] = value.strip()
        if fields:
            yield fields


def release_sha256(release_text):
    """Map path -> (sha256, size) from the SHA256 field of a Release file."""
    fields = next(deb822(release_text))
    entries = {}
    for line in fields.get("SHA256", "").splitlines():
        parts = line.split()
        if len(parts) == 3:
            entries[parts[2]] = (parts[0], int(parts[1]))
    if not entries:
        die("signed Release has no SHA256 entries")
    return fields, entries


def apt_signed_release(repo, keyring, workdir):
    base = repo["url"].rstrip("/") + "/"
    if repo["layout"] == "flat":
        release_url = base + "Release"
        release = os.path.join(workdir, "Release")
        signature = os.path.join(workdir, "Release.gpg")
        with open(release, "wb") as stream:
            stream.write(fetch(release_url))
        with open(signature, "wb") as stream:
            stream.write(fetch(release_url + ".gpg"))
        signer = keyring.verify(signature, release)
        with open(release, encoding="utf-8") as stream:
            text = stream.read()
        index_base = base
    else:
        suite = repo["suite"]
        inrelease = os.path.join(workdir, "InRelease")
        with open(inrelease, "wb") as stream:
            stream.write(fetch(f"{base}dists/{suite}/InRelease"))
        release = os.path.join(workdir, "Release")
        signer = keyring.verify(inrelease, output_path=release)
        with open(release, encoding="utf-8") as stream:
            text = stream.read()
        index_base = f"{base}dists/{suite}/"
    return text, index_base, signer


def apt_packages(repo, arch, keyring, workdir):
    text, index_base, signer = apt_signed_release(repo, keyring, workdir)
    fields, entries = release_sha256(text)
    if repo["layout"] == "flat":
        stem = "Packages"
    else:
        stem = f"{repo.get('component', 'main')}/binary-{arch}/Packages"
    for suffix in (".xz", ".gz", ""):
        if stem + suffix in entries:
            name = stem + suffix
            break
    else:
        die(f"signed Release lists no {stem} index")
    sha, size = entries[name]
    data = fetch(index_base + name)
    if hashlib.sha256(data).hexdigest() != sha or len(data) != size:
        die(f"{index_base}{name} does not match the signed Release")
    packages = [p for p in deb822(decompress(name, data).decode("utf-8"))
                if p.get("Architecture") in (arch, "all")]
    record = {"release_date": fields.get("Date", ""), "signed_by": signer,
              "index": index_base + name, "index_sha256": sha}
    return packages, record


def deb_source(package):
    source = package.get("Source", package["Package"]).split()
    name = source[0]
    version = source[1].strip("()") if len(source) > 1 else package["Version"]
    return name, version


def deb_upstream(version):
    version = version.split(":", 1)[-1]
    return version.rsplit("-", 1)[0] if "-" in version else version


def dpkg_compare(a, b):
    if a == b:
        return 0
    if subprocess.run(["dpkg", "--compare-versions", a, "lt", b], check=False).returncode == 0:
        return -1
    return 1


def select_apt(packages, repo, version):
    """Pick the rsyslog source at <version> and the newest library sources."""
    by_source = {}
    for package in packages:
        name, source_version = deb_source(package)
        by_source.setdefault(name, {}).setdefault(source_version, []).append(package)
    selected = []
    chosen = {}
    rsyslog = {v: pkgs for v, pkgs in by_source.get("rsyslog", {}).items()
               if deb_upstream(v) == version}
    if not rsyslog:
        die(f"no rsyslog {version} source version in the daily repository")
    # A daily can be rebuilt with the same upstream version (for example
    # after a library rebuild); the newest build is the one it serves.
    full_version = sorted(rsyslog, key=functools.cmp_to_key(dpkg_compare))[-1]
    pkgs = rsyslog[full_version]
    chosen["rsyslog"] = full_version
    selected.extend(pkgs)
    for library in repo.get("library_sources", []):
        versions = by_source.get(library, {})
        if not versions:
            continue
        newest = sorted(versions, key=functools.cmp_to_key(dpkg_compare))[-1]
        chosen[library] = newest
        selected.extend(versions[newest])
    return selected, chosen


def fetch_apt(repos, version, arch, out_dir, workdir):
    imported = {"packages": [], "sources": []}
    seen = {}
    rsyslog_version = None
    for repo_name, repo in repos:
        keyring = Keyring(workdir, repo["key_file"], repo["key_fingerprint"])
        repo_dir = tempfile.mkdtemp(dir=workdir)
        packages, record = apt_packages(repo, arch, keyring, repo_dir)
        selected, chosen = select_apt(packages, repo, version) if repo.get("provides_rsyslog", True) \
            else select_libraries_apt(packages, repo)
        rsyslog_version = rsyslog_version or chosen.get("rsyslog")
        record.update({"repository": repo_name, "url": repo["url"], "selected_sources": chosen})
        imported["sources"].append(record)
        base = repo["url"].rstrip("/") + "/"
        for package in selected:
            filename = os.path.basename(package["Filename"])
            if not SAFE_NAME.match(filename) or not filename.endswith(".deb"):
                die(f"unsafe package filename {package['Filename']!r}")
            if filename in seen:
                if seen[filename] != package["SHA256"]:
                    die(f"{filename} is offered with different content by two sources")
                continue
            seen[filename] = package["SHA256"]
            download(base + package["Filename"], os.path.join(out_dir, filename),
                     package["SHA256"], package.get("Size"))
            imported["packages"].append({"file": filename, "sha256": package["SHA256"],
                                         "from": repo_name})
    if not rsyslog_version:
        die("no source provided rsyslog")
    return rsyslog_version, imported


def select_libraries_apt(packages, repo):
    selected = []
    chosen = {}
    by_source = {}
    for package in packages:
        name, source_version = deb_source(package)
        by_source.setdefault(name, {}).setdefault(source_version, []).append(package)
    for library in repo.get("library_sources", []):
        versions = by_source.get(library, {})
        if versions:
            newest = sorted(versions, key=functools.cmp_to_key(dpkg_compare))[-1]
            chosen[library] = newest
            selected.extend(versions[newest])
    return selected, chosen


# --- RPM ------------------------------------------------------------------

def safe_xml(data, what):
    def refuse(*_args):
        die(f"{what}: DTD and entity declarations are not allowed")
    guard = expat.ParserCreate()
    guard.StartDoctypeDeclHandler = refuse
    guard.EntityDeclHandler = refuse
    guard.UnparsedEntityDeclHandler = refuse
    try:
        guard.Parse(data, True)
        return ET.fromstring(data)  # nosec B314 - DTD/entities refused by the guard
    except (expat.ExpatError, ET.ParseError) as error:
        die(f"{what}: not well-formed XML: {error}")
    return None


def rpm_split(nevr):
    """Split name-version-release.arch.rpm (source RPM file name)."""
    stem = nevr[:-len(".src.rpm")] if nevr.endswith(".src.rpm") else nevr
    name, version, release = stem.rsplit("-", 2)
    return name, version, release


def rpmvercmp(a, b):
    """Compare two RPM version strings the way rpm does (no tilde/caret support needed)."""
    if a == b:
        return 0
    seg = re.compile(r"(\d+|[A-Za-z]+|~|\^)")
    left = seg.findall(a)
    right = seg.findall(b)
    for x, y in zip(left, right):
        if x == y:
            continue
        if x == "~" or y == "~":
            return -1 if x == "~" else 1
        if x.isdigit() and y.isdigit():
            return (int(x) > int(y)) - (int(x) < int(y))
        if x.isdigit() != y.isdigit():
            return 1 if x.isdigit() else -1
        return (x > y) - (x < y)
    if len(left) == len(right):
        return 0
    longer = left if len(left) > len(right) else right
    nxt = longer[min(len(left), len(right))]
    if nxt == "~":
        return -1 if longer is left else 1
    return 1 if longer is left else -1


def evr_compare(a, b):
    return rpmvercmp(a[0], b[0]) or rpmvercmp(a[1], b[1])


def rpm_primary(repo, keyring, workdir):
    base = repo["url"].rstrip("/") + "/"
    repomd = os.path.join(workdir, "repomd.xml")
    with open(repomd, "wb") as stream:
        stream.write(fetch(base + "repodata/repomd.xml", 4 * 1024 * 1024))
    with open(repomd + ".asc", "wb") as stream:
        stream.write(fetch(base + "repodata/repomd.xml.asc", 1024 * 1024))
    signer = keyring.verify(repomd + ".asc", repomd)
    with open(repomd, "rb") as stream:
        root = safe_xml(stream.read(), "repomd.xml")
    for data in root.findall(REPO_NS + "data"):
        if data.get("type") != "primary":
            continue
        href = data.find(REPO_NS + "location").get("href")
        checksum = data.find(REPO_NS + "checksum")
        if not re.fullmatch(r"repodata/[A-Za-z0-9._-]+", href or ""):
            die(f"unsafe primary location {href!r}")
        if checksum is None or checksum.get("type") != "sha256":
            die("primary metadata checksum is not sha256")
        content = fetch(base + href)
        if hashlib.sha256(content).hexdigest() != checksum.text.strip():
            die(f"{href} does not match the signed repomd.xml")
        primary = safe_xml(decompress(href, content), href)
        return primary, {"signed_by": signer, "index": base + href,
                         "index_sha256": checksum.text.strip()}
    die("repomd.xml has no primary metadata")
    return None, None


def rpm_entries(primary):
    for package in primary.findall(RPM_NS + "package"):
        version = package.find(RPM_NS + "version")
        checksum = package.find(RPM_NS + "checksum")
        fmt = package.find(RPM_NS + "format")
        sourcerpm = fmt.find(RPM_RPM_NS + "sourcerpm") if fmt is not None else None
        arch = package.find(RPM_NS + "arch").text
        name = package.find(RPM_NS + "name").text
        if arch == "src":
            source = (name, version.get("ver"), version.get("rel"))
        else:
            if sourcerpm is None or not sourcerpm.text:
                continue
            source = rpm_split(sourcerpm.text)
        if checksum is None or checksum.get("type") != "sha256":
            die(f"{name}: package checksum is not sha256")
        yield {
            "name": name, "arch": arch, "source": source,
            "href": package.find(RPM_NS + "location").get("href"),
            "sha256": checksum.text.strip(),
            "size": package.find(RPM_NS + "size").get("package"),
        }


def rpm_checksig(rpm_path, package_keyring, workdir):
    dbpath = os.path.join(workdir, "rpmdb")
    if not os.path.isdir(dbpath):
        os.makedirs(dbpath)
        subprocess.run(["rpmkeys", "--dbpath", dbpath, "--import", package_keyring.armored_path],
                       check=True, capture_output=True)
    result = subprocess.run(["rpmkeys", "--dbpath", dbpath, "--checksig", "--verbose", rpm_path],
                            capture_output=True, check=False)
    output = result.stdout.decode(errors="replace")
    short_id = package_keyring.fingerprint[-8:].lower()
    if result.returncode != 0 or f"key ID {short_id}: OK" not in output:
        die(f"RPM signature of {os.path.basename(rpm_path)} does not verify with "
            f"{package_keyring.fingerprint}:\n{output}{result.stderr.decode(errors='replace')}")


def rpm_by_source(primary, arch):
    """Group the entries of a primary index by source package and EVR."""
    by_source = {}
    for entry in rpm_entries(primary):
        if entry["arch"] not in (arch, "noarch", "src"):
            continue
        name, ver, rel = entry["source"]
        by_source.setdefault(name, {}).setdefault((ver, rel), []).append(entry)
    return by_source


def select_rpm(repo_name, repo, by_source, version):
    """Pick the rsyslog source at <version> and the newest library sources."""
    chosen = {}
    selected = []
    if repo.get("provides_rsyslog", True):
        matches = {evr: e for evr, e in by_source.get("rsyslog", {}).items() if evr[0] == version}
        if not matches:
            die(f"{repo_name}: no rsyslog {version} build in the daily repository")
        # Same-version rebuilds: promote the newest, which the daily serves.
        evr = sorted(matches, key=functools.cmp_to_key(evr_compare))[-1]
        entries = matches[evr]
        chosen["rsyslog"] = "-".join(evr)
        selected.extend(entries)
    for library in repo.get("library_sources", []):
        versions = by_source.get(library, {})
        if versions:
            newest = sorted(versions, key=functools.cmp_to_key(evr_compare))[-1]
            chosen[library] = "-".join(newest)
            selected.extend(versions[newest])
    return selected, chosen


def select_srpms(repo, keyring, chosen, workdir):
    """Source RPMs of the chosen builds from the repository's SRPMS index."""
    srpm_repo = dict(repo, url=repo["srpm_url"])
    primary, record = rpm_primary(srpm_repo, keyring, tempfile.mkdtemp(dir=workdir))
    wanted = {(name, *evr.split("-", 1)) for name, evr in chosen.items()}
    selected = [dict(entry, base=srpm_repo["url"]) for entry in rpm_entries(primary)
                if entry["arch"] == "src" and entry["source"] in wanted]
    record["url"] = srpm_repo["url"]
    return selected, record


def copy_rpm(entry, base, out_dir, with_sources, seen):
    """Download one verified package; return its path, or None if skipped."""
    filename = os.path.basename(entry["href"])
    if not SAFE_NAME.match(filename) or not filename.endswith(".rpm"):
        die(f"unsafe package filename {entry['href']!r}")
    if entry["href"].startswith("/") or ".." in entry["href"].split("/"):
        die(f"unsafe package location {entry['href']!r}")
    if filename in seen:
        if seen[filename] != entry["sha256"]:
            die(f"{filename} is offered with different content by two sources")
        return None
    seen[filename] = entry["sha256"]
    subdir = "srpm" if filename.endswith(".src.rpm") else "rpms"
    if subdir == "srpm" and not with_sources:
        return None
    path = os.path.join(out_dir, subdir, filename)
    download(entry.get("base", base).rstrip("/") + "/" + entry["href"], path,
             entry["sha256"], entry["size"])
    return path


def fetch_rpm(repos, version, arch, out_dir, workdir, with_sources):
    imported = {"packages": [], "sources": []}
    rsyslog_version = None
    os.makedirs(os.path.join(out_dir, "rpms"), exist_ok=True)
    os.makedirs(os.path.join(out_dir, "srpm"), exist_ok=True)
    seen = {}
    for repo_name, repo in repos:
        url = repo["url"].replace("{arch}", arch)
        repo = dict(repo, url=url)
        keyring = Keyring(workdir, repo["key_file"], repo["key_fingerprint"])
        package_keyring = None
        if repo.get("package_key_file"):
            package_keyring = Keyring(workdir, repo["package_key_file"],
                                      repo["package_key_fingerprint"])
        primary, record = rpm_primary(repo, keyring, tempfile.mkdtemp(dir=workdir))
        selected, chosen = select_rpm(repo_name, repo, rpm_by_source(primary, arch), version)
        rsyslog_version = rsyslog_version or chosen.get("rsyslog")
        record.update({"repository": repo_name, "url": url, "selected_sources": chosen})
        imported["sources"].append(record)
        if repo.get("srpm_url") and with_sources:
            srpms, srpm_record = select_srpms(repo, keyring, chosen, workdir)
            selected.extend(srpms)
            srpm_record["repository"] = repo_name
            imported["sources"].append(srpm_record)
        for entry in selected:
            path = copy_rpm(entry, url, out_dir, with_sources, seen)
            if path is None:
                continue
            if package_keyring:
                rpm_checksig(path, package_keyring, workdir)
            imported["packages"].append({"file": os.path.basename(path), "sha256": entry["sha256"],
                                         "from": repo_name})
    if not rsyslog_version:
        die("no source provided rsyslog")
    return rsyslog_version, imported


# --- commands -------------------------------------------------------------

def cmd_list_targets(args):
    family = None
    if args[:1] == ["--family"] and len(args) == 2:
        family = args[1]
    elif args:
        die("usage: list-targets [--family apt|rpm]")
    for name, config in sorted(load_sources()["targets"].items()):
        if family is None or config["family"] == family:
            print(name)


def cmd_show(args):
    if len(args) != 2:
        die("usage: show <target> <origin>")
    sources = load_sources()
    config = target_config(sources, args[0])
    if args[1] not in config.get("origins", {}):
        die(f"target {args[0]} has no origin {args[1]!r}")
    origin = config["origins"][args[1]]
    out = {key: value for key, value in config.items() if key != "origins"}
    out["origin"] = args[1]
    out["architectures"] = origin["architectures"]
    out["repositories"] = origin["repositories"]
    print(json.dumps(out, sort_keys=True))


RUNNERS = {"amd64": "ubuntu-24.04", "x86_64": "ubuntu-24.04",
           "arm64": "ubuntu-24.04-arm", "aarch64": "ubuntu-24.04-arm"}


def cmd_plan(args):
    """Print GitHub Actions outputs (key=value lines) for one import run."""
    if len(args) != 3:
        die("usage: plan <target> <origin> <version>")
    target, origin, version = args[:3]
    sources = load_sources()
    config = target_config(sources, target)
    if origin not in config.get("origins", {}):
        die(f"target {target} has no origin {origin!r}")
    plan = [(arch, origin, version) for arch in config["origins"][origin]["architectures"]]
    for _arch, _origin, entry_version in plan:
        if not re.fullmatch(r"8\.[0-9]{4}\.(0|[1-9][0-9]*)", entry_version):
            die(f"version {entry_version!r} is not an upstream rsyslog version like 8.2612.1")
    arches = [entry[0] for entry in plan]
    matrix = [{"arch": arch, "runner": RUNNERS[arch], "first": index == 0,
               "origin": arch_origin, "version": arch_version}
              for index, (arch, arch_origin, arch_version) in enumerate(plan)]
    values = {
        "family": config["family"],
        "label": config["label"],
        "prefix": config["prefix"],
        "public_url": "https://packages.rsyslog.com/" + config["prefix"],
        "image": config["image"],
        "suite": config.get("suite", ""),
        "component": config.get("component", ""),
        "repo_name": config.get("repo_name", ""),
        "architectures": " ".join(arches),
        "extra_package_keys": " ".join(config.get("extra_package_keys", [])),
        "matrix": json.dumps({"include": matrix}, separators=(",", ":")),
    }
    for key, value in values.items():
        if "\n" in value:
            die(f"{key} must not contain a newline")
        print(f"{key}={value}")


def cmd_apk_args(args):
    """Print, one per line, the arguments of apk-scheduled-stable-fetch.sh
    after <out-dir> for one APK target and architecture."""
    if len(args) != 4:
        die("usage: apk-args <target> <origin> <version> <arch>")
    target, origin, version, arch = args
    sources = load_sources()
    config, _entry, repos = origin_config(sources, target, origin, arch)
    if config["family"] != "apk":
        die(f"target {target} is not an APK target")
    first = repos[0][1]
    key_path = os.path.relpath(os.path.join(KEY_DIR, first["key_file"]), REPO_ROOT)
    values = [key_path, first["key_sha256"], version, target, arch]
    for _name, repo in repos:
        if (repo["key_file"], repo["key_sha256"]) != (first["key_file"], first["key_sha256"]):
            die("all repositories of an APK target must share one key")
        values += [repo["url"].replace("{arch}", arch).rstrip("/"),
                   ",".join(repo.get("library_sources", []))]
    for value in values:
        print(value)


def cmd_fetch(args):
    with_sources = True
    if args[:1] == ["--no-source-packages"]:
        with_sources = False
        args = args[1:]
    if len(args) != 5:
        die("usage: fetch [--no-source-packages] <target> <origin> <version> <arch> <out-dir>")
    target, origin, version, arch, out_dir = args
    if not re.fullmatch(r"8\.[0-9]{4}\.(0|[1-9][0-9]*)", version):
        die(f"version {version!r} is not an upstream rsyslog version like 8.2612.1")
    sources = load_sources()
    config, _entry, repos = origin_config(sources, target, origin, arch)
    os.makedirs(out_dir, exist_ok=True)
    if os.listdir(out_dir):
        die(f"output directory {out_dir} is not empty")
    workdir = tempfile.mkdtemp(prefix="scheduled-stable-import-")
    os.chmod(workdir, 0o700)
    try:
        if config["family"] == "apt":
            full_version, imported = fetch_apt(repos, version, arch, out_dir, workdir)
        elif config["family"] == "rpm":
            full_version, imported = fetch_rpm(repos, version, arch, out_dir, workdir, with_sources)
        else:
            raise SystemExit(f"scheduled-stable-import: family {config['family']!r} is fetched "
                             "by apk-scheduled-stable-fetch.sh (see apk-args)")
    finally:
        shutil.rmtree(workdir, ignore_errors=True)
    record = {
        "format": "rsyslog-scheduled-stable-import v1",
        "target": target,
        "origin": origin,
        "architecture": arch,
        "upstream_version": version,
        "rsyslog_package_version": full_version,
        "sources": imported["sources"],
        "packages": sorted(imported["packages"], key=lambda p: p["file"]),
    }
    with open(os.path.join(out_dir, "import.json"), "w", encoding="utf-8") as stream:
        json.dump(record, stream, indent=2, sort_keys=True)
        stream.write("\n")
    print(full_version)


def main(argv):
    if not argv:
        die(__doc__.strip().split("\n\n")[1])
    command, args = argv[0], argv[1:]
    commands = {"list-targets": cmd_list_targets, "show": cmd_show, "plan": cmd_plan,
                "fetch": cmd_fetch, "apk-args": cmd_apk_args}
    if command not in commands:
        die(f"unknown command {command!r}")
    commands[command](args)


if __name__ == "__main__":
    main(sys.argv[1:])
