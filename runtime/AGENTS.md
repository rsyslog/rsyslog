# AGENTS.md – Runtime subtree

These instructions apply to all files under `runtime/`, which implement the
rsyslog core (message queues, networking backends, parsers, scheduler, stats
collection, and process orchestration).

## Purpose & scope
- Treat this tree as the authoritative implementation of the rsyslog engine.
  Changes here affect every module and deployment profile.
- Consult the top-level `AGENTS.md` and component-specific guides (e.g.
  `plugins/AGENTS.md`) when a change crosses directory boundaries.

## Key components
- `rsyslog.c` / `rsyslog.h`: main entry point and daemon lifecycle helpers.
- `modules.c`, `module-template.h`: module loader contracts shared with
  `plugins/` and `contrib/`.
- `queue.c`, `wti.c`, `wtp.c`: work queue implementation and worker threads.
  Disk-assisted mode creates two queue objects: an in-memory parent and a
  first-class disk child (`pqDA`). Disk queue semantics for `.qi` state,
  segment files, `queue.onCorruption`, quarantine, and runtime corruption
  handling apply to the DA child just as they apply to pure disk queues.
- `tcpsrv.c`, `tcpclt.c`, `net*.c`: TCP/TLS listeners and clients.
- `parser.c`, `prop.c`, `template.c`: core message parsing and property engine.
- `statsobj.c`, `dynstats*.c`: statistics registry and dynamic counters.
- `timezones.c`, `datetime.c`: time conversion helpers.
- `yamlconf.c` / `yamlconf.h`: YAML configuration frontend — parses `.yaml`/`.yml`
  files and produces the same `cnfobj`+`nvlst` trees that the RainerScript grammar
  produces, then feeds them into the shared `cnfDoObj()` backend in `rsconf.c`.
  **Any change to config objects, statement types, template modifiers, or global
  parameters must be reflected here as well as in `grammar/`.** See the
  `rsyslog_config` skill for parity rules.

## Build & validation
- **Efficient Build:** Use `make -j$(nproc) check TESTS=""` to incrementally build the core, shared libraries, and test dependencies. This ensures that tests can dynamically load the runtime via `-M../runtime/.libs`.
- **Bootstrap/Configure:** Run `./autogen.sh` and `./configure --enable-testbench` only when build scripts change (`configure.ac`, `Makefile.am`, etc.) or if the `Makefile` is missing. Run these from the repository root.
- **Run Tests:** Prefer targeted test runs:
  - Directly invoke the most relevant shell test under `tests/` (e.g. `./tests/queue-persist.sh`).
  - Use `make check TESTS='<script>.sh'` when you need automake’s harness or Valgrind variants (`*-vg.sh`).
  - For configuration validation edits, run `./tests/validation-run.sh`.
- JSONF `dataType="auto"` numeric conversion is covered by
  `tests/jsonf-auto-leading-zero.sh` and
  `tests/yaml-jsonf-auto-leading-zero.sh` for RainerScript and YAML templates.
  They check leading-zero normalization (including all-zero strings), exact
  integer values beyond native integer ranges, and unchanged string controls.
- `tests/queue-sampling-isolation.sh` checks independent sampling by global
  action queues at equal and mixed intervals (imdiag required).
- Local-graph full-queue input termination and accepted worker handoff have
  deterministic coverage in `tests/local-queue-input-force-term.sh` and
  `tests/local-queue-global-input-force-term.sh` (imdiag and impstats required).
- First-batch worker startup at the full delay mark is covered by
  `tests/imfile-queue-fulldelay.sh` and `tests/yaml-imfile-queue-fulldelay.sh`.
  Both require imfile and imdiag, the latter also requires libyaml. Check all
  100 IDs before sending TERM, which could release a stalled producer.
- Classic DA action-queue shutdown persistence with a pinned worker item and
  full primary tier is covered by `tests/queue-shutdown-save-full-inflight.sh`
  (testbench worker-exit hook and impstats required).
- Known-success FE/BE callback retirement through cooperative immediate stop
  and cancellation has deterministic post-return gates in
  `tests/local-queue-known-success.sh`; existing force-term action tests retain
  interrupted transaction replay coverage.
- Partial local-graph startup failure, worker-pool rollback, DA child unwind,
  and legacy disabled-action cleanup are covered by
  `tests/local-queue-startup-failure.sh` (imtcp and imdiag required).
