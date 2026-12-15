#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate per-distribution exposure profiles for rsyslog.

Security assessments must answer, for every relevant distribution and for
rsyslog's own packages: which rsyslog version ships, which modules and
actions the shipped configuration activates, which network inputs listen,
whether rsyslogd keeps root or drops privileges, which systemd hardening the
unit applies, and whether AppArmor or SELinux confines the daemon.

This script derives those facts from public package metadata and the
package files themselves (rsyslog.conf, rsyslog.d, the systemd unit and any
AppArmor profile).  It never installs or runs a package.  Facts that cannot
be read from a package, such as whether a distribution enables SELinux by
default, come from a small static table and are labelled as such.

The output keys match the distribution keys used for per-case exposure rows
in security assessments (for example ``debian-12``, ``rhel-9``,
``adiscon-ppa`` and ``docker``).
"""

from __future__ import annotations

import argparse
import datetime
import fnmatch
import gzip
import io
import json
import lzma
import posixpath
import re
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.parse
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))

from generate_distro_component_map import (  # noqa: E402
    ar_members,
    fetch_url,
    parse_apkindex,
    repodata_location,
    zstd_decompress,
)

import defusedxml.ElementTree as ET  # noqa: E402

SCHEMA_VERSION = 1

# Package paths that describe how rsyslogd runs.  Paths are relative, without
# a leading slash, as they appear in package payloads.
WANTED_PATTERNS = (
    "etc/rsyslog.conf",
    "etc/rsyslog.d/*",
    "etc/rsyslog/*",
    "lib/systemd/system/rsyslog*.service",
    "usr/lib/systemd/system/rsyslog*.service",
    "etc/apparmor.d/*rsyslog*",
    "etc/default/rsyslog",
    "etc/sysconfig/rsyslog",
    "etc/conf.d/rsyslog",
    "etc/init.d/rsyslog",
    "usr/share/rsyslog/*.conf",
)
MAX_WANTED_FILE = 256 * 1024

NETWORK_INPUTS = {
    "imudp", "imtcp", "imptcp", "imrelp", "imgssapi", "imhttp", "imdtls",
    "imbeats", "imczmq", "im3195",
}
# imkafka and imhiredis are clients of a broker, not listeners.
# Output modules that are compiled into rsyslogd and need no module() load.
BUILTIN_ACTIONS = {"omfile", "omfwd", "omusrmsg", "ompipe", "omdiscard", "omshell"}
SYSTEMD_KEYS = (
    "User", "Group", "ExecStart", "Type", "ProtectSystem", "ProtectHome",
    "PrivateTmp", "PrivateDevices", "NoNewPrivileges", "CapabilityBoundingSet",
    "AmbientCapabilities", "ReadWritePaths", "ReadOnlyPaths", "ProtectKernelTunables",
    "ProtectKernelModules", "ProtectKernelLogs", "ProtectControlGroups", "ProtectClock",
    "ProtectHostname", "RestrictAddressFamilies", "RestrictNamespaces", "SystemCallFilter",
    "MemoryDenyWriteExecute", "LockPersonality",
)


@dataclass(frozen=True)
class Target:
    key: str
    label: str
    kind: str  # deb, rpm, apk, arch, docker
    urls: tuple[str, ...] = ()
    package: str = "rsyslog"
    proxy_for: str | None = None
    mac_default: dict[str, str] = field(default_factory=dict)


APPARMOR_UBUNTU = {"framework": "apparmor", "enabled_by_default": "yes",
                   "basis": "AppArmor is enabled by default on Ubuntu"}
APPARMOR_DEBIAN = {"framework": "apparmor", "enabled_by_default": "yes",
                   "basis": "AppArmor is enabled by default since Debian 10"}
SELINUX_REDHAT = {"framework": "selinux", "enabled_by_default": "yes", "mode": "enforcing",
                  "domain": "syslogd_t",
                  "basis": "SELinux targeted policy enforcing by default; rsyslogd runs as syslogd_t "
                           "(policy module 'logging' in selinux-policy, not part of the rsyslog package)"}
SELINUX_OPENSUSE = {"framework": "selinux", "enabled_by_default": "yes", "mode": "enforcing",
                    "domain": "syslogd_t",
                    "basis": "SELinux is the default for new installations; policy derived from the "
                             "Fedora reference policy (not verified per release)"}
NO_MAC = {"framework": "none", "enabled_by_default": "no", "basis": "no MAC framework enabled by default"}


def _deb(base: str, suites: tuple[str, ...], component: str = "main", ext: str = "gz") -> tuple[str, ...]:
    return tuple(f"{base}/dists/{s}/{component}/binary-amd64/Packages.{ext}" for s in suites)


def _debian(codename: str) -> tuple[str, ...]:
    return (_deb("https://deb.debian.org/debian", (codename, f"{codename}-updates"))
            + _deb("https://deb.debian.org/debian-security", (f"{codename}-security",)))


def _ubuntu(codename: str) -> tuple[str, ...]:
    return _deb("https://archive.ubuntu.com/ubuntu", (codename, f"{codename}-updates", f"{codename}-security"))


def _alma(release: str) -> tuple[str, ...]:
    return tuple(f"https://repo.almalinux.org/almalinux/{release}/{repo}/x86_64/os/repodata/repomd.xml"
                 for repo in ("BaseOS", "AppStream"))


def _fedora(release: str) -> tuple[str, ...]:
    base = "https://dl.fedoraproject.org/pub/fedora/linux"
    return (f"{base}/releases/{release}/Everything/x86_64/os/repodata/repomd.xml",
            f"{base}/updates/{release}/Everything/x86_64/repodata/repomd.xml")


TARGETS = (
    Target("debian-12", "Debian 12 (bookworm)", "deb", _debian("bookworm"), mac_default=APPARMOR_DEBIAN),
    Target("debian-13", "Debian 13 (trixie)", "deb", _debian("trixie"), mac_default=APPARMOR_DEBIAN),
    Target("ubuntu-22.04", "Ubuntu 22.04 LTS", "deb", _ubuntu("jammy"), mac_default=APPARMOR_UBUNTU),
    Target("ubuntu-24.04", "Ubuntu 24.04 LTS", "deb", _ubuntu("noble"), mac_default=APPARMOR_UBUNTU),
    Target("ubuntu-26.04", "Ubuntu 26.04 LTS", "deb", _ubuntu("resolute"), mac_default=APPARMOR_UBUNTU),
    Target("rhel-8", "RHEL 8 family", "rpm", _alma("8"), proxy_for="AlmaLinux 8 binary rebuild",
           mac_default=SELINUX_REDHAT),
    Target("rhel-9", "RHEL 9 family", "rpm", _alma("9"), proxy_for="AlmaLinux 9 binary rebuild",
           mac_default=SELINUX_REDHAT),
    Target("rhel-10", "RHEL 10 family", "rpm", _alma("10"), proxy_for="AlmaLinux 10 binary rebuild",
           mac_default=SELINUX_REDHAT),
    Target("fedora-44", "Fedora 44", "rpm", _fedora("44"), mac_default=SELINUX_REDHAT),
    Target("fedora-45", "Fedora 45", "rpm", _fedora("45"), mac_default=SELINUX_REDHAT),
    Target("opensuse-leap-16.0", "openSUSE Leap 16.0", "rpm",
           ("https://download.opensuse.org/distribution/leap/16.0/repo/oss/repodata/repomd.xml",
            "https://download.opensuse.org/distribution/leap/16.0/repo/oss/x86_64/repodata/repomd.xml"),
           proxy_for="also the basis of SUSE Linux Enterprise 16", mac_default=SELINUX_OPENSUSE),
    Target("opensuse-tumbleweed", "openSUSE Tumbleweed", "rpm",
           ("https://download.opensuse.org/tumbleweed/repo/oss/repodata/repomd.xml",),
           mac_default=SELINUX_OPENSUSE),
    Target("alpine-3.23", "Alpine 3.23", "apk", ("https://dl-cdn.alpinelinux.org/alpine/v3.23/main/x86_64/",),
           mac_default=NO_MAC),
    Target("alpine-3.24", "Alpine 3.24", "apk", ("https://dl-cdn.alpinelinux.org/alpine/v3.24/main/x86_64/",),
           mac_default=NO_MAC),
    Target("arch", "Arch Linux", "arch", ("https://geo.mirror.pkgbuild.com/extra/os/x86_64/extra.db",),
           mac_default=NO_MAC),
    Target("adiscon-ppa", "Adiscon PPA v8-stable (Ubuntu 24.04)", "deb",
           _deb("https://ppa.launchpadcontent.net/adiscon/v8-stable/ubuntu", ("noble",)),
           mac_default=APPARMOR_UBUNTU),
    Target("adiscon-daily", "rsyslog daily stable (packages.rsyslog.com, Ubuntu 26.04)", "deb",
           _deb("https://packages.rsyslog.com/apt/daily-stable/ubuntu/26.04", ("resolute",), ext="xz"),
           mac_default=APPARMOR_UBUNTU),
    Target("adiscon-rpm", "Adiscon RPM v8-stable (EL 9)", "rpm",
           ("https://rpms.adiscon.com/v8-stable/epel-9/x86_64/repodata/repomd.xml",),
           mac_default=SELINUX_REDHAT),
    Target("docker", "rsyslog container images (from packaging/docker/rsyslog)", "docker",
           mac_default={"framework": "container-runtime", "enabled_by_default": "unclear",
                        "basis": "confinement depends on the container runtime (seccomp, AppArmor docker-default)"}),
)


# --------------------------------------------------------------------------
# Version comparison


def _rpm_segments(s: str) -> list[str]:
    return re.findall(r"~|\^|[0-9]+|[A-Za-z]+", s)


def rpmvercmp(a: str, b: str) -> int:
    """Compare two RPM version or release strings like rpmvercmp(3)."""
    if a == b:
        return 0
    sa, sb = _rpm_segments(a), _rpm_segments(b)
    while True:
        x = sa.pop(0) if sa else None
        y = sb.pop(0) if sb else None
        if x is None and y is None:
            return 0
        if x == "~" or y == "~":
            if x != y:
                return -1 if x == "~" else 1
            continue
        if x == "^" or y == "^":
            if x == y:
                continue
            if x is None:
                return -1
            if y is None:
                return 1
            return 1 if x == "^" else -1
        if x is None:
            return -1
        if y is None:
            return 1
        if x.isdigit() != y.isdigit():
            return 1 if x.isdigit() else -1
        if x.isdigit():
            if int(x) != int(y):
                return 1 if int(x) > int(y) else -1
        elif x != y:
            return 1 if x > y else -1


def evr_cmp(a: tuple[str, str, str], b: tuple[str, str, str]) -> int:
    ea, eb = int(a[0] or 0), int(b[0] or 0)
    if ea != eb:
        return 1 if ea > eb else -1
    return rpmvercmp(a[1], b[1]) or rpmvercmp(a[2], b[2])


def _deb_order(c: str) -> int:
    if c == "~":
        return -1
    if c.isalpha():
        return ord(c)
    return ord(c) + 256 if c else 0


def _deb_part_cmp(a: str, b: str) -> int:
    while a or b:
        na = re.match(r"[^0-9]*", a).group(0)
        nb = re.match(r"[^0-9]*", b).group(0)
        a, b = a[len(na):], b[len(nb):]
        for i in range(max(len(na), len(nb))):
            oa = _deb_order(na[i]) if i < len(na) else 0
            ob = _deb_order(nb[i]) if i < len(nb) else 0
            if oa != ob:
                return 1 if oa > ob else -1
        da = re.match(r"[0-9]*", a).group(0)
        db = re.match(r"[0-9]*", b).group(0)
        a, b = a[len(da):], b[len(db):]
        if int(da or 0) != int(db or 0):
            return 1 if int(da or 0) > int(db or 0) else -1
    return 0


def debvercmp(a: str, b: str) -> int:
    """Compare two Debian version strings like dpkg --compare-versions."""
    def split(v: str) -> tuple[int, str, str]:
        epoch, _, rest = v.partition(":") if ":" in v else ("0", "", v)
        upstream, _, revision = rest.rpartition("-") if "-" in rest else (rest, "", "")
        return int(epoch or 0), upstream, revision
    ea, ua, ra = split(a)
    eb, ub, rb = split(b)
    if ea != eb:
        return 1 if ea > eb else -1
    return _deb_part_cmp(ua, ub) or _deb_part_cmp(ra, rb)


# --------------------------------------------------------------------------
# Package payload access


def _tar_wanted(tf: tarfile.TarFile, strip: str = "") -> tuple[dict[str, str], list[str]]:
    files: dict[str, str] = {}
    names: list[str] = []
    for member in tf:
        name = member.name
        if name.startswith("./"):
            name = name[2:]
        name = name.lstrip("/")
        if strip and name.startswith(strip):
            name = name[len(strip):]
        if not member.isfile():
            continue
        names.append(name)
        if member.size > MAX_WANTED_FILE or not any(fnmatch.fnmatch(name, p) for p in WANTED_PATTERNS):
            continue
        fh = tf.extractfile(member)
        if fh is not None:
            files["/" + name] = fh.read().decode("utf-8", errors="replace")
    return files, names


def _tar_from_bytes(data: bytes) -> tuple[dict[str, str], list[str]]:
    if data[:4] == b"\x28\xb5\x2f\xfd":
        data = zstd_decompress(data) or b""
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:*") as tf:
        return _tar_wanted(tf)


def payload_deb(data: bytes) -> tuple[dict[str, str], list[str], dict[str, str]]:
    members = ar_members(data)
    control: dict[str, str] = {}
    name = next((n for n in members if n.startswith("control.tar")), None)
    if name:
        raw = members[name]
        if name.endswith(".zst"):
            raw = zstd_decompress(raw) or b""
        try:
            with tarfile.open(fileobj=io.BytesIO(raw), mode="r:*") as tf:
                for member in tf:
                    base = posixpath.basename(member.name)
                    if member.isfile() and base in ("postinst", "conffiles"):
                        fh = tf.extractfile(member)
                        if fh is not None:
                            control[base] = fh.read(MAX_WANTED_FILE).decode("utf-8", errors="replace")
        except tarfile.TarError as exc:
            # The profile stays usable; the gap is recorded with it.
            control["error"] = f"control archive unreadable: {exc}"
    name = next((n for n in members if n.startswith("data.tar")), None)
    if name is None:
        raise ValueError("deb without data.tar member")
    raw = members[name]
    if name.endswith(".zst"):
        raw = zstd_decompress(raw)
        if raw is None:
            raise ValueError("zstd decompression failed")
    files, names = _tar_from_bytes(raw)
    return files, names, control


def payload_rpm(data: bytes) -> tuple[dict[str, str], list[str]]:
    with tempfile.NamedTemporaryFile(suffix=".rpm") as tmp:
        tmp.write(data)
        tmp.flush()
        proc = subprocess.run(["bsdtar", "-c", "-f", "-", "--format", "ustar", f"@{tmp.name}"],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    if proc.returncode != 0:
        raise ValueError("bsdtar could not read rpm payload: " + proc.stderr.decode(errors="replace")[:200])
    return _tar_from_bytes(proc.stdout)


def payload_zst_tar(data: bytes) -> tuple[dict[str, str], list[str]]:
    raw = zstd_decompress(data)
    if raw is None:
        raise ValueError("zstd decompression failed")
    return _tar_from_bytes(raw)


# --------------------------------------------------------------------------
# rsyslog configuration analysis


def strip_comments(text: str) -> str:
    """Remove '#' and C-style comments outside of quoted strings."""
    out: list[str] = []
    i, n = 0, len(text)
    quote: str | None = None
    while i < n:
        c = text[i]
        if quote:
            out.append(c)
            if c == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if c == quote:
                quote = None
            i += 1
            continue
        if c in "\"'`":
            quote = c
            out.append(c)
        elif c == "#":
            while i < n and text[i] != "\n":
                i += 1
            continue
        elif c == "/" and text.startswith("/*", i) and (i == 0 or text[i - 1] in " \t\n;)"):
            # A path such as /etc/rsyslog.d/*.conf is not a comment start.
            end = text.find("*/", i + 2)
            skipped = text[i: n if end < 0 else end + 2]
            out.append("\n" * skipped.count("\n"))
            i = n if end < 0 else end + 2
            continue
        else:
            out.append(c)
        i += 1
    return "".join(out)


PARAM_RX = re.compile(r'([A-Za-z0-9_.]+)\s*=\s*("(?:[^"\\]|\\.)*"|`[^`]*`|\[[^\]]*\]|[^\s)]+)')
OBJECT_RX = re.compile(r"\b(module|input|action|global|include)\s*\(", re.IGNORECASE)
THEN_LEGACY_RX = re.compile(r"\bthen[ \t]+(?!action\s*\(|\{|stop\b|call\b|set\b|unset\b|reset\b)([^\s{][^\n]*)",
                            re.IGNORECASE)
SELECTOR_RX = re.compile(
    r"^\s*((?:[a-z0-9*]+(?:,[a-z0-9*]+)*\.!?[=<>]*[a-z*]+(?:;[ \t]*)?)+"
    r"|:[a-z0-9-]+\s*,\s*!?[a-z_-]+\s*,\s*\"(?:[^\"\\]|\\.)*\")"
    r"\s+(\S.*)$",
    re.IGNORECASE,
)
CONTINUATION_RX = re.compile(r"^\s*&\s*(\S.*)$")


BACKTICK_ECHO_RX = re.compile(r"^echo\s+\$\{?([A-Za-z_][A-Za-z0-9_]*)\}?\s*$")


def resolve_value(value: str, env: dict[str, str] | None) -> str | None:
    """Resolve a backtick `echo $VAR` value with env; None if unknown."""
    m = BACKTICK_ECHO_RX.match(value.strip())
    if not m:
        return value
    if env is None or m.group(1) not in env:
        return None
    return env[m.group(1)]


def enabled_state(params: dict[str, str], env: dict[str, str] | None) -> str:
    """'on', 'off' or 'conditional' for an object's config.enabled."""
    if "config.enabled" not in params:
        return "on"
    v = resolve_value(params["config.enabled"], env)
    if v is None:
        return "conditional"
    return "off" if v.strip().lower() in ("off", "no", "0", "false", "") else "on"


