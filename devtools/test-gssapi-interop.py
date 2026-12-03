#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the required live matrix. Only validated fixture records can reach CI logs."""

import itertools
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path


CELL = re.compile(
    r"GSS_INTEROP_PASS sender=(legacy|candidate|netstream) receiver=(legacy|candidate|netstream) "
    r"mode=(encryption|integrity) messages=16 wraps=([1-9][0-9]{0,6}) sealed=(true|false)"
)
PEERS = ("legacy", "candidate", "netstream")
BUILDS = ("reference", "candidate")
EXPECTED_CELLS = set(itertools.product(PEERS, PEERS, ("encryption", "integrity")))
CONFIG = re.compile(r"GSS_LEGACY_CONFIG_PASS build=(reference|candidate) case=(default|shared|reset) (.*)")
EXPECTED_CONFIG = {
    "default": "config=N1 input=conf actions=1 mode=encryption keepalive=off messages=16",
    "shared": "config=N1 input=yaml-include actions=2 mode=integrity keepalive=on messages=32",
    "reset": "config=N1 input=conf actions=1 mode=encryption keepalive=off messages=16",
}
OBSERVATION = re.compile(r"GSS_LEGACY_CONFIG_OBSERVATION build=(reference|candidate) "
                         r"after_reset_builtin_template=(available|missing)")


def read_summary(path):
    with path.open("rb") as stream:
        data = stream.read(4097)
    if len(data) > 4096:
        sys.exit("Invalid GSSAPI summary size")
    return data.decode("ascii", errors="replace").splitlines()


def check_cells(lines):
    seen = set()
    rows = ["| Sender | Receiver | Mode | Messages | Wraps | Sealed |",
            "| --- | --- | --- | ---: | ---: | --- |"]
    for line in lines:
        match = CELL.fullmatch(line)
        if not match:
            sys.exit("Invalid GSSAPI cell record")
        sender, receiver, mode, wraps, sealed = match.groups()
        key = sender, receiver, mode
        if key in seen or (sealed == "true") != (mode == "encryption"):
            sys.exit("Duplicate cell or incorrect GSSAPI protection")
        seen.add(key)
        rows.append(f"| {sender} | {receiver} | {mode} | 16 | {wraps} | {sealed} |")
    return rows, seen


def check_configs(lines):
    seen = set()
    observations = {}
    rows = ["| Build | Legacy configuration | Result |", "| --- | --- | --- |"]
    for line in lines:
        observation = OBSERVATION.fullmatch(line)
        if observation:
            build, state = observation.groups()
            if build in observations:
                sys.exit("Duplicate reset-template observation")
            observations[build] = state
            rows.append(f"| {build} | Built-in template after reset | {state} |")
            continue
        match = CONFIG.fullmatch(line)
        if not match:
            sys.exit("Invalid legacy configuration record")
        build, scenario, result = match.groups()
        if (build, scenario) in seen or result != EXPECTED_CONFIG[scenario]:
            sys.exit("Duplicate or unexpected legacy configuration result")
        seen.add((build, scenario))
        rows.append(f"| {build} | {scenario} | {result} |")
    return rows, seen, observations


def main():
    current = Path.cwd()
    reference = Path(sys.argv[1]).resolve()
    if current == reference or os.environ.get("TEST_RUN_TYPE", "").upper().startswith("MOCK"):
        sys.exit("GSSAPI CI requires distinct builds and live tests")
    with tempfile.TemporaryDirectory(prefix="gssapi-ci-", dir=os.environ.get("RUNNER_TEMP")) as private:
        cells, configs = Path(private, "cells"), Path(private, "configs")
        cells.touch(mode=0o600)
        configs.touch(mode=0o600)
        env = dict(os.environ, OLD_RSYSLOG=str(reference), PYTHON=sys.executable, TMPDIR=private,
                   RSYSLOG_TEST_GSSAPI_SUMMARY=str(cells), RSYSLOG_TEST_GSSAPI_CONFIG_SUMMARY=str(configs),
                   RSYSLOG_TEST_GSSAPI_REQUIRED="1")
        # diag.sh can print process listings on failure. Only the dedicated
        # readiness marker descriptor may write to the workflow log.
        with os.fdopen(os.dup(sys.stdout.fileno()), "wb") as marker:
            env["RSYSLOG_TEST_GSSAPI_PHASE_FD"] = str(marker.fileno())
            result = subprocess.run(["./gssapi-interop.sh"], cwd=current / "tests", env=env,
                                    pass_fds=(marker.fileno(),), stdout=subprocess.DEVNULL,
                                    stderr=subprocess.STDOUT, check=False)
        cell_rows, seen_cells = check_cells(read_summary(cells))
        config_rows, seen_configs, observations = check_configs(read_summary(configs))
    report = "\n".join([*config_rows, "", *cell_rows])
    print(report, flush=True)
    if job_summary := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(job_summary, "a", encoding="utf-8") as stream:
            print(report, file=stream)
    if (result.returncode or seen_cells != EXPECTED_CELLS or set(observations) != set(BUILDS) or
            seen_configs != set(itertools.product(BUILDS, EXPECTED_CONFIG))):
        sys.exit(f"GSSAPI fixture exit {result.returncode}, {len(seen_cells)}/18 transport cells, "
                 f"{len(seen_configs)}/6 configurations, {len(observations)}/2 reset-template observations")


if __name__ == "__main__":
    main()
