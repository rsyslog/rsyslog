# AGENTS.md – Contrib modules subtree

These instructions apply to everything under `contrib/`.

## Workflow & Skills

AI agents working in `contrib/` MUST follow the standardized skills in `.agent/skills/`:

- **Build**: Use [`rsyslog_build`](../.agent/skills/rsyslog_build/SKILL.md) for incremental parallel builds.
- **Test**: Use [`rsyslog_test`](../.agent/skills/rsyslog_test/SKILL.md) for `diag.sh` based validation.
- **Doc**: Use [`rsyslog_doc`](../.agent/skills/rsyslog_doc/SKILL.md) for metadata and documentation.
- **Module**: Use [`rsyslog_module`](../.agent/skills/rsyslog_module/SKILL.md) for `MODULE_METADATA.yaml` requirements.

## Contrib Expectations

- Changes SHOULD preserve backward compatibility.
- Use `MODULE_METADATA.yaml` to document third-party dependencies and manual setup.

## pmdb2diag regression coverage

- `tests/pmdb2diag_parse.sh` covers the documented imfile setup;
  `tests/pmdb2diag_malformed_tail.sh` covers truncated records behind imtcp.
- `tests/pmdb2diag-mmanon-msgoffset.sh` (needs imtcp and mmanon) verifies
  that pmdb2diag leaves a valid MSG offset when fed by a network input: the
  exact `%msg%` output after mmanon is the oracle.

## imhiredis regression coverage

- `tests/imhiredis-queue-lpop.sh` and
  `tests/yaml-imhiredis-default-server-port-yamlonly.sh` verify that omitting
  `server` preserves an explicit Redis port, using exactly three ordered
  queue records. The YAML test uses the pure-YAML configuration frontend.
- `tests/imhiredis-queue.sh` covers an explicit host and port as a
  connection/control path. These tests use the standard isolated Redis helper.
## Regression coverage

- `imbatchreport`: `tests/imbatchreport-multiple-inputs.sh` and its native
  YAML wrapper configure three distinct report globs with three files each.
  Exact output and consumed-file checks cover retention of every input
  instance; the existing single-input tests remain controls.

---
*For human-facing guidelines, see [CONTRIBUTING.md](../CONTRIBUTING.md).*

## Batch-report whitespace regression

`tests/imbatchreport-newline-state.sh` and its pure-YAML companion
`tests/yaml-imbatchreport-newline-state-yamlonly.sh` verify that trailing-space
deduplication preserves every encoded newline, including consecutive blank
lines. Each dedup mode runs in a separate single-input daemon and compares
exact message bytes against ordinary-space and dedup-off controls.

## mmlua coverage

The mmlua tests need `--enable-mmlua`, which needs the Lua development
package.

- `tests/rscript_mmlua_basic.sh` checks the rs API on message properties and
  JSON variables, and how the outcome sets `$parsesuccess`.
  `tests/rscript_mmlua_convert.sh` checks the conversion of values between
  Lua and JSON.
- `tests/rscript_mmlua_path.sh` checks luaPath and luaCPath,
  `tests/rscript_mmlua_cache.sh` the sources kept at config load, and
  `tests/rscript_mmlua_safe_env.sh` the restricted environment.
- `tests/rscript_mmlua_cmodule.sh` requires `tests/luaprobe.la`, a Lua C
  module not linked against liblua.
- `tests/rscript_mmlua_errorfile.sh` checks the errorfile, its reopening on
  HUP and `rs.debug()`.
- `tests/rscript_mmlua_reload.sh` checks the reload of the scripts on HUP,
  and `tests/rscript_mmlua_reload_busy.sh` a HUP that runs while two workers
  are inside a call: the calls end with the old version, the next messages
  use the new one.
- `tests/yaml-mmlua-params.sh` sets every action parameter through YAML.
- The `-vg.sh` wrappers run the basic, convert, errorfile and reload tests
  under valgrind.

## Focused coverage

- `tests/imkubernetes-defaultfacility-unknown.sh` and
  `tests/imkubernetes-defaultfacility-range.sh` verify invalid symbolic or
  numeric facilities retain the default ordinal for queued messages.
- `tests/omhttpfs-exceptions.sh` runs omhttpfs against a loopback HttpFS
  fixture (`tests/omhttpfs-server.py`). It verifies that incomplete or
  wrong-typed CREATE error replies are reported as creation failures and that
  a FileAlreadyExistsException reply still leads to a successful append.
- `tests/mmcount-distinct-values.sh` verifies independent counters for distinct
  property values with colliding hashes. Its YAML companion checks action
  parameter parity.
- `tests/mmcount-maxcardinality.sh` verifies that `maxCardinality` bounds the
  number of tracked values, keeps counting already tracked values, and warns
  once. Its YAML companion checks action parameter parity.
