# AGENTS.md – Core plugins subtree

These instructions apply to everything under `plugins/` (except `plugins/external`,
which vendors third-party code; do not modify it unless specifically requested).

## Build & bootstrap reminders
- **Efficient Build:** Use `make -j$(nproc) check TESTS=""` to incrementally build the core and all test dependencies. This is the primary build command.
- **Bootstrap/Configure:** Only run `./autogen.sh` and `./configure` if:
    1.  The `Makefile` is missing (first run).
    2.  You have modified `configure.ac`, `Makefile.am`, or `m4/` files.
    3.  You need to change build options (e.g., enabling a new module).
- **Testbench:** Keep the testbench enabled with `./configure --enable-testbench` (when configuring) so module-specific tests continue to compile.
- **Run Tests:** Execute the most relevant smoke/regression test directly (e.g., `./tests/imtcp-basic.sh`). Direct invocation keeps stdout/stderr visible. Use `make check` only when mirroring CI.

## Module-level agent guides
High-complexity modules benefit from their own `AGENTS.md` living directly
inside the module directory (for example `plugins/omelasticsearch/AGENTS.md`).
Use them to capture:

- A short overview plus links to user-facing docs.
- Build or dependency switches that only affect this module.
- Smoke/regression tests to run locally and any helper scripts to prepare
  external services.
- Common troubleshooting tips (log messages, stats counters, error files).
- Coordination notes when touching shared helpers or cross-module contracts.
- References to `MODULE_METADATA.yaml` and other metadata that must stay in
  sync.

Copy `plugins/MODULE_AGENTS_TEMPLATE.md` when creating a new module guide and
update it whenever workflows or dependencies change.

## Metadata required for every module
Each module directory (for example `plugins/omfile/`) should contain a
`MODULE_METADATA.yaml` file.  The file communicates ownership and expectations
for both humans and agents.

### Required keys
```yaml
support_status: core-supported | contributor-supported | stalled
maturity_level: fully-mature | mature | fresh | experimental | deprecated
primary_contact: "GitHub Discussions & Issues <https://github.com/rsyslog/rsyslog/discussions>"
last_reviewed: YYYY-MM-DD
```

#### Support status values
- `core-supported`: Maintained by the rsyslog core team.
- `contributor-supported`: Maintained primarily by a community contributor; the
  core team reviews but does not lead feature work.
- `stalled`: No active maintainer; use extra caution before changing behavior.

#### Maturity level values
- `fully-mature`: Long-standing module with well-established interfaces.
- `mature`: Stable but with medium deployment footprint or recent major changes.
- `fresh`: Recently added or lightly used; expect feedback-driven revisions.
- `experimental`: Works, but explicitly needs broader testing feedback before it
  can be considered stable.
- `deprecated`: Kept only for backward compatibility; avoid new feature work and
  document migration paths in user-facing docs.

### Optional keys
Add keys as needed to help future contributors:
- `build_dependencies`: List library or tool requirements (match configure
  options when possible).
- `runtime_dependencies`: Libraries or services the module needs at runtime.
- `ci_targets`: Names of CI jobs or scripts that exercise this module.
- `documentation`: Links into `doc/` or external references.
- `support_channels`: Overrides or supplements the default GitHub Discussions
  and Issues flow when a module has a bespoke support process.
- `notes`: Free-form guidance for reviewers and contributors.

Replace `primary_contact` with a specific maintainer string (e.g.
`"Full Name <email@example.com>"`) when a module has an active owner outside the
standard GitHub Discussions and Issues queue.

### Template
Copy `plugins/MODULE_METADATA_TEMPLATE.yaml` when creating or updating
module metadata.  Keep values accurate and review them whenever ownership or
support expectations change.

## Coding expectations
- Follow `MODULE_AUTHOR_CHECKLIST.md` for concurrency and documentation tasks.
- Update the module's top-of-file "Concurrency & Locking" comment when
  behavior changes.
- Update `doc/ai/module_map.yaml` if concurrency expectations change.
- When adding a new module, create its own `plugins/<module>/Makefile.am`, add
  the `--enable-<module>` option and `plugins/<module>/Makefile` to
  `AC_CONFIG_FILES` in `configure.ac`, add a conditional `SUBDIRS +=` entry in
  the top-level `Makefile.am` (there is no `plugins/Makefile.am`), and provide
  tests under `tests/` to cover the new behavior.
- **Documentation**: Every new configuration parameter **must** be documented in
  `doc/source/reference/parameters/` and linked from the module's `.rst` file.
  Include a YAML example alongside the RainerScript example so operators using
  either format can understand the parameter.
