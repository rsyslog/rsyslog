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
"""Sign and check Alpine APK files on the runner host.

Package tooling (abuild, apk, the Alpine container image and its packages)
is not trusted with the archive signing key.  The container builds the
packages and an unsigned index; this helper, which needs only Python and
the host's openssl, checks what the container produced and signs it.

Commands:
  sign <key-source> <public-key-name> <file>
      Prepend an abuild-sign compatible RSA256 signature segment to <file>
      (for example an unsigned APKINDEX.tar.gz).
  sign-apk <key-source> <public-key-name> <apk>
      Sign an APK package: drop any existing signature segment and sign the
      control segment, as abuild does.
  verify <public-key-file> <file>
      Check the signature segment of a signed index or package.
  check-index [options] <unsigned-index> <apk>...
      Check that every entry of an unsigned APKINDEX.tar.gz describes one of
      the given APK files, or is unchanged from --previous (a signed index
      that is verified first with --public-key).
      --previous FILE      published index this one was merged from
      --public-key FILE    key that must have signed --previous
      --keep-previous      every --previous entry must still be present
      --description TEXT   expected DESCRIPTION of the index
      --newer-than-previous NAME
                           every given APK of package NAME must be newer
                           than all versions of NAME in --previous

<key-source> is --key-file PATH (a regular file with mode 0600 owned by the
caller) or --key-stdin.  Add --remove-key-file to delete the key file after
signing.  The key is never accepted as a command line value.
"""

import base64
import gzip
import hashlib
import io
import os
import re
import shutil
import stat
import subprocess  # nosec B404 - runs the host openssl with fixed arguments
import sys
import tarfile
import tempfile
import zlib

SIGN_PREFIX = ".SIGN."
PUBLIC_KEY_NAME = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._@+-]*\.rsa\.pub$")
MAX_FILE = 512 * 1024 * 1024


def die(message):
    raise SystemExit(f"apk-host-sign: {message}")


def openssl():
    path = shutil.which("openssl")
    if not path:
        die("openssl is required")
    return path


def read_file(path):
    with open(path, "rb") as handle:
        data = handle.read(MAX_FILE + 1)
    if len(data) > MAX_FILE:
        die(f"{path} is too large")
    return data


# --- gzip segments ----------------------------------------------------------

def gzip_segments(data, what):
    """Split concatenated gzip members, returning their compressed bytes."""
    segments = []
    offset = 0
    while offset < len(data):
        decoder = zlib.decompressobj(wbits=31)
        try:
            decoder.decompress(data[offset:], 0)
        except zlib.error as error:
            die(f"{what}: broken gzip segment at byte {offset}: {error}")
        if not decoder.eof:
            die(f"{what}: truncated gzip segment at byte {offset}")
        end = len(data) - len(decoder.unused_data)
        segments.append(data[offset:end])
        offset = end
    if not segments:
        die(f"{what}: empty file")
    return segments


def tar_members(segment, what):
    """Return {name: bytes} for the regular files of one gzip+tar segment."""
    raw = gzip.decompress(segment)
    members = {}
    try:
        with tarfile.open(fileobj=io.BytesIO(raw), mode="r:") as archive:
            for member in archive:
                if member.name in members:
                    die(f"{what}: duplicate member {member.name}")
                if member.isfile():
                    handle = archive.extractfile(member)
                    members[member.name] = handle.read() if handle else b""
                else:
                    members[member.name] = None
    except tarfile.TarError as error:
        die(f"{what}: unreadable tar segment: {error}")
    return members


def is_signature_segment(segment, what):
    members = tar_members(segment, what)
    names = list(members)
    if names and all(name.startswith(SIGN_PREFIX) for name in names):
        if len(names) != 1:
            die(f"{what}: more than one signature")
        return True
    return False


def signature_segment(name, signature):
    """Build the gzip+tar segment abuild-sign prepends (tar end blocks cut)."""
    info = tarfile.TarInfo(name)
    info.size = len(signature)
    info.mode = 0o644
    info.mtime = 0
    info.uname = info.gname = "root"
    header = info.tobuf(format=tarfile.USTAR_FORMAT)
    padding = b"\0" * ((512 - len(signature) % 512) % 512)
    # gzip.compress() takes mtime only from Python 3.8 on; GzipFile works
    # with the Python 3.6 of the older testbench platforms too.
    out = io.BytesIO()
    with gzip.GzipFile(fileobj=out, mode="wb", compresslevel=9, mtime=0) as stream:
        stream.write(header + signature + padding)
    return out.getvalue()


# --- keys and signatures ----------------------------------------------------