- Mbed TLS authentication and transport tests are registered in `tests/Makefile.am`.
  `imtcp-tls-mbedtls-authorized-peers.sh` covers SHA-256 pins, DNS SAN precedence,
  and Common Name fallback. `imtcp-tls-mbedtls-depth-expiry.sh` and
  `yaml-imtcp-tls-mbedtls-depth-expiry.sh` check the chain-depth boundary and
  delivery with an expired leaf and a warning. `mbedtls-unsupported-options.sh`
  and `yaml-mbedtls-unsupported-options.sh` check imtcp and omfwd diagnostics.
  `sndrcv_mbedtls_plain_credentials.sh` checks plaintext forwarding with
  irrelevant TLS credentials. `runtime_unit_mbedtls_io` checks that application
  I/O waits for authorization and covers partial I/O, retry, and peer closure.
- **Existing smoke coverage:** `tests/omfile-sizelimitcmd-async.sh` covers
  `stream.c` size-limit rotation with `asyncWriting="on"`, i.e. that the async
  writer thread survives a rotation. `tests/omfile-sizelimitcmd-many.sh` covers
  the same rotation path with the default synchronous writer.
- `tests/omfile-gcry-invalid-info-vg.sh` covers `libgcry.c` cleanup when the
  `.encinfo` file cannot be opened: valgrind must report no lost cipher
  (libgcrypt required; also with YAML).
- `runtime_unit_obj_construct` covers the object constructor macros in
  `obj-types.h`: an error in the constructor body must reach the caller of
  `Construct()`, and the caller's pointer must stay untouched.
- `runtime_unit_net_cmphost` covers the sender comparison in
  `net_cmphost.h`: equal link-local IPv6 addresses on different interfaces
  are different hosts, and the port never matters.
- `tests/zstd-plain.sh` covers `stream.c` closing an uncompressed file while
  the zstd driver is selected (zstd required; also with YAML).
- `tests/lookup-regex-limit.sh` (RainerScript) and
  `tests/yaml-lookup-regex-limit.sh` (YAML) cover the `lookup.c`
  `regex.maxKeyLength` boundary: a key at the limit is still matched, a
  longer key returns the table's `nomatch` value, and `0` disables the
  limit; the rendered lookup results are the oracle.
- `tests/preservefqdn-hup.sh` (RainerScript) and
  `tests/yaml-preservefqdn-hup.sh` (YAML) cover the `glbl.c` local host name
  refresh on HUP with `preserveFQDN="on"`: each HUP picks up the current
  `gethostname()` result (LD_PRELOAD override), including a return to a name
  seen before, and every message is stamped with the name valid at that time.
- `ratelimitMsg()` in `ratelimit.c` must release a message whose early parse
  fails: `tests/imuxsock-empty-msg.sh` (default severity threshold of the
  local socket) and `tests/imtcp-msgreduc-zlib-empty.sh` (repeated-message
  reduction). Only their `-vg` wrappers detect the leak. Both base tests have a
  `yaml-` companion for the YAML frontend.
- `tests/imtcp-tls-gtls-certinfo-long-names.sh` (and its `-vg` wrapper)
  covers the `nsd_gtls.c` peer certificate-info dump with a long DN and SAN,
  i.e. the name buffer growth path (GnuTLS tests and imtcp required).
- `tests/imtcp-tls-gtls-cn-attribute.sh` (RainerScript) and
  `tests/yaml-imtcp-tls-gtls-cn-attribute.sh` (YAML) cover the `nsd_gtls.c`
  x509/name check: only the real subject CN attribute may authorize a peer,
  never `CN=` text inside another attribute, with PrioritizeSAN off and on
  (GnuTLS tests and imtcp required).
- `tests/imtcp-tls-gtls-permitexpired-unknown-ca.sh` (RainerScript) and
  `tests/yaml-imtcp-tls-gtls-permitexpired-unknown-ca.sh` (YAML) cover
  `gtlsChkPeerCertValidity()` in `nsd_gtls.c`: PermitExpiredCerts tolerates
  only the expiry; an expired certificate that is also self-signed, forged or
  revoked is refused (GnuTLS tests, imtcp and the openssl tool required).
- `tests/imtcp-tls-gtls-prioritize-san-types.sh` (RainerScript) and
  `tests/yaml-imtcp-tls-gtls-prioritize-san-types.sh` (YAML) cover the
  `nsd_gtls.c` SAN scan with PrioritizeSAN on: SANs of any type (e.g. URI)
  suppress the CN fallback, and an over-long SAN entry does not hide the
  DNS names after it (GnuTLS tests and imtcp required).
