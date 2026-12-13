# AGENTS.md – Built-in tool modules

The `tools/` directory holds historic built-in modules that share code with the
core but are compiled directly into the rsyslog binary:

- `omfile.c`
- `omusrmsg.c`
- `omfwd.c`
- `ompipe.c`
- `omshell.c`
- `omdiscard.c`

## Build & testing expectations
- These modules are always built as part of the default configuration; no
  additional `./configure` flags are required.
- **Efficient Build:** Use `make -j$(nproc) check TESTS=""` to incrementally build the tools and test dependencies.
- **Bootstrap:** Run `./autogen.sh` only when autotools inputs change.
- Validate built-in modules with targeted configuration tests under `tests/`
  (e.g. `./tests/omfile-basic.sh`) and add regressions as needed.
- ompipe template coverage: `tests/ompipe-module-template.sh` checks module
  defaults, explicit action overrides, and legacy selector compatibility;
  `tests/yaml-ompipe-module-template.sh` checks the modern actions through YAML.
  `tests/ompipe-default-template.sh` checks the unchanged built-in default when
  no module template is configured.
- omfile dynafile names and provider files:
  `tests/omfile-dynafile-cry-statefile.sh` checks that a dynafile cannot take
  the name of the `.encinfo` file of another one (imtcp required);
  `tests/omfile-encrypted-names.sh` checks which names stay usable. Both need
  libgcrypt and have a YAML companion.
- omusrmsg terminal delivery: `tests/omusrmsg-wall-non-tty.sh` adds utmp
  login records whose terminal name leads to a regular file (through a
  symlink below /dev/shm and a "../" path) and to a real pty; the pty must get
  the message and both files must stay unchanged. Needs root and Linux with
  glibc; skipped on hosts booted with systemd, where omusrmsg asks logind.

- omusrmsg terminal output: `tests/omusrmsg-c1-controls_root.sh` (root test,
  utmp path only) logs a test user in on a pty with
  `tests/omusrmsg-tty-session.py` and checks that C1 control characters are
  masked while other UTF-8 text arrives unchanged.

- Internal diagnostic mutex fallback coverage is registered as
  `runtime_unit_iminternal_lock` from `tests/unit/iminternal_lock_test.c`.
  It checks transient contention and bounded timeout without daemon startup.
  `runtime_unit_iminternal_contention` from
  `tests/unit/iminternal_contention_test.c` also exercises the real message-list
  callers, checking ownership transfer, timeout destruction, and cancellation
  cleanup through the existing macOS path on every platform.
- `tests/internal-msg-mainloop-wakeup.sh` (Linux): an internal message that
  arrives just before the main loop goes to sleep is processed at once. The
  `tests/override_pselect_delay.c` preload makes this moment longer.

## Compiled file formatting

`smfile.c` implements `RSYSLOG_FileFormat`. Run
`tests/smfile-final-lf.sh` and its `-vg` companion for exact output checks
against the documented list template. Binary TCP frames preserve zero, one,
and two terminal message LFs; empty-MSG controls cover zero-length safety
without changing the existing compiled separator behavior.

## Metadata
- Shared metadata lives in `tools/MODULE_METADATA.json` so we do not duplicate
  YAML files beside each source.
- Keep the JSON array sorted by module name and update the `last_reviewed` field
  whenever support status, maturity, or contacts change.
- The default `primary_contact` points at the rsyslog GitHub Discussions and
  Issues queue; replace it with a specific maintainer only when a new owner is
  explicitly assigned.

## Documentation touchpoints
- Most of these modules have reference guides under
  `doc/source/configuration/modules/`. Update the relevant `.rst` files when you
  change defaults or add features.
- Cross-reference changes in `doc/ai/module_map.yaml` if the concurrency or
  locking guidance shifts.

## omfwd network namespace coverage

- `tests/omfwd-netns-tcp-reconnect.sh` (root only) checks that a TCP reconnect
  inside a batch stays in the configured `networkNamespace`.
- `tests/omfwd-tcp-missing-namespace.sh` checks that a namespace that does not
  exist is reported when the connection is set up; no privileges needed.
- Both have a `yaml-` companion that configures the action through YAML.

## Rotation command environment

- `tests/omfile-sizelimitcmd-sigmask.sh` checks that `rotation.sizeLimitCommand`
  starts with an empty signal mask (`execProg()` in `runtime/srutils.c`).
- `tests/omfile-sizelimitcmd-closefds.sh` checks that the command inherits no
  descriptor above standard error (imtcp and `/proc` required).

## omfile size limit range

- `tests/omfile-sizelimit-large.sh` and its YAML companion
  `tests/yaml-omfile-sizelimit-large.sh` check that `rotation.sizeLimit`
  values of 2 GiB and more are used as configured.

## omfile dynafile names

- `tests/omfile-dynafile-traversal-normalized.sh` and
  `tests/omfile-normalized-parent.sh`, each with a YAML companion, check that
  omfile opens the normalized name that its containment check accepted.
- The containment check is a safety net, not a complete protection. Do not
  extend it for more special cases; `secpath-replace` is the protection.

## omfwd UDP source-address coverage

- `tests/omfwd-udp-source-family.sh` and its YAML/send-to-all wrappers check
  exact compatible-family delivery with controlled DNS ordering.
- `tests/omfwd-udp-source-family-dual-local.sh` checks both actual local socket
  families against an IPv4 destination.
- `tests/omfwd-udp-source-address.sh` exercises numeric-source socket lifecycle
  without a preload, including sanitizer builds.
- `tests/omfwd-udp-source-socket-failure.sh` and its YAML companion check the
  valid-source control and suspended fallback when socket creation fails.
  The `-vg` wrapper checks target-resolution cleanup across failed retries.
- `tests/omfile-dyna-flush.sh` and its YAML companion: a dynafile that cannot be
  opened does not cost a message for the next file of the batch.
- `tests/omfile-dynafile-unopenable-existing.sh` and its YAML companion: the
  same if the name exists and is a directory.
- `tests/ompipe-high-fd.sh`: ompipe works with a descriptor above FD_SETSIZE
  (LD_PRELOAD helper, not with ASan). Its YAML companion is
  yaml-ompipe-high-fd.sh.
