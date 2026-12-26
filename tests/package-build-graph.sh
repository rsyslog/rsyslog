#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Others
#
# This file is part of the rsyslog project, released under ASL 2.0.
# Check the package build graph (.github/package-build-graph.yml) and that
# the library build order of devtools/release/sister-lib-packages.sh
# (ALL_LIBRARIES) follows it:
# - the file uses the simple documented format, every "needs" entry names a
#   package of the graph and the graph has no cycle
# - rsyslog needs every library of the graph
# - every library in ALL_LIBRARIES is in the graph and comes after all the
#   libraries it needs that are packaged as well
# The oracle is the exit status of the embedded checker; it needs only
# python3 (no YAML library), so the check runs everywhere.
set -eu

test_dir=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
srcdir="$test_dir" bash "$test_dir/diag.sh" solaris-subset-skip "${0##*/}"
repo_dir="$test_dir/.."
command -v python3 >/dev/null 2>&1 || exit 77

order="$(sed -n 's/^ALL_LIBRARIES="\(.*\)"$/\1/p' \
	"$repo_dir/devtools/release/sister-lib-packages.sh")"
[ -n "$order" ] || { echo "FAIL: ALL_LIBRARIES not found" >&2; exit 1; }

python3 -I - "$repo_dir/.github/package-build-graph.yml" "$order" <<'PY'
import re
import sys

path, order = sys.argv[1], sys.argv[2].split()
graph = {}
current = None
in_packages = False
for number, line in enumerate(open(path, encoding="utf-8"), 1):
    text = line.rstrip("\n")
    if not text.strip() or text.lstrip().startswith("#"):
        continue
    if text == "packages:":
        in_packages = True
        continue
    match = re.fullmatch(r"  ([a-z0-9-]+):", text)
    if in_packages and match:
        current = match.group(1)
        if current in graph:
            sys.exit(f"{path}:{number}: {current} listed twice")
        graph[current] = None
        continue
    match = re.fullmatch(r"    needs: \[([a-z0-9, -]*)\]", text)
    if current and match:
        graph[current] = [n.strip() for n in match.group(1).split(",") if n.strip()]
        continue
    if current and re.fullmatch(r"    repository: [A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", text):
        continue
    sys.exit(f"{path}:{number}: unexpected line: {text!r}")

for name, needs in graph.items():
    if needs is None:
        sys.exit(f"{name}: no needs line")
    for need in needs:
        if need not in graph:
            sys.exit(f"{name} needs unknown package {need}")

state = {}


def visit(name, stack):
    if state.get(name) == "done":
        return
    if state.get(name) == "active":
        sys.exit("cycle: " + " -> ".join(stack + [name]))
    state[name] = "active"
    for need in graph[name]:
        visit(need, stack + [name])
    state[name] = "done"


for name in graph:
    visit(name, [])

if "rsyslog" not in graph:
    sys.exit("rsyslog is missing from the graph")
missing = sorted(set(graph) - {"rsyslog"} - set(graph["rsyslog"]))
if missing:
    sys.exit("rsyslog does not need: " + ", ".join(missing))

for index, name in enumerate(order):
    if name not in graph:
        sys.exit(f"ALL_LIBRARIES entry {name} is not in the graph")
    for need in graph[name]:
        if need in order and order.index(need) > index:
            sys.exit(f"ALL_LIBRARIES builds {name} before {need}, which it needs")
print("package build graph checks passed:", " ".join(order))
PY
