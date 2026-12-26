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
"""Tests for devtools/release/apk-host-sign.py.

What is tested:
  * sign and sign-apk produce signatures that verify accepts with the
    matching public key and rejects with another key or after tampering;
  * sign-apk replaces an existing package signature and signs the control
    segment only, so the package's data segment stays byte-identical;
  * the key is accepted only from a 0600 file of the caller or stdin, and
    --remove-key-file deletes it;
  * check-index accepts an index whose entries are the given packages plus
    unchanged entries of the verified previous index, and rejects a wrong
    checksum or size, an entry that is neither, a missing package, a
    dropped previous entry with --keep-previous, an unsigned or foreign
    previous index, a wrong description, and an older candidate version.

The oracle is the helper's exit status (and, for sign-apk, the bytes of the
data segment).  Keys are generated with the host openssl; no network and
no Alpine tooling is needed.  Compatibility with the real apk and abuild
tools is checked in the publishing workflows, which verify the published
repository with apk.
"""

import base64
import gzip
import hashlib
import io
import os
import subprocess
import sys
import tarfile
import tempfile
import zlib

HELPER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "apk-host-sign.py")
FAILURES = []


def run(*args, stdin=None):
    return subprocess.run([sys.executable, "-I", HELPER, *args], input=stdin,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)


def expect(name, result, ok):
    if (result.returncode == 0) != ok:
        FAILURES.append(f"{name}: expected {'success' if ok else 'failure'}, got "
                        f"{result.returncode}: {result.stderr.decode().strip()}")


def tar_segment(files, cut=True):
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w", format=tarfile.USTAR_FORMAT) as archive:
        for name, data in files.items():
            info = tarfile.TarInfo(name)
            info.size = len(data)
            archive.addfile(info, io.BytesIO(data))
    raw = buffer.getvalue()
    if cut:
        raw = raw.rstrip(b"\0")
        raw += b"\0" * ((512 - len(raw) % 512) % 512)
    return gzip.compress(raw, mtime=0)


def make_apk(path, name, version, arch="x86_64"):
    data = tar_segment({"usr/bin/" + name: b"payload " + version.encode()}, cut=False)
    pkginfo = (f"pkgname = {name}\npkgver = {version}\narch = {arch}\n"
               f"datahash = {hashlib.sha256(data).hexdigest()}\n").encode()
    control = tar_segment({".PKGINFO": pkginfo})
    with open(path, "wb") as handle:
        handle.write(control + data)
    return control, data


def segments(blob):
    parts = []
    while blob:
        decoder = zlib.decompressobj(wbits=31)
        decoder.decompress(blob)
        end = len(blob) - len(decoder.unused_data)
        parts.append(blob[:end])
        blob = blob[end:]
    return parts


def index_entry(path, name, version, arch="x86_64"):
    with open(path, "rb") as handle:
        blob = handle.read()
    control = segments(blob)[-2]
    checksum = "Q1" + base64.b64encode(hashlib.sha1(control, usedforsecurity=False).digest()).decode()
    return f"C:{checksum}\nP:{name}\nV:{version}\nA:{arch}\nS:{len(blob)}\n"


def make_index(path, entries, description="rsyslog test"):
    files = {"DESCRIPTION": description.encode(), "APKINDEX": "\n".join(entries).encode() + b"\n"}
    with open(path, "wb") as handle:
        handle.write(tar_segment(files))


