#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Decide whether a daily stable APT target has new build inputs.

The scheduled Debian and Ubuntu daily stable workflows call this helper in
their preflight job.  It compares the inputs of the build about to start with
the inputs recorded for the package that is actually published for the same
target.  The published state, not the last started or green CI run, is the
reference: a run that failed or never reached the archive leaves the old
record in place, so its changes are built again on the next run.

Commands:

record     Describe the build inputs of one target as JSON.  The build job
           embeds the same record in each architecture's manifest.json,
           which the publication copies to
           <archive>/snapshots/<date>/<version>/<arch>/manifest.json.
published  Read the signed indexes that debian-daily-stable.sh
           fetch-verified-indexes stored, find the newest published rsyslog
           binary per architecture and load the build-input record of that
           exact package from its snapshot manifest.  The manifest is only
           accepted when its rsyslog .deb checksum matches the signed index.
decide     Compare a record with the published state and print the decision.
           Unchanged inputs still build when the signed metadata expires
           within --refresh-before-seconds (default two days).
summarize  Print a record as Markdown for the job summary.

Exit status: 0 on success, 1 on usage or input errors, 3 when the published
state cannot be read (network failure, unexpected HTTP status).  Callers must
not treat exit status 3 as "nothing published yet".
"""

import argparse
import datetime as dt
import email.utils
import hashlib
import importlib.util
import json
import lzma
import os
from pathlib import Path
import subprocess
import sys
import time
import urllib.error
import urllib.request

SCHEMA = 1

# The publish jobs sign Release with a 7-day Valid-Until.  Publish again when
# less than this remains, even with unchanged inputs, so APT clients never see
# expired metadata; two days leave room for one failed nightly run.
DEFAULT_REFRESH_BEFORE_SECONDS = 2 * 24 * 3600

# Paths in the source checkout that never reach the dist tarball or the
# package build.  Everything else counts, so an unknown new path triggers a
# build instead of being silently ignored.  The target's own packaging files
# under .github/ and devtools/release/ are covered by PACKAGING_INPUTS below,
# read from the automation checkout that actually runs the build.
SOURCE_EXCLUDES = (
    ".agent",
    ".claude",
    ".codex",
    ".github",
    "AGENTS.local.md",
    "AGENTS.md",
    "CLAUDE.md",
    "doc/ai",
)

# Automation-checkout files whose content shapes the Debian-family source
# and binary packages.  The workflow file and the target policy are added
# per target.  test-daily-build-inputs.py checks that every devtools/ or
# .github/ file the workflows reference is either listed here or explicitly
# classified as not affecting the packages.
PACKAGING_INPUTS = (
    ".github/daily-stable-package-features.yml",
    ".github/scripts/debian_package_build.sh",
    "devtools/release/daily-build-inputs.py",
    "devtools/release/daily-version.py",
    "devtools/release/debian-daily-stable.sh",
    "devtools/release/package-feature-overlay.py",
    "devtools/release/sister-lib-deb.sh",
    "devtools/release/upstream_patch_detect.py",
)


class StateUnavailable(Exception):
    """The published state could not be read; do not guess."""


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":")).encode("utf-8")


def git(source_dir, *args):
    return subprocess.run(
        ["git", "-C", str(source_dir), *args],
        check=True, capture_output=True,
    ).stdout


def is_excluded(path):
    return any(path == prefix or path.startswith(prefix + "/") for prefix in SOURCE_EXCLUDES)


def source_inputs(source_dir):
    commit = git(source_dir, "rev-parse", "HEAD^{commit}").decode().strip()
    # ls-tree lists mode, object id and path of every tracked file; the
    # digest of the relevant entries changes exactly when relevant tracked
    # content changes.  (ls-tree does not support exclude pathspecs.)
    entries = git(source_dir, "ls-tree", "-r", "-z", "--full-tree", "HEAD").split(b"\0")
    listing = b"\0".join(
        entry for entry in entries
        if entry and not is_excluded(entry.split(b"\t", 1)[1].decode("utf-8", "surrogateescape"))
    )
    if not listing:
        raise ValueError(f"no relevant files found in {source_dir}")
    return {
        "commit": commit,
        "tree_sha256": sha256_bytes(listing),
        "excluded_paths": list(SOURCE_EXCLUDES),
    }


def referenced_files(automation_dir, rel):
    """Files a JSON policy references relative to its own directory.

    Target policies name replacement patches and similar content this way;
    the build reads them, so their content is a packaging input too.
    """
    root = Path(automation_dir).resolve()
    policy = root / rel
    try:
        data = json.loads(policy.read_text(encoding="utf-8"))
    except (ValueError, UnicodeDecodeError):
        return set()
    found = set()
    stack = [data]
    while stack:
        item = stack.pop()
        if isinstance(item, dict):
            stack.extend(item.values())
        elif isinstance(item, list):
            stack.extend(item)
        elif isinstance(item, str) and "/" in item and "\n" not in item:
            candidate = (policy.parent / item).resolve()
            if candidate.is_file() and root in candidate.parents:
                found.add(candidate.relative_to(root).as_posix())
    return found


def packaging_inputs(automation_dir, extra_files):
    files = {}
    selected = set(PACKAGING_INPUTS) | set(extra_files)
    for rel in sorted(selected):
        if (Path(automation_dir) / rel).is_file():
            selected |= referenced_files(automation_dir, rel)
    for rel in sorted(selected):
        path = Path(automation_dir) / rel
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"packaging input {rel} is missing or not a regular file")
        files[rel] = sha256_bytes(path.read_bytes())
    return {"files": files, "sha256": sha256_bytes(canonical(files))}


def strip_epoch(version):
    return version.split(":", 1)[1] if ":" in version else version


def make_record(target, builder, source, packaging, native_version):
    native_version = strip_epoch(native_version.strip())
    if not native_version:
        raise ValueError("native packaging baseline version is empty")
    fingerprint_input = {
        "schema": SCHEMA,
        "target": target,
        "builder": builder,
        "source_tree_sha256": source["tree_sha256"],
        "packaging_sha256": packaging["sha256"],
        "native_baseline_version": native_version,
    }
    return {
        "schema": SCHEMA,
        "target": target,
        "builder": builder,
        "source": source,
        "packaging": packaging,
        "native_baseline": {"package": "rsyslog", "version": native_version},
        "fingerprint": sha256_bytes(canonical(fingerprint_input)),
    }


def load_daily_version():
    path = Path(__file__).with_name("daily-version.py")
    spec = importlib.util.spec_from_file_location("daily_version", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def parse_packages(path):
    with lzma.open(path, "rt", encoding="utf-8") as fh:
        text = fh.read()
    stanzas = []
    for block in text.split("\n\n"):
        fields = {}
        key = None
        for line in block.splitlines():
            if line.startswith((" ", "\t")) and key:
                fields[key] += "\n" + line.strip()
            elif ":" in line:
                key, value = line.split(":", 1)
                fields[key] = value.strip()
        if fields:
            stanzas.append(fields)
    return stanzas


def dpkg_version_gt(left, right):
    return subprocess.run(
        ["dpkg", "--compare-versions", left, "gt", right], check=False
    ).returncode == 0


def newest_rsyslog(stanzas, arch):
    best = None
    for stanza in stanzas:
        if stanza.get("Package") != "rsyslog" or stanza.get("Architecture") != arch:
            continue
        if best is None or dpkg_version_gt(stanza["Version"], best["Version"]):
            best = stanza
    return best


def fetch(url):
    """Return the body, or None on HTTP 404.  Raise StateUnavailable otherwise."""
    allowed = ("https://",)
    # Same test hook as debian-daily-stable.sh: the loopback fixture in
    # test-daily-build-inputs.py serves plain HTTP.  Production stays HTTPS.
    if os.environ.get("ARCHIVE_FETCH_ALLOW_HTTP") == "true":
        allowed += ("http://",)
    if not url.startswith(allowed):
        raise StateUnavailable(f"refusing non-HTTPS URL {url}")

    class RedirectHandler(urllib.request.HTTPRedirectHandler):
        # Like curl --proto-redir =https in debian-daily-stable.sh: never
        # follow a redirect to another scheme.
        def redirect_request(self, req, fp, code, msg, headers, newurl):
            if not newurl.startswith(allowed):
                raise StateUnavailable(f"refusing redirect to {newurl}")
            return super().redirect_request(req, fp, code, msg, headers, newurl)

    opener = urllib.request.build_opener(RedirectHandler)
    retries = max(1, int(os.environ.get("ARCHIVE_FETCH_RETRIES", "3")))
    last_error = None
    for attempt in range(1, retries + 1):
        request = urllib.request.Request(url, headers={"Cache-Control": "no-cache"})
        try:
            # Scheme checked above and on every redirect.
            with opener.open(request, timeout=30) as response:  # nosec B310
                return response.read()
        except urllib.error.HTTPError as error:
            if error.code == 404:
                return None
            last_error = f"HTTP {error.code}"
        except (urllib.error.URLError, OSError) as error:
            last_error = str(error)
        if attempt < retries:
            time.sleep(5 * attempt)
    raise StateUnavailable(f"cannot download {url}: {last_error}")


def published_arch_state(repo_url, stanzas, arch, target):
    stanza = newest_rsyslog(stanzas, arch)
    if stanza is None:
        return {"state": "missing", "detail": f"no rsyslog {arch} package in the signed index"}
    version = stanza["Version"]
    result = {"version": version}
    upstream = strip_epoch(version).rsplit("-", 1)[0]
    try:
        day = load_daily_version().version_date(upstream)
    except ValueError:
        result.update(state="no-record", detail=f"{version} is not a calendar daily version")
        return result
    url = (f"{repo_url.rstrip('/')}/snapshots/{day.isoformat()}/"
           f"{strip_epoch(version)}/{arch}/manifest.json")
    result["manifest_url"] = url
    body = fetch(url)
    if body is None:
        result.update(state="no-record", detail="snapshot manifest is missing (HTTP 404)")
        return result
    try:
        manifest = json.loads(body)
    except ValueError:
        result.update(state="no-record", detail="snapshot manifest is not valid JSON")
        return result
    deb_name = f"rsyslog_{strip_epoch(version)}_{arch}.deb"
    listed = {entry.get("name"): entry.get("sha256") for entry in manifest.get("files", [])}
    expected = (stanza.get("SHA256") or "").lower()
    if (manifest.get("version") != version or manifest.get("architecture") != arch
            or not expected or listed.get(deb_name, "").lower() != expected):
        # Do not trust a record that does not describe the signed package.
        result.update(state="no-record",
                      detail="snapshot manifest does not match the signed index")
        return result
    inputs = manifest.get("build_inputs")
    if not isinstance(inputs, dict) or not inputs.get("fingerprint"):
        result.update(state="no-record",
                      detail="published package predates build-input records")
        return result
    if inputs.get("target") != target:
        result.update(state="no-record", detail=f"record is for {inputs.get('target')}")
        return result
    result.update(state="recorded", build_inputs=inputs)
    return result


def release_valid_until(release_file):
    """Valid-Until of a verified Release text as an aware datetime, or None."""
    for line in Path(release_file).read_text(encoding="utf-8").splitlines():
        if not line:
            break
        if line.startswith("Valid-Until:"):
            return email.utils.parsedate_to_datetime(line.split(":", 1)[1].strip())
    return None


def published_state(indexes_dir, repo_url, component, arches, target, release_file=None):
    indexes = {arch: Path(indexes_dir) / component / f"binary-{arch}" / "Packages.xz"
               for arch in arches}
    present = [arch for arch, path in indexes.items() if path.is_file()]
    if not present:
        return {"state": "first-publication", "target": target, "architectures": {}}
    if len(present) != len(arches):
        raise StateUnavailable("verified indexes are incomplete: "
                               + ", ".join(sorted(set(arches) - set(present))))
    result = {"state": "published", "target": target, "architectures": {}}
    valid_until = release_valid_until(release_file) if release_file else None
    if valid_until:
        result["valid_until"] = valid_until.astimezone(dt.timezone.utc).isoformat()
    for arch in arches:
        result["architectures"][arch] = published_arch_state(
            repo_url, parse_packages(indexes[arch]), arch, target)
    return result


COMPONENTS = (
    ("source", lambda r: r.get("source", {}).get("tree_sha256")),
    ("packaging", lambda r: r.get("packaging", {}).get("sha256")),
    ("native_baseline", lambda r: r.get("native_baseline", {}).get("version")),
    ("builder", lambda r: r.get("builder")),
    ("schema", lambda r: r.get("schema")),
)


def changed_components(current, recorded):
    return [name for name, get in COMPONENTS if get(current) != get(recorded)]


def decide(current, published, now=None,
           refresh_before_seconds=DEFAULT_REFRESH_BEFORE_SECONDS):
    state = published.get("state")
    if state == "first-publication":
        return {"decision": "build", "change_state": "first-publication",
                "reason": "nothing has been published for this target yet"}
    if state != "published":
        raise ValueError(f"unexpected published state {state!r}")
    reasons = []
    versions = set()
    for arch, info in sorted(published["architectures"].items()):
        if info["state"] != "recorded":
            reasons.append(f"{arch}: {info['detail']}")
            continue
        versions.add(info["version"])
        recorded = info["build_inputs"]
        if recorded["fingerprint"] != current["fingerprint"]:
            components = changed_components(current, recorded) or ["fingerprint"]
            reasons.append(f"{arch}: {', '.join(components)} changed since "
                           f"{info['version']}")
    if reasons:
        unrecorded = all(info["state"] != "recorded"
                         for info in published["architectures"].values())
        return {"decision": "build",
                "change_state": "no-comparable-record" if unrecorded else "changed",
                "reason": "; ".join(reasons)}
    if published.get("valid_until"):
        now = now or dt.datetime.now(dt.timezone.utc)
        valid_until = dt.datetime.fromisoformat(published["valid_until"])
        if valid_until - now < dt.timedelta(seconds=refresh_before_seconds):
            return {"decision": "build", "change_state": "metadata-refresh",
                    "reason": f"inputs unchanged, but the signed metadata expires "
                              f"{published['valid_until']}"}
    return {"decision": "skip", "change_state": "unchanged",
            "reason": "build inputs match published " + ", ".join(sorted(versions))}


def summarize(record):
    return "\n".join((
        f"- Source commit: `{record['source']['commit']}`",
        f"- Native packaging baseline: `rsyslog {record['native_baseline']['version']}`",
        f"- Packaging inputs: `{record['packaging']['sha256']}`",
        f"- Build inputs fingerprint: `{record['fingerprint']}`",
    ))


def write_json(path, value):
    data = json.dumps(value, indent=2, sort_keys=True) + "\n"
    if path == "-":
        sys.stdout.write(data)
    else:
        Path(path).write_text(data, encoding="utf-8")


def read_json(path):
    return json.loads(Path(path).read_text(encoding="utf-8"))


def github_output(values):
    output = os.environ.get("GITHUB_OUTPUT")
    if not output:
        return
    with open(output, "a", encoding="utf-8") as fh:
        for key, value in values.items():
            if "\n" in str(value):
                raise ValueError(f"output {key} must be a single line")
            fh.write(f"{key}={value}\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)

    record = commands.add_parser("record")
    record.add_argument("--target", required=True, help="e.g. ubuntu/26.04")
    record.add_argument("--builder", required=True, help="build container image")
    record.add_argument("--source-dir", required=True)
    record.add_argument("--automation-dir", required=True)
    record.add_argument("--packaging-file", action="append", default=[],
                        help="target-specific file relative to the automation checkout")
    record.add_argument("--native-version", required=True)
    record.add_argument("--output", required=True)

    published = commands.add_parser("published")
    published.add_argument("--indexes-dir", required=True, help="<repo-dir>/dists/<suite>")
    published.add_argument("--repo-url", required=True)
    published.add_argument("--component", required=True)
    published.add_argument("--target", required=True)
    published.add_argument("--arch", action="append", required=True)
    published.add_argument("--release-file", help="verified Release text of the indexes")
    published.add_argument("--output", required=True)

    summary = commands.add_parser("summarize")
    summary.add_argument("record")

    dec = commands.add_parser("decide")
    dec.add_argument("--current", required=True)
    dec.add_argument("--published", required=True)
    dec.add_argument("--output", default="-")
    dec.add_argument("--now", help="ISO 8601 time to evaluate Valid-Until against (tests)")
    dec.add_argument("--refresh-before-seconds", type=int,
                     default=DEFAULT_REFRESH_BEFORE_SECONDS)

    args = parser.parse_args()
    try:
        if args.command == "record":
            value = make_record(
                args.target, args.builder, source_inputs(args.source_dir),
                packaging_inputs(args.automation_dir, args.packaging_file),
                args.native_version)
            write_json(args.output, value)
            github_output({"fingerprint": value["fingerprint"]})
            print(f"build inputs fingerprint {value['fingerprint']}")
        elif args.command == "published":
            write_json(args.output, published_state(
                args.indexes_dir, args.repo_url, args.component, args.arch, args.target,
                args.release_file))
        elif args.command == "summarize":
            print(summarize(read_json(args.record)))
        else:
            now = dt.datetime.fromisoformat(args.now) if args.now else None
            value = decide(read_json(args.current), read_json(args.published),
                           now, args.refresh_before_seconds)
            write_json(args.output, value)
            github_output(value)
    except StateUnavailable as error:
        print(f"ERROR: published archive state unavailable: {error}", file=sys.stderr)
        sys.exit(3)
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
