#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# This file is part of the rsyslog project, released under ASL 2.0.
# Verify rpm-daily-stable.sh import-packages, which copies our own library
# packages from their signed archive prefix (for example rpm/libs/el/8) into
# the rsyslog daily-stable index, so that users need only one repository.
#
# Served by a local HTTP server (test hook ARCHIVE_FETCH_ALLOW_HTTP=true):
# - the newest package of every name of a good signed source repository is
#   copied byte for byte (older versions are not); a package that the target
#   index already lists with the same name, arch, EVR and sha256 is skipped
# - the target index listing the same package with another sha256 fails
# - a package file that does not match the signed source metadata fails
#   and leaves no file behind
# - a location href that is not a plain file below Packages/ fails
# - a source repository signed by another key fails
# - an existing file of the same name in the destination fails
# - an empty, never published source prefix (HTTP 404) imports nothing
# - generate-repo (when createrepo_c, mergerepo_c and rpmbuild exist): two
#   architectures that both built the same source RPM with different bytes
#   publish one source RPM, and it is the one the merged index names
# The oracle is the exit status of each command plus the files it leaves.
# The loopback server writes its port after listening. Poll that file and
# allow up to 60 seconds for Python startup on loaded runners.
set -eu

test_dir=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
srcdir="$test_dir" bash "$test_dir/diag.sh" solaris-subset-skip "${0##*/}"
repo_dir="$test_dir/.."
helper="$repo_dir/devtools/release/rpm-daily-stable.sh"
work_dir="$(pwd)/daily-stable-rpm-import-packages-work.$$"

for tool in sha256sum gpg gpgconf gpgv curl python3 awk gzip; do
	command -v "$tool" >/dev/null 2>&1 || exit 77
done

server_pid=""
gnupg_dir=""
cleanup() {
	if [ -n "$server_pid" ]; then
		kill "$server_pid" 2>/dev/null || true
		wait "$server_pid" 2>/dev/null || true
	fi
	if [ -n "$gnupg_dir" ]; then
		GNUPGHOME="$gnupg_dir/good" gpgconf --kill all >/dev/null 2>&1 || true
		GNUPGHOME="$gnupg_dir/other" gpgconf --kill all >/dev/null 2>&1 || true
		rm -rf -- "$gnupg_dir"
	fi
	rm -rf -- "$work_dir"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$work_dir"

fail() {
	echo "FAIL: $*" >&2
	exit 1
}

# gpg-agent sockets live in GNUPGHOME; keep its path short.
gnupg_dir="$(mktemp -d)"
export GNUPGHOME="$gnupg_dir/good"
other_home="$gnupg_dir/other"
install -m 700 -d "$GNUPGHOME" "$other_home"
gpg --batch --pinentry-mode loopback --passphrase '' --quick-generate-key \
	"archive test <test@example.invalid>" ed25519 sign 0 >/dev/null 2>&1 ||
	fail "could not create a GPG test key"
GNUPGHOME="$other_home" gpg --batch --pinentry-mode loopback --passphrase '' \
	--quick-generate-key "other <other@example.invalid>" ed25519 sign 0 \
	>/dev/null 2>&1
fpr="$(gpg --batch --list-secret-keys --with-colons |
	awk -F: '$1 == "fpr" {print $10; exit}')"

www="$work_dir/www"