def _params(body: str) -> dict[str, str]:
    params: dict[str, str] = {}
    for key, value in PARAM_RX.findall(body):
        if value[:1] in "\"`" and value[-1:] in "\"`":
            value = value[1:-1]
        params[key.lower()] = value
    return params


def _objects(text: str) -> list[tuple[str, dict[str, str], int, int]]:
    found = []
    for m in OBJECT_RX.finditer(text):
        depth, i, quote = 1, m.end(), None
        while i < len(text) and depth:
            c = text[i]
            if quote:
                if c == "\\":
                    i += 1
                elif c == quote:
                    quote = None
            elif c in "\"`":
                quote = c
            elif c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
            i += 1
        found.append((m.group(1).lower(), _params(text[m.end(): i - 1]), m.start(), i))
    return found


def legacy_action_module(action: str) -> str | None:
    """Map a legacy (sysklogd-style) action field to the module that runs it."""
    a = action.strip().rstrip(";").strip()
    if not a or a.lower() in ("stop", "~"):
        return None
    m = re.match(r":([a-z0-9_]+):", a, re.IGNORECASE)
    if m:
        return m.group(1).lower()
    if a.startswith("@"):
        return "omfwd"
    if a.startswith("|"):
        return "ompipe"
    if a.startswith("^"):
        return "omshell"
    if a.startswith(("/", "-/", "?", "-?")):
        return "omfile"
    if a == "*" or re.match(r"^[a-z_][a-z0-9_.-]*(\s*,\s*[a-z_][a-z0-9_.-]*)*$", a, re.IGNORECASE):
        return "omusrmsg"
    return None


