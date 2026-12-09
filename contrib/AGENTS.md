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

## Focused coverage

- `tests/imkubernetes-defaultfacility-unknown.sh` and
  `tests/imkubernetes-defaultfacility-range.sh` verify invalid symbolic or
  numeric facilities retain the default ordinal for queued messages.
- `tests/mmcount-distinct-values.sh` verifies independent counters for distinct
  property values with colliding hashes. Its YAML companion checks action
  parameter parity.
- `tests/mmcount-maxcardinality.sh` verifies that `maxCardinality` bounds the
  number of tracked values, keeps counting already tracked values, and warns
  once. Its YAML companion checks action parameter parity.

## pmrelayed coverage

- `tests/pmrelayed-basic.sh` checks the restored fromhost-ip, fromhost,
  fromhost-port and timegenerated, and that invalid values and unknown keys
  are ignored. `tests/pmrelayed-vars.sh` checks the `$!` and `$.` variables,
  and `tests/pmrelayed-raw.sh` checks which messages lose their header, with
  and without a prefix. `tests/pmrelayed-udp.sh` checks that the sender lookup
  imudp defers does not overwrite the restored values, and
  `tests/pmrelayed-oversize.sh` checks that the times are still restored when
  imudp logs a truncated datagram before the parsers, and
  `tests/pmrelayed-ratelimit.sh` that the input rate limiter still counts on
  the receiver clock. Each but these two has a `-vg.sh` Valgrind wrapper.
  `tests/yaml-pmrelayed-prefix.sh` covers the prefix parameter and the parser
  chain through the YAML frontend.