class PrivateKey:
    """A private key file that only openssl reads, removed when asked."""

    def __init__(self, path=None, from_stdin=False, remove=False):
        self.tmpdir = None
        self.remove = remove
        if from_stdin:
            data = sys.stdin.buffer.read(64 * 1024)
            if not data.strip():
                die("no private key on stdin")
            self.tmpdir = tempfile.mkdtemp(prefix="apk-host-sign-")
            self.path = os.path.join(self.tmpdir, "key")
            fd = os.open(self.path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
            with os.fdopen(fd, "wb") as handle:
                handle.write(data)
            return
        info = os.lstat(path)
        if not stat.S_ISREG(info.st_mode):
            die("the key file must be a regular file")
        if info.st_mode & 0o077:
            die("the key file must not be readable by group or others (mode 0600)")
        if info.st_uid != os.getuid():
            die("the key file must belong to the calling user")
        self.path = path

    def close(self):
        if self.tmpdir:
            shutil.rmtree(self.tmpdir, ignore_errors=True)
        elif self.remove:
            os.unlink(self.path)


def rsa256_sign(key, data):
    result = subprocess.run(  # nosec B603 - fixed openssl arguments
        [openssl(), "dgst", "-sha256", "-sign", key.path],
        input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    if result.returncode != 0 or not result.stdout:
        die("openssl could not sign: " + result.stderr.decode(errors="replace").strip())
    return result.stdout


def rsa_verify(public_key, digest, data, signature):
    with tempfile.TemporaryDirectory(prefix="apk-host-verify-") as tmp:
        sig_path = os.path.join(tmp, "signature")
        with open(sig_path, "wb") as handle:
            handle.write(signature)
        result = subprocess.run(  # nosec B603 - fixed openssl arguments
            [openssl(), "dgst", digest, "-verify", public_key, "-signature", sig_path],
            input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    return result.returncode == 0


def check_key_name(name):
    if not PUBLIC_KEY_NAME.match(name):
        die(f"invalid public key name {name!r} (expected <name>.rsa.pub)")
    return name


def sign_bytes(key, key_name, payload):
    return signature_segment(SIGN_PREFIX + "RSA256." + key_name, rsa256_sign(key, payload))


def write_atomic(path, data):
    tmp = path + ".signing"
    with open(tmp, "wb") as handle:
        handle.write(data)
    os.replace(tmp, path)


def cmd_sign(key, key_name, path):
    data = read_file(path)
    segments = gzip_segments(data, path)
    if is_signature_segment(segments[0], path):
        die(f"{path} is already signed")
    write_atomic(path, sign_bytes(key, key_name, data) + data)


def cmd_sign_apk(key, key_name, path):
    segments = gzip_segments(read_file(path), path)
    if is_signature_segment(segments[0], path):
        segments = segments[1:]
    if len(segments) != 2:
        die(f"{path}: expected a control and a data segment")
    control = tar_members(segments[0], path)
    if ".PKGINFO" not in control or control[".PKGINFO"] is None:
        die(f"{path}: control segment has no .PKGINFO")
    write_atomic(path, sign_bytes(key, key_name, segments[0]) + segments[0] + segments[1])


def verify(public_key, path):
    """Verify a signed index or package; return its segments after the signature."""
    segments = gzip_segments(read_file(path), path)
    if len(segments) < 2 or not is_signature_segment(segments[0], path):
        die(f"{path} is not signed")
    members = list(tar_members(segments[0], path).items())
    if len(members) != 1:
        die(f"{path}: expected exactly one signature")
    name, signature = members[0]
    # abuild signs packages with RSA (SHA-1) by default and indexes with
    # RSA256 when asked; both name the public key after the type.
    digests = {SIGN_PREFIX + kind + "." + os.path.basename(public_key): digest
               for kind, digest in (("RSA256", "-sha256"), ("RSA", "-sha1"))}
    if name not in digests:
        die(f"{path}: signed as {name}, not by {os.path.basename(public_key)}")
    if len(segments) > 3:
        die(f"{path}: unexpected number of segments")
    # A package signature covers its control segment, an index signature
    # the index segment: both are the segment right after the signature.
    signed = segments[1]
    if not rsa_verify(public_key, digests[name], signed, signature or b""):
        die(f"{path}: signature does not verify with {public_key}")
    return segments[1:]


# --- index checks -----------------------------------------------------------

def parse_index(text, what):
    entries = []
    for block in text.split("\n\n"):
        if not block.strip():
            continue
        fields = {}
        for line in block.split("\n"):
            if len(line) < 2 or line[1] != ":":
                die(f"{what}: malformed index line {line!r}")
            fields.setdefault(line[0], line[2:])
        for field in "PVAC":
            if field not in fields:
                die(f"{what}: index entry without {field}: field")
        entries.append((block.strip("\n"), fields))
    return entries


def index_contents(segment, what):
    members = tar_members(segment, what)
    if "APKINDEX" not in members or members["APKINDEX"] is None:
        die(f"{what}: no APKINDEX member")
    unexpected = set(members) - {"APKINDEX", "DESCRIPTION"}
    if unexpected:
        die(f"{what}: unexpected index members {sorted(unexpected)}")
    description = (members.get("DESCRIPTION") or b"").decode("utf-8").strip("\n")
    return parse_index(members["APKINDEX"].decode("utf-8"), what), description


def pkginfo(control):
    fields = {}
    for line in control.decode("utf-8").splitlines():
        if line.startswith("#") or " = " not in line:
            continue
        name, value = line.split(" = ", 1)
        fields.setdefault(name, value)
    return fields


def describe_apk(path):
    data = read_file(path)
    segments = gzip_segments(data, path)
    if is_signature_segment(segments[0], path):
        segments = segments[1:]
    if len(segments) != 2:
        die(f"{path}: expected a control and a data segment")
    control = tar_members(segments[0], path).get(".PKGINFO")
    if control is None:
        die(f"{path}: control segment has no .PKGINFO")
    info = pkginfo(control)
    checksum = "Q1" + base64.b64encode(hashlib.sha1(segments[0], usedforsecurity=False).digest()).decode()
    return {"P": info.get("pkgname"), "V": info.get("pkgver"), "A": info.get("arch"),
            "C": checksum, "S": str(len(data)), "path": path}


def version_key(version, what):
    match = re.fullmatch(r"(\d+(?:\.\d+)*)-r(\d+)", version)
    if not match:
        die(f"{what}: cannot compare version {version!r}")
    return tuple(int(part) for part in match.group(1).split(".")), int(match.group(2))


def cmd_check_index(options, index_path, apks):
    entries, description = index_contents(gzip_segments(read_file(index_path), index_path)[0], index_path)
    if options["description"] is not None and description != options["description"]:
        die(f"{index_path}: description {description!r} != {options['description']!r}")
    packages = {}
    for path in apks:
        apk = describe_apk(path)
        key = (apk["P"], apk["V"], apk["A"])
        if None in key or key in packages:
            die(f"{path}: missing or duplicate package identity {key}")
        packages[key] = apk
    previous = {}
    if options["previous"]:
        if not options["public_key"]:
            die("--previous needs --public-key")
        rest = verify(options["public_key"], options["previous"])
        for block, fields in index_contents(rest[0], options["previous"])[0]:
            previous[(fields["P"], fields["V"], fields["A"])] = block
    seen = set()
    for block, fields in entries:
        key = (fields["P"], fields["V"], fields["A"])
        if key in seen:
            die(f"{index_path}: duplicate entry {key}")
        seen.add(key)
        apk = packages.get(key)
        if apk:
            for field in "CS":
                if fields.get(field) != apk[field]:
                    die(f"{index_path}: {key} {field}: does not match {apk['path']}")
        elif previous.get(key) != block:
            die(f"{index_path}: entry {key} is neither a given APK nor unchanged from the previous index")
    missing = set(packages) - seen
    if missing:
        die(f"{index_path}: given APKs missing from the index: {sorted(missing)}")
    if options["keep_previous"]:
        dropped = set(previous) - seen
        if dropped:
            die(f"{index_path}: previous entries dropped: {sorted(dropped)}")
    name = options["newer_than"]
    if name:
        old = [version_key(key[1], index_path) for key in previous if key[0] == name]
        for key in packages:
            if key[0] == name and any(version_key(key[1], key[2]) <= version for version in old):
                die(f"{key[1]} of {name} is not newer than the previous index")


# --- command line -----------------------------------------------------------

def take_key(args):
    remove = "--remove-key-file" in args
    args = [arg for arg in args if arg != "--remove-key-file"]
    if args[:1] == ["--key-stdin"]:
        return PrivateKey(from_stdin=True), args[1:]
    if args[:1] == ["--key-file"] and len(args) > 1:
        return PrivateKey(path=args[1], remove=remove), args[2:]
    die("expected --key-file PATH or --key-stdin")
    return None, args


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 0 if argv else 2
    command, args = argv[0], argv[1:]
    if command in ("sign", "sign-apk"):
        key, args = take_key(args)
        try:
            if len(args) != 2:
                die(f"usage: {command} <key-source> <public-key-name> <file>")
            (cmd_sign if command == "sign" else cmd_sign_apk)(key, check_key_name(args[0]), args[1])
        finally:
            key.close()
        return 0
    if command == "verify":
        if len(args) != 2:
            die("usage: verify <public-key-file> <file>")
        verify(args[0], args[1])
        return 0
    if command == "check-index":
        options = {"previous": None, "public_key": None, "keep_previous": False,
                   "description": None, "newer_than": None}
        values = {"--previous": "previous", "--public-key": "public_key",
                  "--description": "description", "--newer-than-previous": "newer_than"}
        while args and args[0].startswith("--"):
            option = args.pop(0)
            if option == "--keep-previous":
                options["keep_previous"] = True
            elif option in values and args:
                options[values[option]] = args.pop(0)
            else:
                die(f"unknown or incomplete option {option}")
        if len(args) < 2:
            die("usage: check-index [options] <unsigned-index> <apk>...")
        cmd_check_index(options, args[0], args[1:])
        return 0
    die(f"unknown command {command}")
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