def resolve_include(pattern: str, files: dict[str, str]) -> list[str]:
    pattern = pattern.strip().strip('"')
    if pattern.endswith("/"):
        pattern += "*"
    return sorted(p for p in files if fnmatch.fnmatch(p, pattern))


def analyze_config(files: dict[str, str], entry: str = "/etc/rsyslog.conf",
                   env: dict[str, str] | None = None) -> dict[str, Any]:
    """Return modules, inputs, actions and privilege settings of a configuration.

    Objects with config.enabled="off" (also via `echo $VAR` and env) are
    skipped; those whose state cannot be resolved are kept and listed in
    "conditional"."""
    result: dict[str, Any] = {
        "config_files": [], "modules_loaded": set(), "inputs": [], "actions": [],
        "privdrop_user": None, "privdrop_group": None, "unresolved_includes": [], "conditional": [],
        "disabled": [],
    }
    seen: set[str] = set()

    def note_action(module: str | None, origin: str, path: str) -> None:
        if module:
            result["actions"].append({"module": module, "origin": origin[:120], "file": path})

    def walk(path: str) -> None:
        if path in seen or path not in files:
            return
        seen.add(path)
        result["config_files"].append(path)
        text = strip_comments(files[path]).replace("\\\n", " ")
        objects = _objects(text)
        spans = [(s, e) for _, _, s, e in objects]
        includes: list[str] = []
        for kind, params, _, _ in objects:
            state = enabled_state(params, env)
            label = f"{kind}({params.get('load') or params.get('type') or ''}"
            label += f" port={resolve_value(params['port'], env)})" if "port" in params else ")"
            if state == "off":
                result["disabled"].append(label)
                continue
            if state == "conditional":
                result["conditional"].append(label)
            if kind == "module" and "load" in params:
                result["modules_loaded"].add(params["load"].lower().removeprefix("builtin:").removesuffix(".so"))
            elif kind == "input" and "type" in params:
                entry_ = {"module": params["type"].lower(), "file": path}
                for k in ("port", "address", "name", "socket", "path"):
                    if k in params:
                        entry_[k] = resolve_value(params[k], env) or params[k]
                result["inputs"].append(entry_)
            elif kind == "action" and "type" in params:
                module = params["type"].lower().removeprefix("builtin:")
                note_action(module, "action(type=" + params["type"] + ")", path)
            elif kind == "global":
                result["privdrop_user"] = params.get("privdrop.user.name", result["privdrop_user"])
                result["privdrop_group"] = params.get("privdrop.group.name", result["privdrop_group"])
            elif kind == "include" and "file" in params:
                includes.append(params["file"])
        # Remove object text so its contents are not read as legacy lines.
        flat = list(text)
        for s, e in spans:
            for i in range(s, e):
                if flat[i] != "\n":
                    flat[i] = " "
        legacy_text = "".join(flat)
        for m in THEN_LEGACY_RX.finditer(text):
            note_action(legacy_action_module(m.group(1)), "then " + m.group(1).strip(), path)
        for line in legacy_text.splitlines():
            s = line.strip()
            if not s:
                continue
            if s.startswith("$"):
                name, _, arg = s[1:].partition(" ")
                name, arg = name.lower(), arg.strip()
                if name == "modload" and arg:
                    result["modules_loaded"].add(arg.split()[0].lower().removesuffix(".so"))
                elif name == "includeconfig" and arg:
                    includes.append(arg)
                elif name == "privdroptouser":
                    result["privdrop_user"] = arg
                elif name == "privdroptogroup":
                    result["privdrop_group"] = arg
                elif name in ("inputtcpserverrun", "inputptcpserverrun", "udpserverrun",
                              "inputudpserverrun", "inputrelpserverrun", "inputgssserverrun"):
                    module = {"inputtcpserverrun": "imtcp", "inputptcpserverrun": "imptcp",
                              "udpserverrun": "imudp", "inputudpserverrun": "imudp",
                              "inputrelpserverrun": "imrelp", "inputgssserverrun": "imgssapi"}[name]
                    result["inputs"].append({"module": module, "port": arg, "file": path})
                continue
            m = SELECTOR_RX.match(line)
            if m and not re.match(r"\s*(if|else|module|input|action|template|ruleset|set|call)\b",
                                  line, re.IGNORECASE):
                note_action(legacy_action_module(m.group(2)), s, path)
                continue
            m = CONTINUATION_RX.match(line)
            if m:
                note_action(legacy_action_module(m.group(1)), s, path)
        for inc in includes:
            matches = resolve_include(inc, files)
            if not matches:
                result["unresolved_includes"].append(inc)
            for match in matches:
                walk(match)

    walk(entry)
    action_modules = {a["module"] for a in result["actions"]}
    input_modules = {i["module"] for i in result["inputs"]}
    active = set(result["modules_loaded"]) | input_modules | (action_modules & BUILTIN_ACTIONS) \
        | (action_modules & set(result["modules_loaded"]))
    result["modules_active"] = sorted(active)
    result["modules_loaded"] = sorted(result["modules_loaded"])
    result["action_modules"] = sorted(action_modules)
    result["network_listeners"] = [i for i in result["inputs"] if i["module"] in NETWORK_INPUTS]
    return result