- `tests/imtcp-tls-ossl-errqueue-isolation.sh` and its YAML companion
  `tests/yaml-imtcp-tls-ossl-errqueue-isolation.sh` check that a refused TLS client
  leaves no error in the OpenSSL queue that closes another client's session.
- `tests/imtcp-tls-ossl-ocsp-highfd.sh` and its YAML companion: `net_ossl.c`:
  the OCSP connect works with descriptors above FD_SETSIZE (openssl CLI,
  imptcp, python3).
- `msg.c` property replacer options (MsgGetProp post-processing) are covered
  one at a time by `tests/template-property-transformations.sh` and chained on
  one property, which reaches the in-place paths, by
  `tests/template-property-chained-transformations.sh` and its YAML twin
  `tests/yaml-template-property-chained-transformations.sh`.
- `tests/imtcp-tls-ossl-crl-revoked-intermediate.sh` and its YAML companion
  check that the ossl driver applies CRLs to intermediate CAs as well.
- The `$NOW` family of system properties (every part, local time and UTC) and
  the `$uptime` format are covered by `tests/now-family-all-parts.sh`
  (libfaketime required).
- `statsobj.c` Prometheus HELP text with bytes that are not valid UTF-8 is
  covered by `tests/stats-prometheus-help-utf8.sh` and
  `tests/yaml-stats-prometheus-help-utf8.sh` (impstats required).
- `statsobj.c` sender statistics must not hold up inputs while their report
  waits for a full queue: `tests/imtcp-impstats-senders-queue-full.sh` and
  its YAML companion (imtcp and impstats required).
- `stringbuf.c` cached property filter regexes: `tests/prop-regex-cache.sh`
  (reuse), `tests/propfilt-regex-concurrency.sh` (first use by several
  workers at once) and `tests/propfilt-regex-invalid-once.sh` with its YAML
  companion (an invalid regex is reported once and never matches).
- `stream.c` debug output of the read buffer is covered by
  `tests/imfile-debug-read-print.sh` (imfile required). Its oracle is the
  sanitizer lane.
- `msg.c` `jsonDeepCopy()` uses a second path for objects with more than 32
  members. Its result is checked by `deep_copy_many_members` in
  `tests/unit/turbo_msgdup_test.c`, its cost by
  `tests/mmjsonparse-deepcopy-many-keys.sh` (imfile, mmjsonparse and python3
  required), which compares one copy with twenty.
- The `uuid` message property (format, stable per message and across actions,
  unique per message) is covered by `tests/uuid-property.sh` (uuid support
  required).
- `tests/omfile-gcry-padding.sh` covers the `stream.c` buffer reserve for
  encryption padding with an `ioBufferSize` that is no multiple of the cipher
  block size, synchronous and asynchronous (libgcrypt required; also with YAML).
- JSON variable array subscripts (`$!name[N]`: index, leading zero, past the
  end, empty or non-numeric index, literal fallback) are covered by
  `tests/json-array-index-forms.sh` (mmjsonparse required).
- The root character of JSON property descriptor names (`!`, `.` or `/`),
  from which `msgAddJSON()` takes the tree, is covered by
  `tests/mmjsontransform-output-tree.sh`.
- `msg.c` property name resolution (aliases, case-insensitive names, `!`/`$!`
  JSON references), `pri-text` and the `date.inUTC` option are covered by
  `tests/property-name-aliases.sh` and its YAML twin
  `tests/yaml-property-name-aliases.sh`.
- `reset` over a whole variable tree (`$!`, `$.`, `$/`) is covered by
  `tests/rscript_reset_root.sh` and its `-vg` wrapper, and the release of
  the turbo snapshot on a `$!` reset by `tests/mmnormalize-turbo-reset.sh`
  (liblognorm turbo required).
- `action.c` retry handling is covered with the test output module
  `tests/omretrytest.c` (no external services):
  `tests/action-resume-error.sh` checks that an unexpected `tryResume` result
  suspends the action like any other failed resume.
  `tests/action-pending-replay.sh` checks that a local retry inside a
  transaction repeats all records since the last commit, not only the last.
  `tests/action-multi-error.sh` (python3) checks that each error file record
  of a batch holds the templates of its own message.