- **Config format parity**: New parameters are automatically available in YAML
  (the YAML frontend uses the `nvlst` key name directly).  However, new
  *statement types* or *block types* require changes to `runtime/yamlconf.c` as
  well as the RainerScript grammar.  Consult the `rsyslog_config` skill before
  touching `grammar/` or adding a new top-level config construct.

## Testing expectations

- `tests/omfile-legacy-dynafile-programname.sh` requires imtcp and covers
  legacy dynafile APP-NAME, disabled limiter defaults, and first-drop labels
  for enabled limits. `tests/yaml-imtcp-ratelimit-first-drop.sh` also requires
  libyaml and checks the YAML interval and burst configuration.
- Prefer module-focused tests in `tests/` named after the module (e.g.
  `omxyz-basic.sh`).
- Ensure new tests run cleanly when invoked directly via `./tests/<script>.sh`.
  When reviewers request a CI reproduction, confirm the test also passes under
  `make check`.
- mmleefparse field limits: `tests/mmleefparse-field-limit.sh` checks the
  default of 256 distinct extension fields; `tests/mmleefparse-maxfields.sh`
  and its YAML wrapper check a configured `maxFields` and `maxFields="0"`.
- mmleefparse delimiter coverage lives in
  `tests/mmleefparse-delimiter-backslash.sh` and
  `tests/yaml-mmleefparse-delimiter-backslash.sh`; these check explicit
  backslash separators, recognised escapes, and ordinary-delimiter controls.
- mmfields numbered field names (`f1`, `f2`, ...) are covered by
  `tests/mmfields-numbered.sh` and `tests/yaml-mmfields-numbered.sh`; the
  exact per-message `$!f2` output is the oracle.
- fmhttp `maxReplySize` is covered by `tests/rscript_http_request-replysize.sh`
  and `tests/yaml-rscript_http_request-replysize.sh` (loopback HTTP fixture);
  the exact output and the logged size diagnostic are the oracle.
- omazuredce startup with an unreachable endpoint is covered by
  `tests/omazuredce-offline.sh`; the logged token failure plus the output of
  the following omfile action are the oracle.
- mmanon simple IPv4 mode with an address at the start of the message text
  is covered by `tests/mmanon_simple_32_ipv4_msgstart.sh` and
  `tests/yaml-mmanon-simple-32-msgstart.sh` (both need imtcp); the exact
  output is the oracle, and sanitizer lanes catch a read before the buffer.
- mmjsontransform output coverage: `tests/mmjsontransform-output-global.sh`
  checks that an output in `$/` is refused at configuration, and
  `tests/mmjsontransform-output-parent.sh` that the missing parents of an
  output are created. `tests/yaml-mmjsontransform-output.sh` checks both,
  and an output in `$.`, through the YAML frontend.
- ommysql reads the MySQL client option files one worker at a time, but
  connects in parallel; `tests/mysql-connect-parallel.sh` checks both with a
  preloaded `mysql_real_connect()` probe. It needs no MySQL server.
- ommysql returns the whole batch to the queue if the connection is lost inside
  a transaction; `tests/mysql-txn-reconnect.sh` checks with preloaded client
  calls that every message is committed. It needs no MySQL server.
- When a module requires external services (databases, message queues, etc.),
  document setup steps in the module metadata and reference any helper scripts
  placed under `tests/`.

### RELP TLS priority strings

`tests/sndrcv_relp_tls_prio.sh` exercises imrelp and omrelp with a custom
priority string for the selected librelp TLS backend. It verifies all
50,000 messages in sequence over a loopback connection. Its companion,
`tests/yaml-sndrcv-relp-tls-prio.sh`, covers the same behavior with YAML
and requires libyaml and librelp's backend-selector API.

### RELP TLS without tls.authmode

`tests/relp-tls-authmode-unset.sh` checks how imrelp and omrelp treat
`tls="on"` without `tls.authmode` for each value of
`global(compatibility.defaults.secure=...)`, also if that `global()` comes last
or after `$ResetConfigVariables`. The oracle is the exit status of
`rsyslogd -N1` and the text of its messages; there is no traffic.
`tests/yaml-relp-tls-authmode-unset.sh` does the same for YAML.

### imjournal state-file paths

`tests/imjournal-statefile-directory.sh` checks a directory at the configured
state-file path. `tests/imjournal-statefile-fifo.sh` checks a FIFO without a
writer. `tests/yaml-imjournal-statefile-directory.sh` loads imjournal and its
parameters from an included YAML file and repeats the directory scenario.
`tests/imjournal-statefile-multi-input.sh` and its YAML companion check the
directory that `input()` instances use for their state files: a FIFO at the
path is kept and reported, a regular file is replaced. They need no journal
message.
With the default `IgnoreNonValidStatefile` setting, each other test checks that
imjournal delivers the journal message exactly once and preserves the path's
original type after shutdown.