def analyze_systemd(files: dict[str, str]) -> dict[str, Any] | None:
    units = sorted(p for p in files if p.endswith(".service") and "/systemd/system/" in p)
    unit = next((u for u in units if posixpath.basename(u) == "rsyslog.service"), units[0] if units else None)
    if unit is None:
        return None
    directives: dict[str, str] = {}
    section = ""
    for line in files[unit].splitlines():
        s = line.strip()
        if s.startswith("["):
            section = s
        elif section == "[Service]" and "=" in s and not s.startswith(("#", ";")):
            k, _, v = s.partition("=")
            if k.strip() in SYSTEMD_KEYS:
                directives[k.strip()] = v.strip()
    return {"unit": unit, "directives": directives}


def analyze_apparmor(files: dict[str, str], control: dict[str, str]) -> dict[str, Any] | None:
    profiles = sorted(p for p in files if p.startswith("/etc/apparmor.d/"))
    if not profiles:
        return None
    text = files[profiles[0]]
    flags = re.search(r"flags\s*=\s*\(([^)]*)\)", text)
    mode = "complain" if flags and "complain" in flags.group(1) else "enforce"
    hints = [line.strip() for line in control.get("postinst", "").splitlines()
             if "apparmor" in line.lower()][:6]
    out = {"profile": profiles[0], "mode_in_profile": mode, "postinst_apparmor_lines": hints}
    if control.get("error"):
        out["control_error"] = control["error"]
    return out