- `stream.c` read mode 2 (indented continuation lines) with an empty
  `escapeLF.replacement` is covered by
  `tests/imfile-readmode2-empty-replacement.sh` and
  `tests/yaml-imfile-readmode2-empty-replacement.sh` (imfile required).
- `nsd_ptcp.c` `global(net.sendTimeout)` is covered by
  `tests/omfwd-tcp-sendtimeout.sh` and its YAML companion
  `tests/yaml-omfwd-tcp-sendtimeout.sh` (python3): a receiver that stops
  reading must see a second connection.
- When changing exported symbols, update `runtime/Makefile.am` and ensure the library version script (if touched) remains consistent with existing SONAME policies.

- Classic disk-queue serializer callback ABI and message round-trip coverage is
  in `tests/diskqueue-serializer-abi.sh`, including reduced macOS builds.
- Message variables nested deeper than the default parser limit survive a Disk
  queue (`tests/diskqueue-deep-json.sh`) and a segmentedDisk queue
  (`tests/segmented-diskqueue-deep-json.sh`).
- `segdisk_codec.c` keeps a record whose variables cannot be parsed:
  `tests/segmented-diskqueue-unparsable-vars.sh`.
- `tcps_sess.c` decompression of a stream whose output fills the buffer
  exactly: `tests/imtcp-zlib-buffer-boundary.sh` and its YAML companion.
- Segmented-disk codec rejection and replay boundaries are covered by
  `tests/runtime_unit_segdisk_codec`: invalid severity, facility and offsets;
  the valid no-MSG boundary, legacy shifted facility and stale after-PRI offset.
- `template.c` field names of short CEE/local-variable properties ("%!name%",
  "%.name%") and the bare indicators ("%!%", "%.%") are covered by
  `tests/template-cee-short-name.sh` (RainerScript) and
  `tests/yaml-template-cee-short-name.sh` (YAML), checking the jsonf keys.
- `datetime.c` weekday remainder bounds and template name/number formatting
  are covered by `tests/timereported-weekday-range.sh`.
- Bounded negative UTC-epoch crossings in `datetime.c` are covered by
  `tests/timestamp-unixtimestamp-offset.sh` (RainerScript) and
  `tests/yaml-timestamp-unixtimestamp-offset.sh` (native YAML string/list
  templates), with minus-one, zero, and positive controls.
- `datetime.c` `date-ordinal` handling of UTC offsets (both signs, large
  positive offsets on 1 January) and the 23:59:59 end-of-day boundary is
  covered by `tests/timereported-dateordinal-utcoffset.sh`.

- Local and UTC ordinal formatting in string and list templates is covered by
  `tests/timestamp-dateordinal-offset.sh` and its YAML companion
  `tests/yaml-timestamp-dateordinal-offset.sh`, including leap-year end.

- The shared input rate limiter has imtcp coverage in
  `tests/omfile-legacy-dynafile-programname.sh` for default-disabled limits,
  APP-NAME on the first drop, and the fallback label on parse failure.
  `tests/yaml-imtcp-ratelimit-first-drop.sh` covers burst-one admission and the
  first-drop label through YAML and requires imtcp and libyaml.

- `srutils.c` `makeFileParentDirs` ownership handling is covered by
  `tests/omfile-dirgroup-swap.sh` and its YAML companion
  `tests/yaml-omfile-dirgroup-swap.sh`: a preload helper replaces a freshly
  created directory by a symlink or by another directory, and dirGroup must
  reach neither. Linux only (LD_PRELOAD), skipped under ASan.
- `srutils.c` `openTrustedLinks`, `findForeignLink`, `linkReportCheck` and the
  link check in `makeFileParentDirs` are covered by
  `tests/omfile-foreign-links.sh` and its YAML companion
  `tests/yaml-omfile-foreign-links.sh`: when rsyslogd runs as root, links of
  another user in the omfile output path are followed with one warning by default,
  and refused with an error in strict mode or with `followSymlinks="off"`. Both
  need root and are skipped otherwise. `findForeignLink` is for messages only;
  the protection is the open itself. Do not use `openat2()` in the default mode
  (older system call filters can end rsyslogd).

- `ruleset.c` `call` execution of a callee whose root statement list is
  replaced by the optimizer is covered by
  `tests/rscript_ruleset_call-optimized-root.sh`: the call statement must
  follow the callee's current root, not a statement freed by optimization.