Configure with `--enable-testbench --enable-imjournal` and libyaml support.
Run the tests on a host with a readable systemd journal:

```sh
make check TESTS="imjournal-statefile-directory.sh imjournal-statefile-fifo.sh yaml-imjournal-statefile-directory.sh"
```

### imjournal field and tag security

`tests/imjournal-field-bounds.sh` and `tests/yaml-imjournal-field-bounds.sh`
check structured-field and tag limits while preserving oversize message policy.
`tests/imjournal-tag-control.sh` checks escaping of identifier and PID control
characters. They require imjournal, `journal_print`, and a readable systemd
journal; the YAML test additionally requires libyaml.

### mmaudit audit identifiers

`tests/mmaudit-auditid.sh` verifies complete audit IDs, numeric types, body
fields, parse status, original messages, leading whitespace, and non-audit
records. `tests/yaml-mmaudit-auditid.sh` runs the same oracle through a YAML
ruleset. These tests use mmaudit's supported legacy action syntax; they do not
exercise the separately documented quoted-value limitation.

### imbeats control characters

`tests/imbeats-basic.sh` and `tests/yaml-imbeats-basic.sh` send one event whose
JSON contains a line feed. They verify that the line feed is escaped in `msg`, as
`parser.escapeControlCharactersOnReceive` asks for, while the decoded fields
and the cumulative ACK stay unchanged.
`tests/imbeats-oversize-escape.sh` and its YAML companion verify that an event
larger than the global `maxMessageSize` still reaches the core's oversize
handling when its text is escaped.

### imbeats non-object metadata

`tests/imbeats-metadata-non-object.sh` (run with
`make check TESTS=imbeats-metadata-non-object.sh`, or directly via
`./tests/imbeats-metadata-non-object.sh`) sends one Lumberjack v2 window whose
events carry a non-object `metadata` member (string, number, array, null,
boolean) or a non-object `metadata.imbeats`. It proves that the window is
ACKed with the last sequence number, every event is delivered exactly once in
order, the module-owned `$!metadata!imbeats` is present, and `%rawmsg%` keeps
the original client payload.

### imbeats stalled TLS acknowledgements

`tests/imbeats-tls-ack-stall.sh` (run with
`make check TESTS=imbeats-tls-ack-stall.sh`, or directly via
`./tests/imbeats-tls-ack-stall.sh`) checks that a TLS client which never reads
its acknowledgements does not block other clients on the same worker, and that
a client gets the acknowledgements of several windows on one connection. It covers
the `Send()` functions of `nsd_ossl.c` and `nsd_gtls.c` and needs a build with
imbeats, OpenSSL and GnuTLS, plus Python 3.

## Documentation touchpoints
- Mention significant behavior or dependency changes in `doc/` (for example,
  module reference guides or changelog entries).
- Cross-link any new documentation from the appropriate `index.rst` so users
  can discover it easily.

## Focused omsnmp coverage

`tests/omsnmp-traptype-range.sh` and its YAML companion decode loopback
SNMPv1 datagrams to check valid generic trap types, the omitted default,
and the invalid-value fallback.
The test-owned receiver binds an ephemeral port and needs no external SNMP
service, pysnmp, or MIB package.

## ommail SMTP session coverage

- `tests/ommail-smtp-reject-close.sh` checks that ommail closes its connection
  when the server rejects a recipient. It uses a loopback Python helper only.
- `tests/ommail-smtp-timeout.sh` (with its YAML companion) and
  `tests/ommail-smtp-trickle.sh` check that `smtp.timeout` ends a session with
  a silent server and with one that keeps sending continuation lines.
- `tests/ommail-smtp-quit-timeout.sh` checks that a mail the server accepted is
  not sent again when the server then never answers `QUIT`.

## mmsnmptrapd validation coverage

Enable `--enable-mmsnmptrapd` and run `tests/mmsnmptrapd-severity-sign.sh`
and `tests/yaml-mmsnmptrapd-severity-sign-yamlonly.sh` to compare sign-only
severity codes with valid and invalid numeric controls using configuration
validation exit status. The YAML test exercises the existing legacy directive
and action through a ruleset script.

## imuxsock PRI digit coverage

`tests/imuxsock-pri-digit-limit.sh` sends an overlong numeric PRI field through
a real Unix socket. Run it in an instrumented build when checking integer
arithmetic in the receive path.
## Module regression coverage