def privileges(config: dict[str, Any], systemd: dict[str, Any] | None,
               docker_user: str | None = None) -> dict[str, str]:
    user = docker_user or (systemd or {}).get("directives", {}).get("User")
    if user and user not in ("root", "0"):
        return {"class": "privdrop", "user": user, "basis": "started as a non-root user (no root phase)"}
    if config.get("privdrop_user") and config["privdrop_user"] not in ("root", "0"):
        return {"class": "privdrop", "user": config["privdrop_user"],
                "basis": "rsyslogd drops privileges after start-up (inputs opened as root)"}
    return {"class": "root", "user": "root", "basis": "no privilege drop configured"}


def apply_maintainer_copies(files: dict[str, str], control: dict[str, str]) -> list[str]:
    """Add configuration that a deb maintainer script installs.

    Ubuntu ships /etc/rsyslog.d/50-default.conf as /usr/share/rsyslog/
    50-default.conf and installs it from postinst (ucf), so it is not in the
    package payload under its final path.
    """
    postinst = control.get("postinst", "")
    added = []
    for path in sorted(p for p in files if p.startswith("/usr/share/rsyslog/")):
        dest = "/etc/rsyslog.d/" + posixpath.basename(path)
        if dest in postinst and dest not in files:
            files[dest] = files[path]
            added.append(f"{path} -> {dest}")
    return added


