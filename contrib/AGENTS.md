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

## Config reload coverage

- `tests/config-load-twice-mm.sh` and `tests/yaml-config-load-twice-mm.sh`
  include mmtaghostname, mmsequence and mmcount when they are built: their
  config must load three more times, detached, with the same result as the
  first load and be freed again (leaks show up in the sanitizer lanes). See
  "Config reload of message modification modules" in `plugins/AGENTS.md`.

## pmdb2diag regression coverage

- `tests/pmdb2diag_parse.sh` covers the documented imfile setup;
  `tests/pmdb2diag_malformed_tail.sh` covers truncated records behind imtcp.
- `tests/pmdb2diag-mmanon-msgoffset.sh` (needs imtcp and mmanon) verifies
  that pmdb2diag leaves a valid MSG offset when fed by a network input: the
  exact `%msg%` output after mmanon is the oracle.
- `tests/pmdb2diag_tzoff_range.sh` and its YAML companion (need imtcp) verify
  that a record with an impossible time zone offset is kept, but without its
  timestamp.

## imhttp regression coverage

- `tests/imhttp-ratelimit-threads.sh` covers the rate limiter that all CivetWeb
  worker threads of an imhttp input share: parallel clients post distinct
  messages with `$RepeatedMsgReduction on`; every message must be stored once
  and rsyslogd must stay up. `tests/omhttp-retry-ratelimit-threads.sh` does the
  same for the workers of an omhttp action with `retry.ruleset`. Both have a
  `yaml-` companion that configures module, input and action through YAML.

## imhiredis regression coverage

- `tests/imhiredis-queue-lpop.sh` and
  `tests/yaml-imhiredis-default-server-port-yamlonly.sh` verify that omitting
  `server` preserves an explicit Redis port, using exactly three ordered
  queue records. The YAML test uses the pure-YAML configuration frontend.
- `tests/imhiredis-queue.sh` covers an explicit host and port as a
  connection/control path. These tests use the standard isolated Redis helper.
- `tests/imhiredis-queue-pop-error.sh` and its YAML companion
  `tests/yaml-imhiredis-queue-pop-error.sh` let POP fail with a wrong key type.
  They check the back-off by the number of POP commands Redis received, and
  the delivery after the key was corrected.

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

## impcap DNS coverage

`runtime_unit_impcap_dns` from `tests/unit/impcap_dns_test.c` checks that
`DNS_Names` lists at most 16 questions while `DNS_QDCOUNT` keeps the header
count, with 1, 16 and 17 questions.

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
- `tests/impcap-timestamp.sh` reads the first packet of `tests/http.cap` with
  impcap and verifies the complete RFC 3339 timestamp, including fractional
  seconds and offset. Run it with an AddressSanitizer build to also check the
  size of the timestamp buffer.
- `tests/mmcount-maxcardinality.sh` verifies that `maxCardinality` bounds the
  number of tracked values, keeps counting already tracked values, and warns
  once. Its YAML companion checks action parameter parity.
- `tests/omamqp1-load.sh` verifies that rsyslogd loads omamqp1 and shuts down
  cleanly. With `abortOnUncleanConfig="on"`, a missing qpid-proton link
  causes startup to fail. No AMQP broker is needed because the test configures
  no omamqp1 action.
- `runtime_unit_impcap_payload` (`tests/unit/impcap_payload_test.c`) checks the
  payload boundaries of the impcap parsers with in-memory frames.
- `runtime_unit_impcap_metadata` (`tests/unit/impcap_metadata_test.c`) checks
  when impcap sets SMB2 fields, ports of IP fragments and HTTP header fields,
  with in-memory frames.
- `tests/omamqp1-foreign-link.sh` and its YAML companion check that omamqp1
  disconnects a peer that starts own links. `tests/amqp-hostile-peer.py` acts as
  the peer, no AMQP broker is needed (python3).
- `tests/mmdarwin-failed-connect-fd.sh` and its YAML companion: mmdarwin leaks
  no socket on failed connects (Linux /proc).
- `tests/imhiredis-malformed-replies.sh` and its YAML companion: imhiredis
  checks reply types before it uses them as text (python3).
- `tests/pm-rewrite-length-aixforwardedfrom.sh` and its YAML companion: the
  length of the raw message is right after pmaixforwardedfrom shortened it.
- `tests/pm-rewrite-length-cisconames.sh` and its YAML companion: the same for
  pmcisconames.
- `tests/imfifo-nonblocking.sh` and its YAML companion: the pipe descriptors of
  imfifo are non-blocking (Linux /proc).

## Regression tests from the hardening work

- `tests/imczmq-peer-address.sh` and its YAML companion: imczmq records the
  transport peer as `fromhost` (omczmq required).
- `tests/imczmq-frame-limit.sh` and its YAML companion: imczmq refuses frames
  above the message size limit (omczmq required).
