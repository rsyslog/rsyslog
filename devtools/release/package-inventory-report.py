#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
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
"""Merge package-inventory.sh outputs into one Markdown and JSON report.

Each input is a TSV written by devtools/release/package-inventory.sh for one
target and architecture.  The Markdown table has one row per logical item
and one column per target; when both architectures agree only one value is
shown, otherwise both are listed.  Targets whose inventory did not run are
listed separately so a missing column is never mistaken for "missing
package".
"""

from __future__ import annotations

import argparse
import json
import sys
from collections import OrderedDict
from pathlib import Path

FIELDS = ("target", "arch", "family", "item", "query", "status", "version", "origin")


def load(paths: list[Path]) -> list[dict[str, str]]:
    rows = []
    for path in paths:
        for line in path.read_text(encoding="utf-8").splitlines():
            if not line.strip():
                continue
            parts = line.split("\t")
            if len(parts) != len(FIELDS):
                raise ValueError(f"{path}: malformed line: {line!r}")
            rows.append(dict(zip(FIELDS, parts)))
    return rows


def cell(entries: dict[str, dict[str, str]], arches: list[str]) -> str:
    def one(entry: dict[str, str]) -> str:
        if entry["status"] == "available":
            value = entry["version"]
            origin = entry["origin"]
            # EL add-on repositories matter for the no-third-party rule.
            if origin and origin != "-" and any(t in origin.lower() for t in ("epel", "crb", "powertools")):
                value += f" ({origin})"
            return value
        return "—" if entry["status"] == "missing" else "error"

    values = OrderedDict((arch, one(e)) for arch, e in sorted(entries.items()))
    # An architecture without a result must stay visible; otherwise one
    # architecture's value would read as valid for both.
    for arch in arches:
        values.setdefault(arch, "n/a")
    distinct = set(values.values())
    if len(distinct) == 1:
        return distinct.pop()
    return "<br>".join(f"{arch}: {v}" for arch, v in values.items())


def build(rows: list[dict[str, str]], expected: list[str], arches: list[str]) -> tuple[str, dict]:
    targets: OrderedDict[str, None] = OrderedDict()
    items: OrderedDict[str, None] = OrderedDict()
    table: dict[str, dict[str, dict[str, dict[str, str]]]] = {}
    errors = []
    for row in rows:
        targets.setdefault(row["target"], None)
        if row["status"] == "error":
            errors.append(row)
        if row["item"] in ("setup",):
            continue
        items.setdefault(row["item"], None)
        table.setdefault(row["item"], {}).setdefault(row["target"], {})[row["arch"]] = row

    ordered_targets = [t for t in expected if t in targets] + [t for t in targets if t not in expected]
    missing_targets = [t for t in expected if t not in targets]
    present = {(row["target"], row["arch"]) for row in rows}
    missing_pairs = [f"{t} {a}" for t in ordered_targets for a in arches if (t, a) not in present]

    lines = ["| Item | " + " | ".join(ordered_targets) + " |",
             "|---|" + "---|" * len(ordered_targets)]
    for item in items:
        if item == "os-release":
            continue
        cells = []
        for target in ordered_targets:
            entries = table.get(item, {}).get(target)
            cells.append(cell(entries, arches) if entries else "n/a")
        lines.append(f"| {item} | " + " | ".join(cells) + " |")

    md = ["## Package inventory", ""]
    md.append("Versions offered by each distribution's own repositories "
              "(EL targets include EPEL and CRB/PowerTools, marked). "
              "— means the package does not exist there.")
    md.append("")
    md.extend(lines)
    if missing_targets:
        md += ["", "**No inventory result for:** " + ", ".join(missing_targets)]
    if missing_pairs:
        md += ["", "**No inventory result for these architectures:** " + ", ".join(missing_pairs)]
    if errors:
        md += ["", "**Errors:**"]
        md += [f"- {e['target']} {e['arch']}: {e['item']} {e['version']}" for e in errors]
    data = {
        "targets": ordered_targets,
        "missing_targets": missing_targets,
        "missing_target_arches": missing_pairs,
        "rows": rows,
    }
    return "\n".join(md) + "\n", data


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--expected", default="", help="comma-separated target labels, in display order")
    parser.add_argument("--arches", default="",
                        help="comma-separated architectures (uname -m) every target must report")
    parser.add_argument("--markdown", type=Path, required=True)
    parser.add_argument("--json", type=Path, required=True)
    parser.add_argument("inputs", nargs="*", type=Path)
    args = parser.parse_args()

    expected = [t for t in args.expected.split(",") if t]
    arches = [a for a in args.arches.split(",") if a]
    md, data = build(load(args.inputs), expected, arches)
    args.markdown.write_text(md, encoding="utf-8")
    args.json.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    sys.stdout.write(md)
    return 0


if __name__ == "__main__":
    sys.exit(main())