def build_profile(files: dict[str, str], names: list[str], control: dict[str, str] | None = None,
                  docker_user: str | None = None, env: dict[str, str] | None = None) -> dict[str, Any]:
    files = dict(files)
    copied = apply_maintainer_copies(files, control or {})
    config = analyze_config(files, env=env)
    config["installed_by_maintainer_script"] = copied
    systemd = analyze_systemd(files)
    apparmor = analyze_apparmor(files, control or {})
    modules_shipped = sorted({posixpath.basename(n)[:-3] for n in names
                              if "/rsyslog/" in n and n.endswith(".so")})
    return {
        "config": config,
        "systemd": systemd,
        "apparmor_profile": apparmor,
        "privileges": privileges(config, systemd, docker_user),
        "modules_shipped_in_main_package": modules_shipped,
    }


def secco_row(target: Target, profile: dict[str, Any]) -> dict[str, str]:
    """Row defaults for a security assessment (module_default is per case)."""
    framework = target.mac_default.get("framework")
    mac = "unclear"
    if framework == "selinux":
        mac = "selinux"
    elif framework == "apparmor":
        aa = profile.get("apparmor_profile")
        mac = "apparmor" if aa and aa["mode_in_profile"] == "enforce" else "none"
    elif framework == "none":
        mac = "none"
    return {"distro": target.key, "privileges": profile["privileges"]["class"], "mac": mac}


# --------------------------------------------------------------------------
# Per-format package discovery


def _decompress_index(url: str, data: bytes) -> bytes:
    if url.endswith(".gz"):
        return gzip.decompress(data)
    if url.endswith(".xz"):
        return lzma.decompress(data)
    if url.endswith(".zst"):
        out = zstd_decompress(data)
        if out is None:
            raise ValueError("zstd decompression failed")
        return out
    return data


def _deb_records(raw: bytes) -> list[dict[str, str]]:
    records, current = [], {}
    for line in raw.decode("utf-8", errors="replace").splitlines():
        if not line.strip():
            if current:
                records.append(current)
                current = {}
            continue
        if line[:1] in " \t" or ":" not in line:
            continue
        k, _, v = line.partition(":")
        current[k] = v.strip()
    if current:
        records.append(current)
    return records


def find_deb(target: Target, cache: Path, errors: list) -> tuple[dict[str, Any], str] | None:
    best: tuple[dict[str, str], str] | None = None
    for url in target.urls:
        data = fetch_url(url, cache, errors)
        if data is None:
            continue
        for rec in _deb_records(_decompress_index(url, data)):
            if rec.get("Package") != target.package or not rec.get("Filename"):
                continue
            if best is None or debvercmp(rec.get("Version", ""), best[0].get("Version", "")) > 0:
                best = (rec, url.split("/dists/", 1)[0] + "/")
    if best is None:
        return None
    rec, root = best
    meta = {"name": rec["Package"], "version": rec.get("Version"), "priority": rec.get("Priority"),
            "url": urllib.parse.urljoin(root, rec["Filename"]), "sha256": rec.get("SHA256")}
    return meta, meta["url"]


def _rpm_index(repomd_url: str, cache: Path, errors: list, data_type: str) -> bytes | None:
    repomd = fetch_url(repomd_url, cache, errors)
    if repomd is None:
        return None
    loc = repodata_location(repomd_url, repomd, data_type)
    if loc is None:
        return None
    data = fetch_url(loc, cache, errors)
    return None if data is None else _decompress_index(loc, data)


def rpm_comps_groups(xml: bytes, package: str) -> list[str]:
    groups = []
    root = ET.fromstring(xml)
    for group in root.iter("group"):
        gid = group.findtext("id") or "?"
        for req in group.iter("packagereq"):
            if (req.text or "").strip() == package and req.attrib.get("type", "default") in ("mandatory", "default"):
                groups.append(f"{gid}({req.attrib.get('type', 'default')})")
    return groups


def find_rpm(target: Target, cache: Path, errors: list) -> tuple[dict[str, Any], str] | None:
    best = None
    groups: list[str] = []
    for repomd_url in target.urls:
        primary = _rpm_index(repomd_url, cache, errors, "primary")
        if primary is None:
            continue
        root_url = repomd_url.split("/repodata/", 1)[0] + "/"
        for _, elem in ET.iterparse(io.BytesIO(primary), events=("end",)):
            if not elem.tag.endswith("}package"):
                continue
            ns = elem.tag[:-len("package")]
            name = elem.findtext(f"{ns}name")
            arch = elem.findtext(f"{ns}arch")
            if name == target.package and arch in ("x86_64", "noarch"):
                v = elem.find(f"{ns}version")
                loc = elem.find(f"{ns}location")
                if v is not None and loc is not None:
                    evr = (v.attrib.get("epoch", "0"), v.attrib.get("ver", ""), v.attrib.get("rel", ""))
                    if best is None or evr_cmp(evr, best[0]) > 0:
                        best = (evr, urllib.parse.urljoin(root_url, loc.attrib["href"]))
            elem.clear()
        for gtype in ("group", "group_gz"):
            try:
                comps = _rpm_index(repomd_url, cache, [], gtype)
            except (ValueError, OSError):
                comps = None
            if comps:
                groups.extend(g for g in rpm_comps_groups(comps, target.package) if g not in groups)
                break
    if best is None:
        return None
    evr, url = best
    version = (f"{evr[0]}:" if evr[0] not in ("", "0") else "") + f"{evr[1]}-{evr[2]}"
    return {"name": target.package, "version": version, "url": url, "comps_default_groups": groups}, url