# make_repo <dir> <gnupg-home> <name:content[:href[:version]]>...: a
# repository with Packages/<name>-<version>-1.el8.x86_64.rpm files (version
# 1.0 unless given), primary.xml.gz and a signed repomd.xml.  A non-empty
# third field is the location href instead (the file itself is still written
# below Packages/).
make_repo() {
	local dir="$1" home="$2"
	shift 2
	python3 -I - "$dir" "$@" <<'PY'
import gzip
import hashlib
import io
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
(root / "Packages").mkdir(parents=True, exist_ok=True)
(root / "repodata").mkdir(parents=True, exist_ok=True)
packages = []
for spec in sys.argv[2:]:
    parts = spec.split(":")
    name, content = parts[0], parts[1]
    ver = parts[3] if len(parts) > 3 else "1.0"
    file_name = f"{name}-{ver}-1.el8.x86_64.rpm"
    data = (content + "\n").encode()
    (root / "Packages" / file_name).write_bytes(data)
    href = parts[2] if len(parts) > 2 and parts[2] else f"Packages/{file_name}"
    digest = hashlib.sha256(data).hexdigest()
    packages.append(
        f'<package type="rpm"><name>{name}</name><arch>x86_64</arch>'
        f'<version epoch="0" ver="{ver}" rel="1.el8"/>'
        f'<checksum type="sha256" pkgid="YES">{digest}</checksum>'
        f'<location href="{href}"/></package>'
    )
primary = (
    '<?xml version="1.0" encoding="UTF-8"?>\n'
    '<metadata xmlns="http://linux.duke.edu/metadata/common" '
    f'packages="{len(packages)}">' + "".join(packages) + "</metadata>\n"
).encode()
# Preserve deterministic metadata with the Python 3.6 GzipFile API.
compressed = io.BytesIO()
with gzip.GzipFile(fileobj=compressed, mode="wb", compresslevel=9, mtime=0) as stream:
    stream.write(primary)
primary_gz = compressed.getvalue()
primary_digest = hashlib.sha256(primary_gz).hexdigest()
primary_name = f"{primary_digest}-primary.xml.gz"
(root / "repodata" / primary_name).write_bytes(primary_gz)
(root / "repodata" / "repomd.xml").write_text(
    '<?xml version="1.0" encoding="UTF-8"?>\n'
    '<repomd xmlns="http://linux.duke.edu/metadata/repo"><revision>1</revision>'
    f'<data type="primary"><checksum type="sha256">{primary_digest}</checksum>'
    f'<location href="repodata/{primary_name}"/><size>{len(primary_gz)}</size>'
    "</data></repomd>\n",
    encoding="utf-8",
)
PY
	GNUPGHOME="$home" gpg --batch --yes --armor --detach-sign \
		--output "$dir/repodata/repomd.xml.asc" "$dir/repodata/repomd.xml"
}

make_repo "$www/libs/x86_64" "$GNUPGHOME" liba:old::0.9 liba:aaa libb:bbb \
	libb:old::0.10
make_repo "$www/tampered/x86_64" "$GNUPGHOME" liba:aaa
printf 'evil\n' >"$www/tampered/x86_64/Packages/liba-1.0-1.el8.x86_64.rpm"
make_repo "$www/traversal/x86_64" "$GNUPGHOME" "liba:aaa:Packages/../x.rpm"
make_repo "$www/nested/x86_64" "$GNUPGHOME" "liba:aaa:Packages/sub/x.rpm"
make_repo "$www/foreign/x86_64" "$other_home" liba:aaa
mkdir -p "$www/empty"

# Target indexes as fetch-verified-metadata leaves them: only repodata/.
make_repo "$work_dir/target-same/x86_64" "$GNUPGHOME" liba:aaa rsyslog:r
make_repo "$work_dir/target-other/x86_64" "$GNUPGHOME" liba:changed
rm -rf "$work_dir/target-same/x86_64/Packages" "$work_dir/target-other/x86_64/Packages"
mkdir -p "$work_dir/target-none"

cat >"$work_dir/server.py" <<'PYEOF'
import http.server
import os
import socketserver
import sys


class Handler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


# Python 3.6 (used by CentOS 8) predates the handler's directory argument.
os.chdir(sys.argv[1])
server = socketserver.TCPServer(("127.0.0.1", 0), Handler)
with open(sys.argv[2] + ".tmp", "w") as stream:
    stream.write(str(server.server_address[1]))
os.rename(sys.argv[2] + ".tmp", sys.argv[2])
server.serve_forever()
PYEOF
python3 -I "$work_dir/server.py" "$www" "$work_dir/port" >"$work_dir/server.log" 2>&1 &
server_pid=$!
server_deadline=$((SECONDS + 60))
while [ ! -s "$work_dir/port" ]; do
	if ! kill -0 "$server_pid" 2>/dev/null; then
		cat "$work_dir/server.log" >&2
		fail "test HTTP server exited before reporting its port"
	fi
	if [ "$SECONDS" -ge "$server_deadline" ]; then
		cat "$work_dir/server.log" >&2
		fail "test HTTP server did not report its port within 60 seconds"
	fi
	sleep 0.1
done
base="http://127.0.0.1:$(cat "$work_dir/port")"
export ARCHIVE_FETCH_RETRIES=0
export ARCHIVE_FETCH_ALLOW_HTTP=true

# run_import <source> <target> : import x86_64 into a fresh $work_dir/dest
run_import() {
	rm -rf "$work_dir/dest"
	"$helper" import-packages "$base/$1" "$fpr" "$work_dir/$2" x86_64 \
		"$work_dir/dest"
}
dest_files() {
	find "$work_dir/dest" -type f 2>/dev/null | sed 's|.*/||' | sort | tr '\n' ' '
}