- `tests/mmjsonparse-find-json-scan-stats.sh` and its pure-YAML companion
  verify that `scan.truncated` counts byte-window cutoffs rather than completed
  unsuccessful searches. They also assert exact message bytes, parse outcomes,
  and lengths for final-brace, boundary, ordinary-miss, and valid-object cases.

## mmexternal skip-path coverage

- `tests/mmexternal-errorfile.sh` and its YAML companion
  `tests/yaml-mmexternal-errorfile.sh` check that messages the helper cannot
  process continue unmodified and get one `errorFile` JSON Lines record each
  (helper exits without reply; helper answers with non-JSON). Shell helpers
  only, no external services.
- `runtime_unit_mmexternal_retry` (`tests/unit/mmexternal_retry_test.c`)
  checks that a broken pipe allows at most one helper restart per request.
- `tests/mmexternal-reply-eof.sh` checks that helper pipes are closed before
  waiting for the helper to exit, so a helper draining stdin terminates.
- `tests/mmexternal-escaped-reply.sh` checks that replies longer than
  `maxMessageSize` due to JSON escaping are accepted.
- `tests/mmexternal-set-prop-longer.sh` and its YAML companion check a reply
  that replaces PROCID and MSGID with values one byte longer
  (`rsCStrSetSzStr()` in `runtime/stringbuf.c`, also covered by
  `tests/unit/stringbuf_test.c`).
- `tests/mmexternal-non-object-reply.sh`, its YAML companion and its valgrind
  variant check that replies which are no JSON object are rejected and freed
  (python3).

## imuxsock timestamp rewrite coverage

`tests/imuxsock-timestamp-rewrite.sh`, its `-vg.sh` wrapper, and the YAML
companion exercise malformed PRI and short/variable-width timestamps through
real Unix sockets, checking raw-message preservation and tag/body cursors.

## Permitted-peer construction coverage

`tests/tls-permittedpeer-invalid.sh` checks malformed module and omfwd peer
lists. `tests/imtcp-permittedpeer-invalid-input.sh` and
`tests/yaml-tls-permittedpeer-invalid.sh` keep invalid input overrides
disabled during best-effort startup, including a partially compiled list, while
a healthy listener continues to receive. Plain and wildcard many-connection
TLS controls exercise immutable matching under sanitizer lanes.

The imbeats TLS listener-rearm and YAML basic tests also keep malformed peer
arrays disabled while valid Lumberjack events still receive their ACKs. Legacy
omfwd peer directive failures remain sticky until configuration reset and reject
TCP actions; the TLS malformed-list tests cover that path in both frontends.

## imklog LogPath coverage

`tests/imklog-logpath-eof.sh` checks that imklog resumes reading when records
are appended after EOF and logs a single warning. It samples daemon CPU use
when Linux `/proc/<pid>/stat` is readable. `tests/imklog-logpath-read-error.sh`
checks that a non-retryable read error ends the input thread. It requires
Linux `/proc/self/mem` with a successful open and a failing read.
The `yaml-imklog-logpath-*.sh` companions run the same checks with YAML.

## imklog message sanitization and priority

`tests/imklog_control_chars.sh` checks control-character escaping;
`tests/imklog_secondary_pri.sh`, `tests/imklog_secondary_pri_permit_off.sh`,
`tests/imklog_split_continuation.sh`, and `tests/imklog_short_lines.sh` cover
priority injection, split messages, and short inputs. The `yaml-imklog-secondary-pri*`
companions cover YAML configuration. These use a regular file as LogPath; YAML
coverage requires libyaml.

## omelasticsearch retry rate limiter

`tests/omelasticsearch-retry-ratelimit-threads.sh` covers the rate limiter that
all workers of an action share for `retryruleset`, with
`$RepeatedMsgReduction on`. A local stub rejects every bulk item; no
Elasticsearch server is needed. The `yaml-` companion configures the action
through YAML.

## immark interval validation

`tests/immark-interval-validation.sh` uses configuration-validation mode only
(`-N1`) to check positive/default periods, zero rejection, and negative-period
rejection through modern and legacy syntax. The YAML companion
`tests/yaml-immark-interval-validation.sh` checks the module parameter through
that frontend. Neither regression starts a negative-period input thread.

## imfile deletion, link and overflow coverage

- `tests/imfile-deleted-files-rotation.sh` and its YAML companion: a rotation is
  noticed while other deleted files wait for their release.
- `tests/imfile-deleted-files-reappear.sh` and its YAML companion: files and
  links that reappear are read while the deleted ones wait for their release.