def find_apk(target: Target, cache: Path, errors: list) -> tuple[dict[str, Any], str] | None:
    for base in target.urls:
        index = fetch_url(urllib.parse.urljoin(base, "APKINDEX.tar.gz"), cache, errors)
        if index is None:
            continue
        for pkg in parse_apkindex(index):
            if pkg.get("P") == target.package and pkg.get("V"):
                url = urllib.parse.urljoin(base, f"{pkg['P']}-{pkg['V']}.apk")
                return {"name": pkg["P"], "version": pkg["V"], "url": url}, url
    return None


def find_arch(target: Target, cache: Path, errors: list) -> tuple[dict[str, Any], str] | None:
    for url in target.urls:
        data = fetch_url(url, cache, errors)
        if data is None:
            continue
        if data[:4] == b"\x28\xb5\x2f\xfd":
            data = zstd_decompress(data) or b""
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:*") as tf:
            for member in tf:
                if not member.name.endswith("/desc") or not member.name.startswith(target.package + "-"):
                    continue
                fh = tf.extractfile(member)
                desc = fh.read().decode("utf-8", errors="replace") if fh else ""
                fields = dict(re.findall(r"%([A-Z]+)%\n([^\n]*)", desc))
                if fields.get("NAME") == target.package and fields.get("FILENAME"):
                    pkg_url = urllib.parse.urljoin(url, fields["FILENAME"])
                    return {"name": target.package, "version": fields.get("VERSION"), "url": pkg_url}, pkg_url
    return None


# --------------------------------------------------------------------------
# Container images, read from the source tree


DOCKER_VARIANTS = (
    ("minimal", None),
    ("standard", "minimal"),
    ("collector", "standard"),
    ("dockerlogs", "standard"),
    ("etl", "standard"),
    ("imbeats", "standard"),
)


def docker_runtime_env(env: dict[str, str]) -> dict[str, str]:
    """Environment as minimal/start.sh derives it before rsyslogd starts."""
    out = dict(env)
    if out.get("RSYSLOG_ROLE") == "collector":
        out.setdefault("VESPA_USE_HTTPS", "on")
        out.setdefault("VESPA_ALLOW_UNSIGNED_CERTS", "off")
        out["NEED_IMTCP"] = "on" if "on" in (out.get("ENABLE_TCP"), out.get("ENABLE_TLS")) else "off"
    return out


def docker_profiles(repo_root: Path) -> dict[str, Any]:
    base = repo_root / "packaging" / "docker" / "rsyslog"
    layers: dict[str, tuple[dict[str, str], str | None]] = {}
    out: dict[str, Any] = {}
    for variant, parent in DOCKER_VARIANTS:
        vdir = base / variant
        dockerfile = vdir / "Dockerfile"
        if not dockerfile.exists():
            continue
        files, user, env = ((dict(layers[parent][0]), layers[parent][1], dict(layers[parent][2]))
                            if parent in layers else ({}, None, {}))
        df = dockerfile.read_text(encoding="utf-8", errors="replace")
        for line in df.splitlines():
            s = line.strip()
            m = re.match(r"COPY\s+(.+)\s+(\S+)$", s)
            if m and not s.startswith("COPY --from"):
                srcs, dest = m.group(1).split(), m.group(2)
                for src in srcs:
                    path = vdir / src
                    if not path.is_file():
                        continue
                    target = dest + posixpath.basename(src) if dest.endswith("/") else dest
                    files[target] = path.read_text(encoding="utf-8", errors="replace")
            m = re.match(r"ENV\s+([A-Za-z_][A-Za-z0-9_]*)=(\S*)", s)
            if m:
                env[m.group(1)] = m.group(2).strip('"')
            m = re.match(r"USER\s+(\S+)", s)
            if m:
                user = m.group(1).split(":")[0]
            if "rm -rf /etc/rsyslog.d/50-default.conf" in s:
                files.pop("/etc/rsyslog.d/50-default.conf", None)
        layers[variant] = (files, user, env)
        names = [p.lstrip("/") for p in files]
        profile = build_profile(files, names, docker_user=user, env=docker_runtime_env(env))
        profile["image"] = f"rsyslog/rsyslog-{variant}" if variant != "standard" else "rsyslog/rsyslog"
        profile["final_user"] = user or "root"
        out[variant] = profile
    return out


# --------------------------------------------------------------------------


FINDERS = {"deb": find_deb, "rpm": find_rpm, "apk": find_apk, "arch": find_arch}