- `ruleset.c` `script_error()` starts clear for each message:
  `tests/rscript_script_error_worker.sh` and its YAML companion check successive
  messages of one worker, `tests/rscript_script_error-batch.sh` those of one
  batch.
- `ruleset.c` processing continues after a foreach whose last element is null
  (`tests/json_null_array_last.sh` and its YAML companion, mmjsonparse) or whose
  iterator was unset (`tests/rscript_foreach_cleanup.sh`).

- `tests/template-jsonr-incomplete-unicode-escape.sh` and its YAML companion: jsonr and jsonfr
  escape an incomplete `\u` sequence (python3).
- `tests/diskqueue-write-error-rollback-cry.sh`: `stream.c`/`queue.c`: the same
  for an encrypted queue file, which continues in a new file (gcry).
- `tests/diskqueue-write-error-rollback.sh` and its YAML companion:
  `stream.c`/`queue.c`: a record whose write failed part-way is taken back
  (prlimit).
- `tests/segmented-diskqueue-append-failure.sh` and its YAML companion:
  `segdisk_store.c`: a failed append leaves no partial record (prlimit).
- `tests/segmented-diskqueue-torn-tail.sh` and its YAML companion:
  `segdisk_store.c`: the payload of a torn record is not searched for records.
- `tests/rscript-function-input-bounds.sh`: `grammar/rainerscript.c`:
  `format_time()` with an unknown format and `parse_json()` with an
  unterminated comment.
- `tests/stats-json-es-dupname.sh` and its YAML companion: `statsobj.c`:
  json-elasticsearch reports equal names once.
- `tests/stats-json-many-counters.sh` and its YAML companion: `statsobj.c`:
  JSON reports with 50000 counters finish in time (python3).
- `tests/stats-prometheus-ctr-destruct.sh` and its YAML companion:
  `statsobj.c`: the Prometheus renderer uses no counter destructed meanwhile.
- `tests/segmented-da-oversize-record.sh`: `queue.c`: a message too large for a
  segmentedDisk record cannot block the shutdown.
- `tests/sndrcv_tls_gtls_certless_verifydepth.sh` and its YAML companion:
  `nsd_gtls.c`: the verify depth also applies without a local certificate.
## Coding expectations
- Follow `COMMENTING_STYLE.md` and add/update "Concurrency & Locking" blocks in
  files that manage shared state (queues, network sessions, statistics).
- Keep worker/thread behavior aligned with `MODULE_AUTHOR_CHECKLIST.md` rules:
  per-worker state stays in `wrkrInstanceData_t`, shared state is guarded in
  per-action data structures.
- Use `atomic.h` helpers instead of raw `__atomic_*` / `__sync_*` builtins.
  Raw builtins must sit inside an `HAVE_ATOMIC_BUILTINS` (or
  `HAVE_ATOMIC_BUILTINS64`) branch so builds without them still compile;
  `devtools/check-raw-atomics.py` enforces this in CI.
- Update `doc/ai/module_map.yaml` when locking guarantees, queue semantics, or
  exported helper APIs change so module authors know what to depend on.
- Update or create unit helpers (e.g. under `tests/` or `runtime/hashtable/`)
  when you modify reusable primitives.

## Coordination & documentation
- Before changing queue locking, waiter wakeup, or enqueue allocation
  timing, read
  [`doc/ai/rejected_engineering_paths.md`](../doc/ai/rejected_engineering_paths.md)
  and the
  [`rsyslog_rejected_paths`](../.agent/skills/rsyslog_rejected_paths/SKILL.md)
  skill. Do not revive a dated `rejected` or `parked` design without
  meeting its `reopen_if` conditions and refreshing measurements.
- Notify module owners (via metadata or review notes) when adjusting
  `module-template.h`, initialization flows, or statistics surfaces consumed by
  plugins.
- Cross-reference user docs in `doc/` if behavior visible to operators changes
  (configuration syntax, stats counters, TLS requirements, etc.).
- Leave `ChangeLog` and `NEWS` edits to the maintainers; do not modify those
  files in routine patches.

## Debugging tips
- Enable extra runtime logging with `export RSYSLOG_DEBUG="..."` in tests (see
  `tests/diag.sh`) when chasing race conditions.
- Use the testbench Valgrind helpers by running the corresponding `*-vg.sh`
  scripts to flush out memory and threading regressions.