def keypair(tmp, name):
    private = os.path.join(tmp, name + ".rsa")
    public = os.path.join(tmp, name + ".rsa.pub")
    subprocess.run(["openssl", "genrsa", "-out", private, "2048"], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run(["openssl", "rsa", "-in", private, "-pubout", "-out", public], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.chmod(private, 0o600)
    return private, public


def copy(path, target):
    with open(path, "rb") as source, open(target, "wb") as out:
        out.write(source.read())
    return target


def main():
    with tempfile.TemporaryDirectory() as tmp:
        key, pub = keypair(tmp, "archive")
        _other_key, other_pub = keypair(tmp, "other")
        pubname = os.path.basename(pub)

        # Key sources.
        apk1 = os.path.join(tmp, "rsyslog-1.0-r0.apk")
        _control, data1 = make_apk(apk1, "rsyslog", "1.0-r0")
        loose = copy(key, os.path.join(tmp, "loose.rsa"))
        os.chmod(loose, 0o644)
        expect("group-readable key file", run("sign-apk", "--key-file", loose, pubname, apk1), False)
        with open(key, "rb") as handle:
            key_bytes = handle.read()
        expect("key on stdin", run("sign-apk", "--key-stdin", pubname, apk1, stdin=key_bytes), True)
        expect("signed package verifies", run("verify", pub, apk1), True)
        expect("foreign key rejected", run("verify", other_pub, apk1), False)
        with open(apk1, "rb") as handle:
            if not handle.read().endswith(data1):
                FAILURES.append("sign-apk changed the data segment")
        removable = copy(key, os.path.join(tmp, "removable.rsa"))
        os.chmod(removable, 0o600)
        expect("re-sign package", run("sign-apk", "--key-file", removable, "--remove-key-file", pubname, apk1), True)
        if os.path.exists(removable):
            FAILURES.append("--remove-key-file kept the key")
        expect("re-signed package verifies", run("verify", pub, apk1), True)
        expect("bad key name", run("sign-apk", "--key-file", key, "../x.rsa.pub", apk1), False)

        # Tampering with a signed package.
        tampered = copy(apk1, os.path.join(tmp, "tampered.apk"))
        with open(tampered, "rb") as handle:
            blob = bytearray(handle.read())
        sig_len = len(segments(bytes(blob))[0])
        other = make_apk(os.path.join(tmp, "x.apk"), "rsyslog", "6.6-r6")[0]
        with open(tampered, "wb") as handle:
            handle.write(bytes(blob[:sig_len]) + other + data1)
        expect("tampered package rejected", run("verify", pub, tampered), False)

        # Previous index, signed on the host.
        old = os.path.join(tmp, "rsyslog-0.9-r0.apk")
        make_apk(old, "rsyslog", "0.9-r0")
        lib = os.path.join(tmp, "libfoo-1-r0.apk")
        make_apk(lib, "libfoo", "1-r0")
        old_entries = [index_entry(old, "rsyslog", "0.9-r0"), index_entry(lib, "libfoo", "1-r0")]
        previous = os.path.join(tmp, "previous.tar.gz")
        make_index(previous, old_entries)
        expect("unsigned previous rejected by verify", run("verify", pub, previous), False)
        expect("sign index", run("sign", "--key-file", key, pubname, previous), True)
        expect("signed index verifies", run("verify", pub, previous), True)
        expect("double signing refused", run("sign", "--key-file", key, pubname, previous), False)

        new_entry = index_entry(apk1, "rsyslog", "1.0-r0")
        base = ["--previous", previous, "--public-key", pub, "--keep-previous",
                "--description", "rsyslog test", "--newer-than-previous", "rsyslog"]

        def check(name, entries, ok, options=None, apks=None, description="rsyslog test"):
            index = os.path.join(tmp, name.replace(" ", "-") + ".tar.gz")
            make_index(index, entries, description)
            expect(name, run("check-index", *(base if options is None else options), index,
                             *(apks or [apk1])), ok)

        check("good merged index", old_entries + [new_entry], True)
        check("wrong checksum", old_entries + [new_entry.replace("C:Q1", "C:Q1A")], False)
        check("wrong size", old_entries + [new_entry.replace("\nS:", "\nS:1")], False)
        forged = index_entry(apk1, "rsyslog", "1.0-r0").replace("P:rsyslog", "P:evil")
        check("foreign entry", old_entries + [new_entry, forged], False)
        check("changed previous entry", [old_entries[0].replace("A:x86_64", "A:x86_64\nD:evil"),
                                         old_entries[1], new_entry], False)
        check("missing package", old_entries, False)
        check("dropped previous entry", [old_entries[1], new_entry], False)
        check("dropped entry allowed without --keep-previous", [old_entries[1], new_entry], True,
              options=["--previous", previous, "--public-key", pub])
        check("wrong description", old_entries + [new_entry], False, description="other")
        check("foreign previous signer", old_entries + [new_entry], False,
              options=["--previous", previous, "--public-key", other_pub])
        older = os.path.join(tmp, "rsyslog-0.8-r0.apk")
        make_apk(older, "rsyslog", "0.8-r0")
        check("older candidate", old_entries + [index_entry(older, "rsyslog", "0.8-r0")], False,
              apks=[older])
        check("first publication", [new_entry], True, options=["--description", "rsyslog test"])

    if FAILURES:
        for failure in FAILURES:
            print("FAIL:", failure)
        return 1
    print("apk-host-sign tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