def profile_target(target: Target, cache: Path, repo_root: Path) -> dict[str, Any]:
    entry: dict[str, Any] = {"label": target.label, "kind": target.kind, "source_urls": list(target.urls),
                             "mac_default": target.mac_default, "status": "unknown", "errors": []}
    if target.proxy_for:
        entry["proxy_for"] = target.proxy_for
    errors: list[dict[str, str]] = entry["errors"]
    try:
        if target.kind == "docker":
            variants = docker_profiles(repo_root)
            entry["variants"] = variants
            entry["status"] = "ok" if variants else "error"
            users = {v["privileges"]["class"] for v in variants.values()}
            entry["secco_row"] = {"distro": target.key, "mac": "unclear",
                                  "privileges": users.pop() if len(users) == 1 else "unclear"}
            entry["modules_active_any_variant"] = sorted({m for v in variants.values()
                                                          for m in v["config"]["modules_active"]})
            return entry
        found = FINDERS[target.kind](target, cache, errors)
        if found is None:
            entry["status"] = "not_found" if not errors or len(errors) < len(target.urls) else "error"
            return entry
        meta, pkg_url = found
        entry["package"] = meta
        blob = fetch_url(pkg_url, cache, errors)
        if blob is None:
            entry["status"] = "error"
            return entry
        control: dict[str, str] = {}
        if target.kind == "deb":
            files, names, control = payload_deb(blob)
        elif target.kind == "rpm":
            files, names = payload_rpm(blob)
        elif target.kind == "arch":
            files, names = payload_zst_tar(blob)
        else:
            files, names = _tar_from_bytes(blob)
        entry.update(build_profile(files, names, control))
        entry["secco_row"] = secco_row(target, entry)
        entry["status"] = "ok"
    except (ValueError, OSError, tarfile.TarError, ET.ParseError, lzma.LZMAError) as exc:
        errors.append({"url": "", "error": f"{type(exc).__name__}: {exc}"})
        entry["status"] = "error"
    return entry


def generate(repo_root: Path, cache: Path, only: set[str] | None = None) -> dict[str, Any]:
    out: dict[str, Any] = {
        "schema_version": SCHEMA_VERSION,
        "generated_at": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "description": "Per-distribution rsyslog exposure profiles derived from public package metadata.",
        "caveats": [
            ("Derived from the rsyslog package of each distribution; configuration added by other packages "
             "or by administrators is not covered."),
            "mac_default is static knowledge about the distribution, not read from packages.",
            ("privileges 'privdrop' means rsyslogd does not keep root: either it opens its inputs as root and then "
             "drops to the named user, or it starts as that user (see privileges.basis)."),
            "Not authoritative for any distribution; confirm downstream-specific claims with its security team.",
            ("Docker profiles evaluate config.enabled with the image's ENV defaults; inputs that depend on "
             "unresolved settings are listed under config.conditional."),
        ],
        "targets": {},
    }
    for target in TARGETS:
        if only and target.key not in only:
            continue
        started = time.monotonic()
        print(f"profiling {target.key} ...", file=sys.stderr, flush=True)
        out["targets"][target.key] = profile_target(target, cache, repo_root)
        print(f"  {target.key}: {out['targets'][target.key]['status']} in {time.monotonic() - started:.0f} s",
              file=sys.stderr, flush=True)
    return out


def summary_markdown(data: dict[str, Any]) -> str:
    """Render a short human-readable table of the profiles."""
    lines = [
        "# rsyslog distribution exposure profiles",
        "",
        f"Generated {data['generated_at']} by `scripts/generate_distro_exposure_profiles.py`.",
        "Details and caveats: `distro-exposure-profiles.json`.",
        "",
        "| Target | rsyslog | Run as | MAC | Network listeners | Active modules |",
        "|---|---|---|---|---|---|",
    ]
    for key, t in data["targets"].items():
        if t["status"] != "ok":
            lines.append(f"| {key} | {t['status']} | | | | |")
            continue
        if t["kind"] == "docker":
            for name, v in t["variants"].items():
                listeners = ", ".join(f"{i['module']}:{i.get('port', '?')}"
                                      for i in v["config"]["network_listeners"]) or "none"
                lines.append(f"| docker/{name} | from source | {v['final_user']} | runtime | {listeners} | "
                             + ", ".join(v["config"]["modules_active"]) + " |")
            continue
        row = t["secco_row"]
        listeners = ", ".join(f"{i['module']}:{i.get('port', '?')}"
                              for i in t["config"]["network_listeners"]) or "none"
        run_as = t["privileges"]["user"] + (" (privdrop)" if row["privileges"] == "privdrop" else "")
        lines.append(f"| {key} | {t['package'].get('version')} | {run_as} | {row['mac']} | {listeners} | "
                     + ", ".join(t["config"]["modules_active"]) + " |")
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo-root", default=".")
    parser.add_argument("--output", default="distro-exposure-profiles.json")
    parser.add_argument("--cache-dir", default=None)
    parser.add_argument("--only", action="append", help="limit to these target keys (repeatable)")
    parser.add_argument("--summary", default=None, help="also write a Markdown summary table here")
    parser.add_argument("--fail-on-error", action="store_true",
                        help="exit 1 if any target could not be profiled")
    parser.add_argument("--min-ok", type=int, default=0,
                        help="exit 1 if fewer targets than this were profiled (keeps the last good data)")
    args = parser.parse_args()
    repo_root = Path(args.repo_root).resolve()
    with tempfile.TemporaryDirectory() as tmp:
        cache = Path(args.cache_dir) if args.cache_dir else Path(tmp)
        cache.mkdir(parents=True, exist_ok=True)
        data = generate(repo_root, cache, set(args.only) if args.only else None)
    Path(args.output).write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    if args.summary:
        Path(args.summary).write_text(summary_markdown(data), encoding="utf-8")
    failed = [k for k, v in data["targets"].items() if v["status"] != "ok"]
    for key in failed:
        print(f"warning: {key}: {data['targets'][key]['status']} {data['targets'][key]['errors'][:2]}",
              file=sys.stderr)
    ok = len(data["targets"]) - len(failed)
    if ok < args.min_ok:
        print(f"error: only {ok} targets profiled, need {args.min_ok}", file=sys.stderr)
        return 1
    return 1 if args.fail_on_error and failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