- `tests/imfile-maxlines-maxbytes-per-minute.sh` and its YAML companion: the
  line and byte budgets restart together. The helper itself is checked in
  `tests/unit/imfile_path_test.c`.
- `tests/imfile-inotify-overflow-drain.sh` and its YAML companion: followed
  files are read after an overflow of the inotify queue.

## imdtls session end

`tests/imdtls-close-notify-trailing.sh` and its YAML companion
`tests/yaml-imdtls-close-notify-trailing.sh` send one datagram after the client's
close_notify through a local relay. rsyslogd must release the session and stay
idle. The tests measure CPU time and need a Linux-style `/proc`.

`tests/imdtls-errqueue-isolation.sh` and its YAML companion
`tests/yaml-imdtls-errqueue-isolation.sh` end DTLS sessions with a fatal alert
while another client logs. The error must not end the session of that client.
The tests need the openssl tool and are skipped if it cannot send the alert.

## imklog internal message facility

`tests/imklog-internalmsgfacility.sh` and its YAML companion
`tests/yaml-imklog-internalmsgfacility.sh` check that an imklog diagnostic
uses the configured facility and retains its error severity.

## omdtls handshake timeout coverage

- `tests/omdtls-handshake-timeout.sh` and its YAML companion
  `tests/yaml-omdtls-handshake-timeout.sh` point omdtls at a loopback UDP
  port that never answers and expect the handshake timeout error (default
  10000 ms, 2000 ms via `handshakeTimeout` in the YAML variant). They need
  only OpenSSL and python3, no external services.

## imdtls peer certificate reference

`tests/imdtls-permittedpeer-reject-vg.sh` runs the permitted-peer reject test
under valgrind. It fails if imdtls keeps its reference to the peer certificate
after the name or fingerprint check.

## imklog maximum message size

`tests/yaml-imklog-maxmessagesize.sh` checks that a record larger than the
default limit is delivered intact when YAML increases the limit and sets
imklog's LogPath.

## mmsnareparse parser cost and debug output

- `tests/mmsnareparse-linear-scan.sh` (imtcp, python3) compares the time for
  long uppercase descriptions with that for lowercase ones of the same size.
- `tests/mmsnareparse-basic.sh` checks a multi-word label that follows
  capitalized text.
- `tests/mmsnareparse-debugjson.sh` and its YAML companion
  `tests/yaml-mmsnareparse-debugjson.sh` check that `emit.debugjson="on"`
  adds an empty `Unparsed` array to a fully parsed event.

## ompgsql result handling

`tests/pgsql-large-result.sh` and its YAML companion
`tests/yaml-pgsql-large-result.sh` check that rows returned by an insert
template are not collected in memory. `tests/pgsql-template-cnf6.sh` returns a
row per insert and checks that the next statement works. They need the
PostgreSQL service of the pgsql test family.

## mmnormalize turbo results

`tests/mmnormalize-turbo-second-normalize.sh` (liblognorm turbo required)
checks that a second turbo action keeps the fields of the first one, whether or
not they were used in between.

## mmanon punctuation after IPv6 addresses

`tests/mmanon_ipv6_port.sh` (imtcp required) compares the complete output for
ports, trailing colons and runs of colons next to abbreviated addresses.

## Config reload of message modification modules

`tests/config-load-twice-mm.sh` and its YAML companion
`tests/yaml-config-load-twice-mm.sh` (imdiag required) load a config with an
action of each reload-capable mm* module that was built (mmjsonparse,
mmnormalize, mmanon, mmutf8fix, mmfields, mmpstrucdata, mmrm1stspace,
mmjsontransform, and the contrib modules mmtaghostname, mmsequence, mmcount)
three more times, detached. Oracle: each detached load has the same result,
summary, per-action settings and messages as the first one and is freed again
without touching process state (`tests/config-load-twice-common.sh`).
mmdblookup is covered by its own tests under `RSYSLOG_TESTBENCH_LOAD_TWICE=1`.

## Regression tests from the hardening work

- `tests/mmanon-linear-scan.sh`: the CPU time of mmanon grows linearly with the
  length of a message. Its YAML companion is yaml-mmanon-linear-scan.sh.
- `tests/imtcp-input-validation.sh`: imtcp, imptcp, imudp and imbeats do not
  listen for an input with invalid parameters.
- `tests/imfile-foreign-links.sh` and its YAML companion: imfile follows
  links of other accounts to files they do not own with one warning by default,
  and refuses them in strict mode or with `followForeignSymlinks="off"` (needs root).
- `tests/imfile-container-links.sh` and its YAML companion: the link layouts of
  Kubernetes and Docker keep working with rotation and restarts.