run_import libs target-none >/dev/null || fail "import into an empty index failed"
[ "$(dest_files)" = "liba-1.0-1.el8.x86_64.rpm libb-1.0-1.el8.x86_64.rpm " ] ||
	fail "import into an empty index copied: $(dest_files)"
for name in liba libb; do
	cmp -s "$www/libs/x86_64/Packages/$name-1.0-1.el8.x86_64.rpm" \
		"$work_dir/dest/$name-1.0-1.el8.x86_64.rpm" ||
		fail "$name was not copied byte for byte"
done

run_import libs target-same >/dev/null || fail "import with a listed package failed"
[ "$(dest_files)" = "libb-1.0-1.el8.x86_64.rpm " ] ||
	fail "import did not skip the package already listed: $(dest_files)"

if run_import libs target-other >/dev/null 2>&1; then
	fail "import accepted a package listed with other content"
fi

for name in tampered traversal nested foreign; do
	if run_import "$name" target-none >/dev/null 2>&1; then
		fail "import accepted the '$name' source"
	fi
	[ -z "$(dest_files)" ] || fail "import of '$name' left files: $(dest_files)"
done

rm -rf "$work_dir/dest"
mkdir -p "$work_dir/dest"
printf 'own\n' >"$work_dir/dest/liba-1.0-1.el8.x86_64.rpm"
if "$helper" import-packages "$base/libs" "$fpr" "$work_dir/target-none" \
	x86_64 "$work_dir/dest" >/dev/null 2>&1; then
	fail "import overwrote an existing destination file"
fi

run_import empty target-none >/dev/null 2>&1 ||
	fail "import from an empty, never published prefix failed"
[ -z "$(dest_files)" ] || fail "import from an empty prefix copied: $(dest_files)"

# ---- generate-repo: one source RPM for several architectures -----------

if command -v createrepo_c >/dev/null 2>&1 &&
	command -v mergerepo_c >/dev/null 2>&1 &&
	command -v rpmbuild >/dev/null 2>&1; then
	cat >"$work_dir/t.spec" <<'EOF'
Name: tpkg
Version: 1.0
Release: 1
Summary: generate-repo test package
License: Apache-2.0
BuildArch: noarch
%description
generate-repo test package
%files
EOF
	for arch in x86_64 aarch64; do
		mkdir -p "$work_dir/art/$arch/rpms" "$work_dir/art/$arch/srpm"
		# A per-arch build host makes the two source RPMs differ in content.
		rpmbuild -ba --define "_topdir $work_dir/top-$arch" \
			--define "_buildhost build-$arch" "$work_dir/t.spec" \
			>"$work_dir/rpmbuild-$arch.log" 2>&1 ||
			{ cat "$work_dir/rpmbuild-$arch.log" >&2; fail "rpmbuild failed"; }
		cp "$work_dir/top-$arch"/RPMS/noarch/*.rpm "$work_dir/art/$arch/rpms/"
		cp "$work_dir/top-$arch"/SRPMS/*.rpm "$work_dir/art/$arch/srpm/"
	done
	if cmp -s "$work_dir/art/x86_64/srpm/tpkg-1.0-1.src.rpm" \
		"$work_dir/art/aarch64/srpm/tpkg-1.0-1.src.rpm"; then
		fail "the two test source RPMs are identical; the check would prove nothing"
	fi
	: >"$work_dir/passphrase"
	for arch in x86_64 aarch64; do
		"$helper" generate-repo "$work_dir/art/$arch" "$work_dir/gen" "$arch" \
			"$fpr" "$work_dir/passphrase" >"$work_dir/gen-$arch.log" 2>&1 ||
			{ cat "$work_dir/gen-$arch.log" >&2; fail "generate-repo failed for $arch"; }
	done
	published="$(sha256sum "$work_dir/gen/SRPMS/Packages/tpkg-1.0-1.src.rpm" | awk '{print $1}')"
	listed="$(gzip -dc "$work_dir"/gen/SRPMS/repodata/*-primary.xml.gz |
		grep -o 'pkgid="YES">[0-9a-f]*' | sed 's/.*>//')"
	[ "$listed" = "$published" ] ||
		fail "the published source RPM ($published) is not the one the index lists ($listed)"
else
	echo "Skipping generate-repo checks: createrepo_c, mergerepo_c or rpmbuild missing"
fi

echo "daily-stable rpm import-packages checks passed"
