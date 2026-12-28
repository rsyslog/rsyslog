TEST_EXTENSIONS=.sh
TESTS_WEEKDAY_RANGE = timereported-weekday-range.sh
EXTRA_DIST = \
	testsuites/imtcp-bind-failure-common.sh \
	tabescape_dflt.sh \
	tabescape_dflt-udp.sh \
	tabescape_off.sh \
	tabescape_off-udp.sh \
	tabescape_on.sh \
	inputname-imtcp.sh \
	fieldtest.sh \
	fieldtest-udp.sh \
	proprepltest-nolimittag-udp.sh \
	proprepltest-nolimittag.sh \
	proprepltest-rfctag-udp.sh \
	proprepltest-rfctag.sh \
	unit/README.md \
	reload-report-common.sh
EXTRA_DIST += $(TESTS_WEEKDAY_RANGE)

TESTS_RELOAD_REPORT_YAML = reload-report-basic-yaml.sh reload-report-off-yaml.sh \
	reload-report-timeout-yaml.sh reload-report-on-unsupported-yaml.sh \
	reload-report-objects-yaml.sh
TESTS_RELOAD_REPORT_IMPSTATS = reload-report-burst.sh
TESTS_RELOAD_REPORT_IMPSTATS_YAML = reload-report-burst-yaml.sh
TESTS_RELOAD_REPORT_IMTCP_YAML = reload-report-exitcode.sh
TESTS_RELOAD_GATE_IMTCP = reload-gate-swap.sh
TESTS_RELOAD_GATE_OMRULESET_IMTCP = reload-gate-nested.sh
EXTRA_DIST += $(TESTS_RELOAD_REPORT_YAML) $(TESTS_RELOAD_REPORT_IMPSTATS) \
	$(TESTS_RELOAD_REPORT_IMPSTATS_YAML) $(TESTS_RELOAD_REPORT_IMTCP_YAML) \
	$(TESTS_RELOAD_GATE_IMTCP) $(TESTS_RELOAD_GATE_OMRULESET_IMTCP)

TESTS_CONFIG_LOAD_TWICE = config-load-twice.sh
TESTS_CONFIG_LOAD_TWICE_YAML = yaml-config-load-twice.sh
TESTS_CONFIG_RELOAD_LEGACY = config-reload-legacy-reset.sh
TESTS_CONFIG_RELOAD_OMSTDOUT = config-reload-module-not-capable.sh
TESTS_CONFIG_LOAD_TWICE_MM = config-load-twice-mm.sh
TESTS_CONFIG_LOAD_TWICE_MM_YAML = yaml-config-load-twice-mm.sh
TESTS_CONFIG_LOAD_TWICE_INPUTS = config-load-twice-inputs.sh
TESTS_CONFIG_LOAD_TWICE_INPUTS_YAML = yaml-config-load-twice-inputs.sh
EXTRA_DIST += config-load-twice-common.sh $(TESTS_CONFIG_LOAD_TWICE) $(TESTS_CONFIG_LOAD_TWICE_YAML) \
	$(TESTS_CONFIG_RELOAD_LEGACY) $(TESTS_CONFIG_RELOAD_OMSTDOUT) \
	$(TESTS_CONFIG_LOAD_TWICE_MM) $(TESTS_CONFIG_LOAD_TWICE_MM_YAML) \
	$(TESTS_CONFIG_LOAD_TWICE_INPUTS) $(TESTS_CONFIG_LOAD_TWICE_INPUTS_YAML)

TESTS_RSCRIPT_PRI_RANGE = rscript-pri-optimizer-range.sh
EXTRA_DIST += $(TESTS_RSCRIPT_PRI_RANGE)
# needs the Linux-only liboverride_pselect_delay preload fixture
TESTS_INTERNAL_MSG_WAKEUP = internal-msg-mainloop-wakeup.sh
EXTRA_DIST += $(TESTS_INTERNAL_MSG_WAKEUP)
TESTS_IMKLOG_INTERNALMSGFACILITY = imklog-internalmsgfacility.sh
TESTS_IMKLOG_INTERNALMSGFACILITY_YAML = yaml-imklog-internalmsgfacility.sh
EXTRA_DIST += $(TESTS_IMKLOG_INTERNALMSGFACILITY) $(TESTS_IMKLOG_INTERNALMSGFACILITY_YAML)

TESTS_RSCRIPT_NUMERIC_COMPARISON = rscript-numeric-comparison.sh
EXTRA_DIST += $(TESTS_RSCRIPT_NUMERIC_COMPARISON)

TESTS_LOCAL_QUEUE_STATS_HELPER = local-queue-stats-greater.sh
EXTRA_DIST += $(TESTS_LOCAL_QUEUE_STATS_HELPER)

TESTS_IMKLOG_KTEXT = \
	imklog_secondary_pri.sh \
	imklog_secondary_pri_permit_off.sh \
	imklog_split_continuation.sh \
	imklog_short_lines.sh \
	imklog_control_chars.sh
TESTS_IMKLOG_KTEXT_YAML = \
	yaml-imklog-secondary-pri.sh \
	yaml-imklog-secondary-pri-permit-off.sh
EXTRA_DIST += $(TESTS_IMKLOG_KTEXT) $(TESTS_IMKLOG_KTEXT_YAML)

TESTS_STATSLOG_PERCENT = statslog-evicted-percent.sh
EXTRA_DIST += $(TESTS_STATSLOG_PERCENT) helpers/statslog-evicted-percent.sh
TESTS_IMKLOG_MAXLINE = imklog-maxmessagesize-intmax.sh
TESTS_IMKLOG_MAXLINE_YAML = yaml-imklog-maxmessagesize.sh
EXTRA_DIST += $(TESTS_IMKLOG_MAXLINE) $(TESTS_IMKLOG_MAXLINE_YAML)
TESTS_MINITCP_EXCLUSIVE = minitcpsrv-exclusive-port.sh
EXTRA_DIST += $(TESTS_MINITCP_EXCLUSIVE)
TESTS_MINITCP_ABORT_RESERVE = minitcpsrv-abort-reserve.sh
EXTRA_DIST += $(TESTS_MINITCP_ABORT_RESERVE)
TESTS_IMFILE_FSTAT_RELEVANCE = imfile-fstat-relevance.sh
EXTRA_DIST += $(TESTS_IMFILE_FSTAT_RELEVANCE)
TESTS_IMUXSOCK_FIXPID = imuxsock-use-pid-from-system.sh imuxsock-plain-z.sh imuxsock-annotate-z.sh
TESTS_IMUXSOCK_FIXPID_YAML = yaml-imuxsock-use-pid-from-system.sh yaml-imuxsock-annotate-z.sh
EXTRA_DIST += $(TESTS_IMUXSOCK_FIXPID) $(TESTS_IMUXSOCK_FIXPID_YAML)

TESTS_IMKLOG_LOGPATH = \
	imklog-logpath-eof.sh \
	imklog-logpath-read-error.sh
TESTS_IMKLOG_LOGPATH_YAML = \
	yaml-imklog-logpath-eof.sh \
	yaml-imklog-logpath-read-error.sh
EXTRA_DIST += $(TESTS_IMKLOG_LOGPATH) $(TESTS_IMKLOG_LOGPATH_YAML)

TESTS_DISK_QUEUE_SERIALIZER = \
	diskqueue-serializer-abi.sh \
	diskqueue-qi-reload-abi.sh
EXTRA_DIST += $(TESTS_DISK_QUEUE_SERIALIZER)
TESTS_UUID = uuid-property.sh
EXTRA_DIST += $(TESTS_UUID)
TESTS_IMKLOG_CONSOLELOGLEVEL = imklog-consoleloglevel-restore.sh
EXTRA_DIST += $(TESTS_IMKLOG_CONSOLELOGLEVEL)
TESTS_IMKLOG_KERNEL_TIMESTAMP = imklog-kernel-timestamp-range.sh
TESTS_IMKLOG_KERNEL_TIMESTAMP_YAML = yaml-imklog-kernel-timestamp-range.sh
EXTRA_DIST += $(TESTS_IMKLOG_KERNEL_TIMESTAMP) $(TESTS_IMKLOG_KERNEL_TIMESTAMP_YAML)

TESTS_LOCAL_OMFILE_CANCEL = local-queue-omfile-cancel.sh local-queue-omfile-hup.sh
TESTS_LOCAL_OMFILE_ACTIVATION = local-queue-omfile-activation.sh
TESTS_LOCAL_OMFILE_YAML = yaml-local-queue-omfile-activation.sh
EXTRA_DIST += $(TESTS_LOCAL_OMFILE_CANCEL) $(TESTS_LOCAL_OMFILE_ACTIVATION) $(TESTS_LOCAL_OMFILE_YAML)

TESTS_FUZZING = \
	fuzz-syslog-message-smoke.sh \
	fuzz-imtcp-session-smoke.sh
TESTS_RELEASE_PACKAGING = \
	ubuntu-noble-logrotate.sh \
	ubuntu-qpid-generation-order.sh \
	rpm-baseline-patch-policy.sh \
	daily-stable-package-drift.sh \
	daily-stable-archive-store.sh \
	daily-stable-archive-publication.sh \
	daily-stable-rpm-metadata-fetch.sh \
	daily-stable-rpm-import-packages.sh \
	package-build-graph.sh \
	daily-stable-apk-sister-libs.sh \
	sister-lib-deb.sh \
	daily-stable-apk-own-libraries.sh \
	daily-stable-failure-report.sh
FUZZING_CORPUS = \
	fuzz/README.md \
	fuzz/prepare-imtcp-session-corpus.py \
	fuzz/oss-fuzz-build.sh \
	fuzz/corpus/imtcp-session/additional-delimiter.hex \
	fuzz/corpus/imtcp-session/multiline.hex \
	fuzz/corpus/imtcp-session/octet-counted.hex \
	fuzz/corpus/imtcp-session/octet-malformed.hex \
	fuzz/corpus/imtcp-session/oversized.hex \
	fuzz/corpus/imtcp-session/plain-lf.hex \
	fuzz/corpus/imtcp-session/regex-framing.hex \
	fuzz/corpus/imtcp-session/regex-framing-zstd-no-newline-oct10.hex \
	fuzz/corpus/imtcp-session/regex-framing-zstd-no-newline-oct13.hex \
	fuzz/corpus/imtcp-session/zlib-octet.hex \
	fuzz/corpus/imtcp-session/zlib-trailer.hex \
	fuzz/corpus/imtcp-session/zlib-truncated.hex \
	fuzz/corpus/imtcp-session/zlib-valid.hex \
	fuzz/corpus/imtcp-session/zstd-octet.hex \
	fuzz/corpus/imtcp-session/zstd-rle-expansion.hex \
	fuzz/corpus/imtcp-session/zstd-trailer.hex \
	fuzz/corpus/imtcp-session/zstd-truncated.hex \
	fuzz/corpus/imtcp-session/zstd-valid.hex \
	fuzz/corpus/imtcp-session/zstd-window-limit.hex \
	fuzz/corpus/syslog-message/rfc3164-basic \
	fuzz/corpus/syslog-message/rfc3164-long-secfrac \
	fuzz/corpus/syslog-message/rfc3164-no-pri \
	fuzz/corpus/syslog-message/rfc3164-rfc3339 \
	fuzz/corpus/syslog-message/rfc3164-short \
	fuzz/corpus/syslog-message/rfc5424-basic \
	fuzz/corpus/syslog-message/rfc5424-escaped-sd \
	fuzz/corpus/syslog-message/rfc5424-long-secfrac \
	fuzz/corpus/syslog-message/rfc5424-nil \
	fuzz/corpus/syslog-message/rfc5424-year-int-max
EXTRA_DIST += $(TESTS_FUZZING) $(TESTS_RELEASE_PACKAGING) $(FUZZING_CORPUS) unit/qpid_generation_order.py

TESTS_FLAKE_EVIDENCE_STATUSES = flake-evidence-statuses.sh
EXTRA_DIST += $(TESTS_FLAKE_EVIDENCE_STATUSES)

# Trusted coverage upload boundaries are pure helper tests, not daemon tests.
TESTS_PR_COVERAGE = pr-coverage-artifact.sh pr-coverage-source.sh
EXTRA_DIST += $(TESTS_PR_COVERAGE) pr-coverage-artifact.py pr-coverage-source.cjs \
	../devtools/validate-pr-coverage.py ../devtools/pr-coverage-source.cjs

TESTS_MERMAID_OFFLINE = mermaid-offline.sh
EXTRA_DIST += $(TESTS_MERMAID_OFFLINE) mermaid-offline.py

# Release SBOM generator (devtools/sbom); pure helper test, no daemon.
TESTS_SBOM_GENERATOR = sbom-generator.sh
EXTRA_DIST += $(TESTS_SBOM_GENERATOR) sbom-generator.py \
	../devtools/sbom/generate-sbom.py ../devtools/sbom/sbom-components.toml

TESTS_GATHER_CHECK_LOGS = gather-check-logs.sh
EXTRA_DIST += $(TESTS_GATHER_CHECK_LOGS)

TESTS_JSON_OMITIFZERO = json-omitifzero.sh json-omitifzero-subtree.sh json-whitespace.sh
EXTRA_DIST += $(TESTS_JSON_OMITIFZERO)

TESTS_JSONF_AUTO = jsonf-auto-leading-zero.sh
TESTS_JSONF_AUTO_YAML = yaml-jsonf-auto-leading-zero.sh \
	yaml-template-json-control-chars.sh
TESTS_CONFIG_LOAD_ABORT_YAML = yaml-config-load-abort.sh
EXTRA_DIST += $(TESTS_CONFIG_LOAD_ABORT_YAML) config-load-abort-common.sh
TESTS_TEMPLATE_CEE_SHORT_YAML = yaml-template-cee-short-name.sh
EXTRA_DIST += $(TESTS_TEMPLATE_CEE_SHORT_YAML)
EXTRA_DIST += $(TESTS_JSONF_AUTO) $(TESTS_JSONF_AUTO_YAML)

TESTS_TEMPLATE_REGEX_BOUNDS = template-regex-index-bounds.sh
TESTS_TEMPLATE_REGEX_BOUNDS_LIBYAML = yaml-template-regex-index-bounds.sh
EXTRA_DIST += $(TESTS_TEMPLATE_REGEX_BOUNDS) $(TESTS_TEMPLATE_REGEX_BOUNDS_LIBYAML)

TESTS_RSCRIPT_OBJECT_STRINGS = rscript-object-string-escapes.sh
EXTRA_DIST += $(TESTS_RSCRIPT_OBJECT_STRINGS)

TESTS_MMSNMPTRAPD_SEVERITY = mmsnmptrapd-severity-sign.sh
TESTS_MMSNMPTRAPD_SEVERITY_YAML = yaml-mmsnmptrapd-severity-sign-yamlonly.sh
EXTRA_DIST += $(TESTS_MMSNMPTRAPD_SEVERITY) $(TESTS_MMSNMPTRAPD_SEVERITY_YAML)
TESTS_RANDOM_PLATFORM_LIMIT = rscript-random-platform-limit.sh
TESTS_RANDOM_PLATFORM_LIMIT_YAML = yaml-random-platform-limit-yamlonly.sh
EXTRA_DIST += $(TESTS_RANDOM_PLATFORM_LIMIT) $(TESTS_RANDOM_PLATFORM_LIMIT_YAML)

TESTS_MMAUDIT = mmaudit-auditid.sh
TESTS_MMAUDIT_YAML = yaml-mmaudit-auditid.sh
EXTRA_DIST += $(TESTS_MMAUDIT) $(TESTS_MMAUDIT_YAML)

TESTS_RSCRIPT_FNMATCH = rscript_fnmatch.sh
EXTRA_DIST += $(TESTS_RSCRIPT_FNMATCH)

TESTS_RSCRIPT_REPLACE_OVERLAP = rscript_replace-overlap.sh
EXTRA_DIST += $(TESTS_RSCRIPT_REPLACE_OVERLAP)

TESTS_OMFWD_UDP_SOURCE_FAMILY = omfwd-udp-source-socket-failure.sh omfwd-udp-source-address.sh omfwd-udp-source-family.sh omfwd-udp-source-family-sendall.sh omfwd-udp-source-family-dual-local.sh
TESTS_OMFWD_UDP_SOURCE_FAMILY_LIBYAML = yaml-omfwd-udp-source-socket-failure.sh yaml-omfwd-udp-source-family.sh yaml-omfwd-udp-source-family-sendall.sh
TESTS_OMFWD_UDP_SOURCE_FAMILY_VG = omfwd-udp-source-socket-failure-vg.sh
EXTRA_DIST += $(TESTS_OMFWD_UDP_SOURCE_FAMILY) $(TESTS_OMFWD_UDP_SOURCE_FAMILY_LIBYAML) $(TESTS_OMFWD_UDP_SOURCE_FAMILY_VG)

TESTS_IMUDP_BUFFER_SIZING = imudp-batchsize-range.sh imudp-batchsize-runtime.sh imudp-maxmessagesize.sh
TESTS_IMUDP_BUFFER_SIZING_LIBYAML = yaml-imudp-batchsize-range.sh yaml-imudp-ipfreebind.sh yaml-imudp-maxmessagesize.sh
EXTRA_DIST += $(TESTS_IMUDP_BUFFER_SIZING) $(TESTS_IMUDP_BUFFER_SIZING_LIBYAML)

TESTS_IMUDP_HOSTNAME_ACL = \
	imudp-acl-hostname-legacy-deny.sh \
	imudp-acl-hostname-legacy-ok.sh \
	imudp-acl-hostname-legacy-ratelimit.sh \
	imudp-acl-hostname-modern.sh
EXTRA_DIST += $(TESTS_IMUDP_HOSTNAME_ACL)

TESTS_OMUDPSPOOF_MODULE_TEMPLATE = omudpspoof-module-template-default.sh
TESTS_OMUDPSPOOF_MODULE_TEMPLATE_YAML = yaml-omudpspoof-module-template-default.sh \
	yaml-omudpspoof-invalid-source.sh
TESTS_OMUDPSPOOF_YAML = yaml-omudpspoof-mtu-range.sh
EXTRA_DIST += $(TESTS_OMUDPSPOOF_MODULE_TEMPLATE) $(TESTS_OMUDPSPOOF_MODULE_TEMPLATE_YAML) \
	$(TESTS_OMUDPSPOOF_YAML) \
	testsuites/yaml-omudpspoof-module-template-default.yaml \
	testsuites/yaml-omudpspoof-invalid-source.yaml \
	testsuites/yaml-omudpspoof-mtu-range.yaml

TESTS_IMMARK_INTERVAL = immark-interval-validation.sh
TESTS_IMMARK_INTERVAL_YAML = yaml-immark-interval-validation.sh
EXTRA_DIST += $(TESTS_IMMARK_INTERVAL) $(TESTS_IMMARK_INTERVAL_YAML)

TESTS_RSCRIPT_REPLACE_LIMIT = rscript-replace-result-limit.sh
EXTRA_DIST += $(TESTS_RSCRIPT_REPLACE_LIMIT)

TESTS_PRIFILT_TRAILING_SEPARATOR = prifilt-trailing-separator.sh prifilt-trailing-separator-vg.sh
EXTRA_DIST += $(TESTS_PRIFILT_TRAILING_SEPARATOR)

TESTS_TEMPLATE_PARAMETER_ERRORS = template-parameter-errors.sh
EXTRA_DIST += $(TESTS_TEMPLATE_PARAMETER_ERRORS)

TESTS_QUEUE_BENCHMARK_ORACLE = queue-benchmark-oracle.sh
EXTRA_DIST += $(TESTS_QUEUE_BENCHMARK_ORACLE) ../benchmarks/queue-contention/selftest.sh

TESTS_QUEUE_BENCHMARK_LATENCY_ORACLE = queue-benchmark-latency-oracle.sh
EXTRA_DIST += $(TESTS_QUEUE_BENCHMARK_LATENCY_ORACLE) ../benchmarks/queue-contention/latency-observer.py \
	../benchmarks/queue-contention/latency-observer-selftest.py ../benchmarks/queue-contention/trial-latency.sh \
	../benchmarks/queue-contention/compare-latency.py ../benchmarks/queue-contention/docker_image.py

TESTS_QUEUE_LEASE = queue-discard-only-lease.sh queue-lease-attribution.sh
EXTRA_DIST += $(TESTS_QUEUE_LEASE)

TESTS_QUEUE_SAMPLING = queue-sampling-isolation.sh
TESTS_QUEUE_SAMPLING_LIBYAML = yaml-queue-sampling-isolation.sh
EXTRA_DIST += $(TESTS_QUEUE_SAMPLING) $(TESTS_QUEUE_SAMPLING_LIBYAML) \
	testsuites/yaml-queue-sampling-isolation.yaml

TESTS_QUEUE_DISCARD_SEVERITY_NAME = queue-discardseverity-name.sh
EXTRA_DIST += $(TESTS_QUEUE_DISCARD_SEVERITY_NAME)

TESTS_MAIN_QUEUE_DISCARD_SEVERITY = main-queue-discardseverity-udp-pri.sh
EXTRA_DIST += $(TESTS_MAIN_QUEUE_DISCARD_SEVERITY)

TESTS_QUEUE_BENCHMARK_THROUGHPUT_CONFIG = queue-benchmark-throughput-config.sh
EXTRA_DIST += $(TESTS_QUEUE_BENCHMARK_THROUGHPUT_CONFIG) ../benchmarks/queue-contention/trial-multi.sh \
	../benchmarks/queue-contention/compare.py
TESTS_QUEUE_BENCHMARK_THROUGHPUT_LOCAL = queue-benchmark-throughput-local.sh
EXTRA_DIST += $(TESTS_QUEUE_BENCHMARK_THROUGHPUT_LOCAL)
TESTS_WTP_TARGETED_WAKEUP = wtp-targeted-wakeup.sh wtp-exiting-worker-restart.sh
EXTRA_DIST += $(TESTS_WTP_TARGETED_WAKEUP) unit/wtp_wakeup_test.c
TESTS_QUEUE_SHUTDOWN_SAVE = queue-shutdown-save-full-inflight.sh
EXTRA_DIST += $(TESTS_QUEUE_SHUTDOWN_SAVE)
TESTS_OMPIPE_MODULE_TEMPLATE = ompipe-module-template.sh ompipe-default-template.sh
EXTRA_DIST += $(TESTS_OMPIPE_MODULE_TEMPLATE)

TESTS_OMPIPE_LEGACY_PATH = ompipe-legacy-path-length.sh
TESTS_OMPIPE_HIGH_FD = ompipe-high-fd.sh
TESTS_OMPIPE_HIGH_FD_YAML = yaml-ompipe-high-fd.sh
EXTRA_DIST += $(TESTS_OMPIPE_HIGH_FD) $(TESTS_OMPIPE_HIGH_FD_YAML)
TESTS_OMPIPE_LEGACY_PATH_VALGRIND = ompipe-legacy-path-length-vg.sh
EXTRA_DIST += $(TESTS_OMPIPE_LEGACY_PATH) $(TESTS_OMPIPE_LEGACY_PATH_VALGRIND)

TESTS_SEGQUEUE_TOOL = rsyslog-segqueue-tool.py rsyslog-segqueue-runtime.sh
EXTRA_DIST += $(TESTS_SEGQUEUE_TOOL)

TESTS_SEGMENTED_DISK_QUEUE = \
	segmented-diskqueue-config.sh \
	segmented-diskqueue.sh \
	segmented-diskqueue-restart.sh \
	segmented-diskqueue-discard-dequeue.sh \
	segmented-diskqueue-ruleset-fallback.sh \
	segmented-diskqueue-event-properties.sh \
	segmented-diskqueue-corruption.sh \
	segmented-diskqueue-corruption-framing.sh \
	segmented-diskqueue-corruption-codec.sh \
	segmented-diskqueue-torn-tail.sh \
	yaml-segmented-diskqueue-torn-tail.sh \
	segmented-diskqueue-append-failure.sh \
	yaml-segmented-diskqueue-append-failure.sh \
	segmented-diskqueue-state-slots.sh \
	segmented-diskqueue-missing-checkpoint.sh \
	segmented-diskqueue-missing-state.sh \
	segmented-diskqueue-empty-dir.sh \
	segmented-diskqueue-v1-state.sh \
	segmented-diskqueue-missing-segment.sh \
	segmented-diskqueue-multiple-recovery.sh \
	segmented-diskqueue-recovery-budget.sh \
	segmented-diskqueue-multiworker-frontier.sh \
	segmented-diskqueue-fsync.sh \
	segmented-diskqueue-maxdiskspace.sh \
	segmented-diskqueue-rfc5424.sh \
	segmented-diskqueue-cee.sh \
	segmented-diskqueue-deep-json.sh \
	segmented-diskqueue-unparsable-vars.sh \
	segmented-diskqueue-fromhost-port.sh \
	diskqueue-scope-main.sh \
	diskqueue-scope-ruleset.sh \
	diskqueue-scope-action.sh \
	segmented-diskqueue-scope-main.sh \
	segmented-diskqueue-scope-ruleset.sh \
	segmented-diskqueue-scope-action.sh \
	segmented-diskqueue-pipeaction.sh \
	segmented-diskqueue-dircreate.sh \
	segmented-diskqueue-checkpoint-0.sh \
	segmented-diskqueue-checkpoint-1.sh \
	segmented-diskqueue-checkpoint-5.sh \
	segmented-diskqueue-crash-reservation.sh \
	segmented-diskqueue-crash-reservation-empty-open.sh \
	segmented-diskqueue-crash-reservation-empty-recover.sh \
	segmented-diskqueue-crash-reservation-repeat.sh \
	segmented-diskqueue-crash-create.sh \
	segmented-diskqueue-crash-seal-write.sh \
	segmented-diskqueue-crash-seal-rename.sh \
	segmented-diskqueue-crash-checkpoint.sh \
	segmented-diskqueue-crash-checkpoint-repeat.sh \
	segmented-diskqueue-crash-commit.sh \
	segmented-diskqueue-crash-predelete.sh \
	segmented-diskqueue-crash-unlink.sh \
	segmented-da-config-errors.sh \
	segmented-da-engine-transition.sh \
	segmented-da-event-properties.sh \
	segmented-da-event-properties-fixedarray.sh \
	segmented-da-behavior.sh \
	segmented-da-tcp-spill-exact.sh \
	classic-da-behavior.sh \
	segmented-da-persist.sh \
	classic-da-persist.sh \
	segmented-da-retry-restart.sh \
	classic-da-retry-restart.sh \
	segmented-da-oversize-record.sh \
	segmented-da-multiworker-frontier.sh \
	segmented-da-recovery-budget.sh \
	segmented-da-idle-retry.sh \
	segmented-da-idle-crash-state.sh \
	segmented-da-idle-crash-segments.sh \
	segmented-da-idle-crash-state-unlink.sh \
	segmented-da-idle-crash-directory.sh
TESTS_SEGMENTED_DISK_QUEUE_LIBYAML = yaml-segmented-diskqueue.sh yaml-segmented-da-config.sh \
	yaml-segmented-da-config-errors.sh yaml-segmented-diskqueue-discard-dequeue.sh
TESTS_SEGMENTED_DISK_QUEUE_IMPSTATS = segmented-diskqueue-startup-bounded.sh \
	segmented-da-idle-dematerialize.sh \
	segmented-da-idle-timeout-values.sh \
	segmented-da-idle-cleanup-failure.sh \
	segmented-da-maxdiskspace.sh \
	segmented-da-maxdiskspace-fixedarray.sh
EXTRA_DIST += $(TESTS_SEGMENTED_DISK_QUEUE) $(TESTS_SEGMENTED_DISK_QUEUE_LIBYAML) \
	$(TESTS_SEGMENTED_DISK_QUEUE_IMPSTATS) segdisk-inspect.py \
	testsuites/segmented-diskqueue-checkpoint-driver.sh \
	testsuites/segmented-diskqueue-crash-driver.sh \
	testsuites/segmented-da-idle-crash-driver.sh \
	testsuites/da-engine-behavior-driver.sh \
	testsuites/da-engine-persist-driver.sh \
	testsuites/da-engine-retry-restart-driver.sh \
	testsuites/segmented-diskqueue-invalid-state-driver.sh \
	testsuites/pure-disk-queue-scope-driver.sh

TESTS_LOCAL_QUEUE_CONFIG = local-queue-config.sh local-queue-s4-config.sh
TESTS_LOCAL_QUEUE_CONFIG_YAML = local-queue-config-yaml.sh local-queue-s4-config-yaml.sh
EXTRA_DIST += $(TESTS_LOCAL_QUEUE_CONFIG) $(TESTS_LOCAL_QUEUE_CONFIG_YAML)

TESTS_LOCAL_QUEUE = \
	local-queue-known-success.sh \
	local-queue-s6-linkedlist-oom.sh \
	local-queue-s6-linkedlist-retry-oom.sh \
	local-queue-s6-schedule.sh \
	local-queue-s6-slowdown.sh \
	local-queue-s6-sampling-retry.sh \
	local-queue-s6-discard.sh \
	local-queue-s6-linkedlist-discard.sh \
	local-queue-s6-sampling.sh \
	local-queue-s6-segmented-sampling.sh \
	local-queue-s6-min-batch.sh \
	local-queue-s6-linkedlist-tiered.sh \
	local-queue-s6-linkedlist-help-capacity.sh \
	local-queue-s6-linkedlist-stats.sh \
	local-queue-s6-linkedlist-persistence.sh \
	local-queue-s6-linkedlist-segmented-persistence.sh \
	local-queue-s5-store-failure.sh \
	local-queue-s5-da-emergency-lease.sh \
	local-queue-s5-segmented-store-failure.sh \
	local-queue-s5-save-disabled.sh \
	local-queue-s5-segmented-save-disabled.sh \
	local-queue-s5-graph-shutdown.sh \
	local-queue-s5-segmented-graph-shutdown.sh \
	local-queue-s5-spill.sh \
	local-queue-s5-segmented-spill.sh \
	local-queue-s5-persistence.sh \
	local-queue-s5-segmented-persistence.sh \
	local-queue-s4-graph.sh \
	local-queue-s4-global-boundary.sh \
	local-queue-s4-direct-main.sh \
	local-queue-s4-shutdown.sh \
	local-queue-helper-force-term-actions.sh \
	local-queue-helper-replay-actions.sh \
	local-queue-helper-cancel-actions.sh \
	local-queue-helping.sh \
	local-queue-help-capacity.sh \
	local-queue-helping-default.sh \
	local-queue-help-wake-before.sh \
	local-queue-help-wake-after.sh \
	local-queue-help-wake-handoff.sh \
	local-queue-imtcp-tiered.sh \
	local-queue-imtcp-internal.sh \
	local-queue-imtcp-partial-batch.sh \
	local-queue-imtcp-shutdown.sh \
	local-queue-force-term-actions.sh
TESTS_LOCAL_QUEUE_INET = \
	local-queue-s4-output-tcp.sh \
	local-queue-s4-output-tcp-recovery.sh \
	local-queue-s4-output-tcp-fallback.sh
TESTS_LOCAL_QUEUE_ELASTICSEARCH = \
	local-queue-s4-output-es.sh \
	local-queue-s4-output-es-partial.sh
TESTS_LOCAL_QUEUE_IMDIAG = \
	local-queue-redirect-publication.sh \
	local-queue-stats-lifetime.sh
TESTS_LOCAL_QUEUE_IMDIAG_IMPSTATS = local-queue-be-force-term-actions.sh \
    local-queue-input-force-term.sh \
    local-queue-global-input-force-term.sh \
    local-queue-shutdown-loss-report.sh
TESTS_LOCAL_QUEUE_IMDIAG_IMPSTATS_OMTESTING = \
	local-queue-stats-reconciliation.sh \
	local-queue-submit-batches.sh \
	local-queue-global-shutdown-loss-report.sh \
	local-queue-global-shutdown-loss-report-linkedlist.sh
TESTS_LOCAL_QUEUE_EPOLL = \
	local-queue-imtcp-registration.sh \
	local-queue-imtcp-shutdown-multi-fe.sh
EXTRA_DIST += $(TESTS_LOCAL_QUEUE) $(TESTS_LOCAL_QUEUE_INET) $(TESTS_LOCAL_QUEUE_ELASTICSEARCH) \
	$(TESTS_LOCAL_QUEUE_IMDIAG) $(TESTS_LOCAL_QUEUE_IMDIAG_IMPSTATS) \
	$(TESTS_LOCAL_QUEUE_IMDIAG_IMPSTATS_OMTESTING) $(TESTS_LOCAL_QUEUE_EPOLL) local-queue-common.sh

TESTS_LOCAL_QUEUE_FAILURES = \
	local-queue-imtcp-tls-failure.sh \
	local-queue-imtcp-cache-failure.sh \
	local-queue-imtcp-worker-failure.sh
TESTS_LOCAL_QUEUE_STARTUP_FAILURE = local-queue-startup-failure.sh
TESTS_LOCAL_QUEUE_PRODUCER_LIFECYCLE = local-queue-imtcp-producer-exit.sh
EXTRA_DIST += $(TESTS_LOCAL_QUEUE_FAILURES) $(TESTS_LOCAL_QUEUE_STARTUP_FAILURE) \
	$(TESTS_LOCAL_QUEUE_PRODUCER_LIFECYCLE)

TESTS_IMFIFO = imfifo.sh imfifo-vg.sh yaml-imfifo.sh imfifo-startup-failure.sh imfifo-nonblocking.sh yaml-imfifo-nonblocking.sh
EXTRA_DIST += $(TESTS_IMFIFO)

TESTS_GSSAPI = \
	imgssapi-listen-port-file.sh \
	imgssapi-plain-acl.sh \
	imgssapi-maxsessions.sh
TESTS_GSSAPI_LIBYAML = \
	imgssapi-yaml-include-listen-port-file.sh
EXTRA_DIST += $(TESTS_GSSAPI) $(TESTS_GSSAPI_LIBYAML) unit/gss_token_util_test.c \
	gssapi-interop.sh helpers/gssapi-wire.py helpers/gssapi-legacy-config.sh \
	testsuites/gssapi-legacy/input-custom.conf \
	testsuites/gssapi-legacy/input-default.conf \
	testsuites/gssapi-legacy/input-reset.conf \
	testsuites/gssapi-legacy/output-default.conf \
	testsuites/gssapi-legacy/output-reset-default.conf \
	testsuites/gssapi-legacy/output-reset.conf \
	testsuites/gssapi-legacy/output-shared.conf

EXTRA_DIST += unit/impcap_arp_parser_test.c
EXTRA_DIST += impcap-timestamp.sh yaml-impcap-timestamp.sh http.cap
EXTRA_DIST += unit/imbeats_seq_test.c
EXTRA_DIST += unit/segdisk_state_test.c
EXTRA_DIST += unit/queue_spsc_test.c
EXTRA_DIST += unit/omazuredce_utils_test.c
EXTRA_DIST += unit/imbeats_parser_test.c
EXTRA_DIST += unit/mmaitag_gemini_response_test.c
EXTRA_DIST += unit/turbo_msgdup_test.c unit/segdisk_codec_test.c

TESTS_IMPTCP_TABESCAPE = \
	tabescape_dflt.sh \
	tabescape_dflt-udp.sh \
	tabescape_off.sh \
	tabescape_off-udp.sh \
	tabescape_on.sh \
	inputname-imtcp.sh \
	fieldtest.sh \
	fieldtest-udp.sh \
	proprepltest-nolimittag-udp.sh \
	proprepltest-nolimittag.sh \
	proprepltest-rfctag-udp.sh \
	proprepltest-rfctag.sh

TESTS_IMHTTP_RATELIMIT_YAML = yaml-imhttp-ratelimit-threads.sh
EXTRA_DIST += $(TESTS_IMHTTP_RATELIMIT_YAML)
TESTS_OMHTTP_RATELIMIT_YAML = yaml-omhttp-retry-ratelimit-threads.sh
EXTRA_DIST += $(TESTS_OMHTTP_RATELIMIT_YAML)

# Runs against a local stub, no Elasticsearch server needed.
TESTS_OMELASTICSEARCH_STUB = omelasticsearch-retry-ratelimit-threads.sh
EXTRA_DIST += $(TESTS_OMELASTICSEARCH_STUB)
TESTS_OMELASTICSEARCH_STUB_YAML = yaml-omelasticsearch-retry-ratelimit-threads.sh
EXTRA_DIST += $(TESTS_OMELASTICSEARCH_STUB_YAML)

TESTS_ELASTICSEARCH_MINIMAL = \
	es-duplicated-ruleset.sh \
	es-basic.sh \
	es-basic-bulk.sh \
	elasticsearch-stop.sh

TESTS_ELASTICSEARCH_MINIMAL_VALGRIND = \
	es-duplicated-ruleset-vg.sh \
	es-basic-vg.sh

TESTS_ELASTICSEARCH_MINIMAL_HELGRIND = \
	es-basic-vgthread.sh

TESTS_ELASTICSEARCH_SERVER = \
	es-basic-server.sh \
	es-execOnlyWhenPreviousSuspended.sh \
	es-maxbytes-bulk.sh \
	es-basic-errfile-empty.sh \
	es-basic-errfile-popul.sh \
	es-bulk-errfile-empty.sh \
	es-bulk-errfile-popul.sh \
	diskqueue-multithread-es.sh \
	es-writeoperation.sh

TESTS_ELASTICSEARCH_IMPSTATS = \
	es-basic-ha.sh \
	es-bulk-response-errors.sh \
	es-bulk-retry.sh

TESTS_ELASTICSEARCH_IMFILE = \
	es-bulk-errfile-popul-def-format.sh \
	es-bulk-errfile-popul-erronly.sh \
	es-bulk-errfile-popul-erronly-interleaved.sh \
	es-bulk-errfile-popul-def-interleaved.sh

TESTS_ELASTICSEARCH_VALGRIND = \
	es-basic-bulk-vg.sh \
	es-basic-ha-vg.sh

TESTS_DEFAULT = $(TESTS_IMMARK_INTERVAL) \
	module-search-path-list.sh \
	imtcp-bind-failure-window.sh \
	kafka-dependency-download-cache.sh \
	record-container-validation.sh \
	local-validation-log-preservation.sh \
	codex-pre-push-container-gate.sh \
	mysql-reconnect-relevance.sh \
	backtick-cat-procfs.sh \
	preservefqdn-hup.sh \
	preservefqdn-localhostname-internal.sh \
	net-enabledns-off-localhostname.sh \
	dnscache-ptr-control-chars.sh \
	immark.sh \
	immark-inputname.sh \
	immark-ruleset.sh \
	immark-ruleset-custom-msg.sh \
	operatingstate-basic.sh \
	operatingstate-empty.sh \
	operatingstate-unclean.sh \
	smtradfile.sh \
	loadbalance.sh \
	empty-hostname.sh \
	timestamp-3164.sh \
	timestamp-3339.sh \
	timestamp-secfrac-long.sh \
	timestamp-isoweek.sh \
	template-fixedwidth-empty.sh \
	timestamp-unixtimestamp-offset.sh \
	timestamp-dateordinal-offset.sh \
	timestamp-mysql.sh \
	timestamp-pgsql.sh \
	timestamp-subseconds.sh \
	msleep_usage_output.sh \
	mangle_qi_usage_output.sh \
	chkseq_usage_output.sh \
	chkseq-duplicate-increments.sh \
	minitcpsrv_usage_output.sh \
	minitcpsrv-reconnect.sh \
	diagtalker-retry.sh \
	test_id_usage_output.sh \
	inputfilegen-size-limit.sh \
	uxsockrcvr_usage_output.sh \
	prop-programname.sh \
	prop-programname-with-slashes.sh \
	hostname-with-slash-pmrfc5424.sh \
	$(TESTS_WEEKDAY_RANGE) \
	timereported-dateordinal-utcoffset.sh \
	hostname-with-slash-pmrfc3164.sh \
	hostname-with-slash-dflt-invld.sh \
	func-substring-invld-startpos.sh \
	func-substring-large-endpos.sh \
	func-substring-large-neg-endpos.sh \
	func-substring-relative-endpos.sh \
	hostname-with-slash-dflt-slash-valid.sh \
	empty-app-name.sh \
	endswith-basic.sh \
	$(TESTS_RSCRIPT_FNMATCH) \
	contains-longer-needle.sh \
	stop-localvar.sh \
	stop-msgvar.sh \
	glbl-ruleset-queue-defaults.sh \
	filecreatemode-invalid-digits.sh \
	glbl-internalmsg_severity-info-shown.sh \
	glbl-internalmsg_severity-debug-shown.sh \
	glbl-internalmsg_severity-debug-not_shown.sh \
	glbl-internalmsg_severity-invalid-long.sh \
	glbl-umask.sh \
	glbl-unloadmodules.sh \
	glbl-invld-param.sh \
	glbl_setenv_2_vars.sh \
	glbl_setenv_err.sh \
	glbl_setenv_err_too_long.sh \
	glbl_setenv.sh \
	mmexternal-SegFault.sh \
	mmexternal-set-msg-null-crash.sh \
	mmexternal-set-syslogtag-null-crash.sh \
	mmexternal-set-prop-longer.sh \
	mmexternal-non-object-reply.sh \
	yaml-mmexternal-non-object-reply.sh \
	mmexternal-interface-output-none.sh \
	mmexternal-single-instance.sh \
	mmexternal-reply-eof.sh \
	mmexternal-escaped-reply.sh \
	mmexternal-response-too-long.sh \
	mmexternal-response-timeout.sh \
	mmexternal-response-timeout-trickle.sh \
	mmexternal-errorfile.sh \
	nested-call-shutdown.sh \
	dnscache-TTL-0.sh \
	invalid_nested_include.sh \
	omfwd-lb-1target-retry-full_buf.sh \
	omfwd-lb-1target-retry-1_byte_buf.sh \
	omfwd-lb-1target-retry-1_byte_buf-TargetFail.sh \
	omfwd-lb-susp.sh \
	omfwd-lb-2target-basic.sh \
	omfwd-lb-2target-hash.sh \
	omfwd-lb-2target-hash-distinct-keys.sh \
	omfwd-lb-2target-hash-failover.sh \
	omfwd-hash-udp-rejected.sh \
	omfwd-hash-stream-compression-rejected.sh \
	omfwd-lb-2target-retry.sh \
	omfwd-lb-2target-one_fail.sh \
	omfwd-missing-target.sh \
	omfwd-suspended-no-early-commit.sh \
	omfwd-netns-tcp-reconnect.sh \
	omfwd-tcp-missing-namespace.sh \
	omfwd-tls-invalid-permitExpiredCerts.sh \
	omfwd-keepalive.sh \
	omfwd-tcp-sendtimeout.sh \
	omfwd-tcp-user-timeout.sh \
	yaml-omfwd-tcp-user-timeout.sh \
	omfwd-rebind-on-hup.sh \
	yaml-omfwd-rebind-on-hup.sh \
	omfwd-subtree-tpl.sh \
	omfwd-errfile-maxsize.sh \
	omfwd-errfile-maxsize-filled.sh \
	omfwd-errfile-maxsize-full.sh \
	omfile-subtree-jsonf.sh \
	omusrmsg-errmsg-no-params.sh \
	omusrmsg-noabort.sh \
	omusrmsg_ratelimit_name.sh \
	omusrmsg-wall-non-tty.sh \
	omfile-module-params.sh \
	omfile-dynafile-template-type-invalid.sh \
	omfile-dynafile-relative-root.sh \
	action-pending-replay.sh \
	action-multi-error.sh \
	omfile-normalized-parent.sh \
	yaml-omfile-normalized-parent.sh \
	omfile-dyna-flush.sh \
	yaml-omfile-dyna-flush.sh \
	omfile-dynafile-template-type-list-default.sh \
	omfile-dynafile-template-type-override.sh \
	omfile-dynafilecachesize-invalid.sh \
	omfile-dynafile-mmnormalize-property.sh \
	omfile-read-only-errmsg.sh \
	omfile-followsymlinks.sh \
	omfile-followsymlinks-legacy.sh \
	omfile-dirgroup-swap.sh \
	omfile-foreign-links.sh \
	omfile-null-filename.sh \
	omfile-whitespace-filename.sh \
	omfile-read-only.sh \
	omfile-outchannel.sh \
	omfile-sizelimitcmd-async.sh \
	omfile-sizelimitcmd-sigmask.sh \
	omfile-sizelimitcmd-closefds.sh \
	omfile-sizelimit-large.sh \
	omfile_both_files_set.sh \
	omfile_hup.sh \
	msgvar-concurrency.sh \
	localvar-concurrency.sh \
	exec_tpl-concurrency.sh \
	imdiag-hup-count.sh \
	reload-report-basic.sh \
	reload-report-objects.sh \
	reload-report-off.sh \
	reload-report-timeout.sh \
	reload-report-on-unsupported.sh \
	reload-gate-off.sh \
	rscript-parse-error-noleak.sh \
	config-load-abort.sh \
	rscript_privdropuser.sh \
	rscript_privdropuserid.sh \
	rscript_privdropgroup.sh \
	rscript_privdropgroupid.sh \
	rscript_privdropuserid-groupid0.sh \
	privdropuser.sh \
	privdropuserid.sh \
	privdrop-setuid-fail.sh \
	privdropgroup.sh \
	privdropgroupid.sh \
	privdropabortonidfail.sh \
	privdropabortonidfaillegacy.sh \
	json-nonstring.sh \
	json-onempty-at-end.sh \
	template-json.sh \
	template-json-control-chars.sh \
	$(TESTS_RSCRIPT_OBJECT_STRINGS) \
	template-property-transformations.sh \
	template-property-chained-transformations.sh \
	property-name-aliases.sh \
	template-cee-short-name.sh \
	$(TESTS_TEMPLATE_PARAMETER_ERRORS) \
        template-pure-json.sh \
	template-jsonf-nested.sh \
	template-jsonf-nested-fallback-flat.sh \
	template-jsonf-trailing-backslash.sh \
	template-jsonr-incomplete-unicode-escape.sh \
	yaml-template-jsonr-incomplete-unicode-escape.sh \
	template-missing-jsonvars-queue.sh \
	template-pos-from-to.sh \
	template-pos-from-to-lowercase.sh \
	template-pos-from-to-oversize.sh \
	template-pos-from-to-oversize-lowercase.sh \
	template-pos-from-to-missing-jsonvar.sh \
	template-const-jsonf.sh \
	$(TESTS_TEMPLATE_REGEX_BOUNDS) \
	template-topos-neg.sh \
	template-topos-neg-underflow.sh \
	template-regex-match-large-offset.sh \
	fac_authpriv.sh \
	fac_local0.sh \
	fac_local7.sh \
	fac_mail.sh \
	fac_news.sh \
	fac_ftp.sh \
	fac_ntp.sh \
	fac_uucp.sh \
	fac_invld1.sh \
	fac_invld2.sh \
	fac_invld3.sh \
	fac_invld4_rfc5424.sh \
	rfc5424parser-sp_at_msg_start.sh \
	compresssp.sh \
	compresssp-stringtpl.sh \
	rawmsg-after-pri.sh \
	rawmsg-after-pri-short.sh \
	rfc5424parser.sh \
	pmrfc3164-msgFirstSpace.sh \
	pmrfc3164-AtSignsInHostname.sh \
	pmrfc3164-SquareBracketsInHostname-oversize.sh \
	pmrfc3164-AtSignsInHostname_off.sh \
	pmrfc3164-tagEndingByColon.sh \
	pmrfc3164-parsehostnameandtag-off.sh \
	pmrfc3164_force_tag_no_colon.sh \
	pmrfc3164-defaultTag.sh \
	pmrfc3164-headerless.sh \
	pmrfc3164-drop.sh \
	pmrfc3164-json.sh \
	tcp_forwarding_tpl.sh \
	tcp_forwarding_dflt_tpl.sh \
	tcp_forwarding_retries.sh \
	mainq_actq_DA.sh \
	queue_warnmsg-oversize.sh \
	queue-minbatch.sh \
	queue-minbatch-queuefull.sh \
	queue-direct-with-no-params.sh \
	queue-direct-with-params-given.sh \
	arrayqueue.sh \
	global_vars.sh \
	no-parser-errmsg.sh \
	da-mainmsg-q.sh \
	validation-run.sh \
	msgdup.sh \
	msgdup_props.sh \
	empty-ruleset.sh \
	ruleset-direct-queue.sh \
	imtcp-listen-port-file-2.sh \
	allowed-sender-tcp-ok.sh \
	allowed-sender-tcp-fail.sh \
	allowed-sender-tcp-zero-mask.sh \
	allowed-sender-modern.sh \
	allowed-sender-empty-array.sh \
	allowed-sender-tcp-hostname-ok.sh \
	allowed-sender-tcp-hostname-fail.sh \
	allowed-sender-wildcard-invalid-bits.sh \
	imtcp-discard-truncated-msg.sh \
	da-queue-persist.sh \
	daqueue-persist.sh \
	daqueue-invld-qi.sh \
	daqueue-dirty-shutdown-recovery.sh \
	daqueue-truncated-segment-startup.sh \
	diskq-rfc5424.sh \
	diskqueue-truncated-segment-startup.sh \
	diskqueue-final-symlink.sh \
	diskqueue.sh \
	diskqueue-fsync.sh \
	diskqueue-full.sh \
	diskqueue-fail.sh \
	diskqueue-write-error-rollback.sh \
	yaml-diskqueue-write-error-rollback.sh \
	queue-invalid-spooldirectory-empty.sh \
	queue-invalid-workerthreads-zero.sh \
	diskqueue-oncorruption-missing-segment.sh \
	diskqueue-non-unique-prefix.sh \
	rulesetmultiqueue.sh \
	rulesetmultiqueue-v6.sh \
	manytcp.sh \
	rsf_getenv.sh \
	msg-deadlock-headerless-noappname.sh \
	sndrcv.sh \
	sndrcv_failover.sh \
	sndrcv_gzip.sh \
	sndrcv_udp_nonstdpt.sh \
	sndrcv_udp_nonstdpt_v6.sh \
	imudp_thread_hang.sh \
	imudp-ipfreebind.sh \
	imudp-listenportfilename-secure.sh \
	imudp-bind-failure.sh \
	imudp-timerequery-negative.sh \
	imudp-ratelimit-programname.sh \
	imudp_ratelimit_name.sh \
	omfwd_ratelimit_name.sh \
	omelasticsearch_ratelimit_name.sh \
	omelasticsearch-bulk-readonly-retry.sh \
	omelasticsearch-dynsearch-template.sh \
	omelasticsearch-maxbytes-boundary.sh \
	omelasticsearch-bulk-metadata-escape.sh \
	omelasticsearch-nonbulk-url-encoding.sh \
	omelasticsearch-dynerrorfile.sh \
	omelasticsearch-dynerrorfile-secpath-required.sh \
	omelasticsearch-searchtype-deprecated.sh \
	omhttp_ratelimit_name.sh \
	imhttp_ratelimit_name.sh \
	imjournal_ratelimit_name.sh \
	imklog_ratelimit_name.sh \
	imuxsock_ratelimit_name.sh \
	yaml-imuxsock_ratelimit_name.sh \
	asynwr_simple.sh \
	asynwr_simple_2.sh \
	asynwr_timeout.sh \
	asynwr_timeout_2.sh \
	asynwr_small.sh \
	asynwr_tinybuf.sh \
	wr_large_async.sh \
	wr_large_sync.sh \
	asynwr_deadlock.sh \
	asynwr_deadlock_2.sh \
	asynwr_deadlock2.sh \
	asynwr_deadlock4.sh \
	asynwr_dynfile_flushtxend-off.sh \
	diag-core-classification.sh \
	diag-vg-child-status.sh \
	imdiag-modern-module-config.sh \
	imdiag-proper-termination-core-ignore.sh \
	imdiag-proper-termination-timeoutguard.sh \
	tcpflood-proper-termination.sh \
	global-maxopenfiles-rainerscript.sh \
	global-systemd-notifyreadydelay-rainerscript.sh \
	compat-configformat-rainerscript.sh \
	compat-defaults-secure-dynafile-rainerscript.sh \
	abort-uncleancfg-goodcfg.sh \
	abort-uncleancfg-goodcfg-check.sh \
	abort-uncleancfg-continue-nop.sh \
	abort-uncleancfg-badcfg-check.sh \
	abort-uncleancfg-badcfg-check_1.sh \
	variable_leading_underscore.sh \
	gzipwr_hup_multi_file.sh \
	gzipwr_hup_single_file.sh \
	gzipwr_rscript.sh \
	gzipwr_flushInterval.sh \
	gzipwr_flushOnTXEnd.sh \
	gzipwr_large.sh \
	gzipwr_large_dynfile.sh \
	gzipwr-evict.sh \
	gzipwr_hup.sh \
	dynfile_invld_async.sh \
	dynfile_invld_sync.sh \
	dynfile_invalid2.sh \
	omfile-dynafile-unopenable-existing.sh \
	yaml-omfile-dynafile-unopenable-existing.sh \
	complex1.sh \
	queue-persist.sh \
	pipeaction.sh \
	execonlyonce.sh \
	action-resume-error.sh \
	execonlywhenprevsuspended.sh \
	execonlywhenprevsuspended2.sh \
	execonlywhenprevsuspended3.sh \
	execonlywhenprevsuspended4.sh \
	execonlywhenprevsuspended_multiwrkr.sh \
	action-reporting-concurrency-tsan.sh \
	execonlywhenprevsuspended-queue.sh \
	execonlywhenprevsuspended-nonsusp.sh \
	execonlywhenprevsuspended-nonsusp-queue.sh \
	pipe_noreader.sh \
	dircreate_dflt.sh \
	dircreate_off.sh \
	imuxsock_legacy.sh \
	imuxsock_missing_socket.sh \
	imuxsock_logger.sh \
	imuxsock_unlink_off_stale_socket.sh \
	imuxsock_socket_path_checks.sh \
	imuxsock_logger_ratelimit.sh \
	imuxsock_logger_ruleset.sh \
	imuxsock_logger_ruleset_ratelimit.sh \
	imuxsock_logger_err.sh \
	imuxsock_logger_parserchain.sh \
	imuxsock_annotate_large.sh \
	imuxsock_annotate_escape.sh \
	imuxsock_scm_rights.sh \
	imuxsock-NUL.sh \
	imuxsock-empty-msg.sh \
	imuxsock-pri-digit-limit.sh \
	imuxsock-timestamp-rewrite.sh \
	imuxsock_traillf.sh \
	imuxsock-systemd-socket-activation.sh \
	imuxsock_ccmiddle.sh \
	imuxsock_logger_syssock.sh \
	imuxsock_traillf_syssock.sh \
	imuxsock_ccmiddle_syssock.sh \
	discard-rptdmsg.sh \
	discard-allmark.sh \
	discard.sh \
	stop.sh \
	failover-async.sh \
	failover-double.sh \
	failover-basic.sh \
	failover-rptd.sh \
	failover-no-rptd.sh \
	failover-no-basic.sh \
	suspend-via-file.sh \
	suspend-omfwd-via-file.sh \
	externalstate-failed-rcvr.sh \
	rcvr_fail_restore.sh \
	snd-array-cmp-json.sh \
	rscript_b64_decode.sh \
	rscript-json-var-eval-semantics.sh \
	rscript-if-chain-snapshot.sh \
	rscript_tocef.sh \
	rscript_contains.sh \
	rscript_bare_var_root.sh \
	rscript_bare_var_root-empty.sh \
	rscript_ipv42num.sh \
	rscript_field.sh \
	rscript_stop.sh \
	rscript_stop2.sh \
	rscript_prifilt.sh \
	rscript_prifilt_negated_exact.sh \
	$(TESTS_PRIFILT_TRAILING_SEPARATOR) \
	rscript_optimizer1.sh \
	rscript_optimizer_const_cmp.sh \
	$(TESTS_RSCRIPT_NUMERIC_COMPARISON) \
	rscript_ruleset_call.sh \
	rscript_ruleset_call-recursion-limit.sh \
	rscript_ruleset_call-optimized-root.sh \
	rscript_ruleset_call_indirect-basic.sh \
	rscript_ruleset_call_indirect-var.sh \
	rscript_ruleset_call_indirect-invld.sh \
	rscript_set_unset_invalid_var.sh \
	rscript_set_modify.sh \
	rscript_set_root_type.sh \
	rscript_reset_root.sh \
	rscript_unaffected_reset.sh \
	rscript_replace_complex.sh \
	$(TESTS_RSCRIPT_REPLACE_OVERLAP) \
	rscript_wrap2.sh \
	rscript_wrap3.sh \
	rscript_re_extract_i.sh \
	rscript_re_extract.sh \
	rscript_re_extract_loop.sh \
	rscript_re_match_i.sh \
	rscript_re_match.sh \
	rscript_re_match-dbl_quotes.sh \
	rscript_eq.sh \
	rscript_eq_var.sh \
	rscript_ge.sh \
	rscript_ge_var.sh \
	rscript_gt.sh \
	rscript_gt_var.sh \
	rscript_le.sh \
	rscript_le_var.sh \
	rscript_lt.sh \
	rscript_lt_var.sh \
	rscript_ne.sh \
	rscript_ne_var.sh \
	rscript_number_comparison_LE.sh \
	rscript_div_overflow.sh \
	rscript_number_comparison_LT.sh \
	rscript_compare_str-numstr.sh \
	rscript_compare_str-num.sh \
	rscript_compare_numstr-str.sh \
	rscript_compare_num-str.sh \
	rscript_compare_numstr-numstr.sh \
	rscript_compare_numstr-num.sh \
	rscript_compare_num-numstr.sh \
	rscript_compare_num-num.sh \
	rscript_compare_str-str.sh \
	rscript_num2ipv4.sh \
	rscript_int2Hex.sh \
	rscript_trim.sh \
	rscript_substring.sh \
	rscript_toupper.sh \
	rscript_format_time.sh \
	rscript-function-input-bounds.sh \
	rscript_parse_time.sh \
	rscript_is_time.sh \
	rscript_is_in_subnet.sh \
	rscript_script_error.sh \
	rscript_script_error_worker.sh \
	yaml-rscript_script_error_worker.sh \
	rscript_script_error-batch.sh \
	rscript_parse_json.sh \
	rscript_foreach_cleanup.sh \
	rscript_parse_json_issue.sh \
	rscript_previous_action_suspended.sh \
	rscript_str2num_negative.sh \
	rscript_exists-yes.sh \
	rscript_exists-yes2.sh \
	rscript_exists-not1.sh \
	rscript_exists-not2.sh \
	rscript_exists-not3.sh \
	rscript_exists-not4.sh \
	rscript-config_enable-on.sh \
	rscript_get_property.sh \
	rscript_split.sh \
	rscript_append_json.sh \
	msg_json_set_regression.sh \
	config_output-o-option.sh \
	config_output-o-option-same-file.sh \
	rs-cbool.sh \
	rs-cnum.sh \
	rs-substring.sh \
	rs-int2hex.sh \
	empty-prop-comparison.sh \
	propfilt-regex-concurrency.sh \
	propfilt-regex-invalid-once.sh \
	prop-regex-cache.sh \
	rs_optimizer_pri.sh \
	$(TESTS_RSCRIPT_PRI_RANGE) \
	cee_simple.sh \
	cee_diskqueue.sh \
	diskqueue-deep-json.sh \
	incltest.sh \
	incltest_dir.sh \
	incltest_dir_wildcard.sh \
	incltest_dir_empty_wildcard.sh \
	linkedlistqueue.sh \
	lookup-regex-limit.sh \
	lookup_table.sh \
	lookup_table-daemon-shutdown.sh \
	lookup_table-hup-backgrounded.sh \
	lookup_table_no_hup_reload.sh \
	container-noise-drop.sh \
	debug-logfile-config-check.sh \
	key_dereference_on_uninitialized_variable_space.sh \
	array_lookup_table.sh \
	sparse_array_lookup_table.sh \
	lookup_table_duplicate.sh \
	action-duplicate-name.sh \
	action-copymsg.sh \
	action-writeallmark-off.sh \
	lookup_table_bad_configs.sh \
	lookup_table_rscript_reload.sh \
	lookup_table_rscript_reload_without_stub.sh \
	config_multiple_include.sh \
	rscript_bool_constant_warning.sh \
	config_enabled-off-action.sh \
	include-obj-text-from-file.sh \
	include-obj-text-from-file-noexist.sh \
	multiple_lookup_tables.sh \
	lookup_sparse_array_ipv4.sh \
	parsertest-parse1.sh \
	parsertest-parse1-udp.sh \
	imudp-headerless-fromhost-ip.sh \
	parsertest-parse2.sh \
	parsertest-parse2-udp.sh \
	parsertest-parse_8bit_escape.sh \
	parsertest-parse_8bit_escape-udp.sh \
	parsertest-parse3.sh \
	parsertest-parse3-udp.sh \
	parsertest-parse_invld_regex.sh \
	parsertest-parse_invld_regex-udp.sh \
	parsertest-parse-3164-buggyday.sh \
	parsertest-parse-3164-buggyday-udp.sh \
	parsertest-parse-nodate.sh \
	parsertest-parse-nodate-udp.sh \
	parsertest-snare_ccoff_udp.sh \
    parsertest-snare_ccoff_udp2.sh

TESTS_SKELETONS = \
	omfwd-lb-1target-retry-test_skeleton.sh \
	omfwd-lb-1target-retry-test_skeleton-TargetFail.sh

TESTS_INACTIVE = \
	prop-all-json-concurrency.sh

TESTS_MMSNAREPARSE_IMTCP = \
	mmsnareparse-linear-scan.sh

TESTS_LIBYAML_MMSNAREPARSE = \
	yaml-mmsnareparse-debugjson.sh

TESTS_MMSNAREPARSE_MINIMAL = \
	mmsnareparse-debugjson.sh \
	mmsnareparse-basic.sh \
	mmsnareparse-json.sh \
	mmsnareparse-syslog.sh \
	mmsnareparse-comprehensive.sh \
	mmsnareparse-value-types.sh \
	mmsnareparse-enhanced-validation.sh \
	mmsnareparse-sysmon.sh \
	mmsnareparse-kerberos.sh \
	mmsnareparse-custom.sh \
	mmsnareparse-realworld-4624-4634-5140.sh \
	mmsnareparse-trailing-extradata.sh \
	mmsnareparse-trailing-extradata-regex.sh \
	mmsnareparse-trailing-extradata-regex-anchor.sh

TESTS_MMSNAREPARSE_VALGRIND = \
	mmsnareparse-comprehensive-vg.sh

TESTS_OMSENDERTRACK = \
        omsendertrack-basic.sh \
	omsendertrack-statefile.sh \
	omsendertrack-statefile-recovery.sh

TESTS_OMSENDERTRACK_VALGRIND = \
	omsendertrack-basic-vg.sh \
	omsendertrack-statefile-vg.sh \
	omsendertrack-statefile-recovery-vg.sh

TESTS_OMSENDERTRACK_LIBYAML = \
	yaml-omsendertrack-statefile-recovery.sh

TESTS_LIBZSTD = \
        zstd-plain.sh \
        zstd.sh

TESTS_LIBZSTD_VALGRIND = \
        zstd-vg.sh

TESTS_LIBGCRYPT = \
	omfile-gcry-invalid-info.sh \
	queue-encryption-disk.sh \
	queue-encryption-disk_keyfile.sh \
	queue-encryption-disk_keyprog-invalid-len.sh \
	omfile-gcry-padding.sh \
	queue-encryption-disk_keyprog.sh \
	diskqueue-write-error-rollback-cry.sh \
	omfile-encrypted-names.sh \
	queue-encryption-da.sh

TESTS_GNUTLS_WRONG_OPT = \
	tcpflood_wrong_option_output.sh

TESTS_OSSL_WRONG_OPT = \
	tcpflood_wrong_option_output.sh

TESTS_DEFAULT_VALGRIND = \
	imuxsock-NUL-vg.sh \
	imuxsock-empty-msg-vg.sh \
	imuxsock-timestamp-rewrite-vg.sh \
	omusrmsg-noabort-vg.sh \
	omfile_hup-vg.sh \
	gzipwr_hup-vg.sh \
	imtcp-octet-framing-too-long-vg.sh \
	smtradfile-vg.sh \
	dnscache-TTL-0-vg.sh \
	include-obj-outside-control-flow-vg.sh \
	include-obj-in-if-vg.sh \
	include-obj-text-vg.sh \
	rscript_b64_decode-vg.sh \
	rscript-json-var-eval-semantics-vg.sh \
	rscript-if-chain-snapshot-vg.sh \
	rscript_reset_root-vg.sh \
	rscript_parse_json-vg.sh \
	rscript_backticks-vg.sh \
	rscript_backticks_empty_envvar.sh \
	rscript_backticks_static_text.sh \
	rscript_backticks_braces_envvar.sh \
	rscript-config_enable-off-vg.sh \
	rscript_get_property-vg.sh \
	prop-jsonmesg-vg.sh \
	mmexternal-InvldProg-vg.sh \
	mmexternal-non-object-reply-vg.sh \
	internal-errmsg-memleak-vg.sh \
	glbl-oversizeMsg-log-vg.sh \
	rscript_set_memleak-vg.sh \
	no-parser-vg.sh \
	discard-rptdmsg-vg.sh \
	discard-allmark-vg.sh \
	failover-basic-vg.sh \
	failover-rptd-vg.sh \
	failover-no-basic-vg.sh \
	failover-no-rptd-vg.sh \
	timereported-utc-vg.sh \
	udp-msgreduc-vg.sh \
	udp-msgreduc-orgmsg-vg.sh \
	tcp-msgreduc-vg.sh \
	rscript_field-vg.sh \
	rscript_number_comparison_LE-vg.sh \
	rscript_div_overflow-vg.sh \
	rscript_compare_str-str-vg.sh \
	rscript_compare_str-num-vg.sh \
	rscript_compare_str-numstr-vg.sh \
	rscript_compare_num-str-vg.sh \
	rscript_compare_numstr-str-vg.sh \
	rscript_compare_numstr-num-vg.sh \
	rscript_compare_numstr-numstr-vg.sh \
	rscript_compare_num-num-vg.sh \
	rscript_compare_num-numstr-vg.sh \
	unused_lookup_table-vg.sh \
	lookup_table-vg.sh \
	lookup_table_no_hup_reload-vg.sh \
	array_lookup_table-vg.sh \
	array_lookup_table_misuse-vg.sh \
	sparse_array_lookup_table-vg.sh \
	lookup_table_bad_configs-vg.sh \
	lookup_table_rscript_reload-vg.sh \
	lookup_table_rscript_reload_without_stub-vg.sh \
	multiple_lookup_tables-vg.sh \
	fac_local0-vg.sh \
	badqi.sh \
	threadingmq.sh \
	threadingmqaq.sh \
	func-substring-invld-startpos-vg.sh \
	rscript-parse-error-noleak-vg.sh \
	rscript_trim-vg.sh \
	rscript_split-vg.sh \
	rscript_append_json-vg.sh

TESTS_LIBGCRYPT_IMTCP = \
	omfile-dynafile-cry-statefile.sh

TESTS_LIBGCRYPT_VALGRIND = \
	omfile-gcry-invalid-info-vg.sh \
	queue-encryption-disk_keyfile-vg.sh
TESTS_LIBYAML_OMFWD_NETNS = \
	yaml-omfwd-netns-tcp-reconnect.sh \
	yaml-omfwd-tcp-missing-namespace.sh

TESTS_LIBYAML_OMFILE_SIZELIMIT = \
	yaml-omfile-sizelimit-large.sh

TESTS_LIBYAML_NET_SENDTIMEOUT = \
	yaml-omfwd-tcp-sendtimeout.sh

TESTS_LIBYAML = \
	yaml-omfile-dirgroup-swap.sh \
	yaml-omfile-foreign-links.sh \
	yaml-imuxsock-annotate-escape.sh \
	yaml-ompipe-module-template.sh \
	yaml-imuxsock-timestamp-rewrite.sh \
	config-translate-rs-to-yaml.sh \
	$(TESTS_IMUXSOCK_FIXPID_YAML) \
	yaml-imuxsock-socket-path-checks.sh \
	config-translate-write-error.sh \
	config-translate-rs-filter-actions.sh \
	config-translate-rs-script-expressions.sh \
	config-translate-rs-statements-to-yaml.sh \
	config-translate-legacy-debian-default.sh \
	config-translate-legacy-file-action.sh \
	config-translate-yaml-to-rs.sh \
	compat-configformat-yaml.sh \
	compat-defaults-secure-dynafile-yaml.sh \
	global-maxopenfiles-yaml.sh \
	global-systemd-notifyreadydelay-yaml.sh \
	action-ratelimit-drop.sh \
	action-ratelimit-pace.sh \
	action-ratelimit-reload.sh \
	action-ratelimit-validation.sh \
	ratelimit-many-named-configs.sh \
	yaml-omfile-followsymlinks.sh \
	ratelimit_hup.sh \
	yaml-basic.sh \
	yaml-basic-yamlonly.sh \
	yaml-omfile-dynafilecachesize-invalid.sh \
	yaml-filecreatemode-invalid-digits.sh \
	yaml-omfile-dynafile-template-type-invalid.sh \
	yaml-omfile-dynafile-relative-root.sh \
	yaml-omelasticsearch-dynerrorfile-no-base.sh \
	yaml-include.sh \
	yaml-ruleset-script.sh \
	yaml-error.sh \
	yaml-filter-actions.sh \
	yaml-script-stop.sh \
	yaml-script-call.sh \
	yaml-script-localvar.sh \
	yaml-script-msgvar.sh \
	yaml-imfile-basic.sh \
	yaml-propfilt-basic.sh \
	yaml-propfilt-contains-longer-needle.sh \
	yaml-statements-basic.sh \
	yaml-statements-stop.sh \
	yaml-statements-call.sh \
	yaml-statements-unset.sh \
	yaml-template-controlcharacters.sh \
	yaml-template-list.sh \
	yaml-template-fixedwidth-empty.sh \
	yaml-timestamp-unixtimestamp-offset.sh \
	yaml-timestamp-dateordinal-offset.sh \
	$(TESTS_TEMPLATE_REGEX_BOUNDS_LIBYAML) \
	yaml-template-property-chained-transformations.sh \
	yaml-property-name-aliases.sh \
	yaml-template-subtree.sh \
	yaml-allowed-sender-modern.sh \
	yaml-imudp-timerequery-negative.sh \
	yaml-statements-reload-lookup.sh \
	yaml-lookup-table-duplicate.sh \
	yaml-lookup-regex-limit.sh \
	yaml-preservefqdn-hup.sh \
	yaml-action-duplicate-name.sh \
	yaml-action-copymsg.sh \
	yaml-mmexternal-errorfile.sh \
	yaml-mmexternal-escaped-reply.sh \
	yaml-mmexternal-reply-eof.sh \
	yaml-action-writeallmark-off.sh \
	yaml-omfwd-errfile-maxsize.sh \
	yaml-privdropuserid-groupid0.sh

TESTS_RATELIMIT_WATCH = \
	ratelimit_policy_watch.sh \
	ratelimit_policy_watch_debounce.sh \
	ratelimit_policy_watch_invalid.sh \
	ratelimit_policy_watch_multi.sh \
	yaml-ratelimit-policywatch.sh

TESTS_LIBYAML_IMPTCP_MMJSONPARSE = \
	yaml-statements-foreach.sh \
	yaml-statements-complex.sh

TESTS_IMTCP_IMPTCP = imtcp-input-validation.sh

TESTS_IMTCP = \
	senders-gone-away.sh \
	smtradfile-final-lf.sh \
	omfile-legacy-dynafile-programname.sh \
	fromhost-port.sh \
	fromhost-port-tuple.sh \
	smfile-final-lf.sh \
	fromhost-port-async-ruleset.sh \
	allowed-sender-tcp-ok.sh \
	allowed-sender-tcp-fail.sh \
	allowed-sender-tcp-zero-mask.sh \
	allowed-sender-modern.sh \
	allowed-sender-empty-array.sh \
	allowed-sender-tcp-hostname-ok.sh \
	allowed-sender-tcp-hostname-fail.sh \
	allowed-sender-wildcard-invalid-bits.sh \
	imtcp-discard-truncated-msg.sh \
	imtcp-msgreduc-zlib-empty.sh \
	imtcp-ruleset-no-queue-warning.sh \
	imtcp-basic.sh \
	imtcp-bind-failure.sh \
	rscript_parsehostnameandtag_off.sh \
	imtcp_framing_regex.sh \
	imtcp_framing_regex_maxmsg_overflow.sh \
	imtcp-session-alloc-failure.sh \
	imtcp-multiline.sh \
	imtcp-spacelf-escape.sh \
	legacy-zlib-empty-output.sh \
	imtcp-basic-hup.sh \
	imtcp-impstats-single-thread.sh \
	imtcp-starvation-0.sh \
	imtcp-starvation-1.sh \
	imtcp-starvation-1-single.sh \
	imtcp-maxFrameSize.sh \
	imtcp-framing-error-report-once.sh \
	imtcp-msg-truncation-on-number.sh \
	imtcp-msg-truncation-on-number2.sh \
	imtcp-netns.sh \
	imtcp-NUL.sh \
	imtcp-NUL-rawmsg.sh \
	parser-drop-trailing-cr.sh \
	omfwd-rebind-tcp.sh \
	imtcp_incomplete_frame_at_end.sh \
	imtcp-multiport.sh \
	imtcp-maxmessagesize.sh \
	oversizemsg-errorfile-sizelimit.sh \
	oversizemsg-errorfile-sizelimit-symlink.sh \
	imtcp-oversizemsg-errorfile-sizelimit.sh \
	imtcp-maxmessagesize-regex.sh \
	imtcp-bigmessage-octetcounting.sh \
	imtcp-bigmessage-octetstuffing.sh \
	manytcp.sh \
	imtcp_conndrop.sh \
	imtcp_addtlframedelim.sh \
	imtcp_no_octet_counted.sh \
	imtcp_addtlframedelim_on_input.sh \
	imtcp_spframingfix.sh \
	imtcp-connection-msg-recieved.sh \
	sndrcv.sh \
	sndrcv_failover.sh \
	sndrcv_gzip.sh \
	sndrcv_udp_nonstdpt.sh \
	sndrcv_udp_nonstdpt_v6.sh \
	omfile-dynafile-traversal-default-template.sh \
	omfile-dynafile-traversal-list-template.sh \
	omfile-dynafile-traversal-normalized.sh \
	yaml-omfile-dynafile-traversal-normalized.sh \
	omfile-dynafile-traversal-permit-escape.sh \
	omfile-dynafile-traversal-repro.sh \
	omfile-dynafile-traversal-root-base.sh \
	omfile-dynafile-errmsg-ctrlchars-shutdown.sh

# The pending-accepts fixture exercises epoll's worker/listener teardown.
# Poll has its own deterministic inner-workset shutdown regression.
TESTS_IMTCP_EPOLL = imtcp-shutdown-pending-accepts.sh
TESTS_IMTCP_POLL = imtcp-poll-shutdown-workset.sh

TESTS_IMTCP_STREAM_ALWAYS_ZLIB = \
	imtcp-zlib-buffer-boundary.sh \
	yaml-imtcp-zlib-buffer-boundary.sh \
	imtcp-stream-always-zlib-basic.sh \
	imtcp-stream-always-zlib-completion-release.sh \
	imtcp-stream-always-zlib-flushoff.sh \
	imtcp-stream-always-zlib-corrupt.sh \
	imtcp-stream-always-zlib-truncated.sh \
	imtcp-stream-always-zlib-fragmented-ratio.sh \
	imtcp-stream-always-zlib-expansion-guard.sh \
	imtcp-stream-always-zlib-z-prefix.sh

TESTS_IMTCP_STREAM_ALWAYS_ZLIB_IMPSTATS = \
	imtcp-stream-always-zlib-impstats.sh

TESTS_IMTCP_STREAM_ALWAYS_ZSTD = \
	imtcp-stream-always-zstd-basic.sh \
	imtcp-stream-always-zstd-flushoff.sh \
	imtcp-stream-always-zstd-corrupt.sh \
	imtcp-stream-always-zstd-truncated.sh \
	imtcp-stream-always-zstd-empty-close.sh \
	imtcp-stream-always-zstd-window-guard.sh \
	imtcp-stream-always-zstd-window-budget.sh \
	imtcp-stream-always-zstd-secure-defaults.sh \
	imtcp-stream-always-zstd-expansion-guard.sh \
	imtcp-stream-always-zstd-to-zlib-mismatch.sh

TESTS_IMTCP_STREAM_ALWAYS_ZSTD_YAML = \
	yaml-imtcp-stream-always-zstd-secure-defaults.sh

TESTS_IMTCP_STREAM_ALWAYS_ZSTD_IMPSTATS = \
	imtcp-stream-always-zstd-impstats.sh

TESTS_IMTCP_STREAM_ALWAYS_GNUTLS = \
	imtcp-stream-always-zlib-tls-gtls.sh

TESTS_IMTCP_STREAM_ALWAYS_MBEDTLS = \
	imtcp-stream-always-zlib-tls-mbedtls.sh

TESTS_IMTCP_STREAM_ALWAYS_OSSL = \
	imtcp-stream-always-zlib-tls-ossl.sh

TESTS_IMTCP_YAML = \
	yaml-senders-gone-away.sh \
	yaml-imtcp-ratelimit-first-drop.sh \
	yaml-parser-drop-trailing-cr.sh \
	yaml-imtcp-ruleset-no-queue-warning.sh \
	yaml-imtcp-stream-always-zlib-basic.sh \
	yaml-imtcp-spacelf-escape.sh \
	yaml-imtcp-maxmessagesize.sh \
	yaml-oversizemsg-errorfile-sizelimit.sh \
	yaml-imtcp-starvation-1-single.sh \
	yaml-omfile-dynafile-traversal-list-template.sh \
	yaml-allowed-sender-modern.sh \
	imtcp-persource-ratelimit.sh \
	ratelimit-legacy-persource-discard.sh \
	ratelimit-persource-shard-eviction.sh \
	ratelimit-persource-repeat-summary.sh \
	ratelimit-policy-persource-key-reload.sh \
	ratelimit-policy-persource-topn-default-reload.sh \
	ratelimit-policy-persource-mixed-invalid.sh

TESTS_IMTCP_VALGRIND = \
	senders-gone-away-vg.sh \
	smtradfile-final-lf-vg.sh \
	imtcp-msgreduc-zlib-empty-vg.sh \
	imtcp-octet-framing-too-long-vg.sh \
	omfwd-rebind-tcp-vg.sh \
	smfile-final-lf-vg.sh

TESTS_RATELIMIT = \
	ratelimit_exclusivity.sh \
	ratelimit_name.sh \
	ratelimit_duplicate.sh \
	omfwd_ratelimit_name.sh \
	omelasticsearch_ratelimit_name.sh \
	imklog_ratelimit_name.sh \
	imuxsock_ratelimit_name.sh \
	yaml-imuxsock_ratelimit_name.sh

TESTS_RATELIMIT_YAML = \
	imudp-persource-ratelimit-policy.sh \
	imtcp-persource-port-keys.sh

TESTS_RATELIMIT_IMPTCP_YAML = \
	imptcp-persource-ratelimit-policy.sh \
	imptcp-persource-port-keys.sh

TESTS_IMPTCP_FROMHOST_PORT = \
	imptcp-fromhost-port.sh

TESTS_IMTCP_IMPSTATS = \
	imtcp-impstats.sh \
	imtcp-impstats-senders-queue-full.sh \
	queue-mutex-contention-impstats-default.sh \
	queue-mutex-contention-impstats.sh

TESTS_SNMP_MINIMAL = \
	omsnmp-traptype-range.sh \
	omsnmp_errmsg_no_params.sh

TESTS_SNMP_YAML = \
	yaml-omsnmp-traptype-range.sh

TESTS_SNMP_FULL = \
	sndrcv_omsnmpv1_udp.sh \
	sndrcv_omsnmpv1_udp_dynsource.sh \
	sndrcv_omsnmpv1_udp_invalidoid.sh

TESTS_MMCOUNT = \
	mmcount-distinct-values.sh \
	mmcount-maxcardinality.sh
TESTS_MMCOUNT_YAML = \
	yaml-mmcount-distinct-values.sh \
	yaml-mmcount-maxcardinality.sh
EXTRA_DIST += $(TESTS_MMCOUNT) $(TESTS_MMCOUNT_YAML)

TESTS_MMUTF8FIX = \
        mmutf8fix_no_error.sh \
        mmutf8fix_replacement_sequence.sh \
        mmutf8fix_replacement_sequence_conflict.sh \
        mmutf8fix_tag.sh

TESTS_MMUTF8FIX_YAML = \
        yaml-mmutf8fix-replacement-sequence.sh

TESTS_MMUTF8FIX_SD = \
        mmutf8fix_sd.sh

TESTS_MMAITAG = \
        mmaitag-basic.sh \
		mmaitag-invalid-key.sh \
		mmaitag-transfer-limits-invalid.sh

TESTS_MAIL = \
	ommail_errmsg_no_params.sh \
	ommail-smtp.sh \
	ommail-smtp-reject-close.sh \
	ommail-smtp-timeout.sh \
	ommail-smtp-trickle.sh \
	ommail-smtp-quit-timeout.sh \
	ommail-sendmail.sh \
	ommail-sendmail-body-off.sh \
	ommail-sendmail-fail.sh \
	ommail-sendmail-bad-binary.sh \
	ommail-sendmail-exec-fail.sh \
	ommail-sendmail-default-binary.sh

TESTS_MAIL_YAML = yaml-ommail-smtp-timeout.sh

TESTS_MAIL_MMJSONPARSE = \
	ommail-subject-template-header-sendmail.sh \
	ommail-subject-template-header-smtp.sh

TESTS_MMANON_IMTCP = mmanon-linear-scan.sh yaml-mmanon-linear-scan.sh
EXTRA_DIST += $(TESTS_MMANON_IMTCP)

TESTS_MMANON = \
	mmanon_with_debug.sh \
	mmanon_excludesubnets.sh \
	mmanon_excludesubnets_invalid.sh \
	yaml-mmanon-excludesubnets.sh \
	mmanon_random_32_ipv4.sh \
	mmanon_random_cons_32_ipv4.sh \
	mmanon_recognize_ipv4.sh \
	mmanon_zero_12_ipv4.sh \
	mmanon_zero_33_ipv4.sh \
	mmanon_zero_8_ipv4.sh \
	mmanon_simple_12_ipv4.sh \
	mmanon_simple_33_ipv4.sh \
	mmanon_simple_32_ipv4_msgstart.sh \
	yaml-mmanon-simple-32-msgstart.sh \
	mmanon_simple_8_ipv4.sh \
	mmanon_simple_mallformed_ipv4.sh \
	mmanon_random_128_ipv6.sh \
	mmanon_zero_128_ipv6.sh \
	mmanon_zero_96_ipv6.sh \
	mmanon_random_cons_128_ipv6.sh \
	mmanon_zero_50_ipv6.sh \
	mmanon_recognize_ipv6.sh \
	mmanon_zero_64_ipv6.sh \
	mmanon_both_modes_compatible.sh \
	mmanon_recognize_ipembedded.sh \
	mmanon_ipv6_port.sh \
	mmanon_random_cons_128_ipembedded.sh \
	mmanon_truncated_dotted_suffix.sh

TESTS_CLICKHOUSE_LIBYAML = yaml-omclickhouse-template-escaping.sh

TESTS_CLICKHOUSE = \
	clickhouse-template-option-sql.sh \
	clickhouse-template-option-stdsql.sh \
	clickhouse-template-type-plugin.sh \
	clickhouse-template-type-subtree.sh \
	clickhouse-start.sh \
	clickhouse-basic.sh \
	clickhouse-dflt-tpl.sh \
	clickhouse-sql-escape.sh \
	clickhouse-retry-error.sh \
	clickhouse-load.sh \
	clickhouse-bulk.sh \
	clickhouse-bulk-load.sh \
	clickhouse-limited-batch.sh \
	clickhouse-select.sh \
	clickhouse-errorfile.sh \
	clickhouse-wrong-quotation-marks.sh \
	clickhouse-wrong-template-option.sh \
	clickhouse-wrong-insert-syntax.sh \
	clickhouse-stop.sh

TESTS_CLICKHOUSE_VALGRIND = \
	clickhouse-basic-vg.sh \
	clickhouse-load-vg.sh \
	clickhouse-bulk-vg.sh \
	clickhouse-bulk-load-vg.sh

# HTTP stub tests. They do not need a live ClickHouse server. Run them
# whenever the module itself is built.
TESTS_CLICKHOUSE_HTTP = \
	clickhouse-http-timeout-config.sh \
	clickhouse-http-status-error.sh \
	clickhouse-http-status-error-404.sh \
	clickhouse-http-poison-row.sh \
	clickhouse-http-poison-row-nobulk.sh \
	clickhouse-http-poison-row-maxbytes.sh \
	clickhouse-http-poison-row-constraint.sh \
	clickhouse-http-poison-row-nocode.sh \
	clickhouse-http-poison-row-after-outage.sh \
	clickhouse-http-reject-limit.sh \
	clickhouse-http-flush-retry.sh \
	clickhouse-http-flush-split.sh \
	clickhouse-http-not-insert.sh \
	clickhouse-http-not-insert-nobulk.sh \
	clickhouse-http-errorfile-unwritable.sh \
	clickhouse-http-retry-backoff.sh \
	clickhouse-jsoneachrow.sh

CLICKHOUSE_HTTP_STUB = clickhouse_http_stub.py

TESTS_CLICKHOUSE_HTTP_LIBYAML = \
	yaml-omclickhouse-maxconsecutiverejects.sh \
	yaml-omclickhouse-jsoneachrow.sh \
	yaml-omclickhouse-timeout-config.sh

TESTS_LIBFAKETIME = \
	action-retry-clock-jump.sh \
	now_family_utc.sh \
	now-family-all-parts.sh \
	now-utc.sh \
	now-utc-ymd.sh \
	now-utc-casecmp.sh \
	now-unixtimestamp.sh \
	timegenerated-ymd.sh \
	timegenerated-uxtimestamp.sh \
	timegenerated-uxtimestamp-invld.sh \
	timegenerated-dateordinal.sh \
	timegenerated-dateordinal-invld.sh \
	template-property-timegenerated.sh \
	template-property-timereceived.sh \
	timegenerated-utc.sh \
	timegenerated-utc-legacy.sh \
	timereported-utc.sh \
	timereported-utc-legacy.sh

TESTS_MMNORMALIZE_FAKETIME = \
	mmnormalize_processing_test1.sh \
	mmnormalize_processing_test2.sh \
	mmnormalize_processing_test3.sh \
	mmnormalize_processing_test4.sh

TESTS_PGSQL_CONFIG = \
	pgsql-long-server-config.sh

TESTS_LIBYAML_PGSQL = \
	yaml-pgsql-large-result.sh

TESTS_PGSQL = \
	pgsql-basic.sh \
	pgsql-long-syslogtag.sh \
	pgsql-basic-cnf6.sh \
	pgsql-large-result.sh \
	pgsql-basic-threads-cnf6.sh \
	pgsql-template.sh \
	pgsql-template-cnf6.sh \
	pgsql-actq-mt-withpause.sh \
	pgsql-template-threads-cnf6.sh \
	pgsql-transaction-retry.sh

TESTS_PGSQL_STATS = \
	pgsql-stats.sh

TESTS_PGSQL_VALGRIND = \
	pgsql-basic-vg.sh \
	pgsql-template-vg.sh \
	pgsql-basic-cnf6-vg.sh \
	pgsql-template-cnf6-vg.sh \
	pgsql-actq-mt-withpause-vg.sh

TESTS_MYSQL = \
	mysqld-start.sh \
	mysql-basic.sh \
	mysql-basic-cnf6.sh \
	mysql-asyn.sh \
	mysql-actq-mt.sh \
	mysql-actq-mt-withpause.sh \
	mysql-reconnect-timeout.sh \
	mysql-unavailable-transaction.sh \
	mysql-schema-range.sh \
	action-tx-single-processing.sh \
	action-tx-errfile-maxsize.sh \
	action-tx-errfile.sh \
	mysqld-stop.sh

TESTS_MYSQL_CONNECT = \
	mysql-txn-reconnect.sh \
	mysql-connect-parallel.sh

TESTS_MYSQL_VALGRIND = \
	mysql-basic-vg.sh \
	mysql-asyn-vg.sh \
	mysql-actq-mt-withpause-vg.sh

TESTS_LIBDBI = \
	libdbi-basic.sh \
	libdbi-asyn.sh

TESTS_LIBDBI_VALGRIND = \
	libdbi-basic-vg.sh

TESTS_FMHTTP = \
	rscript_http_request.sh \
	rscript_http_request-replysize.sh \
	rscript_http_request-protocols.sh

TESTS_FMHTTP_VALGRIND = \
	rscript_http_request-vg.sh

TESTS_FMHTTP_YAML = \
	yaml-rscript_http_request-replysize.sh

TESTS_ROOT = \
	sndrcv_udp.sh \
	imuxsock_logger_root.sh \
	imuxsock_traillf_root.sh \
	imuxsock_ccmiddle_root.sh \
	imklog_permitnonkernelfacility_root.sh

TESTS_ROOT_IP = \
	tcp_forwarding_ns_tpl.sh

TESTS_ROOT_VALGRIND = \
	mmexternal-SegFault-empty-jroot-vg.sh

TESTS_OMHTTP_FLAKY = \
	omhttp-batch-retry-metadata.sh

TESTS_OMHTTP_FLAKY_VALGRIND = \
	omhttp-batch-retry-metadata-vg.sh

TESTS_IMJOURNAL = \
	imjournal-basic.sh \
	imjournal-field-bounds.sh \
	imjournal-namespace-remote-conflict.sh \
	imjournal-persiststateinterval-zero.sh \
	imjournal-statefile.sh \
	imjournal-statefile-directory.sh \
	imjournal-statefile-fifo.sh \
	imjournal-statefile-multi-input.sh \
	imjournal-statefile-symlink.sh \
	imjournal_ratelimit_name.sh

TESTS_IMJOURNAL_IMTCP = \
	imjournal-tag-control.sh

TESTS_IMJOURNAL_YAML = \
	yaml-imjournal-persiststateinterval-zero.sh

TESTS_IMJOURNAL_LIBYAML = \
	yaml-imjournal-field-bounds.sh \
	yaml-imjournal-statefile-multi-input.sh \
	yaml-imjournal-statefile-directory.sh

TESTS_IMJOURNAL_VALGRIND = \
	imjournal-basic-vg.sh \
	imjournal-statefile-vg.sh

TESTS_OMJOURNAL_SEND_ERRORS = omjournal-send-errors.sh
EXTRA_DIST += $(TESTS_OMJOURNAL_SEND_ERRORS)

TESTS_OMJOURNAL = \
	omjournal-abort-template.sh \
	omjournal-abort-no-template.sh \
	omjournal-basic-template.sh \
	omjournal-basic-no-template.sh

TESTS_OMJOURNAL_NAMESPACE = omjournal-namespace-stream.sh
EXTRA_DIST += $(TESTS_OMJOURNAL_NAMESPACE) omjournal_namespace_stream_mock.c

TESTS_IMPROG = \
	improg_errmsg_no_params.sh \
	improg_child_killed.sh \
	improg_prog_simple.sh \
	improg_prog_confirm.sh \
	improg_prog_confirm_killonclose.sh \
	improg_prog_killonclose.sh \
	improg_simple_multi.sh

TESTS_IMPROG_VALGRIND = \
	improg_errmsg_no_params-vg.sh \
	improg_prog_simple-vg.sh

TESTS_MMDARWIN = \
	mmdarwin_errmsg_no_params.sh \
	mmdarwin_errmsg_no_sock.sh \
	mmdarwin-failed-connect-fd.sh \
	yaml-mmdarwin-failed-connect-fd.sh

TESTS_MMDARWIN_VALGRIND = \
	mmdarwin_errmsg_no_sock-vg.sh

TESTS_OMPROG = \
	queue-fixedarray-outoforder.sh \
	omprog-defaults.sh \
	omprog-output-capture.sh \
	omprog-output-capture-mt.sh \
	omprog-feedback.sh \
	omprog-feedback-mt.sh \
	omprog-feedback-timeout.sh \
	omprog-close-unresponsive.sh \
	omprog-close-unresponsive-noterm.sh \
	omprog-restart-terminated.sh \
	omprog-restart-terminated-outfile.sh \
	omprog-diskq-restart-save.sh \
	segmented-diskqueue-omprog-restart-save.sh \
	omprog-single-instance.sh \
	omprog-single-instance-outfile.sh \
	omprog-invalid-args.sh \
	omprog-empty-template.sh \
	omprog-transactions.sh \
	omprog-transactions-single.sh \
	omprog-resume-interval.sh \
	omprog-if-error.sh \
	omprog-transactions-failed-messages.sh \
	omprog-transactions-failed-commits.sh

TESTS_OMPROG_VALGRIND = \
	omprog-defaults-vg.sh \
	omprog-output-capture-vg.sh \
	omprog-feedback-vg.sh \
	omprog-close-unresponsive-vg.sh \
	omprog-restart-terminated-vg.sh \
	omprog-single-instance-vg.sh \
	omprog-transactions-vg.sh

# These run against a local stub, no Elasticsearch server needed.
TESTS_OMELASTICSEARCH_RETRY_ITEM = omelasticsearch-retry-malformed-item.sh
EXTRA_DIST += $(TESTS_OMELASTICSEARCH_RETRY_ITEM)
TESTS_OMELASTICSEARCH_RETRY_ITEM_YAML = yaml-omelasticsearch-retry-malformed-item.sh
EXTRA_DIST += $(TESTS_OMELASTICSEARCH_RETRY_ITEM_YAML)
# The RainerScript base test stands in TESTS_DEFAULT; this is its YAML companion.
TESTS_OMELASTICSEARCH_URL_ENCODING_YAML = yaml-omelasticsearch-nonbulk-url-encoding.sh
EXTRA_DIST += $(TESTS_OMELASTICSEARCH_URL_ENCODING_YAML)

TESTS_OMHTTP = \
	omhttp-auth.sh \
	omhttp-basic.sh \
	omhttp-basic-ignorecodes.sh \
	omhttp-datafail-continues.sh \
	omhttp-datafail-continues-batch.sh \
	omhttp-datafail-continues-batch-single.sh \
	omhttp-batch-fail-with-400.sh \
	omhttp-batch-jsonarray-compress.sh \
	omhttp-batch-jsonarray-retry.sh \
	omhttp-batch-jsonarray.sh \
	omhttp-batch-kafkarest-retry.sh \
	omhttp-batch-kafkarest.sh \
	omhttp-batch-lokirest-retry.sh \
	omhttp-batch-lokirest.sh \
	omhttp-profile-loki.sh \
	omhttp-batch-newline.sh \
	omhttp-retry.sh \
	omhttp-retry-ruleset-recovery.sh \
	omhttp-retry-ratelimit-threads.sh \
	omhttp-retry-timeout.sh \
	wti-shutdown-saveonshutdown-omhttp.sh \
	omhttp-httpheaderkey.sh \
	omhttp-multiplehttpheaders.sh \
	omhttp-dynrestpath.sh \
	omhttp-hup-during-post.sh \
	omhttp-batch-dynrestpath.sh \
	omhttp_ratelimit_name.sh

TESTS_OMHTTP_YAML = \
	yaml-omhttp-hup-during-post.sh

TESTS_OMHTTP_VALGRIND = \
        omhttp-auth-vg.sh \
        omhttp-basic-vg.sh \
        omhttp-basic-ignorecodes-vg.sh \
        omhttp-batch-jsonarray-compress-vg.sh \
        omhttp-batch-jsonarray-retry-vg.sh \
        omhttp-batch-jsonarray-vg.sh \
        omhttp-batch-kafkarest-retry-vg.sh \
        omhttp-batch-lokirest-retry-vg.sh \
        omhttp-retry-vg.sh \
        omhttp-retry-timeout-vg.sh \
        omhttp-batch-lokirest-vg.sh

TESTS_OMHTTP_VICTORIALOGS = \
	omhttp-victorialogs-jsonline.sh

TESTS_OMOTEL = \
        omotel-http-batch.sh \
        omotel-basic.sh \
        omotel-batch.sh \
        omotel-compression.sh \
        omotel-protobuf-basic.sh \
        omotel-proxy.sh \
        omotel-tls.sh \
        omotel-trace-correlation.sh

TESTS_KAFKA_SELFTEST = \
	kafka-selftest.sh

TESTS_OMKAFKA_NO_SERVICE = \
	omkafka-failedmsg-malformed.sh \
	omkafka-failedmsg-configcheck.sh \
	yaml-omkafka-failedmsg-configcheck.sh \
	omkafka-shutdown-reports.sh \
	yaml-omkafka-shutdown-reports.sh \
	omkafka-idle-hup.sh \
	yaml-omkafka-idle-hup.sh \
	omkafka-message-too-large.sh \
	yaml-omkafka-message-too-large.sh \
	omkafka-unreachable-shutdown.sh

# needs omkafka and imkafka, but no broker
TESTS_OMKAFKA_IMKAFKA_NO_SERVICE = \
	kafka-confparam-redact.sh \
	yaml-kafka-confparam-redact.sh

TESTS_KAFKA = \
	omkafka.sh \
	omkafkadynakey.sh \
	omkafka-headers.sh \
	omkafka-batch-too-large-load.sh \
	omkafka-batch-too-large-shutdown.sh \
	imkafka.sh \
	imkafka-backgrounded.sh \
	imkafka-config-err-ruleset.sh \
	imkafka-config-err-param.sh \
	imkafka-hang-on-no-kafka.sh \
	imkafka-hang-other-action-on-no-kafka.sh \
	imkafka_multi_single.sh \
	imkafka_multi_group.sh \
	imkafka_multi_topic.sh \
	imkafka-json-split-valid.sh \
	imkafka-json-split-empty.sh \
	imkafka-json-split-invalid.sh \
	imkafka-json-split-nonarray.sh \
	imkafka-json-split-timestamp.sh \
	sndrcv_kafka.sh \
	sndrcv_kafka_multi_topics.sh

TESTS_KAFKA_YAML = \
	yaml-imkafka-json-split-valid.sh \
	yaml-omkafka-batch-too-large-load.sh \
	yaml-omkafka-batch-too-large-shutdown.sh

TESTS_KAFKA_IMPSTATS = \
	omkafka-batch-too-large.sh

TESTS_KAFKA_IMPSTATS_YAML = \
	yaml-omkafka-batch-too-large.sh

TESTS_KAFKA_VALGRIND = \
	omkafka-vg.sh \
	imkafka-vg.sh

TESTS_OMAZUREEVENTHUBS = \
	omazureeventhubs-basic.sh \
	omazureeventhubs-basic-url.sh \
	omazureeventhubs-list.sh \
	omazureeventhubs-stress.sh \
	omazureeventhubs-interrupt.sh

TESTS_OMAZUREEVENTHUBS_VALGRIND = \
	omazureeventhubs-basic-vg.sh \
	omazureeventhubs-interrupt-vg.sh

TESTS_OMAZUREDCE = \
	omazuredce-offline.sh \
	omazuredce-no-dcr-id.sh \
	omazuredce-default-template.sh \
	omazuredce-bad-template.sh \
	omazuredce-good-template.sh \
	omazuredce-basic.sh \
	omazuredce-compression.sh \
	omazuredce-basic-url.sh \
	omazuredce-batch.sh \
	omazuredce-interrupt.sh \
	omazuredce-timer.sh

TESTS_OMAZUREDCE_VALGRIND = \
	omazuredce-basic-vg.sh

TESTS_OMAZUREDCE_YAML = \
	yaml-omazuredce-compression.sh

TESTS_OMHTTPFS = omhttpfs-exceptions.sh
EXTRA_DIST += $(TESTS_OMHTTPFS) omhttpfs-server.py

TESTS_OMAWSLOGSHLC = \
	omawslogshlc-missing-region.sh \
	omawslogshlc-basic.sh \
	omawslogshlc-batch.sh

TESTS_OMAWSLOGSHLC_IMTCP = \
	omawslogshlc-event-too-large.sh

# The mock is local and needs no AWS account or external service.
TESTS_OMKINESIS = \
	omkinesis-mock.sh \
	omkinesis-endpoint-validation.sh
TESTS_OMKINESIS_YAML = \
	yaml-omkinesis-mock.sh

TESTS_IMDOCKER_MOCK = \
	imdocker-burst.sh \
	imdocker-defaultfacility.sh
TESTS_IMDOCKER_MOCK_YAML = yaml-imdocker-defaultfacility.sh
EXTRA_DIST += $(TESTS_IMDOCKER_MOCK) $(TESTS_IMDOCKER_MOCK_YAML) \
	imdocker-burst-server.py \
	imdocker-facility-server.py

TESTS_IMDOCKER = \
	imdocker-basic.sh \
	imdocker-image-name.sh \
	imdocker-since-deleted-anchor.sh \
	imdocker-long-logline.sh \
	imdocker-long-options.sh \
	imdocker-new-logs-from-start.sh \
	imdocker-multi-line.sh

TESTS_IMDOCKER_VALGRIND = \
	imdocker-basic-vg.sh \
	imdocker-image-name-vg.sh \
	imdocker-long-logline-vg.sh \
	imdocker-new-logs-from-start-vg.sh \
	imdocker-multi-line-vg.sh

TESTS_OMCZMQ = \
	omczmq-sendhwm.sh \
	omczmq-template-teardown.sh

TESTS_OMCZMQ_YAML = \
	yaml-omczmq-template-teardown.sh

TESTS_CZMQ_BOTH = \
	imczmq-frame-limit.sh \
	imczmq-peer-address.sh \
	czmq-curveclient-setup.sh

TESTS_CZMQ_BOTH_YAML = \
	yaml-imczmq-frame-limit.sh \
	yaml-imczmq-peer-address.sh \
	yaml-czmq-curveclient-setup.sh

TESTS_IMCZMQ = \
	imczmq-startup-failure.sh \
	imczmq-topic-too-long.sh

TESTS_IMHTTP = \
	imhttp-post-payload.sh \
	imhttp-post-payload-basic-auth.sh \
	imhttp-post-payload-api-key-auth.sh \
	imhttp-post-payload-auth-header-limits.sh \
	imhttp-post-payload-mixed-auth.sh \
	imhttp-post-payload-query-params.sh \
	imhttp-post-payload-large.sh \
	imhttp-post-payload-content-length-limit.sh \
	imhttp-post-payload-multi.sh \
	imhttp-post-payload-multi-lf.sh \
	imhttp-post-payload-compress.sh \
	imhttp-post-payload-invalid-gzip.sh \
	imhttp-post-payload-compress-size-limit.sh \
	imhttp-post-payload-octet-oversize.sh \
	imhttp-post-payload-framing-error-report-once.sh \
	imhttp-post-payload-basic-auth-challenge.sh \
	imhttp-getrequest-file.sh \
	imhttp-healthcheck.sh \
	imhttp-metrics.sh \
	imhttp-metrics-limit.sh \
	imhttp-healthcheck-api-key-auth.sh \
	imhttp-metrics-api-key-auth.sh \
	imhttp-ratelimit-threads.sh \
	imhttp_ratelimit_name.sh

TESTS_IMHTTP_VALGRIND = \
	imhttp-post-payload-vg.sh \
	imhttp-post-payload-basic-auth-vg.sh \
	imhttp-post-payload-query-params-vg.sh \
	imhttp-post-payload-large-vg.sh \
	imhttp-post-payload-multi-vg.sh \
	imhttp-post-payload-multi-lf-vg.sh \
	imhttp-post-payload-compress-vg.sh \
	imhttp-getrequest-file-vg.sh

TESTS_IMBEATS = \
	imbeats-bind-failure.sh \
	imbeats-accept-error-rearm.sh \
	imbeats-basic.sh \
	imbeats-compressed.sh \
	imbeats-seq-cumulative-two-windows.sh \
	imbeats-seq-cumulative-after-multi-event-window.sh \
	imbeats-seq-restart-per-window.sh \
	imbeats-seq-invalid-in-window.sh \
	imbeats-metadata-collision.sh \
	imbeats-metadata-non-object.sh \
	imbeats-elastic-agent-windows-fixture.sh \
	imbeats-limits.sh \
	imbeats-shutdown-open-session.sh \
	imbeats-maxsessions.sh \
	imbeats-maxsessions-cap-warning.sh \
	imbeats-default-window-size.sh \
	imbeats-maxmessagesize.sh \
	imbeats-session-close-logging.sh \
	imbeats-idle-between-windows.sh \
	imbeats-multiplex-idle-sessions.sh \
	imbeats-submit-timeout.sh \
	imbeats-timeout-queue-wait.sh \
	imbeats-json-trailing-data.sh \
	imbeats-filebeat-docker.sh

TESTS_IMBEATS_OPENSSL = \
	imbeats-tls-listener-rearm.sh

TESTS_IMBEATS_IMPSTATS = \
	imbeats-compressed-window-overflow.sh \
	imbeats-compressed-malformed.sh \
	imbeats-limits-impstats.sh \
	imbeats-resource-budget.sh \
	imbeats-budget-announced-length.sh

TESTS_IMBEATS_IMPSTATS_YAML = \
	yaml-imbeats-budget-announced-length.sh

TESTS_IMBEATS_YAML = \
	yaml-imbeats-basic.sh \
	yaml-imbeats-maxmessagesize.sh \
	yaml-imbeats-default-window-size.sh \
	yaml-imbeats-session-close-logging.sh \
	yaml-imbeats-session-timeouts.sh

TESTS_IMBEATS_ELASTICSEARCH = \
	imbeats-filebeat-omelasticsearch-docker.sh

TESTS_OMRABBITMQ = \
	omrabbitmq_no_params.sh \
	omrabbitmq_params_missing0.sh \
	omrabbitmq_params_missing1.sh \
	omrabbitmq_params_missing2.sh \
	omrabbitmq_params_invalid0.sh \
	omrabbitmq_params_invalid1.sh \
	omrabbitmq_params_invalid2.sh \
	omrabbitmq_params_invalid3.sh \
	omrabbitmq_data_1server.sh \
	omrabbitmq_data_2servers.sh \
	omrabbitmq_error_server0.sh \
	omrabbitmq_error_server1.sh \
	omrabbitmq_error_server2.sh \
	omrabbitmq_error_server3.sh \
	omrabbitmq_json.sh \
	omrabbitmq_raw.sh

TESTS_OMRABBITMQ_VALGRIND = \
	omrabbitmq_data_1server-vg.sh
# needs no Redis server (fake RESP server in Python)
TESTS_IMHIREDIS_FAKESERVER = \
	imhiredis-malformed-replies.sh \
	yaml-imhiredis-malformed-replies.sh

TESTS_IMHIREDIS = \
	imhiredis-stream-readfrom-too-long.sh \
	imhiredis-queue.sh \
	imhiredis-queue-lpop.sh \
	imhiredis-queue-pop-error.sh \
	imhiredis-redis-restart.sh \
	imhiredis-redis-start-after.sh \
	imhiredis-subscribe.sh \
	imhiredis-stream.sh \
	imhiredis-stream-from-beginning.sh \
	imhiredis-stream-consumerGroup-ack.sh \
	imhiredis-stream-consumerGroup-noack.sh \
	imhiredis-stream-consumerGroup-reclaim.sh

TESTS_IMHIREDIS_VALGRIND = \
	imhiredis-queue-vg.sh \
	imhiredis-queue-lpop-vg.sh \
	imhiredis-redis-restart-vg.sh \
	imhiredis-redis-start-after-vg.sh \
	imhiredis-subscribe-vg.sh \
	imhiredis-stream-vg.sh \
	imhiredis-stream-from-beginning-vg.sh \
	imhiredis-stream-consumerGroup-ack-vg.sh \
	imhiredis-stream-consumerGroup-noack-vg.sh \
	imhiredis-stream-consumerGroup-reclaim-vg.sh

TESTS_OMHIREDIS = \
	omhiredis-dynakey.sh \
	omhiredis-publish.sh \
	omhiredis-queue-rpush.sh \
	omhiredis-queue.sh \
	omhiredis-set.sh \
	omhiredis-setex.sh \
	omhiredis-template.sh \
	omhiredis-template-percent.sh \
	omhiredis-withpass.sh \
	omhiredis-wrongpass.sh \
	omhiredis-stream-ack.sh \
	omhiredis-stream-capped.sh \
	omhiredis-stream-del.sh \
	omhiredis-stream-dynack.sh \
	omhiredis-stream-outfield.sh \
	omhiredis-stream.sh

TESTS_OMHIREDIS_VALGRIND = \
	omhiredis-dynakey-vg.sh \
	omhiredis-publish-vg.sh \
	omhiredis-queue-rpush-vg.sh \
	omhiredis-queue-vg.sh \
	omhiredis-set-vg.sh \
	omhiredis-setex-vg.sh \
	omhiredis-template-vg.sh \
	omhiredis-template-percent-vg.sh \
	omhiredis-withpass-vg.sh \
	omhiredis-wrongpass-vg.sh \
	omhiredis-stream-ack-vg.sh \
	omhiredis-stream-capped-vg.sh \
	omhiredis-stream-del-vg.sh \
	omhiredis-stream-dynack-vg.sh \
	omhiredis-stream-outfield-vg.sh \
	omhiredis-stream-vg.sh

TESTS_IMPSTATS = \
	stats-legacy-single-line.sh \
	impstats-hup.sh \
	impstats-overwrite.sh \
	impstats-no-overwrite.sh \
	perctile-invalid-percentile.sh \
	perctile-simple.sh \
	dynstats.sh \
	dynstats_overflow.sh \
	dynstats_reset.sh \
	dynstats_ctr_reset.sh \
	dynstats_nometric.sh \
	no-dynstats-json.sh \
	no-dynstats.sh \
	stats-json.sh \
	stats-json-many-counters.sh \
	yaml-stats-json-many-counters.sh \
	stats-prometheus.sh \
	stats-prometheus-escaping.sh \
	stats-prometheus-help-utf8.sh \
	dynstats-json.sh \
	stats-cee.sh \
	stats-json-es.sh \
	stats-json-es-dupname.sh \
	yaml-stats-json-es-dupname.sh \
	dynstats_reset_without_pstats_reset.sh \
	dynstats_prevent_premature_eviction.sh \
	dynstats-persist.sh \
	dynstats-duplicate-name.sh \
	yaml-dynstats-duplicate-name.sh \
	omfwd-lb-2target-impstats.sh \
	omfwd_fast_imuxsock.sh \
	omfwd_impstats-udp.sh \
	omfwd_impstats-tcp.sh

TESTS_LIBYAML_IMTCP_IMPSTATS_SENDERS = \
	yaml-imtcp-impstats-senders-queue-full.sh

TESTS_LIBYAML_PROPFILT_REGEX = \
	yaml-propfilt-regex-invalid-once.sh

TESTS_LIBYAML_MMEXTERNAL_SETPROP = \
	yaml-mmexternal-set-prop-longer.sh

TESTS_IMPSTATS_IMTCP = stats-prometheus-ctr-destruct.sh
TESTS_IMPSTATS_IMTCP_YAML = yaml-stats-prometheus-ctr-destruct.sh
EXTRA_DIST += $(TESTS_IMPSTATS_IMTCP) $(TESTS_IMPSTATS_IMTCP_YAML)

TESTS_IMPSTATS_YAML = \
	yaml-stats-legacy-single-line.sh \
	yaml-stats-prometheus-help-utf8.sh \
	yaml-perctile-simple.sh

TESTS_SIDECAR_PROMETHEUS = sidecar-prometheus-labels.sh
EXTRA_DIST += $(TESTS_SIDECAR_PROMETHEUS) sidecar-prometheus-labels.py

TESTS_IMPSTATS_PUSH = \
	impstats-push-basic.sh \
	impstats-push-tls-missing-key.sh

TESTS_IMPSTATS_VALGRIND = \
	perctile-simple-vg.sh \
	dynstats-vg.sh \
	dynstats_reset-vg.sh \
	dynstats_overflow-vg.sh \
	dynstats-json-vg.sh \
	stats-json-vg.sh \
	stats-cee-vg.sh \
	dynstats_prevent_premature_eviction-vg.sh \
	dynstats-persist-vg.sh

TESTS_IMPTCP = \
	imptcp-allowed-sender-ok.sh \
	imptcp-allowed-sender-fail.sh \
	imptcp-bind-failure.sh \
	manyptcp.sh \
	imptcp-debug-recv-length.sh \
	imptcp-epoll-add-failure.sh \
	imptcp_framing_regex.sh \
	imptcp_framing_regex-oversize.sh \
	imptcp_framing_regex_maxmsg_overflow.sh \
	imptcp_large.sh \
	imptcp-connection-msg-disabled.sh \
	imptcp-connection-msg-received.sh \
	imptcp-discard-truncated-msg.sh \
	imptcp-discard-truncated-msg-same-session.sh \
	imptcp_addtlframedelim.sh \
	imptcp_conndrop.sh \
	imptcp_no_octet_counted.sh \
	imptcp-framing-error-report-once.sh \
	imptcp-oversize-errorfile-truncate.sh \
	imptcp_multi_line.sh \
	imptcp_spframingfix.sh \
	imptcp_maxsessions.sh \
	imptcp_nonProcessingPoller.sh \
	imptcp_veryLargeOctateCountedMessages.sh \
	imptcp-basic-hup.sh \
	imptcp-maxmessagesize.sh \
	imptcp-maxmessagesize-regex.sh \
	imptcp-NUL.sh \
	imptcp-NUL-rawmsg.sh \
	imptcp-compression-none-pmnull.sh \
	imptcp-compression-none-legacy-single.sh \
	imptcp-stream-compression-auto.sh \
	imptcp-stream-compression-auto-zlib-prefix-plain.sh \
	imptcp-stream-always-zlib-expansion-guard.sh \
	imptcp-stream-always-zlib-per-receive-guard.sh \
	imptcp-stream-always-zlib-within-limits.sh \
	imptcp-stream-auto-z-prefix.sh \
	imptcp-stream-auto-legacy-single.sh \
	rscript_random.sh \
	rscript_hash32.sh \
	rscript_hash64.sh \
	rscript_replace.sh \
	omfile-sizelimitcmd-many.sh \
	omfile-outchannel-many.sh

TESTS_IMPTCP_STREAM_ALWAYS = \
	imptcp-stream-always-basic.sh \
	imptcp-stream-always-flushoff.sh \
	imptcp-stream-always-corrupt.sh \
	imptcp-stream-always-truncated.sh \
	imptcp-stream-always-z-prefix.sh

TESTS_IMPTCP_STREAM_ALWAYS_IMPSTATS = \
	imptcp-stream-always-impstats.sh

TESTS_IMPTCP_YAML = \
	yaml-imptcp-stream-always-zlib-limits.sh \
	yaml-imptcp-maxmessagesize.sh

TESTS_IMPTCP_VALGRIND = \
	imptcp-octet-framing-too-long-vg.sh \
	imptcp_conndrop-vg.sh

TESTS_IMPTCP_FMHASH_VALGRIND = \
	rscript_hash32-vg.sh \
	rscript_hash64-vg.sh

TESTS_IMPTCP_FMUNFLATTEN = \
	rscript_unflatten_arg1_unsuitable.sh \
	rscript_unflatten_arg2_invalid.sh \
	rscript_unflatten_conflict1.sh \
	rscript_unflatten_conflict2.sh \
	rscript_unflatten_conflict3.sh \
	rscript_unflatten_key_truncated.sh \
	rscript_unflatten_non_object.sh \
	rscript_unflatten_object.sh \
	rscript_unflatten_object_exclamation.sh

TESTS_IMPTCP_FMUNFLATTEN_VALGRIND = \
	rscript_unflatten_arg1_unsuitable-vg.sh \
	rscript_unflatten_arg2_invalid-vg.sh \
	rscript_unflatten_conflict1-vg.sh \
	rscript_unflatten_conflict2-vg.sh \
	rscript_unflatten_conflict3-vg.sh \
	rscript_unflatten_key_truncated-vg.sh \
	rscript_unflatten_non_object-vg.sh \
	rscript_unflatten_object-vg.sh \
	rscript_unflatten_object_exclamation-vg.sh

TESTS_IMPTCP_FFAUP = \
	rscript_faup_all.sh \
	rscript_faup_all_2.sh \
	rscript_faup_all_empty.sh \
	rscript_faup_scheme.sh \
	rscript_faup_credential.sh \
	rscript_faup_subdomain.sh \
	rscript_faup_domain.sh \
	rscript_faup_domain_without_tld.sh \
	rscript_faup_host.sh \
	rscript_faup_tld.sh \
	rscript_faup_port.sh \
	rscript_faup_resource_path.sh \
	rscript_faup_query_string.sh \
	rscript_faup_fragment.sh \
	rscript_faup_mozilla_tld.sh

TESTS_IMPTCP_FFAUP_VALGRIND = \
	rscript_faup_all_vg.sh \
	rscript_faup_all_2_vg.sh \
	rscript_faup_all_empty_vg.sh \
	rscript_faup_scheme_vg.sh \
	rscript_faup_credential_vg.sh \
	rscript_faup_subdomain_vg.sh \
	rscript_faup_domain_vg.sh \
	rscript_faup_domain_without_tld_vg.sh \
	rscript_faup_host_vg.sh \
	rscript_faup_tld_vg.sh \
	rscript_faup_port_vg.sh \
	rscript_faup_resource_path_vg.sh \
	rscript_faup_query_string_vg.sh \
	rscript_faup_fragment_vg.sh \
	rscript_faup_mozilla_tld_vg.sh

TESTS_FMPCRE = \
	ffmpcre-basic.sh

TESTS_MMPSTRUCDATA = \
	mmpstrucdata.sh \
	mmpstrucdata-escaping.sh \
	mmpstrucdata-case.sh \
	mmpstrucdata-container-null.sh \
	mmpstrucdata-large-sd.sh \
	mmpstrucdata-max-sd-size.sh \
	mmpstrucdata-rfc3164-skip.sh \
	yaml-mmpstrucdata-container-null.sh

TESTS_MMPSTRUCDATA_VALGRIND = \
	mmpstrucdata-vg.sh \
	mmpstrucdata-invalid-vg.sh

TESTS_MMRFC5424ADDHMAC = \
	mmrfc5424addhmac-long-sdid.sh

TESTS_MMRM1STSPACE = \
	mmrm1stspace-basic.sh

TESTS_PMNULL = \
	pmnull-basic.sh \
	pmnull-withparams.sh

TESTS_PMNULL_YAML = \
	yaml-pmnull-basic.sh

TESTS_PMNULL_VALGRIND = \
	pmnull-basic-vg.sh

TESTS_PMNULL_YAML_VALGRIND = \
	yaml-pmnull-basic-vg.sh

TESTS_OMSTDOUT = \
	omstdout-basic.sh \
	omstdout-empty-template.sh

TESTS_LIBYAML_IMTCP = \
	config-translate-rs-roundtrip.sh \
	config-translate-yaml-roundtrip.sh \
	yaml-queue-mutex-contention-stats.sh \
	yaml-include-recursion.sh

TESTS_LIBYAML_IMTCP_OSSL = \
	yaml-tls-permittedpeer-invalid.sh \
	yaml-imtcp-tls-ossl-errqueue-isolation.sh \
	yaml-imtcp-tls-ossl-crl-revoked-intermediate.sh \
	yaml-sndrcv_tls_ossl_intermediate_ca_chain.sh \
	yaml-imtcp-tls-ossl-prioritize-san-reject-cn.sh

TESTS_LIBYAML_IMTCP_GNUTLS = \
	yaml-sndrcv_tls_gtls_certless_verifydepth.sh \
	yaml-imtcp-tls-gtls-cn-attribute.sh \
	yaml-imtcp-tls-gtls-permitexpired-unknown-ca.sh \
	yaml-imtcp-tls-gtls-prioritize-san-types.sh

TESTS_LIBYAML_IMTCP_MBEDTLS = \
	yaml-imtcp-tls-mbedtls-depth-expiry.sh \
	yaml-mbedtls-unsupported-options.sh

TESTS_LIBYAML_OSSL = \
	yaml-omfwd-tls-ossl-pkcs11-module-defaults.sh

TESTS_LIBYAML_IMHIREDIS = \
	yaml-imhiredis-queue-pop-error.sh \
	yaml-imhiredis-default-server-port-yamlonly.sh

TESTS_LIBYAML_IMHTTP = \
	yaml-imhttp-apikeyfile.sh \
	yaml-imhttp-metrics-apikeyfile.sh

TESTS_LIBYAML_OMSTDOUT = \
	config-translate-legacy-warning.sh

TESTS_PMNORMALIZE = \
	pmnormalize-basic.sh \
	pmnormalize-invld-rulebase.sh \
	pmnormalize-rule.sh \
	pmnormalize-rule_and_rulebase.sh \
	pmnormalize-neither_rule_rulebase.sh \
	pmnormalize-rule_invld-data.sh

TESTS_PMNORMALIZE_DEBUG = \
	pmnormalize-debug.sh

TESTS_PMNORMALIZE_YAML = \
	yaml-pmnormalize-debug.sh

TESTS_PMNORMALIZE_VALGRIND = \
	pmnormalize-basic-vg.sh \
	pmnormalize-invld-rulebase-vg.sh \
	pmnormalize-rule-vg.sh \
	pmnormalize-rule_and_rulebase-vg.sh \
	pmnormalize-neither_rule_rulebase-vg.sh \
	pmnormalize-rule_invld-data-vg.sh

TESTS_MMNORMALIZE = \
        msgvar-concurrency-array.sh \
        msgvar-concurrency-array-event.tags.sh \
        mmexternal-mmnormalize-json-tree.sh \
        mmnormalize-hup-reload.sh \
        mmnormalize_rule_from_string.sh \
        mmnormalize_rule_from_array.sh \
        mmnormalize_parsesuccess.sh

TESTS_MMNORMALIZE_DEBUG = \
	mmnormalize-debug.sh

TESTS_MMNORMALIZE_YAML = \
	yaml-mmnormalize-debug.sh

TESTS_MMNORMALIZE_TURBO = \
	mmnormalize-turbo-message-lifecycle.sh \
	mmnormalize-turbo-json-discard.sh \
	mmnormalize-turbo-json-nested.sh \
	mmnormalize-turbo-hup-tsan.sh \
	mmnormalize-turbo-msgdup-share.sh \
	mmnormalize-turbo-shared-getter-tsan.sh \
	mmnormalize-turbo-shared-set-tsan.sh \
	mmnormalize-turbo-exists.sh \
	mmnormalize-turbo-jsonmesg.sh \
	mmnormalize-turbo-unset.sh \
	mmnormalize-turbo-reset.sh \
	mmnormalize-turbo-second-normalize.sh \
	mmnormalize-turbo-subtree-template.sh \
	mmnormalize-turbo-segdisk-lifecycle.sh

TESTS_MMNORMALIZE_TURBO_OMRULESET = \
	mmnormalize-turbo-msgdup-concurrent-tsan.sh

TESTS_MMNORMALIZE_TURBO_IMPSTATS = \
	mmnormalize-turbo-truncated-stat.sh

TESTS_MMNORMALIZE_TURBO_YAML = \
	yaml-mmnormalize-turbo.sh

TESTS_MMNORMALIZE_VALGRIND = \
	mmnormalize_parsesuccess-vg.sh

TESTS_MMNORMALIZE_IMPTCP = \
	mmnormalize_regex_defaulted.sh \
	mmnormalize_regex_disabled.sh \
	mmnormalize_variable.sh \
	mmnormalize_tokenized.sh

TESTS_MMNORMALIZE_REGEX = \
	mmnormalize_regex.sh

TESTS_MMLEEFPARSE_DELIMITER = mmleefparse-delimiter-backslash.sh \
	mmleefparse-maxfields.sh
TESTS_MMLEEFPARSE_DELIMITER_YAML = yaml-mmleefparse-delimiter-backslash.sh \
	yaml-mmleefparse-maxfields.sh
EXTRA_DIST += $(TESTS_MMLEEFPARSE_DELIMITER) $(TESTS_MMLEEFPARSE_DELIMITER_YAML)

TESTS_MMLEEFPARSE = \
	mmleefparse-field-limit.sh \
	mmleefparse_basic.sh

TESTS_MMJSONPARSE_PART1 = \
	mmjsonparse_qradar.sh \
        mmjsonparse-w-o-cookie.sh \
        mmjsonparse-w-o-cookie-multi-spaces.sh \
        mmjsonparse-find-json-basic.sh \
        mmjsonparse-find-json-budget.sh \
        mmjsonparse-find-json-trailing.sh \
        mmjsonparse-find-json-scan-limit.sh \
        mmjsonparse-find-json-invalid.sh \
        mmjsonparse-find-json-invalid-mode.sh \
        mmjsonparse-find-json-conflict.sh \
        mmjsonparse-find-json-parser-validation.sh \
	json-array-index-forms.sh

TESTS_MMJSONPARSE_PART1_YAML = yaml-mmjsonparse-find-json-budget.sh

TESTS_MMJSONPARSE_IMPSTATS = \
	mmjsonparse-invalid-containerName.sh \
	wtpShutdownAll-assertionFailure.sh

TESTS_MMJSONPARSE_IMTCP_IMPSTATS = mmjsonparse-find-json-scan-stats.sh
TESTS_MMJSONPARSE_IMTCP_IMPSTATS_YAML = yaml-mmjsonparse-find-json-scan-stats-yamlonly.sh

TESTS_MMJSONPARSE_IMPTCP = \
	mmjsonparse_simple.sh \
	imptcp-oversize-message-display.sh \
	imptcp-msg-truncation-on-number.sh \
	imptcp-msg-truncation-on-number2.sh \
	imtcp-netns.sh \
	imptcp-maxFrameSize-parameter.sh \
	mmjsonparse_cim.sh \
	mmjsonparse_cim2.sh \
	mmjsonparse_localvar.sh \
	json_array_subscripting.sh \
	json_array_looping.sh \
	json_object_looping.sh \
	json_nonarray_looping.sh

TESTS_MMJSONPARSE_VALGRIND = \
	mmjsonparse_extra_data-vg.sh \
	mmjsonparse-find-json-conflict-vg.sh \
	json_null_array-vg.sh \
	json_object_looping-vg.sh \
	json_array_looping-vg.sh \
	json_object_suicide_in_loop-vg.sh \
	json_null-vg.sh

TESTS_MMJSONPARSE_IMFILE = \
	mmjsonparse-deepcopy-many-keys.sh

TESTS_MMJSONPARSE_PART2 = \
	stop_when_array_has_element.sh \
	json_null_array.sh \
	json_null_array_last.sh \
	yaml-json_null_array_last.sh \
	json_null.sh \
        json_var_cmpr.sh \
        json_var_case.sh

TESTS_MMJSONTRANSFORM = \
        mmjsontransform-invalid-input.sh \
        mmjsontransform-parsesuccess.sh \
        mmjsontransform-reportfailures.sh \
        mmjsontransform-output-global.sh

TESTS_MMJSONTRANSFORM_YAML = \
        yaml-mmjsontransform-reportfailures.sh \
        yaml-mmjsontransform-output.sh

TESTS_MMJSONTRANSFORM_IMTCP = \
        mmjsontransform-basic.sh \
        mmjsontransform-output-tree.sh \
        mmjsontransform-output-parent.sh

TESTS_MMJSONTRANSFORM_LIBYAML = \
        mmjsontransform-policy-basic.sh

TESTS_MMJSONTRANSFORM_WATCH = \
        mmjsontransform-policy-watch.sh \
        mmjsontransform-policy-watch-invalid.sh \
        yaml-mmjsontransform-policywatch.sh

TESTS_MMJSONTRANSFORM_MMJSONPARSE = \
	data_pipeline-qradar.sh

TESTS_MMDBLOOKUP = \
    mmdb-open-missing.sh \
    mmdb.sh \
    mmdb-space.sh \
    mmdb-container.sh \
    mmdb-container-empty.sh \
    mmdb-compound.sh \
    mmdb-multilevel.sh \
    mmdb-key-forms.sh \
    mmdb-workers-tsan.sh

TESTS_MMDBLOOKUP_VALGRIND = \
    mmdb-open-missing-vg.sh \
    mmdb-vg.sh \
    mmdb-multilevel-vg.sh \
    mmdb-key-forms-vg.sh

TESTS_GNUTLS = \
	gtls-absolute-module-path.sh \
	imtcp-tls-basic.sh \
	tcpflood-gtls-priority-invalid.sh \
	imtcp-tls-input-basic.sh \
	imtcp-tls-input-2certs.sh \
	imtcp-tls-basic-verifydepth.sh \
	imtcp-tls-gtls-revocationcheck-error.sh \
	imtcp_conndrop_tls.sh \
	imtcp-tls-gibberish.sh \
	sndrcv_tls_anon_rebind.sh \
	sndrcv_tls_anon_hostname.sh \
	sndrcv_tls_anon_ipv4.sh \
	sndrcv_tls_anon_ipv6.sh \
	sndrcv_tls_certless_clientonly.sh \
	sndrcv_tls_gtls_servercert_gtls_clientanon.sh \
	sndrcv_tls_gtls_servercert_gtls_clientanon_legacy.sh \
	sndrcv_tls_gtls_serveranon_gtls_clientanon.sh \
	sndrcv_tls_priorityString.sh \
	sndrcv_tls_certvalid.sh \
	sndrcv_tls_certvalid_action_level.sh \
	sndrcv_tls_certvalid_expired.sh \
	sndrcv_tls_certvalid_expired_defaultmode.sh \
	sndrcv_tls_certvalid_revoked.sh \
	imtcp-tls-gtls-crl.sh \
	sndrcv_tls_client_missing_cert.sh \
	imtcp-tls-no-lstn-startup.sh \
	imtcp-tls-gtls-x509fingerprint-invld.sh \
	imtcp-tls-gtls-x509fingerprint.sh \
	imtcp-tls-gtls-x509name-invld.sh \
	imtcp-tls-gtls-x509name-nul-san.sh \
	imtcp-tls-gtls-cn-attribute.sh \
	imtcp-tls-gtls-x509name.sh \
	imtcp-tls-gtls-x509name-legacy.sh \
	omfwd-tls-gtls-no-sni.sh \
	omfwd-tls-gtls-auto-sni.sh \
	omfwd-tls-gtls-configured-sni.sh \
	sndrcv_tls_gtls_native_pq_group.sh \
	imtcp-drvr-in-input-basic.sh \
	imtcp-multi-drvr-basic.sh \
	imtcp-multi-drvr-basic-parallel.sh

TESTS_GNUTLS_IMTCP = \
	sndrcv_tls_gtls_certless_verifydepth.sh \
	imtcp-tls-gtls-certinfo-long-names.sh \
	imtcp-tls-gtls-permitexpired-unknown-ca.sh \
	imtcp-tls-gtls-prioritize-san-types.sh

TESTS_GNUTLS_IMTCP_VALGRIND = \
	imtcp-tls-gtls-certinfo-long-names-vg.sh

TESTS_GNUTLS_VALGRIND = \
	imtcp-tls-basic-vg.sh \
	imtcp_conndrop_tls-vg.sh \
	manytcp-too-few-tls-vg.sh

TESTS_GNUTLS_OPENSSL = \
	omfwd-tls-gtls-module-files-mtls.sh \
	omfwd-tls-gtls-module-pkcs11-defaults-isolation.sh \
	imtcp-multi-drvr-basic-ptcp_gtls_ossl.sh

TESTS_IMTCP_MBEDTLS = \
	imtcp-tls-mbedtls-authorized-peers.sh \
	imtcp-tls-mbedtls-depth-expiry.sh \
	mbedtls-unsupported-options.sh \
	sndrcv_mbedtls_plain_credentials.sh

TESTS_MBEDTLS = \
	imtcp-multi-drvr-basic-ptcp_gtls_mbedtls.sh \
	imtcp-tls-mbedtls-basic.sh \
	imtcp-tls-mbedtls-basic-verifydepth.sh \
	imtcp-tls-mbedtls-error-ca.sh \
	imtcp-tls-mbedtls-error-cert.sh \
	imtcp-tls-mbedtls-error-key2.sh \
	imtcp-tls-mbedtls-error-key.sh \
	imtcp-tls-mbedtls-input-basic.sh \
	imtcp-tls-mbedtls-x509invalid.sh \
	imtcp-tls-mbedtls-x509name_invalid.sh \
	imtcp-tls-mbedtls-x509name.sh \
	imtcp-tls-mbedtls-x509valid.sh \
	imtcp-tls-mbedtls-x509fingerprint-invld.sh \
	imtcp-tls-mbedtls-x509fingerprint.sh \
	imtcp-tls-mbedtls-x509name-multi-wildcard.sh \
	sndrcv_tls_certless_clientonly_mbedtls.sh \
	sndrcv_tls_gtls_serveranon_mbedtls_clientanon.sh \
	sndrcv_tls_gtls_servercert_mbedtls_clientanon.sh \
	sndrcv_tls_mbedtls_certvalid_action_level.sh \
	sndrcv_tls_mbedtls_certvalid_expired.sh \
	sndrcv_tls_mbedtls_certvalid_revoked.sh \
	sndrcv_tls_mbedtls_certvalid.sh \
	sndrcv_tls_mbedtls_servercert_clientcert.sh \
	sndrcv_tls_mbedtls_servercert_mbedtls_clientanon.sh \
	sndrcv_tls_servercert_mbedtls_clientanon.sh \
	sndrcv_tls_mbedtls_certvalid_expired_autrzd.sh \
	sndrcv_tls_mbedtls_gnutlspriorityString_no_suite_in_common.sh \
	sndrcv_tls_mbedtls_gnutlspriorityString_suite_in_common.sh \
	sndrcv_tls_servercert_bad_eku_chk_mbedtls_clientanon.sh \
	sndrcv_tls_servercert_bad_eku_no_chk_mbedtls_clientanon.sh

TESTS_MBEDTLS_VALGRIND = \
	imtcp-tls-mbedtls-basic-vg.sh \
	imtcp-tls-mbedtls-basic-brokenhandshake-vg.sh

# ossl driver tests that receive their messages through imtcp
TESTS_OSSL_IMTCP = \
	imtcp-tls-ossl-crl-revoked-intermediate.sh

TESTS_OSSL = \
	imtcp-tls-ossl-input-2certs.sh \
	imtcp-tls-ossl-basic-verifydepth.sh \
	imtcp-tls-ossl-revocationcheck-off.sh \
	imtcp-tls-ossl-invalid-verifydepth.sh \
	sndrcv_tls_ossl_certvalid.sh \
	sndrcv_tls_ossl_certvalid_action_level.sh \
	sndrcv_tls_ossl_certvalid_tlscommand.sh \
	sndrcv_tls_ossl_certvalid_ciphers.sh \
	sndrcv_tls_ossl_intermediate_ca_chain.sh \
	imtcp-tls-ossl-x509valid.sh \
	imtcp-tls-ossl-x509name.sh \
	imtcp-tls-ossl-prioritize-san-cn-fallback.sh \
	imtcp-tls-ossl-prioritize-san-reject-cn.sh \
	imtcp-tls-ossl-manycon.sh \
	imtcp-tls-ossl-manycon-wildcard.sh \
	tls-permittedpeer-invalid.sh \
	imtcp-permittedpeer-invalid-input.sh \
	imtcp-tls-ossl-x509name-wildcard.sh \
	imtcp-tls-ossl-x509name-wildcard-invld.sh \
	imtcp-tls-ossl-x509name-wildcard-dn.sh \
	imtcp-tls-ossl-x509name-wildcard-dn-prioritizesan.sh \
	imtcp-tls-ossl-x509fingerprint.sh \
	imtcp-tls-ossl-error-ca.sh \
	imtcp-tls-ossl-error-cert.sh \
	imtcp-tls-ossl-error-key.sh

TESTS_OSSL_OPENSSL = \
	imtcp-tls-ossl-crl.sh \
	imtcp-tls-ossl-basic.sh \
	imtcp-tls-ossl-basic-stress.sh \
	imtcp-tls-ossl-input-basic.sh \
	imtcp-tls-ossl-basic-tlscommands.sh \
	imtcp-tls-ossl-error-key2.sh \
	imtcp-tls-ossl-errqueue-isolation.sh \
	omfwd-tls-ossl-pkcs11-error-ca.sh \
	omfwd-tls-ossl-pkcs11-error-cert.sh \
	omfwd-tls-ossl-pkcs11-error-key.sh \
	sndrcv_tls_ossl_native_pq_group.sh \
	sndrcv_tls_ossl_anon_ipv4.sh \
	sndrcv_tls_ossl_anon_ipv6.sh \
	sndrcv_tls_ossl_anon_rebind.sh \
	sndrcv_tls_ossl_anon_ciphers.sh \
	sndrcv_tls_ossl_serveranon_ossl_clientanon.sh \
	sndrcv_tls_ossl_servercert_ossl_clientanon.sh \
	sndrcv_tls_ossl_certvalid_expired.sh \
	sndrcv_tls_ossl_certvalid_revoked.sh

TESTS_OSSL_OPENSSL_VALGRIND = \
	omfwd-tls-ossl-files-mtls-vg.sh \
	omfwd-tls-ossl-pkcs11-ca-mtls-ecdsa-sigalgs-vg.sh \
	omfwd-tls-ossl-pkcs11-ca-mtls-sigalgs-negative-vg.sh \
	omfwd-tls-ossl-pkcs11-ca-mtls-sigalgs-vg.sh \
	omfwd-tls-ossl-pkcs11-cert-mtls-ecdsa-sigalgs-vg.sh \
	omfwd-tls-ossl-pkcs11-cert-mtls-sigalgs-negative-vg.sh \
	omfwd-tls-ossl-pkcs11-cert-mtls-sigalgs-vg.sh \
	omfwd-tls-ossl-pkcs11-error-ca-vg.sh \
	omfwd-tls-ossl-pkcs11-error-cert-vg.sh \
	omfwd-tls-ossl-pkcs11-error-key-vg.sh \
	omfwd-tls-ossl-pkcs11-key-mtls-ecdsa-sigalgs-vg.sh \
	omfwd-tls-ossl-pkcs11-key-mtls-vg.sh \
	omfwd-tls-ossl-pkcs11-key-mtls-sigalgs-negative-vg.sh \
	omfwd-tls-ossl-pkcs11-key-mtls-sigalgs-vg.sh \
	omfwd-tls-ossl-pkcs11-mtls-ecdsa-sigalgs-vg.sh \
	omfwd-tls-ossl-pkcs11-mtls-sigalgs-negative-vg.sh \
	omfwd-tls-ossl-pkcs11-mtls-sigalgs-vg.sh \
	omfwd-tls-ossl-pkcs11-module-mtls-vg.sh \
	omfwd-tls-ossl-pkcs11-module-precedence-vg.sh \
	omfwd-tls-ossl-pkcs11-mtls-vg.sh \
	omfwd-tls-ossl-pkcs11-recover-mtls-vg.sh \
	imtcp-tls-ossl-basic-vg.sh \
	imtcp-tls-ossl-basic-brokenhandshake-vg.sh

# OpenSSL only: the wolfSSL compatibility layer retries SSL_write in place.
TESTS_OSSL_OPENSSL_OMFWD_HASH = \
	omfwd-hash-tls-retry.sh \
	omfwd-hash-tls-retry-midbatch.sh \
	omfwd-hash-tls-retry-exhausted.sh \
	omfwd-hash-tls-retry-oversize.sh \
	omfwd-hash-tls-retry-oversize-exhausted.sh \
	omfwd-hash-tls-retry-partial.sh \
	omfwd-hash-tls-retry-oversize-partial.sh

TESTS_OSSL_OPENSSL_SNI = \
	omfwd-tls-ossl-files-mtls.sh \
	omfwd-tls-ossl-pkcs11-ca-mtls-ecdsa-sigalgs.sh \
	omfwd-tls-ossl-pkcs11-ca-mtls-sigalgs-negative.sh \
	omfwd-tls-ossl-pkcs11-ca-mtls-sigalgs.sh \
	omfwd-tls-ossl-pkcs11-cert-mtls-ecdsa-sigalgs.sh \
	omfwd-tls-ossl-pkcs11-cert-mtls-sigalgs-negative.sh \
	omfwd-tls-ossl-pkcs11-cert-mtls-sigalgs.sh \
	omfwd-tls-ossl-pkcs11-key-mtls-ecdsa-sigalgs.sh \
	omfwd-tls-ossl-pkcs11-key-mtls.sh \
	omfwd-tls-ossl-pkcs11-key-mtls-sigalgs-negative.sh \
	omfwd-tls-ossl-pkcs11-key-mtls-sigalgs.sh \
	omfwd-tls-ossl-pkcs11-module-mtls.sh \
	omfwd-tls-ossl-pkcs11-module-precedence.sh \
	omfwd-tls-ossl-pkcs11-mtls-ecdsa-sigalgs.sh \
	omfwd-tls-ossl-pkcs11-mtls.sh \
	omfwd-tls-ossl-pkcs11-mtls-sigalgs-negative.sh \
	omfwd-tls-ossl-pkcs11-mtls-sigalgs.sh \
	omfwd-tls-ossl-pkcs11-recover-mtls.sh \
	omfwd-tls-ossl-no-sni.sh \
	omfwd-tls-ossl-auto-sni.sh \
	omfwd-tls-ossl-configured-sni.sh

TESTS_OSSL_WOLFSSL = \
	imtcp-tls-ossl-wolfssl-crl-der.sh

TESTS_GNUTLS_OPENSSL_INTEROP = \
	sndrcv_tls_ossl_servercert_gtls_clientanon.sh \
	sndrcv_tls_ossl_serveranon_gtls_clientanon.sh \
	sndrcv_tls_gtls_servercert_ossl_clientanon.sh \
	sndrcv_tls_gtls_serveranon_ossl_clientanon.sh

TESTS_OMUXSOCK = \
	uxsock_simple.sh \
	 uxsock_simple_abstract.sh \
	 uxsock_action_isolation.sh \
	 uxsock_multiple.sh \
	 uxsock_multiple_netns.sh

TESTS_OMUXSOCK_VALGRIND = \
	uxsock_simple_abstract-vg.sh \
	 uxsock_multiple-vg.sh \
	 uxsock_multiple_netns-vg.sh

TESTS_RELP = \
	sndrcv_relp.sh \
	 sndrcv_relp_rebind.sh \
	 omrelp_errmsg_no_connect.sh \
	 omrelp-shutdown-partial-session.sh \
	 imrelp-basic.sh \
	 imrelp-basic-oldstyle.sh \
	 imrelp-basic-hup.sh \
	 imrelp-manyconn.sh \
	 imrelp-maxDataSize-error.sh \
	 imrelp-maxDataSize-range.sh \
	 imrelp-long-msg.sh \
	 imrelp-oversizeMode-truncate.sh \
	 imrelp-oversizeMode-accept.sh \
	 imrelp-invld-tlslib.sh \
	 imrelp-bigmessage.sh \
	 imrelp_ratelimit_name.sh \
	 omrelp-invld-tlslib.sh \
	 relp-tls-authmode-unset.sh \
	 sndrcv_relp_dflt_pt.sh \
	 glbl-oversizeMsg-log.sh \
	 glbl-oversizeMsg-truncate.sh \
	 glbl-oversizeMsg-split.sh

TESTS_RELP_YAML = \
	imrelp-persource-ratelimit-policy.sh \
	 yaml-imrelp-maxDataSize-range.sh \
	 yaml-relp-tls-authmode-unset.sh

TESTS_RELP_OPENSSL = \
	 omrelp-tls-ossl-authfail-no-cacert.sh \
	 omrelp-tls-ossl-authfail-suspend.sh

TESTS_RELP_GNUTLS = \
         sndrcv_relp_tls.sh \
         sndrcv_relp_tls_certvalid.sh \
	 sndrcv_tls_certvalid_action_level.sh \
         sndrcv_relp_tls_prio.sh \
	 sndrcv_relp_tls_chainedcert.sh \
         relp_tls_certificate_not_found.sh \
	 omrelp_wrong_authmode.sh \
	 imrelp-tls.sh \
	 imrelp-tls-randconn-drop.sh \
	 imrelp-tls-chainedcert.sh \
	 imrelp-tls-mixed-chainedcert.sh \
	 imrelp-tls-mixed-chainedcert2.sh

TESTS_RELP_GNUTLS_CFG = \
	 imrelp-tls-cfgcmd.sh \
	 sndrcv_relp_tls-cfgcmd.sh

TESTS_RELP_VALGRIND = \
	 imrelp-basic-vg.sh \
	 imrelp-sessionbreak-vg.sh \
	 imrelp-manyconn-vg.sh \
	 sndrcv_relp-vg-rcvr.sh \
	 sndrcv_relp-vg-sender.sh

TESTS_IMDTLS = \
	imdtls-basic.sh \
	imdtls-basic-tlscommands.sh \
	imdtls-basic-timeout.sh \
	imdtls-nonblocking-handshake.sh \
	imdtls-nonblocking-read.sh \
	imdtls-error-cert.sh \
	imdtls-permittedpeer-reject.sh \
	imdtls-permittedpeer-late-handshake.sh \
	imdtls-sessionbreak.sh \
	imdtls-close-notify-trailing.sh \
	imdtls-errqueue-isolation.sh

TESTS_IMDTLS_YAML = \
	yaml-imdtls-errqueue-isolation.sh \
	yaml-imdtls-permittedpeer-late-handshake.sh

TESTS_IMDTLS_VALGRIND = \
	imdtls-basic-vg.sh \
	imdtls-sessionbreak-vg.sh \
	imdtls-permittedpeer-reject-vg.sh

TESTS_IMDTLS_OMDTLS = \
	omdtls-server-identity.sh \
	omdtls-handshake-timeout.sh \
	dtls-authmode-unsupported.sh \
	sndrcv_dtls_certvalid.sh \
	sndrcv_dtls_anon_ciphers.sh \
	sndrcv_dtls_certvalid_ciphers.sh \
	sndrcv_dtls_certvalid_permitted.sh \
	sndrcv_dtls_certvalid_missing.sh \
	sndrcv_dtls_anon_ciphers.sh

TESTS_IMDTLS_OMDTLS_YAML = omdtls-server-identity.py \
	yaml-omdtls-server-identity.sh \
	yaml-dtls-authmode-unsupported.sh \
	yaml-omdtls-handshake-timeout.sh \
	testsuites/yaml-omdtls-server-identity.yaml

TESTS_IMDTLS_OMDTLS_VALGRIND = \
	sndrcv_dtls_certvalid-vg.sh

TESTS_OMUDPSPOOF = \
	omudpspoof_errmsg_no_params.sh \
	omudpspoof-mtu-range.sh \
	sndrcv_omudpspoof.sh \
	sndrcv_omudpspoof-bigmsg.sh \
	sndrcv_omudpspoof_nonstdpt.sh

TESTS_OMUDPSPOOF_IMTCP = \
	omudpspoof-fragment-send-failure.sh \
	omudpspoof-invalid-source.sh

TESTS_OMRULESET = \
	omruleset.sh \
	omruleset-queue.sh

TESTS_PMDB2DIAG = \
	pmdb2diag_parse.sh \
	pmdb2diag_malformed_tail.sh

TESTS_PMDB2DIAG_IMTCP = \
	pmdb2diag_tzoff_range.sh

TESTS_PMDB2DIAG_IMTCP_LIBYAML = \
	yaml-pmdb2diag_tzoff_range.sh

TESTS_PMDB2DIAG_MMANON = \
	pmdb2diag-mmanon-msgoffset.sh

TESTS_PMCISCOIOS = \
	pmciscoios_truncated_input.sh

TESTS_PMSNARE = \
	pmsnare-default.sh \
	pmsnare-default-udp.sh \
	pmsnare-ccoff.sh \
	pmsnare-ccoff-udp.sh \
	pmsnare-ccdefault.sh \
	pmsnare-ccdefault-udp.sh \
	pmsnare-cccstyle.sh \
	pmsnare-cccstyle-udp.sh \
	pmsnare-ccbackslash.sh \
	pmsnare-ccbackslash-udp.sh \
	pmsnare_malformed_tag_tail.sh \
	pmsnare-modoverride.sh \
	pmsnare-modoverride-udp.sh

TESTS_PMLASTMSG = \
	pmlastmsg.sh \
	pmlastmsg-udp.sh

TESTS_IMFILE_EXTENDED = \
	imfile-basic-2GB-file.sh \
	imfile-truncate-2GB-file.sh

TESTS_IMFILE = \
	imfile-basic.sh \
	imfile-debug-read-print.sh \
	imfile-queue-fulldelay.sh \
	imfile-nul-byte-template-options.sh \
	imfile-basic-legacy.sh \
	imfile-delay-message.sh \
	imfile-discard-truncated-line.sh \
	imfile-truncate-line.sh \
	imfile-file-not-found-error.sh \
	imfile-fileNotFoundError-parameter.sh \
	imfile-error-not-repeated.sh \
	imfile-truncate.sh \
	imfile-truncate-state-past-eof.sh \
	imfile-truncate-state-past-eof-off.sh \
	imfile-truncate-state-past-eof-fstat-error.sh \
	imfile-truncate-multiple.sh \
	imfile-readmode2.sh \
	imfile-readmode2-polling.sh \
	imfile-readmode2-with-persists-data-during-stop.sh \
	imfile-readmode2-with-persists.sh \
	imfile-endregex.sh \
	imfile-endregex-save-lf.sh \
	imfile-endregex-save-lf-persist.sh \
	imfile-endregex-timeout-none-polling.sh \
	imfile-endregex-timeout-polling.sh \
	imfile-endregex-timeout.sh \
	imfile-endregex-timeout-none.sh \
	imfile-endregex-timeout-with-shutdown.sh \
	imfile-endregex-timeout-with-shutdown-polling.sh \
	imfile-endmsg.regex.sh \
	imfile-escapelf.replacement.sh \
	imfile-readmode2-empty-replacement.sh \
	imfile-escapelf.replacement-empty.sh \
	imfile-readmode1.sh \
	imfile-endregex-oversize.sh \
	imfile-endregex-oversize-persist.sh \
	imfile-trimlineoverbytes.sh \
	imfile-statefile-no-file_id.sh \
	imfile-statefile-no-file_id-TO-file_id.sh \
	imfile-statefile-directory.sh \
	imfile-metadata-line-number.sh \
	imfile-no-monitor-config-check.sh \
	imfile-bad-state-file.sh \
	imfile-statefile-delete.sh \
	imfile-statefile-no-delete.sh \
	imfile-persist-state-1.sh \
	imfile-freshStartTail1.sh \
	imfile-freshStartTail2.sh \
	imfile-freshStartTail3.sh \
	imfile-wildcards.sh \
	imfile-wildcards-dirs.sh \
	imfile-wildcards-dirs2.sh \
	imfile-wildcards-dirs-multi.sh \
	imfile-wildcards-dirs-multi2.sh \
	imfile-wildcards-dirs-multi3.sh \
	imfile-wildcards-dirs-multi4.sh \
	imfile-wildcards-dirs-multi5.sh \
	imfile-wildcards-dirs-multi5-polling.sh \
	imfile-same-file-monitors.sh \
	imfile-duplicate-monitor-warning.sh \
	imfile-old-state-file.sh \
	imfile-rename-while-stopped.sh \
	imfile-rename.sh \
	imfile-symlink.sh \
	imfile-symlink-multi.sh \
	imfile-symlink-sibling-file.sh \
	imfile-symlink-to-dir.sh \
	imfile-inotify-fd-release-on-delete.sh \
	imfile-deleted-files-reappear.sh \
	yaml-imfile-deleted-files-reappear.sh \
	imfile-deleted-files-rotation.sh \
	yaml-imfile-deleted-files-rotation.sh \
	imfile-maxlines-maxbytes-per-minute.sh \
	yaml-imfile-maxlines-maxbytes-per-minute.sh \
	imfile-inotify-overflow-drain.sh \
	yaml-imfile-inotify-overflow-drain.sh \
	imfile-symlink-ext-tmp-dir-tree.sh \
	imfile-logrotate.sh \
	imfile-logrotate-async.sh \
	imfile-logrotate-multiple.sh \
	imfile-logrotate-copytruncate.sh \
	imfile-logrotate-nocopytruncate.sh \
	imfile-logrotate-state-files.sh \
	imfile-growing-file-id.sh \
	imfile-ignore-old-file-1.sh \
	imfile-ignore-old-file-2.sh \
	imfile-ignore-old-file-3.sh \
	imfile-ignore-old-file-4.sh \
	imfile-ignore-old-file-5.sh \
	imfile-ignore-old-file-6.sh \
	imfile-ignore-old-file-7.sh \
	glbl-oversizeMsg-truncate-imfile.sh \
	config_enabled-on.sh \
	config_enabled-off.sh

# These imfile tests stress dynamic inotify watch changes. Keep each high-churn
# subcluster ordered while allowing independent chains to run in parallel:
# freshStartTail state handling, wildcard directory expansion, rename/symlink
# handling, and logrotate/truncate handling. This preserves the individual test
# coverage and assertions without making all imfile inotify stress tests wait
# behind one long serial chain.
imfile-freshStartTail2.log: imfile-freshStartTail1.log
imfile-freshStartTail3.log: imfile-freshStartTail2.log
imfile-wildcards-dirs.log: imfile-wildcards.log
imfile-wildcards-dirs2.log: imfile-wildcards-dirs.log
imfile-wildcards-dirs-multi.log: imfile-wildcards-dirs2.log
imfile-wildcards-dirs-multi2.log: imfile-wildcards-dirs-multi.log
imfile-wildcards-dirs-multi3.log: imfile-wildcards-dirs-multi2.log
imfile-wildcards-dirs-multi4.log: imfile-wildcards-dirs-multi3.log
imfile-wildcards-dirs-multi5.log: imfile-wildcards-dirs-multi4.log
imfile-wildcards-dirs-multi5-polling.log: imfile-wildcards-dirs-multi5.log
imfile-rename-while-stopped.log: imfile-old-state-file.log
imfile-rename.log: imfile-rename-while-stopped.log
imfile-symlink.log: imfile-rename.log
imfile-symlink-multi.log: imfile-symlink.log
imfile-symlink-ext-tmp-dir-tree.log: imfile-symlink-multi.log
imfile-symlink-sibling-file.log: imfile-symlink-ext-tmp-dir-tree.log
imfile-symlink-to-dir.log: imfile-symlink-sibling-file.log
imfile-logrotate-async.log: imfile-logrotate.log
imfile-logrotate-multiple.log: imfile-logrotate-async.log
imfile-logrotate-copytruncate.log: imfile-logrotate-multiple.log
imfile-logrotate-nocopytruncate.log: imfile-logrotate-copytruncate.log
imfile-logrotate-state-files.log: imfile-logrotate-nocopytruncate.log

# Keep imtcp listener-heavy tests serialized. macOS TSAN runners are prone to
# transient EADDRINUSE failures when many dynamic TCP listeners start in
# parallel.
fromhost-port-tuple.log: fromhost-port.log
fromhost-port-async-ruleset.log: fromhost-port-tuple.log
allowed-sender-tcp-ok.log: fromhost-port-async-ruleset.log
allowed-sender-tcp-fail.log: allowed-sender-tcp-ok.log
allowed-sender-tcp-zero-mask.log: allowed-sender-tcp-fail.log
allowed-sender-modern.log: allowed-sender-tcp-zero-mask.log
allowed-sender-empty-array.log: allowed-sender-modern.log
allowed-sender-tcp-hostname-ok.log: allowed-sender-empty-array.log
allowed-sender-tcp-hostname-fail.log: allowed-sender-tcp-hostname-ok.log
imtcp-discard-truncated-msg.log: allowed-sender-tcp-hostname-fail.log
imtcp-basic.log: imtcp-discard-truncated-msg.log
imtcp_framing_regex.log: imtcp-basic.log
imtcp_framing_regex_maxmsg_overflow.log: imtcp_framing_regex.log
imtcp-multiline.log: imtcp_framing_regex_maxmsg_overflow.log
imtcp-basic-hup.log: imtcp-multiline.log
imtcp-impstats-single-thread.log: imtcp-basic-hup.log
imtcp-starvation-0.log: imtcp-impstats-single-thread.log
imtcp-starvation-1.log: imtcp-starvation-0.log
imtcp-starvation-1-single.log: imtcp-starvation-1.log
imtcp-maxFrameSize.log: imtcp-starvation-1-single.log
imtcp-msg-truncation-on-number.log: imtcp-maxFrameSize.log
imtcp-msg-truncation-on-number2.log: imtcp-msg-truncation-on-number.log
imtcp-netns.log: imtcp-msg-truncation-on-number2.log
imtcp-NUL.log: imtcp-netns.log
imtcp-NUL-rawmsg.log: imtcp-NUL.log
imtcp_incomplete_frame_at_end.log: imtcp-NUL-rawmsg.log
imtcp-multiport.log: imtcp_incomplete_frame_at_end.log
imtcp-bigmessage-octetcounting.log: imtcp-multiport.log
imtcp-bigmessage-octetstuffing.log: imtcp-bigmessage-octetcounting.log
manytcp.log: imtcp-bigmessage-octetstuffing.log
imtcp_conndrop.log: manytcp.log
imtcp_addtlframedelim.log: imtcp_conndrop.log
imtcp_no_octet_counted.log: imtcp_addtlframedelim.log
imtcp_addtlframedelim_on_input.log: imtcp_no_octet_counted.log
imtcp_spframingfix.log: imtcp_addtlframedelim_on_input.log
imtcp-connection-msg-recieved.log: imtcp_spframingfix.log
sndrcv.log: imtcp-connection-msg-recieved.log
sndrcv_failover.log: sndrcv.log
sndrcv_gzip.log: sndrcv_failover.log
sndrcv_udp_nonstdpt.log: sndrcv_gzip.log
sndrcv_udp_nonstdpt_v6.log: sndrcv_udp_nonstdpt.log
imtcp-stream-always-zlib-basic.log: sndrcv_udp_nonstdpt_v6.log
imtcp-stream-always-zlib-completion-release.log: imtcp-stream-always-zlib-basic.log
imtcp-stream-always-zlib-flushoff.log: imtcp-stream-always-zlib-completion-release.log
imtcp-stream-always-zlib-corrupt.log: imtcp-stream-always-zlib-flushoff.log
imtcp-stream-always-zlib-truncated.log: imtcp-stream-always-zlib-corrupt.log
imtcp-stream-always-zlib-fragmented-ratio.log: imtcp-stream-always-zlib-truncated.log
imtcp-stream-always-zlib-expansion-guard.log: imtcp-stream-always-zlib-fragmented-ratio.log
imtcp-stream-always-zstd-basic.log: imtcp-stream-always-zlib-expansion-guard.log
imtcp-stream-always-zstd-flushoff.log: imtcp-stream-always-zstd-basic.log
imtcp-stream-always-zstd-corrupt.log: imtcp-stream-always-zstd-flushoff.log
imtcp-stream-always-zstd-truncated.log: imtcp-stream-always-zstd-corrupt.log
imtcp-stream-always-zstd-empty-close.log: imtcp-stream-always-zstd-truncated.log
imtcp-stream-always-zstd-window-guard.log: imtcp-stream-always-zstd-empty-close.log
imtcp-stream-always-zstd-window-budget.log: imtcp-stream-always-zstd-window-guard.log
imtcp-stream-always-zstd-secure-defaults.log: imtcp-stream-always-zstd-window-budget.log
yaml-imtcp-stream-always-zstd-secure-defaults.log: imtcp-stream-always-zstd-secure-defaults.log
imtcp-stream-always-zstd-expansion-guard.log: imtcp-stream-always-zstd-secure-defaults.log
imtcp-stream-always-zstd-to-zlib-mismatch.log: imtcp-stream-always-zstd-expansion-guard.log
imtcp-impstats.log: imtcp-stream-always-zlib-truncated.log
imtcp-stream-always-zlib-impstats.log: imtcp-impstats.log
imtcp-stream-always-zstd-impstats.log: imtcp-stream-always-zlib-impstats.log

TESTS_IMFILE_MMNORMALIZE = \
	imfile-endmsg.regex-with-example.sh

TESTS_IMFILE_LINK_OWNER = \
	imfile-foreign-links.sh \
	imfile-container-links.sh

TESTS_IMFILE_LINK_OWNER_YAML = \
	yaml-imfile-foreign-links.sh \
	yaml-imfile-container-links.sh

TESTS_IMFILE_YAML = \
	yaml-imfile-readmode2-empty-replacement.sh \
	yaml-imfile-multiline.sh \
	yaml-imfile-queue-fulldelay.sh

TESTS_IMFILE_IMPSTATS = \
	imfile-statistics.sh \
	imfile-statistics-ctlchar-name.sh \
	imfile-truncate-empty-buffer.sh

TESTS_IMFILE_IMPSTATS_YAML = \
	yaml-imfile-statistics-ctlchar-name.sh

TESTS_IMFILE_VALGRIND = \
	imfile-basic-vg.sh \
	imfile-endregex-vg.sh \
	imfile-endmsg.regex-vg.sh \
	imfile-readmode0-vg.sh \
	imfile-readmode2-vg.sh

TESTS_IMFILE_HELGRIND = \
	imfile-basic-vgthread.sh

TESTS_IMFILE_MMNORMALIZE_VALGRIND = \
	imfile-endmsg.regex-with-example-vg.sh

TESTS_IMBATCHREPORT = \
	imbatchreport-newline-state.sh \
	imbatchreport-empty.sh \
	imbatchreport-multiple-inputs.sh \
	imbatchreport_errmsg_no_params.sh \
	imbatchreport_errmsg_glob_not_regular.sh \
	imbatchreport_errmsg_glob_dir_fake.sh \
	imbatchreport_errmsg_glob_dir_not_dir.sh \
	imbatchreport_errmsg_regex.match.reject.sh \
	imbatchreport_errmsg_regex.match.rename.sh \
	imbatchreport_errmsg_regex.nomatch.sh \
	imbatchreport_errmsg_not_supported1.sh \
	imbatchreport_errmsg_not_supported2.sh \
	imbatchreport_errmsg_not_supported3.sh \
	imbatchreport_errmsg_delete_params.sh \
	imbatchreport_errmsg_rename_params.sh \
	imbatchreport_delete_success.sh \
	imbatchreport_delete_structdata.sh \
	imbatchreport_structdata_nokeys.sh \
	imbatchreport-bare-key.sh \
	imbatchreport_rename_success.sh \
	imbatchreport-keep-existing.sh \
	imbatchreport-short-read-fd.sh \
	imbatchreport-read-error.sh \
	imbatchreport-dir-link.sh \
	imbatchreport_delete_toolarge.sh \
	imbatchreport_rename_toolarge.sh \
	imbatchreport-delete-failure.sh \
	imbatchreport-toolarge-longname.sh \
	imbatchreport-link-report.sh

TESTS_IMBATCHREPORT_LIBYAML = \
	yaml-imbatchreport-newline-state-yamlonly.sh \
	yaml-imbatchreport-bare-key.sh \
	yaml-imbatchreport-keep-existing.sh
TESTS_IMBATCHREPORT_MULTI_LIBYAML = yaml-imbatchreport-multiple-inputs-yamlonly.sh

TESTS_IMBATCHREPORT_VALGRIND = \
	imbatchreport_errmsg_no_params-vg.sh

TESTS_OMTCL = \
	omtcl.sh

TESTS_MMTAGHOSTNAME = \
	mmtaghostname_tag.sh \
	mmtaghostname_server.sh

TESTS_MMKUBERNETES = \
	mmkubernetes-basic.sh \
	mmkubernetes-cache-expire.sh \
	mmkubernetes-url-failover.sh \
	mmkubernetes-namespace-metadata-off.sh \
	mmkubernetes-token-reload.sh

TESTS_MMKUBERNETES_LIBYAML = \
	yaml-mmkubernetes-namespace-metadata-off.sh \
	yaml-mmkubernetes-token-reload.sh

TESTS_MMKUBERNETES_VALGRIND = \
	mmkubernetes-basic-vg.sh \
	mmkubernetes-cache-expire-vg.sh \
	mmkubernetes-token-reload-vg.sh

TESTS_IMKUBERNETES = \
	imkubernetes-cri-partial-accept.sh \
	imkubernetes-cri-basic.sh \
	imkubernetes-cri-partial-bound.sh \
	imkubernetes-cri-partial-hard-cap.sh \
	imkubernetes-cri-partial-split.sh \
	imkubernetes-dockerjson-basic.sh \
	yaml-imkubernetes-dockerjson-basic.sh \
	imkubernetes-defaultfacility-unknown.sh \
	imkubernetes-defaultfacility-range.sh

TESTS_IMTUXEDOULOG = \
	imtuxedoulog_errmsg_no_params.sh \
	imtuxedoulog_data.sh

TESTS_IMTUXEDOULOG_VALGRIND = \
	imtuxedoulog_errmsg_no_params-vg.sh

TESTS_OMAMQP1 = \
	omamqp1-basic.sh \
	omamqp1-load.sh

TESTS_OMAMQP1_FOREIGN_LINK = \
	omamqp1-foreign-link.sh

TESTS_OMAMQP1_FOREIGN_LINK_YAML = \
	yaml-omamqp1-foreign-link.sh

TESTS_OMAMQP1_VALGRIND = \
	omamqp1-basic-vg.sh

TESTS_SRV_DISCOVERY = \
	omfwd-srv-discovery-tcp.sh \
	omfwd-srv-discovery-udp.sh \
	omfwd-srv-discovery-errors.sh

TESTS_ENVIRONMENT = RSYSLOG_MODDIR='$(abs_top_builddir)'/runtime/.libs/
TESTS_ENVIRONMENT+= TOP_BUILDDIR='$(top_builddir)'

EXTRA_DIST += $(TESTS_ELASTICSEARCH_MINIMAL)
EXTRA_DIST += $(TESTS_ELASTICSEARCH_MINIMAL_VALGRIND)
EXTRA_DIST += $(TESTS_ELASTICSEARCH_MINIMAL_HELGRIND)
EXTRA_DIST += $(TESTS_ELASTICSEARCH_SERVER)
EXTRA_DIST += $(TESTS_ELASTICSEARCH_IMPSTATS)
EXTRA_DIST += $(TESTS_ELASTICSEARCH_IMFILE)
EXTRA_DIST += $(TESTS_ELASTICSEARCH_VALGRIND)
EXTRA_DIST += $(TESTS_DEFAULT)
TESTS_TOCEF_IMTCP = rscript_tocef_header_crlf.sh
EXTRA_DIST += $(TESTS_TOCEF_IMTCP)
EXTRA_DIST += $(TESTS_SKELETONS)
EXTRA_DIST += $(TESTS_INACTIVE)
EXTRA_DIST += $(TESTS_MMSNAREPARSE_MINIMAL)
EXTRA_DIST += $(TESTS_LIBYAML_MMSNAREPARSE)
EXTRA_DIST += $(TESTS_MMSNAREPARSE_IMTCP)
EXTRA_DIST += $(TESTS_MMSNAREPARSE_VALGRIND)
EXTRA_DIST += $(TESTS_OMSENDERTRACK)
EXTRA_DIST += $(TESTS_OMSENDERTRACK_VALGRIND)
EXTRA_DIST += $(TESTS_OMSENDERTRACK_LIBYAML)
EXTRA_DIST += $(TESTS_LIBZSTD)
EXTRA_DIST += $(TESTS_LIBZSTD_VALGRIND)
EXTRA_DIST += $(TESTS_LIBGCRYPT)
EXTRA_DIST += $(TESTS_LIBGCRYPT_IMTCP)
EXTRA_DIST += $(TESTS_GNUTLS_WRONG_OPT)
EXTRA_DIST += $(TESTS_OSSL_WRONG_OPT)
EXTRA_DIST += $(TESTS_DEFAULT_VALGRIND)
EXTRA_DIST += $(TESTS_LIBGCRYPT_VALGRIND)
EXTRA_DIST += $(TESTS_LIBYAML)
EXTRA_DIST += $(TESTS_LIBYAML_NET_SENDTIMEOUT)
EXTRA_DIST += $(TESTS_LIBYAML_OMFILE_SIZELIMIT)
EXTRA_DIST += $(TESTS_LIBYAML_OMFWD_NETNS)
TESTS_RATELIMIT_LEAK_YAML = yaml-imuxsock-empty-msg.sh
TESTS_RATELIMIT_LEAK_IMTCP_YAML = yaml-imtcp-msgreduc-zlib-empty.sh
EXTRA_DIST += $(TESTS_RATELIMIT_LEAK_YAML) $(TESTS_RATELIMIT_LEAK_IMTCP_YAML)
EXTRA_DIST += $(TESTS_RATELIMIT_WATCH)
EXTRA_DIST += $(TESTS_LIBYAML_IMPTCP_MMJSONPARSE)
EXTRA_DIST += $(TESTS_LIBYAML_IMTCP)
EXTRA_DIST += $(TESTS_LIBYAML_MMEXTERNAL_SETPROP)
EXTRA_DIST += $(TESTS_LIBYAML_PROPFILT_REGEX)
EXTRA_DIST += $(TESTS_LIBYAML_IMTCP_IMPSTATS_SENDERS)
EXTRA_DIST += $(TESTS_LIBYAML_IMTCP_MBEDTLS)
EXTRA_DIST += testsuites/yaml-imtcp-tls-mbedtls-depth-expiry.yaml testsuites/yaml-mbedtls-unsupported-options.yaml
EXTRA_DIST += $(TESTS_LIBYAML_IMTCP_OSSL)
EXTRA_DIST += $(TESTS_LIBYAML_IMTCP_GNUTLS)
EXTRA_DIST += $(TESTS_LIBYAML_OSSL)
EXTRA_DIST += $(TESTS_LIBYAML_IMHIREDIS)
EXTRA_DIST += $(TESTS_LIBYAML_IMHTTP)
EXTRA_DIST += $(TESTS_LIBYAML_OMSTDOUT)
EXTRA_DIST += $(TESTS_IMTCP)
EXTRA_DIST += $(TESTS_IMTCP_IMPTCP)
EXTRA_DIST += $(TESTS_IMTCP_EPOLL)
EXTRA_DIST += $(TESTS_IMTCP_POLL)
EXTRA_DIST += $(TESTS_IMTCP_STREAM_ALWAYS_ZLIB)
EXTRA_DIST += $(TESTS_IMTCP_STREAM_ALWAYS_ZLIB_IMPSTATS)
EXTRA_DIST += $(TESTS_IMTCP_STREAM_ALWAYS_ZSTD)
EXTRA_DIST += $(TESTS_IMTCP_STREAM_ALWAYS_ZSTD_YAML)
EXTRA_DIST += $(TESTS_IMTCP_STREAM_ALWAYS_ZSTD_IMPSTATS)
EXTRA_DIST += $(TESTS_IMTCP_STREAM_ALWAYS_GNUTLS)
EXTRA_DIST += $(TESTS_IMTCP_STREAM_ALWAYS_MBEDTLS)
EXTRA_DIST += $(TESTS_IMTCP_STREAM_ALWAYS_OSSL)
EXTRA_DIST += $(TESTS_IMTCP_YAML)
EXTRA_DIST += testsuites/imtcp-ratelimit-first-drop.yaml
EXTRA_DIST += testsuites/yaml-senders-gone-away.yaml
EXTRA_DIST += $(TESTS_IMTCP_VALGRIND)
EXTRA_DIST += $(TESTS_IMTCP_IMPSTATS)
EXTRA_DIST += $(TESTS_RATELIMIT)
EXTRA_DIST += $(TESTS_RATELIMIT_YAML)
EXTRA_DIST += $(TESTS_RATELIMIT_IMPTCP_YAML)
EXTRA_DIST += $(TESTS_IMPTCP_FROMHOST_PORT)
EXTRA_DIST += ratelimit-persource-port-keys-common.sh
EXTRA_DIST += $(TESTS_SNMP_YAML)
EXTRA_DIST += $(TESTS_SNMP_MINIMAL)
EXTRA_DIST += $(TESTS_SNMP_FULL)
EXTRA_DIST += $(TESTS_MMUTF8FIX)
EXTRA_DIST += $(TESTS_MMUTF8FIX_YAML)
EXTRA_DIST += $(TESTS_MMUTF8FIX_SD)
EXTRA_DIST += $(TESTS_MMAITAG)
EXTRA_DIST += $(TESTS_MAIL)
EXTRA_DIST += $(TESTS_MAIL_YAML)
EXTRA_DIST += $(TESTS_MAIL_MMJSONPARSE)
EXTRA_DIST += $(TESTS_MMANON)
EXTRA_DIST += pm-rewrite-length-cisconames.sh yaml-pm-rewrite-length-cisconames.sh \
	pm-rewrite-length-aixforwardedfrom.sh yaml-pm-rewrite-length-aixforwardedfrom.sh
EXTRA_DIST += $(TESTS_CLICKHOUSE_LIBYAML)
EXTRA_DIST += $(TESTS_CLICKHOUSE)
EXTRA_DIST += $(TESTS_CLICKHOUSE_VALGRIND)
EXTRA_DIST += $(TESTS_CLICKHOUSE_HTTP)
EXTRA_DIST += $(CLICKHOUSE_HTTP_STUB)
EXTRA_DIST += $(TESTS_CLICKHOUSE_HTTP_LIBYAML)
EXTRA_DIST += $(TESTS_LIBFAKETIME)
EXTRA_DIST += $(TESTS_MMNORMALIZE_FAKETIME)
EXTRA_DIST += $(TESTS_PGSQL)
EXTRA_DIST += $(TESTS_LIBYAML_PGSQL)
EXTRA_DIST += $(TESTS_PGSQL_STATS)
EXTRA_DIST += $(TESTS_PGSQL_CONFIG)
EXTRA_DIST += $(TESTS_PGSQL_VALGRIND)
EXTRA_DIST += $(TESTS_MYSQL)
EXTRA_DIST += $(TESTS_MYSQL_CONNECT)
EXTRA_DIST += $(TESTS_MYSQL_VALGRIND)
EXTRA_DIST += $(TESTS_LIBDBI)
EXTRA_DIST += $(TESTS_LIBDBI_VALGRIND)
EXTRA_DIST += $(TESTS_FMHTTP)
EXTRA_DIST += $(TESTS_FMHTTP_VALGRIND)
EXTRA_DIST += $(TESTS_FMHTTP_YAML)
EXTRA_DIST += $(TESTS_ROOT)
EXTRA_DIST += $(TESTS_ROOT_IP)
EXTRA_DIST += $(TESTS_ROOT_VALGRIND)
EXTRA_DIST += $(TESTS_OMHTTP_FLAKY)
EXTRA_DIST += $(TESTS_OMHTTP_FLAKY_VALGRIND)
EXTRA_DIST += $(TESTS_IMJOURNAL)
EXTRA_DIST += $(TESTS_IMJOURNAL_IMTCP)
EXTRA_DIST += $(TESTS_IMJOURNAL_YAML)
EXTRA_DIST += $(TESTS_IMJOURNAL_LIBYAML)
EXTRA_DIST += $(TESTS_IMJOURNAL_VALGRIND)
EXTRA_DIST += $(TESTS_OMJOURNAL)
EXTRA_DIST += $(TESTS_IMPROG)
EXTRA_DIST += $(TESTS_IMPROG_VALGRIND)
EXTRA_DIST += $(TESTS_MMDARWIN)
EXTRA_DIST += $(TESTS_MMDARWIN_VALGRIND)
EXTRA_DIST += $(TESTS_OMPROG)
EXTRA_DIST += $(TESTS_OMPROG_VALGRIND)
EXTRA_DIST += $(TESTS_OMHTTP)
EXTRA_DIST += $(TESTS_OMHTTP_YAML)
EXTRA_DIST += $(TESTS_OMHTTP_VALGRIND)
EXTRA_DIST += $(TESTS_OMHTTP_VICTORIALOGS)
EXTRA_DIST += $(TESTS_OMOTEL)
EXTRA_DIST += $(TESTS_KAFKA_SELFTEST)
EXTRA_DIST += $(TESTS_OMKAFKA_NO_SERVICE)
EXTRA_DIST += $(TESTS_OMKAFKA_IMKAFKA_NO_SERVICE)
EXTRA_DIST += $(TESTS_KAFKA)
EXTRA_DIST += $(TESTS_KAFKA_YAML)
EXTRA_DIST += $(TESTS_KAFKA_IMPSTATS)
EXTRA_DIST += $(TESTS_KAFKA_IMPSTATS_YAML)
EXTRA_DIST += $(TESTS_KAFKA_VALGRIND)
EXTRA_DIST += $(TESTS_OMAZUREEVENTHUBS)
EXTRA_DIST += $(TESTS_OMAZUREEVENTHUBS_VALGRIND)
EXTRA_DIST += $(TESTS_OMAZUREDCE)
EXTRA_DIST += $(TESTS_OMAZUREDCE_VALGRIND)
EXTRA_DIST += $(TESTS_OMAZUREDCE_YAML)
EXTRA_DIST += omazuredce-env.sh
EXTRA_DIST += testsuites/yaml-omazuredce-compression.yaml
EXTRA_DIST += testsuites/yaml-imuxsock-annotate-escape.yaml
EXTRA_DIST += $(TESTS_OMAWSLOGSHLC)
EXTRA_DIST += $(TESTS_OMAWSLOGSHLC_IMTCP)
EXTRA_DIST += $(TESTS_OMKINESIS) $(TESTS_OMKINESIS_YAML) omkinesis-mock-common.sh omkinesis-mock-server.py
EXTRA_DIST += omawslogshlc-env.sh
EXTRA_DIST += $(TESTS_IMDOCKER)
EXTRA_DIST += $(TESTS_IMDOCKER_VALGRIND)
EXTRA_DIST += $(TESTS_IMCZMQ) $(TESTS_OMCZMQ) $(TESTS_OMCZMQ_YAML)
EXTRA_DIST += $(TESTS_CZMQ_BOTH) $(TESTS_CZMQ_BOTH_YAML)
EXTRA_DIST += $(TESTS_IMHTTP)
EXTRA_DIST += $(TESTS_IMHTTP_VALGRIND)
EXTRA_DIST += $(TESTS_IMBEATS)
EXTRA_DIST += $(TESTS_IMBEATS_OPENSSL)
EXTRA_DIST += $(TESTS_IMBEATS_IMPSTATS) $(TESTS_IMBEATS_IMPSTATS_YAML)
EXTRA_DIST += $(TESTS_IMBEATS_YAML)
EXTRA_DIST += $(TESTS_IMBEATS_ELASTICSEARCH)
EXTRA_DIST += $(TESTS_OMRABBITMQ)
EXTRA_DIST += $(TESTS_OMRABBITMQ_VALGRIND)
EXTRA_DIST += $(TESTS_IMHIREDIS)
EXTRA_DIST += $(TESTS_IMHIREDIS_FAKESERVER)
EXTRA_DIST += $(TESTS_IMHIREDIS_VALGRIND)
EXTRA_DIST += $(TESTS_OMHIREDIS)
EXTRA_DIST += $(TESTS_OMHIREDIS_VALGRIND)
EXTRA_DIST += $(TESTS_IMPSTATS)
EXTRA_DIST += $(TESTS_IMPSTATS_YAML)
EXTRA_DIST += $(TESTS_IMPSTATS_PUSH)
EXTRA_DIST += $(TESTS_IMPSTATS_VALGRIND)
EXTRA_DIST += $(TESTS_IMPTCP)
EXTRA_DIST += $(TESTS_IMPTCP_STREAM_ALWAYS)
EXTRA_DIST += $(TESTS_IMPTCP_YAML)
EXTRA_DIST += $(TESTS_IMPTCP_STREAM_ALWAYS_IMPSTATS)
EXTRA_DIST += $(TESTS_IMPTCP_VALGRIND)
EXTRA_DIST += $(TESTS_IMPTCP_FMHASH_VALGRIND)
EXTRA_DIST += $(TESTS_IMPTCP_FMUNFLATTEN)
EXTRA_DIST += $(TESTS_IMPTCP_FMUNFLATTEN_VALGRIND)
EXTRA_DIST += $(TESTS_IMPTCP_FFAUP)
EXTRA_DIST += $(TESTS_IMPTCP_FFAUP_VALGRIND)
EXTRA_DIST += $(TESTS_FMPCRE)
EXTRA_DIST += $(TESTS_MMPSTRUCDATA)
EXTRA_DIST += $(TESTS_MMPSTRUCDATA_VALGRIND)
EXTRA_DIST += $(TESTS_MMRFC5424ADDHMAC)
EXTRA_DIST += $(TESTS_MMRM1STSPACE)
EXTRA_DIST += $(TESTS_PMNULL)
EXTRA_DIST += $(TESTS_PMNULL_YAML)
EXTRA_DIST += $(TESTS_PMNULL_VALGRIND)
EXTRA_DIST += $(TESTS_PMNULL_YAML_VALGRIND)
EXTRA_DIST += $(TESTS_OMSTDOUT)
EXTRA_DIST += $(TESTS_PMNORMALIZE)
EXTRA_DIST += $(TESTS_PMNORMALIZE_DEBUG)
EXTRA_DIST += $(TESTS_PMNORMALIZE_YAML)
EXTRA_DIST += $(TESTS_PMNORMALIZE_VALGRIND)
EXTRA_DIST += $(TESTS_MMNORMALIZE)
EXTRA_DIST += $(TESTS_MMNORMALIZE_DEBUG)
EXTRA_DIST += $(TESTS_MMNORMALIZE_YAML)
EXTRA_DIST += $(TESTS_MMNORMALIZE_TURBO)
EXTRA_DIST += $(TESTS_MMNORMALIZE_TURBO_OMRULESET)
EXTRA_DIST += $(TESTS_MMNORMALIZE_TURBO_IMPSTATS)
EXTRA_DIST += $(TESTS_MMNORMALIZE_TURBO_YAML)
EXTRA_DIST += $(TESTS_MMNORMALIZE_VALGRIND)
EXTRA_DIST += $(TESTS_MMNORMALIZE_IMPTCP)
EXTRA_DIST += $(TESTS_MMNORMALIZE_REGEX)
EXTRA_DIST += $(TESTS_MMLEEFPARSE)
EXTRA_DIST += $(TESTS_MMJSONPARSE_PART1)
EXTRA_DIST += $(TESTS_MMJSONPARSE_PART1_YAML)
EXTRA_DIST += $(TESTS_MMJSONPARSE_IMPSTATS)
EXTRA_DIST += $(TESTS_MMJSONPARSE_IMTCP_IMPSTATS)
EXTRA_DIST += $(TESTS_MMJSONPARSE_IMTCP_IMPSTATS_YAML)
EXTRA_DIST += $(TESTS_MMJSONPARSE_IMPTCP)
EXTRA_DIST += $(TESTS_MMJSONPARSE_VALGRIND)
EXTRA_DIST += $(TESTS_MMJSONPARSE_PART2)
EXTRA_DIST += $(TESTS_MMJSONPARSE_IMFILE)
EXTRA_DIST += $(TESTS_MMJSONTRANSFORM)
EXTRA_DIST += $(TESTS_MMJSONTRANSFORM_YAML)
EXTRA_DIST += $(TESTS_MMJSONTRANSFORM_IMTCP)
EXTRA_DIST += $(TESTS_MMJSONTRANSFORM_MMJSONPARSE)
EXTRA_DIST += $(TESTS_MMJSONTRANSFORM_LIBYAML)
EXTRA_DIST += $(TESTS_MMJSONTRANSFORM_WATCH)
EXTRA_DIST += $(TESTS_MMDBLOOKUP)
EXTRA_DIST += $(TESTS_MMDBLOOKUP_VALGRIND)
EXTRA_DIST += $(TESTS_GNUTLS)
EXTRA_DIST += $(TESTS_GNUTLS_VALGRIND)
EXTRA_DIST += $(TESTS_GNUTLS_IMTCP)
EXTRA_DIST += $(TESTS_GNUTLS_IMTCP_VALGRIND)
EXTRA_DIST += $(TESTS_GNUTLS_OPENSSL)
EXTRA_DIST += $(TESTS_IMTCP_MBEDTLS)
EXTRA_DIST += $(TESTS_MBEDTLS)
EXTRA_DIST += $(TESTS_MBEDTLS_VALGRIND)
EXTRA_DIST += $(TESTS_OSSL)
EXTRA_DIST += $(TESTS_OSSL_IMTCP)
EXTRA_DIST += $(TESTS_OSSL_OPENSSL)
EXTRA_DIST += imtcp-tls-ossl-errqueue-isolation.py
EXTRA_DIST += override_ossl_shared_curve.c
EXTRA_DIST += openssl_shared_curve_probe.c
EXTRA_DIST += $(TESTS_OSSL_OPENSSL_VALGRIND)
EXTRA_DIST += $(TESTS_OSSL_OPENSSL_SNI)
EXTRA_DIST += $(TESTS_OSSL_OPENSSL_OMFWD_HASH)
EXTRA_DIST += $(TESTS_OSSL_WOLFSSL)
EXTRA_DIST += $(TESTS_GNUTLS_OPENSSL_INTEROP)
EXTRA_DIST += $(TESTS_OMUXSOCK)
EXTRA_DIST += $(TESTS_OMUXSOCK_VALGRIND)
EXTRA_DIST += $(TESTS_RELP)
# needs the Linux-only liboverride_thread_stack preload fixture
TESTS_RELP_LINUX = \
	 omrelp-small-stack.sh
EXTRA_DIST += $(TESTS_RELP_LINUX)
EXTRA_DIST += $(TESTS_RELP_YAML)
EXTRA_DIST += $(TESTS_RELP_OPENSSL)
EXTRA_DIST += $(TESTS_RELP_GNUTLS)
EXTRA_DIST += yaml-sndrcv-relp-tls-prio.sh
EXTRA_DIST += testsuites/sndrcv-relp-tls-prio-receiver.yaml
EXTRA_DIST += testsuites/sndrcv-relp-tls-prio-sender.yaml
EXTRA_DIST += $(TESTS_RELP_GNUTLS_CFG)
EXTRA_DIST += $(TESTS_RELP_VALGRIND)
EXTRA_DIST += $(TESTS_IMDTLS)
EXTRA_DIST += $(TESTS_IMDTLS_YAML)
TESTS_IMDTLS_CLOSE_NOTIFY_YAML = yaml-imdtls-close-notify-trailing.sh
EXTRA_DIST += $(TESTS_IMDTLS_CLOSE_NOTIFY_YAML)
EXTRA_DIST += testsuites/yaml-imdtls-permittedpeer-late-handshake.yaml
EXTRA_DIST += imdtls-two-flight-proxy.py
EXTRA_DIST += imdtls-close-notify-trailing-proxy.py
EXTRA_DIST += imdtls-permittedpeer-pacing-proxy.py
EXTRA_DIST += $(TESTS_IMDTLS_VALGRIND)
EXTRA_DIST += $(TESTS_IMDTLS_OMDTLS)
EXTRA_DIST += $(TESTS_IMDTLS_OMDTLS_YAML)
EXTRA_DIST += $(TESTS_IMDTLS_OMDTLS_VALGRIND)
EXTRA_DIST += $(TESTS_OMUDPSPOOF) $(TESTS_OMUDPSPOOF_IMTCP)
EXTRA_DIST += $(TESTS_OMRULESET)
EXTRA_DIST += $(TESTS_PMDB2DIAG)
EXTRA_DIST += $(TESTS_PMDB2DIAG_IMTCP) $(TESTS_PMDB2DIAG_IMTCP_LIBYAML)
EXTRA_DIST += $(TESTS_PMDB2DIAG_MMANON)
EXTRA_DIST += $(TESTS_PMCISCOIOS)
EXTRA_DIST += $(TESTS_PMSNARE)
EXTRA_DIST += $(TESTS_PMLASTMSG)
EXTRA_DIST += $(TESTS_IMFILE_EXTENDED)
EXTRA_DIST += $(TESTS_IMFILE)
EXTRA_DIST += $(TESTS_IMFILE_MMNORMALIZE)
EXTRA_DIST += $(TESTS_IMFILE_IMPSTATS) $(TESTS_IMFILE_IMPSTATS_YAML)
EXTRA_DIST += $(TESTS_IMFILE_YAML)
EXTRA_DIST += $(TESTS_IMFILE_LINK_OWNER) $(TESTS_IMFILE_LINK_OWNER_YAML)
EXTRA_DIST += $(TESTS_IMFILE_VALGRIND)
EXTRA_DIST += $(TESTS_IMFILE_HELGRIND)
EXTRA_DIST += $(TESTS_IMFILE_MMNORMALIZE_VALGRIND)
EXTRA_DIST += $(TESTS_IMBATCHREPORT)
EXTRA_DIST += $(TESTS_IMBATCHREPORT_LIBYAML)
EXTRA_DIST += $(TESTS_IMBATCHREPORT_MULTI_LIBYAML)
EXTRA_DIST += $(TESTS_IMBATCHREPORT_VALGRIND)
EXTRA_DIST += $(TESTS_OMTCL)
EXTRA_DIST += $(TESTS_MMTAGHOSTNAME)
EXTRA_DIST += $(TESTS_MMKUBERNETES)
EXTRA_DIST += $(TESTS_MMKUBERNETES_LIBYAML)
EXTRA_DIST += $(TESTS_MMKUBERNETES_VALGRIND)
EXTRA_DIST += $(TESTS_IMKUBERNETES)
EXTRA_DIST += $(TESTS_IMTUXEDOULOG)
EXTRA_DIST += $(TESTS_IMTUXEDOULOG_VALGRIND)
EXTRA_DIST += $(TESTS_OMAMQP1)
EXTRA_DIST += $(TESTS_OMAMQP1_FOREIGN_LINK) $(TESTS_OMAMQP1_FOREIGN_LINK_YAML)
EXTRA_DIST += amqp-hostile-peer.py
EXTRA_DIST += $(TESTS_OMAMQP1_VALGRIND)
EXTRA_DIST += $(TESTS_SRV_DISCOVERY)


CLEANFILES=\
	*_*.conf \
	rsyslog*.started work-*.conf rsyslog.random.data \
	rsyslog*.pid.save xlate*.lkp_tbl \
	log log* *.log \
	work \
	test-spool test-logdir stat-file1 \
	rsyslog.pipe rsyslog.input.* \
	rsyslog.input rsyslog.input.* imfile-state:* omkafka-failed.data \
	rsyslog.input-symlink.log rsyslog-link.*.log targets \
	HOSTNAME \
	rstb_* *.test_policy_hup.yaml \
	zookeeper.pid \
	tmp.qi nocert

CLEANFILES+= \
	IN_AUTO_DEBUG \
	runtime_unit_imbeats_seq \
	runtime_unit_mmaitag_gemini_response
# IN_AUTO_DEBUG should be deleted each time make check is run, but
# there exists no such hook. Se we at least delete it on make clean.
# These unit binaries are conditional, but an outer build with their modules
# enabled can leave them for an inner distcheck configured without them.


check_LTLIBRARIES =

# This service-independent shell regression still needs the testbench helpers.
if ENABLE_TESTBENCH
if ENABLE_OMJOURNAL
check_LTLIBRARIES += libomjournal_send_errors_preload.la
libomjournal_send_errors_preload_la_SOURCES = omjournal-send-errors-preload.c
libomjournal_send_errors_preload_la_CFLAGS =
libomjournal_send_errors_preload_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
TESTS_OMJOURNAL_INDEPENDENT = $(TESTS_OMJOURNAL_SEND_ERRORS)
endif
endif

# klogctl() interposer for unprivileged imklog consoleLogLevel tests
if ENABLE_TESTBENCH
if ENABLE_IMKLOG
if ENABLE_IMKLOG_LINUX
check_LTLIBRARIES += libimklog_klogctl_preload.la
libimklog_klogctl_preload_la_SOURCES = imklog-klogctl-preload.c
libimklog_klogctl_preload_la_CFLAGS =
libimklog_klogctl_preload_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
endif
endif
endif

check_PROGRAMS = runtime_unit_linkedlist runtime_unit_stringbuf runtime_unit_parser_pri runtime_unit_msg_replace \
	runtime_unit_ommongodb_date runtime_unit_segdisk_state runtime_unit_queue_da runtime_unit_omazuredce_utils \
	runtime_unit_wtp_wakeup runtime_unit_queue_lease runtime_unit_queue_spsc runtime_unit_perctile_ringbuf runtime_unit_imudp_buffer \
	runtime_unit_iminternal_lock runtime_unit_imfile_path runtime_unit_iminternal_contention \
	runtime_unit_cfgfiles runtime_unit_keyed_hash
TESTS = $(TESTS_OMJOURNAL_INDEPENDENT) runtime_unit_linkedlist runtime_unit_stringbuf runtime_unit_parser_pri runtime_unit_msg_replace \
	runtime_unit_ommongodb_date runtime_unit_segdisk_state runtime_unit_queue_da runtime_unit_omazuredce_utils \
	runtime_unit_wtp_wakeup runtime_unit_queue_lease runtime_unit_queue_spsc runtime_unit_perctile_ringbuf runtime_unit_imudp_buffer \
	runtime_unit_iminternal_lock runtime_unit_imfile_path runtime_unit_iminternal_contention \
	runtime_unit_cfgfiles runtime_unit_keyed_hash

runtime_unit_keyed_hash_SOURCES = unit/keyed_hash_test.c
runtime_unit_keyed_hash_CPPFLAGS = -I$(top_srcdir)/runtime
runtime_unit_keyed_hash_CFLAGS = $(AM_CFLAGS) $(PTHREADS_CFLAGS)
runtime_unit_keyed_hash_LDADD = $(PTHREADS_LIBS)

check_PROGRAMS += runtime_unit_net_cmphost
TESTS += runtime_unit_net_cmphost
runtime_unit_net_cmphost_SOURCES = unit/net_cmphost_test.c
runtime_unit_net_cmphost_CPPFLAGS = -I$(top_srcdir)/runtime
runtime_unit_net_cmphost_LDADD = $(SOL_LIBS)

check_PROGRAMS += runtime_unit_obj_construct
TESTS += runtime_unit_obj_construct
runtime_unit_obj_construct_SOURCES = unit/obj_construct_test.c
runtime_unit_obj_construct_CPPFLAGS = $(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_obj_construct_LDADD = $(LIBESTR_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)

check_PROGRAMS += runtime_unit_mmexternal_retry
TESTS += runtime_unit_mmexternal_retry
runtime_unit_mmexternal_retry_SOURCES = unit/mmexternal_retry_test.c

runtime_unit_cfgfiles_SOURCES = unit/cfgfiles_test.c ../runtime/cfgfiles.c
runtime_unit_cfgfiles_CPPFLAGS = -I$(top_srcdir) -I$(top_srcdir)/runtime

runtime_unit_iminternal_lock_SOURCES = unit/iminternal_lock_test.c
runtime_unit_iminternal_lock_CPPFLAGS = -I$(top_srcdir)
runtime_unit_iminternal_lock_CFLAGS = $(AM_CFLAGS) $(PTHREADS_CFLAGS)
runtime_unit_iminternal_lock_LDADD = $(PTHREADS_LIBS)

# Caller-level message ownership and cancellation coverage for the macOS lock.
runtime_unit_iminternal_contention_SOURCES = unit/iminternal_contention_test.c
runtime_unit_iminternal_contention_CPPFLAGS = $(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_iminternal_contention_LDADD = $(LIBESTR_LIBS) $(RT_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
EXTRA_DIST += unit/iminternal_contention_test.c

runtime_unit_perctile_ringbuf_SOURCES = unit/perctile_ringbuf_test.c ../runtime/perctile_ringbuf.c
runtime_unit_perctile_ringbuf_CPPFLAGS = -I$(top_srcdir)/runtime

TESTS += $(TESTS_PR_COVERAGE)
TESTS += $(TESTS_SBOM_GENERATOR)

if ENABLE_FUZZING
TESTS += $(TESTS_FUZZING)
endif

runtime_unit_linkedlist_SOURCES = \
	unit/linkedlist_test.c

runtime_unit_stringbuf_SOURCES = \
	unit/stringbuf_test.c

runtime_unit_parser_pri_SOURCES = \
	unit/parser_pri_test.c

runtime_unit_msg_replace_SOURCES = \
	unit/msg_replace_test.c

runtime_unit_ommongodb_date_SOURCES = \
	unit/ommongodb_date_test.c

runtime_unit_segdisk_state_SOURCES = \
	unit/segdisk_state_test.c

runtime_unit_queue_da_SOURCES = \
	unit/queue_da_test.c

runtime_unit_queue_lease_SOURCES = \
	unit/queue_lease_test.c
runtime_unit_queue_spsc_SOURCES = \
	unit/queue_spsc_test.c

runtime_unit_omazuredce_utils_SOURCES = \
	unit/omazuredce_utils_test.c

runtime_unit_wtp_wakeup_SOURCES = \
	unit/wtp_wakeup_test.c

runtime_unit_imudp_buffer_SOURCES = \
	unit/imudp_buffer_test.c

runtime_unit_imfile_path_SOURCES = \
	unit/imfile_path_test.c

runtime_unit_omazuredce_utils_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_omazuredce_utils_LDADD = $(PTHREADS_LIBS) $(SOL_LIBS)

if ENABLE_IMKMSG
check_PROGRAMS += runtime_unit_imkmsg_probe
TESTS += runtime_unit_imkmsg_probe
runtime_unit_imkmsg_probe_SOURCES = unit/imkmsg_probe_test.c
runtime_unit_imkmsg_probe_CPPFLAGS = -I$(top_srcdir)/contrib/imkmsg
endif

if ENABLE_IMPCAP
check_PROGRAMS += runtime_unit_impcap_metadata
TESTS += runtime_unit_impcap_metadata
runtime_unit_impcap_metadata_SOURCES = unit/impcap_metadata_test.c ../contrib/impcap/smb_parser.c \
    ../contrib/impcap/ipv4_parser.c ../contrib/impcap/ipv6_parser.c ../contrib/impcap/tcp_parser.c ../contrib/impcap/udp_parser.c ../contrib/impcap/icmp_parser.c ../contrib/impcap/ftp_parser.c ../contrib/impcap/http_parser.c ../contrib/impcap/dns_parser.c
runtime_unit_impcap_metadata_CPPFLAGS = $(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_impcap_metadata_LDADD = $(LIBFASTJSON_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
check_PROGRAMS += runtime_unit_impcap_dns
TESTS += runtime_unit_impcap_dns
runtime_unit_impcap_dns_SOURCES = unit/impcap_dns_test.c
runtime_unit_impcap_dns_CPPFLAGS = $(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_impcap_dns_LDADD = $(LIBFASTJSON_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)

check_PROGRAMS += runtime_unit_impcap_arp_parser
TESTS += runtime_unit_impcap_arp_parser

runtime_unit_impcap_arp_parser_SOURCES = \
	unit/impcap_arp_parser_test.c

runtime_unit_impcap_arp_parser_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_impcap_arp_parser_LDADD = $(LIBFASTJSON_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)

if ENABLE_TESTBENCH
TESTS += impcap-timestamp.sh yaml-impcap-timestamp.sh
endif # ENABLE_TESTBENCH
endif

if ENABLE_MBEDTLS
check_PROGRAMS += runtime_unit_mbedtls_io
TESTS += runtime_unit_mbedtls_io
runtime_unit_mbedtls_io_SOURCES = unit/mbedtls_io_test.c
runtime_unit_mbedtls_io_CPPFLAGS = $(runtime_unit_linkedlist_CPPFLAGS) $(MBEDTLS_CFLAGS)
runtime_unit_mbedtls_io_LDADD = $(MBEDTLS_LIBS) $(SOL_LIBS)
endif

if ENABLE_GSSAPI
check_PROGRAMS += runtime_unit_gss_token_util
TESTS += runtime_unit_gss_token_util

runtime_unit_gss_token_util_SOURCES = \
	unit/gss_token_util_test.c

runtime_unit_gss_token_util_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_gss_token_util_LDADD = $(PTHREADS_LIBS) $(SOL_LIBS)

if ENABLE_GSSAPI_STREAM_PROTOTYPE
check_PROGRAMS += runtime_unit_gss_stream
TESTS += runtime_unit_gss_stream
runtime_unit_gss_stream_SOURCES = unit/gss_stream_test.c ../runtime/gss_stream.c
runtime_unit_gss_stream_CPPFLAGS = -I$(top_srcdir)/runtime $(GSS_CFLAGS)
runtime_unit_gss_stream_LDADD = $(GSS_LIBS) $(RT_LIBS) $(SOL_LIBS)
endif
endif

if ENABLE_IMBEATS
check_PROGRAMS += runtime_unit_imbeats_seq runtime_unit_imbeats_parser
TESTS += runtime_unit_imbeats_seq runtime_unit_imbeats_parser

runtime_unit_imbeats_seq_SOURCES = \
	unit/imbeats_seq_test.c

runtime_unit_imbeats_seq_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_imbeats_seq_LDADD = $(PTHREADS_LIBS) $(SOL_LIBS)

runtime_unit_imbeats_parser_SOURCES = \
	unit/imbeats_parser_test.c

runtime_unit_imbeats_parser_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS) \
	$(ZLIB_CFLAGS)
runtime_unit_imbeats_parser_LDADD = $(ZLIB_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
endif

if ENABLE_MMAITAG
check_PROGRAMS += runtime_unit_mmaitag_gemini_response
TESTS += runtime_unit_mmaitag_gemini_response

runtime_unit_mmaitag_gemini_response_SOURCES = \
	unit/mmaitag_gemini_response_test.c

runtime_unit_mmaitag_gemini_response_CPPFLAGS = \
	-I$(top_srcdir)/plugins/mmaitag
endif

if LD_LINK_WHOLE_RUNTIME
check_PROGRAMS += runtime_unit_segdisk_codec
TESTS += runtime_unit_segdisk_codec
runtime_unit_segdisk_codec_SOURCES = unit/segdisk_codec_test.c
runtime_unit_segdisk_codec_CPPFLAGS = $(runtime_unit_linkedlist_CPPFLAGS)
if LD_WHOLE_ARCHIVE
runtime_unit_segdisk_codec_LDFLAGS = -export-dynamic \
	-Wl,--whole-archive,$(top_builddir)/runtime/.libs/librsyslog.a,--no-whole-archive
else
runtime_unit_segdisk_codec_LDFLAGS = -export-dynamic \
	-Wl,-force_load,$(top_builddir)/runtime/.libs/librsyslog.a
endif
runtime_unit_segdisk_codec_LDADD = $(top_builddir)/grammar/libgrammar.la \
	$(top_builddir)/runtime/librsyslog.la $(top_builddir)/compat/compat.la \
	$(ZLIB_LIBS) $(ZSTD_LIBS) $(PTHREADS_LIBS) $(LIBESTR_LIBS) $(LIBFASTJSON_LIBS) \
	$(LIBSYSTEMD_LIBS) $(SOL_LIBS) $(LIBUUID_LIBS) $(HASH_XXHASH_LIBS) \
	$(LIBRESOLV_LIBS) $(LIBYAML_LIBS)
endif

if LOGNORM_TURBO_SUPPORTED
if LD_LINK_WHOLE_RUNTIME
check_PROGRAMS += runtime_unit_turbo_msgdup
TESTS += runtime_unit_turbo_msgdup

runtime_unit_turbo_msgdup_SOURCES = \
	unit/turbo_msgdup_test.c

runtime_unit_turbo_msgdup_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
# Drives the full message runtime, so it links the runtime and the config
# grammar like rsyslogd does. The whole runtime archive goes in and is
# exported: the helper modules the runtime loads at init (lmnet, ...)
# resolve their symbols from the executable, and the runtime and grammar
# archives reference each other.
if LD_WHOLE_ARCHIVE
runtime_unit_turbo_msgdup_LDFLAGS = -export-dynamic \
	-Wl,--whole-archive,$(top_builddir)/runtime/.libs/librsyslog.a,--no-whole-archive
else
runtime_unit_turbo_msgdup_LDFLAGS = -export-dynamic \
	-Wl,-force_load,$(top_builddir)/runtime/.libs/librsyslog.a
endif
runtime_unit_turbo_msgdup_LDADD = $(top_builddir)/grammar/libgrammar.la \
	$(top_builddir)/runtime/librsyslog.la $(top_builddir)/compat/compat.la \
	$(ZLIB_LIBS) $(ZSTD_LIBS) $(PTHREADS_LIBS) $(LIBESTR_LIBS) $(LIBFASTJSON_LIBS) \
	$(LIBSYSTEMD_LIBS) $(SOL_LIBS) $(LIBUUID_LIBS) $(HASH_XXHASH_LIBS) \
	$(LIBRESOLV_LIBS) $(LIBYAML_LIBS)
endif
endif

runtime_unit_linkedlist_CPPFLAGS = \
	-DSD_EXPORT_SYMBOLS \
	-D_PATH_MODDIR=\"$(pkglibdir)/\" \
	$(PTHREADS_CFLAGS) \
	$(RSRT_CFLAGS) \
	$(LIBUUID_CFLAGS) \
	$(LIBFASTJSON_CFLAGS) \
	${LIBESTR_CFLAGS} \
	$(LIBYAML_CFLAGS) \
	-I$(top_builddir) \
	-I$(top_srcdir) \
	-I$(top_srcdir)/grammar \
	-I$(top_srcdir)/runtime \
	-I$(top_srcdir)/tools

runtime_unit_stringbuf_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_parser_pri_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_msg_replace_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_ommongodb_date_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS) \
	-I$(top_srcdir)/plugins/ommongodb
runtime_unit_segdisk_state_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_queue_da_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_queue_lease_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_queue_spsc_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_wtp_wakeup_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS) \
	$(WNO_INLINE_CFLAGS)
runtime_unit_imudp_buffer_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS) \
	-I$(top_srcdir)/plugins/imudp
runtime_unit_imfile_path_CPPFLAGS = \
	$(runtime_unit_linkedlist_CPPFLAGS) \
	-I$(top_srcdir)/plugins/imfile

runtime_unit_linkedlist_LDADD = $(RSRT_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
runtime_unit_stringbuf_LDADD = $(LIBESTR_LIBS) $(LIBFASTJSON_LIBS) $(LIBSYSTEMD_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
runtime_unit_parser_pri_LDADD = $(LIBESTR_LIBS) $(LIBFASTJSON_LIBS) $(LIBSYSTEMD_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
runtime_unit_msg_replace_LDADD = $(runtime_unit_linkedlist_LDADD)
runtime_unit_ommongodb_date_LDADD = $(runtime_unit_linkedlist_LDADD)
runtime_unit_segdisk_state_LDADD = $(LIBESTR_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
runtime_unit_queue_da_LDADD = $(LIBESTR_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
# These unit tests pull libestr calls from runtime headers even without optimization.
runtime_unit_queue_lease_LDADD = $(LIBESTR_LIBS) $(PTHREADS_LIBS)
runtime_unit_queue_spsc_LDADD = $(PTHREADS_LIBS) $(SOL_LIBS)
runtime_unit_wtp_wakeup_LDADD = $(LIBESTR_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)

if ENABLE_LIBLOGGING_STDLOG
runtime_unit_linkedlist_CPPFLAGS += $(LIBLOGGING_STDLOG_CFLAGS)
runtime_unit_stringbuf_CPPFLAGS += $(LIBLOGGING_STDLOG_CFLAGS)
runtime_unit_parser_pri_CPPFLAGS += $(LIBLOGGING_STDLOG_CFLAGS)
runtime_unit_msg_replace_CPPFLAGS += $(LIBLOGGING_STDLOG_CFLAGS)
endif

TEST_LIBOVERRIDE_LDFLAGS = -module -shared -avoid-version -rpath $(abs_builddir)

if OS_LINUX
if ENABLE_TESTBENCH
if ENABLE_IMDIAG
TESTS += $(TESTS_RANDOM_PLATFORM_LIMIT)
TESTS += $(TESTS_INTERNAL_MSG_WAKEUP)
if HAVE_LIBYAML
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_RANDOM_PLATFORM_LIMIT_YAML)
endif
endif
check_PROGRAMS += random-range-values
random_range_values_SOURCES = random-range-values.c
check_LTLIBRARIES += librandom_range_read_preload.la
librandom_range_read_preload_la_SOURCES = random-range-read-preload.c
librandom_range_read_preload_la_CFLAGS =
librandom_range_read_preload_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
librandom_range_read_preload_la_LIBADD = $(DL_LIBS) $(PTHREADS_LIBS)
endif
endif
endif

if OS_LINUX
if ENABLE_TESTBENCH
if ENABLE_IMDIAG
if ENABLE_MYSQL
TESTS += $(TESTS_MYSQL_CONNECT)
check_LTLIBRARIES += libmysql_connect_preload.la
libmysql_connect_preload_la_SOURCES = mysql-connect-preload.c
libmysql_connect_preload_la_CPPFLAGS = $(MYSQL_CFLAGS)
libmysql_connect_preload_la_CFLAGS =
libmysql_connect_preload_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
libmysql_connect_preload_la_LIBADD = $(PTHREADS_LIBS)
check_LTLIBRARIES += libmysql_txn_reconnect_preload.la
libmysql_txn_reconnect_preload_la_SOURCES = mysql-txn-reconnect-preload.c
libmysql_txn_reconnect_preload_la_CPPFLAGS = $(MYSQL_CFLAGS)
libmysql_txn_reconnect_preload_la_CFLAGS =
libmysql_txn_reconnect_preload_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
endif
endif
endif
endif

if ENABLE_TESTBENCH
check_LTLIBRARIES += omretrytest.la
omretrytest_la_SOURCES = omretrytest.c
omretrytest_la_CPPFLAGS = -I$(top_srcdir) $(PTHREADS_CFLAGS) $(RSRT_CFLAGS)
omretrytest_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
TESTS += $(TESTS_MINITCP_EXCLUSIVE)
TESTS += $(TESTS_MINITCP_ABORT_RESERVE)
TESTS += $(TESTS_IMFILE_FSTAT_RELEVANCE)
TESTS += $(TESTS_GATHER_CHECK_LOGS)
TESTS += $(TESTS_SIDECAR_PROMETHEUS)
if ENABLE_OMHTTPFS
TESTS += $(TESTS_OMHTTPFS)
endif

if ENABLE_OMCZMQ
check_LTLIBRARIES += libomczmq_socket_options_preload.la
libomczmq_socket_options_preload_la_SOURCES = omczmq-socket-options-preload.c
libomczmq_socket_options_preload_la_CPPFLAGS = $(CZMQ_CFLAGS)
libomczmq_socket_options_preload_la_LIBADD = $(CZMQ_LIBS)
libomczmq_socket_options_preload_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
endif
endif

if ENABLE_TESTBENCH
if ENABLE_OMJOURNAL
if HAVE_SD_JOURNAL_STREAM_FD_WITH_NAMESPACE
check_LTLIBRARIES += liboverride_omjournal_namespace.la
liboverride_omjournal_namespace_la_SOURCES = omjournal_namespace_stream_mock.c
liboverride_omjournal_namespace_la_CFLAGS =
liboverride_omjournal_namespace_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
endif
endif
endif

if ENABLE_TESTBENCH
if ENABLE_IMDIAG
# Keep callback ABI coverage in reduced macOS builds without default tests.
TESTS += $(TESTS_DISK_QUEUE_SERIALIZER)
endif
endif

if ENABLE_TESTBENCH
TESTS += $(TESTS_FLAKE_EVIDENCE_STATUSES)
if ENABLE_IMTCP_TESTS
if ENABLE_IMDIAG
TESTS += $(TESTS_LOCAL_OMFILE_CANCEL)
check_LTLIBRARIES += liblocal_queue_omfile_cancel_preload.la
liblocal_queue_omfile_cancel_preload_la_SOURCES = local-queue-omfile-cancel-preload.c
# External sanitizer symbolizers inherit LD_PRELOAD but do not link its runtime.
# Keep the fixture uninstrumented; daemon synchronization remains intercepted.
liblocal_queue_omfile_cancel_preload_la_CFLAGS =
liblocal_queue_omfile_cancel_preload_la_LINK = $(LIBTOOL) $(AM_V_lt) --tag=CC $(AM_LIBTOOLFLAGS) $(LIBTOOLFLAGS) \
	--mode=link $(CCLD) $(filter-out -fsanitize=%,$(CFLAGS)) \
	$(liblocal_queue_omfile_cancel_preload_la_LDFLAGS) $(filter-out -fsanitize=%,$(LDFLAGS)) -o $@
liblocal_queue_omfile_cancel_preload_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liblocal_queue_omfile_cancel_preload_la_LIBADD = $(DL_LIBS) $(PTHREADS_LIBS)
endif
endif
TESTS += $(TESTS_IMUDP_BUFFER_SIZING) $(TESTS_OMFWD_UDP_SOURCE_FAMILY)
if HAVE_VALGRIND
TESTS += $(TESTS_OMFWD_UDP_SOURCE_FAMILY_VG)
endif
check_LTLIBRARIES += liboverride_gethostname.la
liboverride_gethostname_la_SOURCES = override_gethostname.c
liboverride_gethostname_la_CFLAGS =
liboverride_gethostname_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)

check_LTLIBRARIES += liboverride_gethostname_nonfqdn.la
liboverride_gethostname_nonfqdn_la_SOURCES = override_gethostname_nonfqdn.c
liboverride_gethostname_nonfqdn_la_CFLAGS =
liboverride_gethostname_nonfqdn_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)

check_LTLIBRARIES += liboverride_omfwd_udp_family.la
liboverride_omfwd_udp_family_la_SOURCES = override_omfwd_udp_family.c
liboverride_omfwd_udp_family_la_CFLAGS =
liboverride_omfwd_udp_family_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_omfwd_udp_family_la_LIBADD = $(DL_LIBS)

check_LTLIBRARIES += liboverride_open_highfd.la
liboverride_open_highfd_la_SOURCES = override_open_highfd.c
liboverride_open_highfd_la_CFLAGS =
liboverride_open_highfd_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_open_highfd_la_LIBADD = $(DL_LIBS)

check_LTLIBRARIES += liboverride_getnameinfo_ctrl.la
liboverride_getnameinfo_ctrl_la_SOURCES = override_getnameinfo_ctrl.c
liboverride_getnameinfo_ctrl_la_CFLAGS =
liboverride_getnameinfo_ctrl_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_getnameinfo_ctrl_la_LIBADD = $(DL_LIBS)

check_LTLIBRARIES += liboverride_getaddrinfo.la
liboverride_getaddrinfo_la_SOURCES = override_getaddrinfo.c
liboverride_getaddrinfo_la_CFLAGS =
liboverride_getaddrinfo_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)

if OS_LINUX
check_LTLIBRARIES += liboverride_mkdir_swap.la
liboverride_mkdir_swap_la_SOURCES = override_mkdir_swap.c
liboverride_mkdir_swap_la_CFLAGS =
liboverride_mkdir_swap_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_mkdir_swap_la_LIBADD = $(DL_LIBS)
endif # if OS_LINUX

if ENABLE_IMPTCP
check_LTLIBRARIES += liboverride_epoll_ctl.la
liboverride_epoll_ctl_la_SOURCES = override_epoll_ctl.c
liboverride_epoll_ctl_la_CFLAGS =
liboverride_epoll_ctl_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_epoll_ctl_la_LIBADD = $(DL_LIBS)

check_LTLIBRARIES += liboverride_recv_imptcp.la
liboverride_recv_imptcp_la_SOURCES = override_recv_imptcp.c
liboverride_recv_imptcp_la_CFLAGS =
liboverride_recv_imptcp_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_recv_imptcp_la_LIBADD = $(DL_LIBS)
endif

if OS_LINUX
check_LTLIBRARIES += liboverride_pselect_delay.la
liboverride_pselect_delay_la_SOURCES = override_pselect_delay.c
liboverride_pselect_delay_la_CFLAGS =
liboverride_pselect_delay_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_pselect_delay_la_LIBADD = $(DL_LIBS)
endif # if OS_LINUX

if ENABLE_RELP
if OS_LINUX
check_LTLIBRARIES += liboverride_thread_stack.la
liboverride_thread_stack_la_SOURCES = override_thread_stack.c
liboverride_thread_stack_la_CFLAGS =
liboverride_thread_stack_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_thread_stack_la_LIBADD = $(DL_LIBS) $(PTHREADS_LIBS)
endif # if OS_LINUX
endif # if ENABLE_RELP

if ENABLE_IMFILE_TESTS
if OS_LINUX
check_LTLIBRARIES += liboverride_fstat.la
liboverride_fstat_la_SOURCES = override_fstat.c
liboverride_fstat_la_CFLAGS =
liboverride_fstat_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_fstat_la_LIBADD = $(DL_LIBS) $(PTHREADS_LIBS)
endif # if OS_LINUX
endif # if ENABLE_IMFILE_TESTS

if ENABLE_OPENSSL
check_LTLIBRARIES += liboverride_ossl_send_retry.la
liboverride_ossl_send_retry_la_SOURCES = override_ossl_send_retry.c
# Same uninstrumented build as liblocal_queue_omfile_cancel_preload.la: the
# fixture is preloaded into a sanitized rsyslogd and its symbolizers.
liboverride_ossl_send_retry_la_CFLAGS =
liboverride_ossl_send_retry_la_LINK = $(LIBTOOL) $(AM_V_lt) --tag=CC $(AM_LIBTOOLFLAGS) $(LIBTOOLFLAGS) \
	--mode=link $(CCLD) $(filter-out -fsanitize=%,$(CFLAGS)) \
	$(liboverride_ossl_send_retry_la_LDFLAGS) $(filter-out -fsanitize=%,$(LDFLAGS)) -o $@
liboverride_ossl_send_retry_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
# libssl is linked so that it joins the global scope after this fixture:
# rsyslog loads lmnsd_ossl with local scope, where RTLD_NEXT cannot see it.
liboverride_ossl_send_retry_la_LIBADD = $(OPENSSL_LIBS) $(DL_LIBS) $(PTHREADS_LIBS)

check_LTLIBRARIES += liboverride_ossl_shared_curve.la
liboverride_ossl_shared_curve_la_SOURCES = override_ossl_shared_curve.c
liboverride_ossl_shared_curve_la_CPPFLAGS = $(OPENSSL_CFLAGS)
liboverride_ossl_shared_curve_la_CFLAGS =
liboverride_ossl_shared_curve_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
liboverride_ossl_shared_curve_la_LIBADD = $(OPENSSL_LIBS) $(DL_LIBS) $(PTHREADS_LIBS)
check_PROGRAMS += openssl_shared_curve_probe
openssl_shared_curve_probe_SOURCES = openssl_shared_curve_probe.c
openssl_shared_curve_probe_CPPFLAGS = $(OPENSSL_CFLAGS)
openssl_shared_curve_probe_LDADD = $(OPENSSL_LIBS)
endif

if ENABLE_IMKLOG
if ENABLE_IMKLOG_LINUX
TESTS += $(TESTS_IMKLOG_INTERNALMSGFACILITY)
if HAVE_LIBYAML
TESTS += $(TESTS_IMKLOG_INTERNALMSGFACILITY_YAML)
endif
endif
endif

if ENABLE_OMUDPSPOOF
check_LTLIBRARIES += liboverride_libnet_write_fail.la
liboverride_libnet_write_fail_la_SOURCES = override_libnet_write_fail.c
liboverride_libnet_write_fail_la_CFLAGS =
liboverride_libnet_write_fail_la_LDFLAGS = $(TEST_LIBOVERRIDE_LDFLAGS)
endif

check_PROGRAMS += tcpflood chkseq msleep randomgen \
	diagtalker uxsockrcvr syslog_caller inputfilegen minitcpsrv \
	omrelp_dflt_port \
	mangle_qi \
	have_relpSrvSetOversizeMode \
	have_relpEngineSetTLSLibByName \
	have_relpSrvSetTlsConfigCmd \
	check_relpEngineVersion \
	test_id
if ENABLE_JOURNAL_TESTS
if ENABLE_IMJOURNAL
check_PROGRAMS += journal_print
endif
endif # if ENABLE_JOURNAL_TESTS
TESTS += $(TESTS_LOCAL_QUEUE_CONFIG) $(TESTS_STATSLOG_PERCENT) $(TESTS_JSONF_AUTO) $(TESTS_LOCAL_QUEUE_STATS_HELPER)
TESTS += $(TESTS_LOCAL_OMFILE_ACTIVATION)
if HAVE_LIBYAML
TESTS += $(TESTS_IMMARK_INTERVAL_YAML)
TESTS += $(TESTS_LOCAL_QUEUE_CONFIG_YAML)
TESTS += $(TESTS_LOCAL_OMFILE_YAML)
TESTS += $(TESTS_JSONF_AUTO_YAML)
TESTS += $(TESTS_TEMPLATE_CEE_SHORT_YAML)
TESTS += $(TESTS_CONFIG_LOAD_ABORT_YAML)
endif
if ENABLE_IMDIAG
TESTS += $(TESTS_CONFIG_RELOAD_LEGACY)
TESTS += $(TESTS_CONFIG_LOAD_TWICE_MM)
if HAVE_LIBYAML
TESTS += $(TESTS_CONFIG_LOAD_TWICE_MM_YAML)
endif
if ENABLE_OMSTDOUT
TESTS += $(TESTS_CONFIG_RELOAD_OMSTDOUT)
endif
endif
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_CONFIG_LOAD_TWICE)
if ENABLE_IMDIAG
TESTS += $(TESTS_RELOAD_GATE_IMTCP)
if ENABLE_OMRULESET
TESTS += $(TESTS_RELOAD_GATE_OMRULESET_IMTCP)
endif
endif
if HAVE_LIBYAML
TESTS += $(TESTS_CONFIG_LOAD_TWICE_YAML)
endif
endif
if ENABLE_IMDIAG
if ENABLE_IMPSTATS
if ENABLE_IMFILE
if ENABLE_IMPTCP
TESTS += $(TESTS_CONFIG_LOAD_TWICE_INPUTS)
if HAVE_LIBYAML
TESTS += $(TESTS_CONFIG_LOAD_TWICE_INPUTS_YAML)
endif
endif
endif
endif
endif
if ENABLE_IMDIAG
if HAVE_LIBYAML
TESTS += $(TESTS_RELOAD_REPORT_YAML)
if ENABLE_IMPSTATS
TESTS += $(TESTS_RELOAD_REPORT_IMPSTATS_YAML)
endif
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_RELOAD_REPORT_IMTCP_YAML)
endif
endif
if ENABLE_IMPSTATS
TESTS += $(TESTS_RELOAD_REPORT_IMPSTATS)
endif
endif
if ENABLE_IMDIAG
TESTS += $(TESTS_QUEUE_SAMPLING)
if HAVE_LIBYAML
TESTS += $(TESTS_QUEUE_SAMPLING_LIBYAML)
endif
TESTS += $(TESTS_LOCAL_QUEUE_IMDIAG)
if ENABLE_IMPSTATS
TESTS += $(TESTS_LOCAL_QUEUE_IMDIAG_IMPSTATS)
TESTS += $(TESTS_LOCAL_QUEUE_IMDIAG_IMPSTATS_OMTESTING)
endif
endif
if ENABLE_IMTCP_TESTS
if ENABLE_IMDIAG
TESTS += $(TESTS_LOCAL_QUEUE_STARTUP_FAILURE)
endif
if ENABLE_IMPSTATS
if ENABLE_IMDIAG
TESTS += $(TESTS_QUEUE_DISCARD_SEVERITY_NAME)
TESTS += $(TESTS_LOCAL_QUEUE)
TESTS += $(TESTS_LOCAL_QUEUE_FAILURES)
if ENABLE_INET
TESTS += $(TESTS_LOCAL_QUEUE_INET)
endif
if ENABLE_ELASTICSEARCH_TESTS
TESTS += $(TESTS_LOCAL_QUEUE_ELASTICSEARCH)
endif
if ENABLE_IMTCP_EPOLL
TESTS += $(TESTS_LOCAL_QUEUE_EPOLL)
TESTS += $(TESTS_LOCAL_QUEUE_PRODUCER_LIFECYCLE)
endif
endif
endif
endif

if ENABLE_GSSAPI
TESTS += $(TESTS_GSSAPI)
if ENABLE_GSSAPI_STREAM_PROTOTYPE
if ENABLE_IMTCP_TESTS
TESTS += gssapi-interop.sh
endif
endif
if HAVE_LIBYAML
TESTS += $(TESTS_GSSAPI_LIBYAML)
endif # HAVE_LIBYAML
endif



if ENABLE_ELASTICSEARCH
TESTS += $(TESTS_OMELASTICSEARCH_STUB)
if HAVE_LIBYAML
TESTS += $(TESTS_OMELASTICSEARCH_STUB_YAML)
endif # HAVE_LIBYAML
endif

if ENABLE_ELASTICSEARCH_TESTS_MINIMAL
TESTS += $(TESTS_ELASTICSEARCH_MINIMAL)

es-basic-bulk.log: es-basic.log
es-basic-server.log: es-basic-bulk.log

# special "test" for stopping ES once all ES tests are done
elasticsearch-stop.log: es-basic-bulk.log


if HAVE_VALGRIND
TESTS += $(TESTS_ELASTICSEARCH_MINIMAL_VALGRIND)
es-basic-vg.log: es-basic-bulk.log
# for next if block:
es-basic-server.log: es-basic-vg.log
elasticsearch-stop.log: es-basic-vg.log
if ENABLE_HELGRIND

TESTS += $(TESTS_ELASTICSEARCH_MINIMAL_HELGRIND)

es-basic-vgthread.log: es-basic-vg.log
# for next if block:
es-basic-server.log: es-basic-vgthread.log
elasticsearch-stop.log: es-basic-vgthread.log
endif # ENABLE_HELGRIND
endif # HAVE_VALGRIND
endif # ENABLE_ELASTICSEARCH_TESTS_MINIMAL






if ENABLE_ELASTICSEARCH_TESTS
TESTS += $(TESTS_ELASTICSEARCH_SERVER)

es-basic-server.log: es-basic-bulk.log
es-execOnlyWhenPreviousSuspended.log: es-basic-server.log
es-maxbytes-bulk.log: es-execOnlyWhenPreviousSuspended.log
es-basic-errfile-empty.log: es-maxbytes-bulk.log
es-basic-errfile-popul.log: es-basic-errfile-empty.log
es-bulk-errfile-empty.log: es-basic-errfile-popul.log
es-bulk-errfile-popul.log: es-bulk-errfile-empty.log
diskqueue-multithread-es.log: es-bulk-errfile-popul.log
es-writeoperation.log: diskqueue-multithread-es.log
elasticsearch-stop.log: es-writeoperation.log

if ENABLE_IMPSTATS
TESTS += $(TESTS_ELASTICSEARCH_IMPSTATS)

es-basic-ha.log: es-writeoperation.log
es-bulk-response-errors.log: es-basic-ha.log
es-bulk-retry.log: es-bulk-response-errors.log
elasticsearch-stop.log: es-bulk-retry.log
endif

if ENABLE_IMFILE
TESTS += $(TESTS_ELASTICSEARCH_IMFILE)

es-bulk-errfile-popul-def-format.log: es-bulk-retry.log
es-bulk-errfile-popul-erronly.log: es-bulk-errfile-popul-def-format.log
es-bulk-errfile-popul-erronly-interleaved.log: es-bulk-errfile-popul-erronly.log
es-bulk-errfile-popul-def-interleaved.log: es-bulk-errfile-popul-erronly-interleaved.log
elasticsearch-stop.log: es-bulk-errfile-popul-def-interleaved.log
endif

if HAVE_VALGRIND
TESTS += $(TESTS_ELASTICSEARCH_VALGRIND)

es-basic-bulk-vg.log: es-writeoperation.log
es-basic-bulk-vg.log: es-bulk-retry.log
es-basic-bulk-vg.log: es-bulk-errfile-popul-def-interleaved.log
es-basic-ha-vg.log: es-basic-bulk-vg.log
elasticsearch-stop.log: es-basic-ha-vg.log
endif
endif # if ENABLE_ELASTICSEARCH_TESTS




# Helper skeletons which are required by other active tests but should not be run standalone

# The following tests were found to be distributed (in EXTRA_DIST) but not executed
# (missing from TESTS) in the main branch. They likely have pre-existing issues
# (e.g. expired certificates, timing races) and should be audited before re-enabling.












if ENABLE_DEFAULT_TESTS
TESTS += $(TESTS_DEFAULT)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_TOCEF_IMTCP)
endif # ENABLE_IMTCP_TESTS
TESTS += $(TESTS_IMUXSOCK_FIXPID)
if ENABLE_IMKLOG
if ENABLE_IMKLOG_LINUX
TESTS += $(TESTS_IMKLOG_KTEXT)
if HAVE_LIBYAML
TESTS += $(TESTS_IMKLOG_KTEXT_YAML)
endif
endif
endif
TESTS += $(TESTS_MERMAID_OFFLINE)
TESTS += $(TESTS_QUEUE_BENCHMARK_ORACLE)
TESTS += $(TESTS_QUEUE_LEASE)
TESTS += $(TESTS_IMUDP_HOSTNAME_ACL)
TESTS += $(TESTS_QUEUE_BENCHMARK_THROUGHPUT_CONFIG)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_QUEUE_BENCHMARK_LATENCY_ORACLE)
TESTS += $(TESTS_QUEUE_BENCHMARK_THROUGHPUT_LOCAL)
endif
TESTS += $(TESTS_WTP_TARGETED_WAKEUP)
TESTS += $(TESTS_OMPIPE_LEGACY_PATH)
TESTS += $(TESTS_OMPIPE_HIGH_FD)
if HAVE_LIBYAML
TESTS += $(TESTS_OMPIPE_HIGH_FD_YAML)
endif # HAVE_LIBYAML
TESTS += $(TESTS_OMPIPE_MODULE_TEMPLATE)
TESTS += $(TESTS_JSON_OMITIFZERO)
TESTS += $(TESTS_SEGMENTED_DISK_QUEUE)
if ENABLE_SEGQUEUE_TOOL
TESTS += $(TESTS_SEGQUEUE_TOOL)
endif
if ENABLE_IMPSTATS
TESTS += $(TESTS_QUEUE_SHUTDOWN_SAVE)
TESTS += $(TESTS_SEGMENTED_DISK_QUEUE_IMPSTATS)
endif
if HAVE_LIBYAML
TESTS += $(TESTS_SEGMENTED_DISK_QUEUE_LIBYAML)
endif

if ENABLE_MMSNAREPARSE
TESTS += $(TESTS_MMSNAREPARSE_MINIMAL)
if HAVE_LIBYAML
TESTS += $(TESTS_LIBYAML_MMSNAREPARSE)
endif # HAVE_LIBYAML
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_MMSNAREPARSE_IMTCP)
endif # ENABLE_IMTCP_TESTS
if HAVE_VALGRIND
TESTS += $(TESTS_MMSNAREPARSE_VALGRIND)
endif
endif

if ENABLE_OMSENDERTRACK
TESTS += $(TESTS_OMSENDERTRACK)
if HAVE_VALGRIND
TESTS += $(TESTS_OMSENDERTRACK_VALGRIND)
endif # if HAVE_VALGRIND
if HAVE_LIBYAML
TESTS += $(TESTS_OMSENDERTRACK_LIBYAML)
endif
endif

if ENABLE_LIBZSTD
TESTS += $(TESTS_LIBZSTD)
if HAVE_VALGRIND
TESTS += $(TESTS_LIBZSTD_VALGRIND)
endif # if HAVE_VALGRIND
endif

if ENABLE_LIBGCRYPT
TESTS += $(TESTS_LIBGCRYPT)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_LIBGCRYPT_IMTCP)
endif # ENABLE_IMTCP_TESTS
endif # ENABLE_LIBGCRYPT
if HAVE_VALGRIND
# note if the same test is added multiple times, it still is only executed once!
if ENABLE_GNUTLS_TESTS
TESTS += $(TESTS_GNUTLS_WRONG_OPT)
endif # ENABLE_GNUTLS_TESTS
if ENABLE_OSSL
TESTS += $(TESTS_OSSL_WRONG_OPT)
endif # ENABLE_OSSL
TESTS += $(TESTS_DEFAULT_VALGRIND)
TESTS += $(TESTS_OMPIPE_LEGACY_PATH_VALGRIND)
if ENABLE_LIBGCRYPT
TESTS += $(TESTS_LIBGCRYPT_VALGRIND)
endif # ENABLE_LIBGCRYPT
endif # HAVE_VALGRIND
if HAVE_LIBYAML
TESTS += $(TESTS_LIBYAML)
TESTS += $(TESTS_LIBYAML_NET_SENDTIMEOUT)
TESTS += $(TESTS_LIBYAML_OMFILE_SIZELIMIT)
TESTS += $(TESTS_LIBYAML_OMFWD_NETNS)
TESTS += $(TESTS_RATELIMIT_LEAK_YAML)
TESTS += $(TESTS_IMUDP_BUFFER_SIZING_LIBYAML) $(TESTS_OMFWD_UDP_SOURCE_FAMILY_LIBYAML)
TESTS += $(TESTS_LIBYAML_MMEXTERNAL_SETPROP)
TESTS += $(TESTS_LIBYAML_PROPFILT_REGEX)
if ENABLE_INOTIFY
TESTS += $(TESTS_RATELIMIT_WATCH)
endif # ENABLE_INOTIFY
if ENABLE_IMPTCP
if ENABLE_MMJSONPARSE
TESTS += $(TESTS_LIBYAML_IMPTCP_MMJSONPARSE)
endif # ENABLE_MMJSONPARSE
endif # ENABLE_IMPTCP
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_LIBYAML_IMTCP)
if ENABLE_MBEDTLS
TESTS += $(TESTS_LIBYAML_IMTCP_MBEDTLS)
endif # ENABLE_MBEDTLS
if ENABLE_OSSL
TESTS += $(TESTS_LIBYAML_IMTCP_OSSL)
endif # ENABLE_OSSL
if ENABLE_GNUTLS_TESTS
TESTS += $(TESTS_LIBYAML_IMTCP_GNUTLS)
endif # ENABLE_GNUTLS_TESTS
endif # ENABLE_IMTCP_TESTS
if ENABLE_OSSL
TESTS += $(TESTS_LIBYAML_OSSL)
endif # ENABLE_OSSL
if ENABLE_IMHTTP
TESTS += $(TESTS_LIBYAML_IMHTTP)
TESTS += $(TESTS_IMHTTP_RATELIMIT_YAML)
endif # ENABLE_IMHTTP
if ENABLE_OMSTDOUT
TESTS += $(TESTS_LIBYAML_OMSTDOUT)
endif # ENABLE_OMSTDOUT
endif # HAVE_LIBYAML
endif # ENABLE_DEFAULT_TESTS



if ENABLE_ELASTICSEARCH
TESTS += $(TESTS_OMELASTICSEARCH_RETRY_ITEM)
if HAVE_LIBYAML
TESTS += $(TESTS_OMELASTICSEARCH_RETRY_ITEM_YAML)
TESTS += $(TESTS_OMELASTICSEARCH_URL_ENCODING_YAML)
endif # HAVE_LIBYAML
endif # ENABLE_ELASTICSEARCH

if ENABLE_OMHTTP
TESTS += $(TESTS_OMHTTP)
if HAVE_LIBYAML
TESTS += $(TESTS_OMHTTP_YAML)
TESTS += $(TESTS_OMHTTP_RATELIMIT_YAML)
endif
if HAVE_VALGRIND
TESTS += $(TESTS_OMHTTP_VALGRIND)
endif
endif

if ENABLE_IMKLOG
TESTS += $(TESTS_IMKLOG_LOGPATH)
if HAVE_LIBYAML
TESTS += $(TESTS_IMKLOG_LOGPATH_YAML)
endif
endif

if ENABLE_IMFIFO
TESTS += imfifo.sh
TESTS += imfifo-startup-failure.sh
TESTS += imfifo-nonblocking.sh
TESTS += yaml-imfifo-nonblocking.sh
if HAVE_VALGRIND
TESTS += imfifo-vg.sh
endif
if HAVE_LIBYAML
TESTS += yaml-imfifo.sh
endif
endif


if ENABLE_IMKLOG
TESTS += $(TESTS_IMKLOG_MAXLINE)
if HAVE_LIBYAML
TESTS += $(TESTS_IMKLOG_MAXLINE_YAML)
endif
endif

if ENABLE_EXTENDED_TESTS
# random.sh is temporarily disabled as it needs some work
# to rsyslog core to complete in reasonable time
#TESTS += random.sh
if ENABLE_IMFILE_TESTS
TESTS += $(TESTS_IMFILE_EXTENDED)
endif # ENABLE_IMFILE_TESTS
endif



if ENABLE_IMFILE_TESTS
TESTS += $(TESTS_IMFILE)
TESTS += $(TESTS_IMFILE_LINK_OWNER)

if ENABLE_MMNORMALIZE
TESTS += $(TESTS_IMFILE_MMNORMALIZE)
endif
if ENABLE_IMPSTATS
TESTS += $(TESTS_IMFILE_IMPSTATS)
if HAVE_LIBYAML
TESTS += $(TESTS_IMFILE_IMPSTATS_YAML)
endif # HAVE_LIBYAML
endif
if HAVE_LIBYAML
TESTS += $(TESTS_IMFILE_YAML)
TESTS += $(TESTS_IMFILE_LINK_OWNER_YAML)
endif # HAVE_LIBYAML

if HAVE_VALGRIND
TESTS += $(TESTS_IMFILE_VALGRIND)

if ENABLE_HELGRIND
TESTS += $(TESTS_IMFILE_HELGRIND)
endif #  ENABLE_HELGRIND

if ENABLE_MMNORMALIZE
TESTS += $(TESTS_IMFILE_MMNORMALIZE_VALGRIND)
endif # ENABLE_MMNORMALIZE

endif # HAVE_VALGRIND

endif # ENABLE_IMFILE_TESTS






if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_IMTCP)
if ENABLE_IMPTCP
TESTS += $(TESTS_IMTCP_IMPTCP)
endif # ENABLE_IMPTCP
TESTS += $(TESTS_RSCRIPT_REPLACE_LIMIT)
if ENABLE_IMTCP_EPOLL
TESTS += $(TESTS_IMTCP_EPOLL)
else
TESTS += $(TESTS_IMTCP_POLL)
endif
TESTS += $(TESTS_IMTCP_STREAM_ALWAYS_ZLIB)
if ENABLE_LIBZSTD
TESTS += $(TESTS_IMTCP_STREAM_ALWAYS_ZSTD)
if HAVE_LIBYAML
TESTS += $(TESTS_IMTCP_STREAM_ALWAYS_ZSTD_YAML)
endif # HAVE_LIBYAML
endif # ENABLE_LIBZSTD

if HAVE_LIBYAML
TESTS += $(TESTS_IMTCP_YAML)
TESTS += $(TESTS_RATELIMIT_LEAK_IMTCP_YAML)
endif # HAVE_LIBYAML
if ENABLE_IMPTCP
TESTS += $(TESTS_RATELIMIT)
endif # ENABLE_IMPTCP
if HAVE_LIBYAML
TESTS += $(TESTS_RATELIMIT_YAML)
endif # HAVE_LIBYAML

if HAVE_VALGRIND
TESTS += $(TESTS_IMTCP_VALGRIND)
endif # HAVE_VALGRIND
if ENABLE_IMTCP_EPOLL
if ENABLE_IMPSTATS
TESTS += $(TESTS_IMTCP_IMPSTATS)
if HAVE_LIBYAML
TESTS += $(TESTS_LIBYAML_IMTCP_IMPSTATS_SENDERS)
endif # HAVE_LIBYAML
TESTS += $(TESTS_IMTCP_STREAM_ALWAYS_ZLIB_IMPSTATS)
if ENABLE_LIBZSTD
TESTS += $(TESTS_IMTCP_STREAM_ALWAYS_ZSTD_IMPSTATS)
endif # ENABLE_LIBZSTD
endif # ENABLE_IMPSTATS
endif # ENABLE_IMTCP_EPOLL
endif # ENABLE_IMTCP_TESTS



if ENABLE_SNMP
TESTS += $(TESTS_SNMP_MINIMAL)
if HAVE_LIBYAML
TESTS += $(TESTS_SNMP_YAML)
endif
if ENABLE_SNMP_TESTS
TESTS += $(TESTS_SNMP_FULL)
endif # if ENABLE_SNMP_TESTS
endif # if ENABLE_SNMP


# YAML companions of tests registered above.
TESTS_GCRY_INFO_YAML = yaml-omfile-gcry-invalid-info.sh
TESTS_GCRY_INFO_YAML_VALGRIND = yaml-omfile-gcry-invalid-info-vg.sh
EXTRA_DIST += $(TESTS_GCRY_INFO_YAML) $(TESTS_GCRY_INFO_YAML_VALGRIND)
if ENABLE_LIBGCRYPT
if HAVE_LIBYAML
TESTS += $(TESTS_GCRY_INFO_YAML)
if HAVE_VALGRIND
TESTS += $(TESTS_GCRY_INFO_YAML_VALGRIND)
endif # HAVE_VALGRIND
endif # HAVE_LIBYAML
endif # ENABLE_LIBGCRYPT

if ENABLE_MMCOUNT
TESTS += $(TESTS_MMCOUNT)
if HAVE_LIBYAML
TESTS += $(TESTS_MMCOUNT_YAML)
endif
endif

if ENABLE_MMUTF8FIX
TESTS += $(TESTS_MMUTF8FIX)
endif # if ENABLE_MMUTF8FIX

if ENABLE_MMUTF8FIX
if HAVE_LIBYAML
TESTS += $(TESTS_MMUTF8FIX_YAML)
endif # HAVE_LIBYAML
endif # if ENABLE_MMUTF8FIX

if ENABLE_MMUTF8FIX
if ENABLE_MMPSTRUCDATA
TESTS += $(TESTS_MMUTF8FIX_SD)
endif # if ENABLE_MMPSTRUCDATA
endif # if ENABLE_MMUTF8FIX


if ENABLE_MMSNMPTRAPD
TESTS += $(TESTS_MMSNMPTRAPD_SEVERITY)
if HAVE_LIBYAML
TESTS += $(TESTS_MMSNMPTRAPD_SEVERITY_YAML)
endif
endif

if ENABLE_MMAITAG
TESTS += $(TESTS_MMAITAG)
endif


if ENABLE_MAIL
TESTS += $(TESTS_MAIL)
if HAVE_LIBYAML
TESTS += $(TESTS_MAIL_YAML)
endif # if HAVE_LIBYAML
if ENABLE_MMJSONPARSE
TESTS += $(TESTS_MAIL_MMJSONPARSE)
endif # if ENABLE_MMJSONPARSE
endif # if ENABLE_MAIL


if ENABLE_MMANON
TESTS += $(TESTS_MMANON)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_MMANON_IMTCP)
endif # ENABLE_IMTCP_TESTS
endif # if ENABLE_MMANON



if ENABLE_CLICKHOUSE
TESTS += $(TESTS_CLICKHOUSE_HTTP)
if HAVE_LIBYAML
TESTS += $(TESTS_CLICKHOUSE_HTTP_LIBYAML)
endif
endif

if ENABLE_CLICKHOUSE_TESTS
TESTS += $(TESTS_CLICKHOUSE)
if HAVE_LIBYAML
TESTS += $(TESTS_CLICKHOUSE_LIBYAML)
endif

clickhouse-basic.log: clickhouse-start.log
clickhouse-dflt-tpl.log: clickhouse-basic.log
clickhouse-sql-escape.log: clickhouse-dflt-tpl.log
clickhouse-retry-error.log: clickhouse-sql-escape.log
clickhouse-load.log: clickhouse-retry-error.log
clickhouse-bulk.log: clickhouse-load.log
clickhouse-bulk-load.log: clickhouse-bulk.log
clickhouse-limited-batch.log: clickhouse-bulk-load.log
clickhouse-select.log: clickhouse-limited-batch.log
clickhouse-errorfile.log: clickhouse-select.log
clickhouse-wrong-quotation-marks.log: clickhouse-errorfile.log
clickhouse-wrong-template-option.log: clickhouse-wrong-quotation-marks.log
clickhouse-wrong-insert-syntax.log: clickhouse-wrong-template-option.log
clickhouse-stop.log: clickhouse-wrong-insert-syntax.log

if HAVE_VALGRIND
TESTS += $(TESTS_CLICKHOUSE_VALGRIND)

clickhouse-basic-vg.log: clickhouse-wrong-insert-syntax.log
clickhouse-load-vg.log: clickhouse-basic-vg.log
clickhouse-bulk-vg.log: clickhouse-load-vg.log
clickhouse-bulk-load-vg.log: clickhouse-bulk-vg.log
clickhouse-stop.log: clickhouse-bulk-load-vg.log
endif # VALGRIND
endif # CLICKHOUSE_TESTS


if ENABLE_UUID
TESTS += $(TESTS_UUID)
endif

# YAML companion of a test registered above.
TESTS_GCRY_PADDING_YAML = yaml-omfile-gcry-padding.sh
EXTRA_DIST += $(TESTS_GCRY_PADDING_YAML)
if ENABLE_LIBGCRYPT
if HAVE_LIBYAML
TESTS += $(TESTS_GCRY_PADDING_YAML)
endif # HAVE_LIBYAML
endif # ENABLE_LIBGCRYPT

if ENABLE_LIBFAKETIME
TESTS += $(TESTS_LIBFAKETIME)

# now come faketime tests that utilize mmnormalize - aka "no endif here"
if ENABLE_MMNORMALIZE
TESTS += $(TESTS_MMNORMALIZE_FAKETIME)
endif
endif



if ENABLE_PGSQL
TESTS += $(TESTS_PGSQL_CONFIG)

if ENABLE_PGSQL_TESTS
TESTS += $(TESTS_PGSQL)
if HAVE_LIBYAML
TESTS += $(TESTS_LIBYAML_PGSQL)
endif # HAVE_LIBYAML

if ENABLE_IMPSTATS
TESTS += $(TESTS_PGSQL_STATS)

pgsql-stats.log: pgsql-basic.log
pgsql-long-syslogtag.log: pgsql-stats.log
else
pgsql-long-syslogtag.log: pgsql-basic.log
endif
pgsql-basic-cnf6.log: pgsql-long-syslogtag.log
pgsql-basic-threads-cnf6.log: pgsql-basic-cnf6.log
pgsql-template.log: pgsql-basic-threads-cnf6.log
pgsql-template-cnf6.log: pgsql-template.log
pgsql-actq-mt-withpause.log: pgsql-template-cnf6.log
pgsql-template-threads-cnf6.log: pgsql-actq-mt-withpause.log
pgsql-large-result.log: pgsql-template-threads-cnf6.log
if HAVE_LIBYAML
yaml-pgsql-large-result.log: pgsql-large-result.log
endif # HAVE_LIBYAML
if HAVE_VALGRIND
TESTS += $(TESTS_PGSQL_VALGRIND)

if HAVE_LIBYAML
pgsql-basic-vg.log: yaml-pgsql-large-result.log
else
pgsql-basic-vg.log: pgsql-large-result.log
endif # HAVE_LIBYAML
pgsql-template-vg.log: pgsql-basic-vg.log
pgsql-basic-cnf6-vg.log: pgsql-template-vg.log
pgsql-template-cnf6-vg.log: pgsql-basic-cnf6-vg.log
pgsql-actq-mt-withpause-vg.log: pgsql-template-cnf6-vg.log
endif
endif
endif





if ENABLE_MYSQL_TESTS
TESTS += $(TESTS_MYSQL)

MYSQL_PARALLEL_LOGS = \
	$(filter-out mysqld-start.log mysqld-stop.log, $(TESTS_MYSQL:.sh=.log))

if HAVE_VALGRIND
TESTS += $(TESTS_MYSQL_VALGRIND)

MYSQL_PARALLEL_LOGS += $(TESTS_MYSQL_VALGRIND:.sh=.log)
endif

if ENABLE_OMLIBDBI # we piggy-back on MYSQL_TESTS as we need the same environment
TESTS += $(TESTS_LIBDBI)

MYSQL_PARALLEL_LOGS += $(TESTS_LIBDBI:.sh=.log)

if HAVE_VALGRIND
TESTS += $(TESTS_LIBDBI_VALGRIND)

MYSQL_PARALLEL_LOGS += $(TESTS_LIBDBI_VALGRIND:.sh=.log)
endif
endif

# This test changes the MySQL server's global wait_timeout; run it only after
# all other MySQL-backed tests have completed.
mysql-reconnect-timeout.log: $(filter-out mysql-reconnect-timeout.log, $(MYSQL_PARALLEL_LOGS))

# MySQL tests use one shared server but each test creates its own database.
# Start the server once, run independent database tests in parallel, then stop
# the server only after all MySQL-backed tests have completed.
$(MYSQL_PARALLEL_LOGS): mysqld-start.log
mysqld-stop.log: $(MYSQL_PARALLEL_LOGS)
endif #  MYSQL_TESTS



if ENABLE_FMHTTP
TESTS += $(TESTS_FMHTTP)
if HAVE_LIBYAML
TESTS += $(TESTS_FMHTTP_YAML)
endif # HAVE_LIBYAML
if HAVE_VALGRIND
TESTS += $(TESTS_FMHTTP_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_FMHTTP





if ENABLE_ROOT_TESTS
TESTS += $(TESTS_ROOT)
if ENABLE_IP
TESTS += $(TESTS_ROOT_IP)
endif
if HAVE_VALGRIND
TESTS += $(TESTS_ROOT_VALGRIND)
endif
endif

# see comments in configure.ac on flaky tests for important details!!!


if ENABLE_FLAKY_TESTS
#TESTS +=
#
if ENABLE_OMHTTP
TESTS += $(TESTS_OMHTTP_FLAKY)
if HAVE_VALGRIND
TESTS += $(TESTS_OMHTTP_FLAKY_VALGRIND)
endif # end if HAVE_VALGRIND
endif # end if ENABLE_OMHTTP
endif # end if ENABLE_FLAKY_TESTS




if ENABLE_IMKLOG
if ENABLE_IMKLOG_LINUX
TESTS += $(TESTS_IMKLOG_CONSOLELOGLEVEL)
TESTS += $(TESTS_IMKLOG_KERNEL_TIMESTAMP)
if HAVE_LIBYAML
TESTS += $(TESTS_IMKLOG_KERNEL_TIMESTAMP_YAML)
endif
endif
endif


if ENABLE_JOURNAL_TESTS
if ENABLE_IMJOURNAL
TESTS += $(TESTS_IMJOURNAL)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_IMJOURNAL_IMTCP)
endif
if HAVE_LIBYAML
TESTS += $(TESTS_IMJOURNAL_YAML)
TESTS += $(TESTS_IMJOURNAL_LIBYAML)
endif
if HAVE_VALGRIND
TESTS += $(TESTS_IMJOURNAL_VALGRIND)
endif
endif

if ENABLE_OMJOURNAL
TESTS += $(TESTS_OMJOURNAL)
endif
endif #if ENABLE_JOURNAL_TESTS

# This test interposes the v256 namespace stream API, so it does not need a
# live journald namespace and remains runnable in regular PR check containers.
if ENABLE_TESTBENCH
if ENABLE_OMJOURNAL
if HAVE_SD_JOURNAL_STREAM_FD_WITH_NAMESPACE
TESTS += $(TESTS_OMJOURNAL_NAMESPACE)
endif
endif
endif



if ENABLE_IMPROG
TESTS += $(TESTS_IMPROG)
if HAVE_VALGRIND
TESTS += $(TESTS_IMPROG_VALGRIND)
endif # ENABLE_IMPROG
endif



if ENABLE_MMDARWIN
TESTS += $(TESTS_MMDARWIN)
if HAVE_VALGRIND
TESTS += $(TESTS_MMDARWIN_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_IMPROG



if ENABLE_OMPROG
TESTS += $(TESTS_OMPROG)
if HAVE_VALGRIND
TESTS += $(TESTS_OMPROG_VALGRIND)
endif
endif



if ENABLE_OMOTEL
TESTS += $(TESTS_OMOTEL)
endif



if ENABLE_OMKAFKA
if ENABLE_IMKAFKA
TESTS += $(TESTS_OMKAFKA_IMKAFKA_NO_SERVICE)
endif # if ENABLE_IMKAFKA
endif # if ENABLE_OMKAFKA

if ENABLE_OMKAFKA
TESTS += $(TESTS_OMKAFKA_NO_SERVICE)

if ENABLE_IMKAFKA
if ENABLE_KAFKA_TESTS
TESTS += $(TESTS_KAFKA_SELFTEST)
if HAVE_VALGRIND
TESTS += $(TESTS_KAFKA_VALGRIND)
endif
TESTS += $(TESTS_KAFKA)
if ENABLE_IMPSTATS
TESTS += $(TESTS_KAFKA_IMPSTATS)
endif # ENABLE_IMPSTATS
if HAVE_LIBYAML
TESTS += $(TESTS_KAFKA_YAML)
if ENABLE_IMPSTATS
TESTS += $(TESTS_KAFKA_IMPSTATS_YAML)
endif # ENABLE_IMPSTATS
endif

if HAVE_VALGRIND
omkafka-vg.log: kafka-selftest.log
imkafka-vg.log: omkafka-vg.log
omkafka.log: imkafka-vg.log
else
omkafka.log: kafka-selftest.log
endif
imkafka.log: omkafka.log
imkafka-backgrounded.log: imkafka.log
imkafka-config-err-ruleset.log: imkafka-backgrounded.log
imkafka-config-err-param.log: imkafka-config-err-ruleset.log
imkafka-hang-on-no-kafka.log: imkafka-config-err-param.log
imkafka-hang-other-action-on-no-kafka.log: imkafka-hang-on-no-kafka.log
imkafka_multi_single.log: imkafka-hang-other-action-on-no-kafka.log
sndrcv_kafka.log: imkafka_multi_single.log
imkafka_multi_group.log: sndrcv_kafka.log
imkafka_multi_topic.log: imkafka_multi_group.log
sndrcv_kafka_multi_topics.log: imkafka_multi_topic.log
omkafkadynakey.log: sndrcv_kafka_multi_topics.log
omkafka-headers.log: omkafkadynakey.log
imkafka-json-split-valid.log: omkafka-headers.log
imkafka-json-split-empty.log: imkafka-json-split-valid.log
imkafka-json-split-invalid.log: imkafka-json-split-empty.log
imkafka-json-split-nonarray.log: imkafka-json-split-invalid.log
imkafka-json-split-timestamp.log: imkafka-json-split-nonarray.log
omkafka-batch-too-large-load.log: imkafka-json-split-timestamp.log
omkafka-batch-too-large-shutdown.log: omkafka-batch-too-large-load.log
yaml-omkafka-batch-too-large-load.log: yaml-imkafka-json-split-valid.log
yaml-omkafka-batch-too-large-shutdown.log: yaml-omkafka-batch-too-large-load.log
if ENABLE_IMPSTATS
omkafka-batch-too-large.log: omkafka-batch-too-large-shutdown.log
yaml-imkafka-json-split-valid.log: omkafka-batch-too-large.log
yaml-omkafka-batch-too-large.log: yaml-omkafka-batch-too-large-shutdown.log
else
yaml-imkafka-json-split-valid.log: omkafka-batch-too-large-shutdown.log
endif # ENABLE_IMPSTATS

endif
endif
endif



if ENABLE_OMAZUREEVENTHUBS
if ENABLE_OMAZUREEVENTHUBS_TESTS
TESTS += $(TESTS_OMAZUREEVENTHUBS)
if HAVE_VALGRIND
TESTS += $(TESTS_OMAZUREEVENTHUBS_VALGRIND)
endif
endif
endif

if ENABLE_OMAZUREDCE
if ENABLE_OMAZUREDCE_TESTS
TESTS += $(TESTS_OMAZUREDCE)
if HAVE_LIBYAML
TESTS += $(TESTS_OMAZUREDCE_YAML)
endif
if HAVE_VALGRIND
TESTS += $(TESTS_OMAZUREDCE_VALGRIND)
endif
endif
endif

if ENABLE_OMAWSLOGSHLC
if ENABLE_OMAWSLOGSHLC_TESTS
TESTS += $(TESTS_OMAWSLOGSHLC)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_OMAWSLOGSHLC_IMTCP)
endif
endif
endif

if ENABLE_OMKINESIS
TESTS += $(TESTS_OMKINESIS)
if HAVE_LIBYAML
TESTS += $(TESTS_OMKINESIS_YAML)
endif
endif



if ENABLE_IMDOCKER
# The mocked API regression needs the module, not an external Docker daemon.
TESTS += $(TESTS_IMDOCKER_MOCK)
if HAVE_LIBYAML
TESTS += $(TESTS_IMDOCKER_MOCK_YAML)
endif
if ENABLE_IMDOCKER_TESTS
TESTS += $(TESTS_IMDOCKER)
if HAVE_VALGRIND
TESTS += $(TESTS_IMDOCKER_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_IMDOCKER_TESTS
endif # ENABLE_IMDOCKER



if ENABLE_OMCZMQ
TESTS += $(TESTS_OMCZMQ)
if HAVE_LIBYAML
TESTS += $(TESTS_OMCZMQ_YAML)
endif
endif

if ENABLE_IMCZMQ
TESTS += $(TESTS_IMCZMQ)
endif # ENABLE_IMCZMQ

if ENABLE_IMCZMQ
if ENABLE_OMCZMQ
TESTS += $(TESTS_CZMQ_BOTH)
if HAVE_LIBYAML
TESTS += $(TESTS_CZMQ_BOTH_YAML)
endif
endif
endif


if ENABLE_IMHTTP
TESTS += $(TESTS_IMHTTP)
if HAVE_VALGRIND
TESTS += $(TESTS_IMHTTP_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_IMHTTP

if ENABLE_IMBEATS
if ENABLE_TESTBENCH
TESTS += $(TESTS_IMBEATS)
if ENABLE_OPENSSL
TESTS += $(TESTS_IMBEATS_OPENSSL)
endif # ENABLE_OPENSSL
if ENABLE_IMPSTATS
TESTS += $(TESTS_IMBEATS_IMPSTATS)
if HAVE_LIBYAML
TESTS += $(TESTS_IMBEATS_IMPSTATS_YAML)
endif # HAVE_LIBYAML
endif # ENABLE_IMPSTATS
if HAVE_LIBYAML
TESTS += $(TESTS_IMBEATS_YAML)
endif # HAVE_LIBYAML
if ENABLE_ELASTICSEARCH_TESTS
TESTS += $(TESTS_IMBEATS_ELASTICSEARCH)
endif # ENABLE_ELASTICSEARCH_TESTS
endif # ENABLE_TESTBENCH
endif # ENABLE_IMBEATS



if ENABLE_OMRABBITMQ
check_PROGRAMS += miniamqpsrvr
miniamqpsrvr_SOURCES = miniamqpsrvr.c
miniamqpsrvr_CPPFLAGS = $(PTHREADS_CFLAGS) $(RABBITMQ_CFLAGS) $(RSRT_CFLAGS)
miniamqpsrvr_LDADD = $(SOL_LIBS) $(PTHREADS_LIBS)

TESTS += $(TESTS_OMRABBITMQ)
if HAVE_VALGRIND
TESTS += $(TESTS_OMRABBITMQ_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_OMRABBITMQ





if ENABLE_IMHIREDIS
TESTS += $(TESTS_IMHIREDIS_FAKESERVER)
endif # ENABLE_IMHIREDIS
if ENABLE_REDIS_TESTS
if ENABLE_IMHIREDIS
TESTS += $(TESTS_IMHIREDIS)
if HAVE_LIBYAML
TESTS += $(TESTS_LIBYAML_IMHIREDIS)
endif # HAVE_LIBYAML
if HAVE_VALGRIND
TESTS += $(TESTS_IMHIREDIS_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_IMHIREDIS

if ENABLE_OMHIREDIS
TESTS += $(TESTS_OMHIREDIS)
if HAVE_VALGRIND
TESTS += $(TESTS_OMHIREDIS_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_OMHIREDIS
endif # ENABLE_REDIS_TESTS



if ENABLE_IMPSTATS
TESTS += $(TESTS_IMPSTATS)
if HAVE_LIBYAML
TESTS += $(TESTS_IMPSTATS_YAML)
endif # HAVE_LIBYAML
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_IMPSTATS_IMTCP)
if HAVE_LIBYAML
TESTS += $(TESTS_IMPSTATS_IMTCP_YAML)
endif # HAVE_LIBYAML
endif # ENABLE_IMTCP_TESTS
if ENABLE_PMNULL
TESTS += $(TESTS_MAIN_QUEUE_DISCARD_SEVERITY)
endif
if ENABLE_IMPSTATS_PUSH
TESTS += $(TESTS_IMPSTATS_PUSH)
endif
if HAVE_VALGRIND
TESTS += $(TESTS_IMPSTATS_VALGRIND)
endif
endif









if ENABLE_IMPTCP
# note that some tests simply USE imptcp, but they also
# need to be disabled if we do not have this module
TESTS += $(TESTS_IMPTCP)
TESTS += $(TESTS_IMPTCP_STREAM_ALWAYS)
TESTS += $(TESTS_IMPTCP_FROMHOST_PORT)
if HAVE_LIBYAML
TESTS += $(TESTS_IMPTCP_YAML)
TESTS += $(TESTS_RATELIMIT_IMPTCP_YAML)
endif # HAVE_LIBYAML
if HAVE_VALGRIND
TESTS += $(TESTS_IMPTCP_VALGRIND)
if ENABLE_FMHASH
TESTS += $(TESTS_IMPTCP_FMHASH_VALGRIND)
endif # ENABLE_FMHASH
endif # HAVE_VALGRIND
if ENABLE_FMUNFLATTEN
TESTS += $(TESTS_IMPTCP_FMUNFLATTEN)
if HAVE_VALGRIND
TESTS += $(TESTS_IMPTCP_FMUNFLATTEN_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_FMUNFLATTEN
if ENABLE_FFAUP
TESTS += $(TESTS_IMPTCP_FFAUP)
if HAVE_VALGRIND
TESTS += $(TESTS_IMPTCP_FFAUP_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_FFAUP
if ENABLE_IMPSTATS
TESTS += $(TESTS_IMPTCP_STREAM_ALWAYS_IMPSTATS)
endif # ENABLE_IMPSTATS
endif


if ENABLE_FMPCRE
TESTS += $(TESTS_FMPCRE)
endif



if ENABLE_MMPSTRUCDATA
TESTS += $(TESTS_MMPSTRUCDATA)
if HAVE_VALGRIND
TESTS += $(TESTS_MMPSTRUCDATA_VALGRIND)
endif
endif

if ENABLE_MMRFC5424ADDHMAC
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_MMRFC5424ADDHMAC)
endif
endif


# YAML companion of a test registered above.
TESTS_GZIP_EVICT_YAML = yaml-gzipwr-evict.sh
EXTRA_DIST += $(TESTS_GZIP_EVICT_YAML)
if ENABLE_DEFAULT_TESTS
if HAVE_LIBYAML
TESTS += $(TESTS_GZIP_EVICT_YAML)
endif # HAVE_LIBYAML
endif # ENABLE_DEFAULT_TESTS

if ENABLE_MMRM1STSPACE
TESTS += $(TESTS_MMRM1STSPACE)
endif


if ENABLE_PMNULL
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_PMNULL)
if HAVE_VALGRIND
TESTS += $(TESTS_PMNULL_VALGRIND)
endif # HAVE_VALGRIND
if HAVE_LIBYAML
TESTS += $(TESTS_PMNULL_YAML)
if HAVE_VALGRIND
TESTS += $(TESTS_PMNULL_YAML_VALGRIND)
endif # HAVE_VALGRIND
endif # HAVE_LIBYAML
endif # ENABLE_IMTCP_TESTS
endif # ENABLE_PMNULL


if ENABLE_OMSTDOUT
TESTS += $(TESTS_OMSTDOUT)
endif



# YAML companion of a test registered above.
TESTS_ZSTD_PLAIN_YAML = yaml-zstd-plain.sh
EXTRA_DIST += $(TESTS_ZSTD_PLAIN_YAML)
if ENABLE_LIBZSTD
if HAVE_LIBYAML
TESTS += $(TESTS_ZSTD_PLAIN_YAML)
endif # HAVE_LIBYAML
endif # ENABLE_LIBZSTD

if ENABLE_PMNORMALIZE
TESTS += $(TESTS_PMNORMALIZE)
if HAVE_VALGRIND
TESTS += $(TESTS_PMNORMALIZE_VALGRIND)
endif
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_PMNORMALIZE_DEBUG)
if HAVE_LIBYAML
TESTS += $(TESTS_PMNORMALIZE_YAML)
endif
endif
endif





if ENABLE_MMNORMALIZE
TESTS += $(TESTS_MMNORMALIZE)

if HAVE_VALGRIND
TESTS += $(TESTS_MMNORMALIZE_VALGRIND)
endif

if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_MMNORMALIZE_DEBUG)

if HAVE_LIBYAML
TESTS += $(TESTS_MMNORMALIZE_YAML)
endif

if LOGNORM_TURBO_SUPPORTED
TESTS += $(TESTS_MMNORMALIZE_TURBO)
if ENABLE_OMRULESET
TESTS += $(TESTS_MMNORMALIZE_TURBO_OMRULESET)
endif
if LOGNORM_TURBO_TRUNCATION_SUPPORTED
if ENABLE_IMPSTATS
TESTS += $(TESTS_MMNORMALIZE_TURBO_IMPSTATS)
endif
endif
if HAVE_LIBYAML
TESTS += $(TESTS_MMNORMALIZE_TURBO_YAML)
endif
endif
endif

if ENABLE_IMPTCP
TESTS += $(TESTS_MMNORMALIZE_IMPTCP)
endif

if LOGNORM_REGEX_SUPPORTED
TESTS += $(TESTS_MMNORMALIZE_REGEX)
endif
endif # ENABLE_MMNORMALIZE


if ENABLE_MMFIELDS
TESTS += mmfields-numbered.sh
if HAVE_LIBYAML
TESTS += yaml-mmfields-numbered.sh
endif
endif
EXTRA_DIST += mmfields-numbered.sh yaml-mmfields-numbered.sh

if ENABLE_MMAUDIT
TESTS += $(TESTS_MMAUDIT)
if HAVE_LIBYAML
TESTS += $(TESTS_MMAUDIT_YAML)
endif
endif

if ENABLE_MMLEEFPARSE
TESTS += $(TESTS_MMLEEFPARSE_DELIMITER)
if HAVE_LIBYAML
TESTS += $(TESTS_MMLEEFPARSE_DELIMITER_YAML)
endif
if ENABLE_IMPTCP
TESTS += $(TESTS_MMLEEFPARSE)
endif
endif






if ENABLE_MMJSONPARSE
TESTS += $(TESTS_MMJSONPARSE_PART1)
if HAVE_LIBYAML
TESTS += $(TESTS_MMJSONPARSE_PART1_YAML)
endif
if ENABLE_IMPSTATS
TESTS += $(TESTS_MMJSONPARSE_IMPSTATS)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_MMJSONPARSE_IMTCP_IMPSTATS)
if HAVE_LIBYAML
TESTS += $(TESTS_MMJSONPARSE_IMTCP_IMPSTATS_YAML)
endif
endif
endif
if ENABLE_IMPTCP
TESTS += $(TESTS_MMJSONPARSE_IMPTCP)
endif
if HAVE_VALGRIND
TESTS += $(TESTS_MMJSONPARSE_VALGRIND)
endif
TESTS += $(TESTS_MMJSONPARSE_PART2)
if ENABLE_IMFILE_TESTS
TESTS += $(TESTS_MMJSONPARSE_IMFILE)
endif # ENABLE_IMFILE_TESTS
endif



if ENABLE_MMJSONTRANSFORM
TESTS += $(TESTS_MMJSONTRANSFORM)
if HAVE_LIBYAML
TESTS += $(TESTS_MMJSONTRANSFORM_YAML)
endif
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_MMJSONTRANSFORM_IMTCP)
if HAVE_LIBYAML
TESTS += $(TESTS_MMJSONTRANSFORM_LIBYAML)
if ENABLE_INOTIFY
TESTS += $(TESTS_MMJSONTRANSFORM_WATCH)
endif
endif
endif
if ENABLE_MMJSONPARSE
TESTS += $(TESTS_MMJSONTRANSFORM_MMJSONPARSE)
endif
endif



if ENABLE_MMDBLOOKUP
TESTS += $(TESTS_MMDBLOOKUP)
if HAVE_VALGRIND
TESTS += $(TESTS_MMDBLOOKUP_VALGRIND)
endif
endif




if ENABLE_GNUTLS_TESTS
TESTS += $(TESTS_GNUTLS)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_IMTCP_STREAM_ALWAYS_GNUTLS)
TESTS += $(TESTS_GNUTLS_IMTCP)
if HAVE_VALGRIND
TESTS += $(TESTS_GNUTLS_IMTCP_VALGRIND)
endif
endif # ENABLE_IMTCP_TESTS
if HAVE_VALGRIND
TESTS += $(TESTS_GNUTLS_VALGRIND)
endif
if ENABLE_OPENSSL
TESTS += $(TESTS_GNUTLS_OPENSSL)
endif
endif



if ENABLE_MBEDTLS
TESTS += $(TESTS_MBEDTLS)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_IMTCP_MBEDTLS)
TESTS += $(TESTS_IMTCP_STREAM_ALWAYS_MBEDTLS)
endif # ENABLE_IMTCP_TESTS
if HAVE_VALGRIND
TESTS += $(TESTS_MBEDTLS_VALGRIND)
endif
endif





if ENABLE_OSSL
TESTS += $(TESTS_OSSL)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_OSSL_IMTCP)
endif # ENABLE_IMTCP_TESTS

if ENABLE_OPENSSL
TESTS += $(TESTS_OSSL_OPENSSL)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_IMTCP_STREAM_ALWAYS_OSSL)
TESTS += $(TESTS_OSSL_OPENSSL_OMFWD_HASH)
endif # ENABLE_IMTCP_TESTS
if HAVE_VALGRIND
TESTS += $(TESTS_OSSL_OPENSSL_VALGRIND)
endif
endif

if ENABLE_OPENSSL
TESTS += $(TESTS_OSSL_OPENSSL_SNI)
endif
if ENABLE_WOLFSSL
TESTS += $(TESTS_OSSL_WOLFSSL)
endif
endif


if ENABLE_GNUTLS_TESTS
if ENABLE_OPENSSL
TESTS += $(TESTS_GNUTLS_OPENSSL_INTEROP)
endif
endif



if ENABLE_OMUXSOCK
TESTS += $(TESTS_OMUXSOCK)
if HAVE_VALGRIND
TESTS += $(TESTS_OMUXSOCK_VALGRIND)
endif # HAVE_VALGRIND
endif





if ENABLE_RELP
TESTS += $(TESTS_RELP)
if OS_LINUX
TESTS += $(TESTS_RELP_LINUX)
endif # OS_LINUX
if HAVE_LIBYAML
TESTS += $(TESTS_RELP_YAML)
endif # HAVE_LIBYAML
if ENABLE_OPENSSL
TESTS += $(TESTS_RELP_OPENSSL)
endif # ENABLE_OPENSSL
if ENABLE_GNUTLS
TESTS += $(TESTS_RELP_GNUTLS)
if HAVE_LIBYAML
TESTS += yaml-sndrcv-relp-tls-prio.sh
endif # HAVE_LIBYAML
if USE_RELPENGINESETTLSCFGCMD
TESTS += $(TESTS_RELP_GNUTLS_CFG)
endif # USE_RELPENGINESETTLSCFGCMD
endif # ENABLE_GNUTLS
if HAVE_VALGRIND
TESTS += $(TESTS_RELP_VALGRIND)
endif # HAVE_VALGRIND
endif





if ENABLE_IMDTLS
TESTS += $(TESTS_IMDTLS)
if HAVE_LIBYAML
TESTS += $(TESTS_IMDTLS_YAML)
TESTS += $(TESTS_IMDTLS_CLOSE_NOTIFY_YAML)
endif # HAVE_LIBYAML
if HAVE_VALGRIND
TESTS += $(TESTS_IMDTLS_VALGRIND)
endif # HAVE_VALGRIND
if ENABLE_OMDTLS
TESTS += $(TESTS_IMDTLS_OMDTLS)
if HAVE_LIBYAML
TESTS += yaml-omdtls-server-identity.sh
TESTS += yaml-dtls-authmode-unsupported.sh
TESTS += yaml-omdtls-handshake-timeout.sh
endif # HAVE_LIBYAML
if HAVE_VALGRIND
TESTS += $(TESTS_IMDTLS_OMDTLS_VALGRIND)
endif # HAVE_VALGRIND
endif # ENABLE_OMDTLS
endif # ENABLE_IMDTLS


if ENABLE_OMUDPSPOOF
TESTS += $(TESTS_OMUDPSPOOF)
if HAVE_LIBYAML
TESTS += $(TESTS_OMUDPSPOOF_YAML)
endif # HAVE_LIBYAML
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_OMUDPSPOOF_MODULE_TEMPLATE)
if HAVE_LIBYAML
TESTS += $(TESTS_OMUDPSPOOF_MODULE_TEMPLATE_YAML)
endif # HAVE_LIBYAML
TESTS += $(TESTS_OMUDPSPOOF_IMTCP)
endif # ENABLE_IMTCP_TESTS
endif

#disabled as array-passing mode is no longer supported:	omod-if-array.sh
#	omod-if-array.sh
#	omod-if-array-udp.sh
if ENABLE_IMPTCP
TESTS += $(TESTS_IMPTCP_TABESCAPE)
endif


# YAML companions of tests registered above.
TESTS_CRY_NAMES_YAML = yaml-omfile-encrypted-names.sh
EXTRA_DIST += $(TESTS_CRY_NAMES_YAML)
TESTS_CRY_NAMES_IMTCP_YAML = yaml-omfile-dynafile-cry-statefile.sh
EXTRA_DIST += $(TESTS_CRY_NAMES_IMTCP_YAML)
if ENABLE_LIBGCRYPT
if HAVE_LIBYAML
TESTS += $(TESTS_CRY_NAMES_YAML)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_CRY_NAMES_IMTCP_YAML)
endif # ENABLE_IMTCP_TESTS
endif # HAVE_LIBYAML
endif # ENABLE_LIBGCRYPT

if ENABLE_OMRULESET
TESTS += $(TESTS_OMRULESET)
endif


if ENABLE_PMDB2DIAG
TESTS += $(TESTS_PMDB2DIAG)
if ENABLE_IMTCP_TESTS
TESTS += $(TESTS_PMDB2DIAG_IMTCP)
if HAVE_LIBYAML
TESTS += $(TESTS_PMDB2DIAG_IMTCP_LIBYAML)
endif # HAVE_LIBYAML
endif # ENABLE_IMTCP_TESTS
if ENABLE_MMANON
TESTS += $(TESTS_PMDB2DIAG_MMANON)
endif
endif


if ENABLE_IMTCP_TESTS
if ENABLE_PMCISCONAMES
TESTS += pm-rewrite-length-cisconames.sh
TESTS += yaml-pm-rewrite-length-cisconames.sh
endif
if ENABLE_PMAIXFORWARDEDFROM
TESTS += pm-rewrite-length-aixforwardedfrom.sh
TESTS += yaml-pm-rewrite-length-aixforwardedfrom.sh
endif
endif # ENABLE_IMTCP_TESTS

if ENABLE_PMCISCOIOS
TESTS += $(TESTS_PMCISCOIOS)
endif


if ENABLE_PMSNARE
TESTS += $(TESTS_PMSNARE)
endif


if ENABLE_PMLASTMSG
TESTS += $(TESTS_PMLASTMSG)
endif


if ENABLE_IMBATCHREPORT
TESTS += $(TESTS_IMBATCHREPORT)
if HAVE_LIBYAML
TESTS += $(TESTS_IMBATCHREPORT_LIBYAML)
TESTS += $(TESTS_IMBATCHREPORT_MULTI_LIBYAML)
endif
if HAVE_VALGRIND
TESTS += $(TESTS_IMBATCHREPORT_VALGRIND)
endif # ENABLE_IMBATCHREPORT
endif


if ENABLE_OMTCL
TESTS += $(TESTS_OMTCL)
endif


if ENABLE_MMTAGHOSTNAME
TESTS += $(TESTS_MMTAGHOSTNAME)
endif



if ENABLE_MMKUBERNETES
if ENABLE_MMJSONPARSE
if ENABLE_IMFILE
if ENABLE_IMPSTATS
TESTS += $(TESTS_MMKUBERNETES)
if HAVE_LIBYAML
TESTS += $(TESTS_MMKUBERNETES_LIBYAML)
endif # HAVE_LIBYAML
if HAVE_VALGRIND
TESTS += $(TESTS_MMKUBERNETES_VALGRIND)
endif
endif
endif
endif
endif

if ENABLE_IMKUBERNETES
TESTS += $(TESTS_IMKUBERNETES)
endif



if ENABLE_IMTUXEDOULOG
TESTS += $(TESTS_IMTUXEDOULOG)
if HAVE_VALGRIND
TESTS += $(TESTS_IMTUXEDOULOG_VALGRIND)
endif # ENABLE_IMTUXEDOULOG
endif



if ENABLE_OMAMQP1
TESTS += $(TESTS_OMAMQP1)
TESTS += $(TESTS_OMAMQP1_FOREIGN_LINK)
if HAVE_LIBYAML
TESTS += $(TESTS_OMAMQP1_FOREIGN_LINK_YAML)
endif # HAVE_LIBYAML
if HAVE_VALGRIND
TESTS += $(TESTS_OMAMQP1_VALGRIND)
endif
endif # ENABLE_OMAMQP1


if HAVE_SRV_DISCOVERY
TESTS += $(TESTS_SRV_DISCOVERY)
endif # HAVE_SRV_DISCOVERY

TESTS += $(TESTS_RELEASE_PACKAGING)

if ENABLE_GNUTLS
check_PROGRAMS += gnutls_sni_server
gnutls_sni_server_SOURCES = gnutls_sni_server.c
gnutls_sni_server_CFLAGS = $(GNUTLS_CFLAGS)
gnutls_sni_server_CPPFLAGS = $(GNUTLS_CFLAGS)
gnutls_sni_server_LDADD = $(GNUTLS_LIBS) $(SOL_LIBS)
endif
if ENABLE_OPENSSL
check_PROGRAMS += openssl_sni_server openssl_mtls_server
openssl_sni_server_SOURCES = openssl_sni_server.c
openssl_sni_server_CFLAGS = $(OPENSSL_CFLAGS)
openssl_sni_server_CPPFLAGS = $(OPENSSL_CFLAGS)
openssl_sni_server_LDADD = $(OPENSSL_LIBS) $(SOL_LIBS)
openssl_mtls_server_SOURCES = openssl_mtls_server.c minitcp_listener.c minitcp_listener.h
openssl_mtls_server_CFLAGS = $(OPENSSL_CFLAGS)
openssl_mtls_server_CPPFLAGS = $(OPENSSL_CFLAGS)
openssl_mtls_server_LDADD = $(OPENSSL_LIBS) $(SOL_LIBS)
endif

endif # if ENABLE_TESTBENCH

TESTS_ENVIRONMENT+= TESTTOOL_DIR='$(abs_top_builddir)/tests'
DISTCLEANFILES=rsyslog.pid testbench_test_failed_rsyslog

distclean-local:
	rm -rf .dep_cache .dep_wrk



EXTRA_DIST += \
	faketime_common.sh \
	privdrop_common.sh \
	rscript_compare-common.sh \
	omfwd-tls-ossl-pkcs11-error.sh \
	omfwd-tls-ossl-pkcs11-ecdsa-sigalgs-common.sh \
	omfwd-tls-ossl-pkcs11-sigalgs-negative-common.sh \
	omfwd-tls-ossl-pkcs11-sigalgs-common.sh \
	rscript_parse_time_get-ts.py \
	queue-persist-drvr.sh \
	daqueue-persist-drvr.sh \
	omsnmp-traptype-receiver.py \
	snmptrapreceiverv2.py \
	validate_json_shell.sh \
	tls-check-for-certificate.sh \
	set-envvars.in \
	urlencode.py \
	dns_srv_mock.py \
	omrelp-keepalive.sh \
	improg-simul.sh \
	sndrcv_drvr.sh \
	sndrcv_drvr_noexit.sh \
	diag.sh \
	solaris-subset.list \
	testsuites/mmexternal-SegFault-mm-python.py \
	testsuites/mmexternal-hang-no-reply.sh \
	testsuites/mmexternal-exit-after-read.sh \
	testsuites/mmexternal-invalid-reply.sh \
	testsuites/mmexternal-no-output.sh \
	testsuites/mmexternal-single-instance-bin.sh \
	testsuites/mmexternal-null-prop-bin.sh \
	testsuites/mmexternal-longer-prop-bin.sh \
	testsuites/mmexternal-non-object-reply-bin.sh \
	testsuites/mmexternal-too-long-reply-bin.sh \
	testsuites/mmexternal-trickle-no-lf.sh \
	testsuites/mmsnareparse/sample-custom-pattern.data \
	testsuites/mmsnareparse/sample-windows2022-security.data \
	testsuites/mmsnareparse/sample-windows2025-security.data \
	testsuites/mmsnareparse/sample-events.data \
	testsuites/include-std1-omfile-action.conf \
	testsuites/include-std2-omfile-action.conf \
	tls-certs/ca-key.pem \
	tls-certs/ca.pem \
	tls-certs/cert.pem \
	tls-certs/certchained.pem \
	tls-certs/key.pem \
	tls-certs/ca-fail.pem \
	tls-certs/cert-fail.pem \
	tls-certs/key-fail.pem \
	testsuites/x.509/ca.srl \
	testsuites/x.509/client-cert-new.pem \
	testsuites/x.509/client-new.csr \
	testsuites/x.509/client-revoked-key.pem \
	testsuites/x.509/client-revoked-valid.pem \
	testsuites/x.509/client-revoked.csr \
	testsuites/x.509/client-revoked.pem \
	testsuites/x.509/crl.pem \
	testsuites/x.509/crl-expired.pem \
	testsuites/x.509/index.txt \
	testsuites/x.509/index.txt.attr \
	testsuites/x.509/newcerts/01.pem \
	testsuites/x.509/newcerts/02.pem \
	testsuites/x.509/newcerts/03.pem \
	testsuites/x.509/newcerts/04.pem \
	testsuites/x.509/openssl-cmds.sh \
	testsuites/x.509/openssl.cnf \
	testsuites/x.509/serial \
	testsuites/x.509/ca.pem \
	testsuites/x.509/ca-key.pem \
	testsuites/x.509/client-cert.pem \
	testsuites/x.509/client-key.pem \
	testsuites/x.509/machine-cert.pem \
	testsuites/x.509/machine-key.pem \
	testsuites/x.509/client-expired-cert.pem \
	testsuites/x.509/client-expired-key.pem \
	ratelimit_name.sh \
	test_policy_hup.yaml \
	ratelimit_duplicate.sh \
	ratelimit-many-named-configs.sh \
	killrsyslog.sh \
	mmdb.rb \
	test.mmdb \
	with_space.mmdb \
	GeoIP2-City-Test.mmdb \
	testsuites/es.yml \
	es_response_get_msgnum.py \
	elasticsearch-error-format-check.py \
	testsuites/imptcp_framing_regex.testdata \
	testsuites/imtcp-multiline.testdata \
	testsuites/imptcp_framing_regex-oversize.testdata \
	testsuites/imptcp_multi_line.testdata \
	testsuites/no_octet_counted.testdata \
	testsuites/spframingfix.testdata \
	bad_qi/dbq.qi \
	testsuites/mysql-truncate.sql \
	testsuites/mysql-select-msg.sql \
	../devtools/prep-mysql-db.sh \
	../devtools/prepare_clickhouse.sh \
	testsuites/kafka-server.properties \
	testsuites/kafka-server.dep_wrk1.properties \
	testsuites/kafka-server.dep_wrk2.properties \
	testsuites/kafka-server.dep_wrk3.properties \
	testsuites/zoo.cfg \
	testsuites/zoo.dep_wrk1.cfg \
	testsuites/zoo.dep_wrk2.cfg \
	testsuites/zoo.dep_wrk3.cfg \
	testsuites/dynstats_empty_input \
	testsuites/dynstats_input \
	testsuites/dynstats_input_1 \
	testsuites/dynstats_input_2 \
	testsuites/dynstats_input_3 \
	testsuites/dynstats_input_more_0 \
	testsuites/dynstats_input_more_1 \
	testsuites/dynstats_input_more_2 \
	testsuites/mmnormalize_variable.rulebase \
	testsuites/date_time_msg \
	testsuites/mmnormalize_tokenized.rulebase \
	testsuites/tokenized_input \
	testsuites/complex_replace_input \
	testsuites/wrap3_input\
	testsuites/yaml_complex_input \
	testsuites/json_array_input \
	testsuites/json_object_input \
	testsuites/json_nonarray_input \
	testsuites/mmnormalize_regex.rulebase \
	testsuites/regex_input \
	testsuites/stop_when_array_has_elem_input \
	testsuites/xlate.lkp_tbl \
	testsuites/xlate_more.lkp_tbl \
	testsuites/xlate_array.lkp_tbl \
	testsuites/xlate_array_more.lkp_tbl \
	testsuites/xlate_array_misuse.lkp_tbl \
	testsuites/xlate_array_more_misuse.lkp_tbl \
	testsuites/xlate_sparse_array.lkp_tbl \
	testsuites/lookup_sparse_array_ipv4.lkp_tbl \
	testsuites/xlate_sparse_array_more.lkp_tbl \
	testsuites/xlate_array_empty_table.lkp_tbl \
	testsuites/xlate_array_no_index.lkp_tbl \
	testsuites/xlate_array_no_table.lkp_tbl \
	testsuites/xlate_array_no_value.lkp_tbl \
	testsuites/xlate_empty_file.lkp_tbl \
	testsuites/xlate_incorrect_type.lkp_tbl \
	testsuites/xlate_incorrect_version.lkp_tbl \
	testsuites/xlate_sparseArray_empty_table.lkp_tbl \
	testsuites/xlate_sparseArray_no_index.lkp_tbl \
	testsuites/xlate_sparseArray_no_table.lkp_tbl \
	testsuites/xlate_sparseArray_no_value.lkp_tbl \
	testsuites/xlate_string_empty_table.lkp_tbl \
	testsuites/xlate_string_no_index.lkp_tbl \
	testsuites/xlate_string_no_table.lkp_tbl \
	testsuites/xlate_string_no_value.lkp_tbl \
	testsuites/xlate_invalid_json.lkp_tbl \
	testsuites/xlate_array_more_with_duplicates_and_nomatch.lkp_tbl \
	testsuites/xlate_more_with_duplicates_and_nomatch.lkp_tbl \
	testsuites/xlate_sparse_array_more_with_duplicates_and_nomatch.lkp_tbl \
	known_issues.supp \
	libmaxmindb.supp \
	linux_localtime_r.supp \
	CI/centos6-9.supp \
	CI/centos7.supp \
	CI/gcov.supp \
	CI/ubuntu20.04.supp \
	omtcl.tcl \
	testsuites/pgsql-basic.sql \
	testsuites/pgsql-select-msg.sql \
	testsuites/pgsql-select-syslogtag.sql \
	mmkubernetes_test_server.py \
	mmkubernetes-basic.out.json \
	mmkubernetes-cache-expire.out.expected \
	mmkubernetes.supp \
	testsuites/incltest.d/include.conf \
	testsuites/abort-uncleancfg-goodcfg.conf \
	testsuites/include-std-omfile-action.conf \
	testsuites/invalid.conf \
	testsuites/valid.conf \
	testsuites/variable_leading_underscore.conf \
	testsuites/action-tx-errfile.result \
	improg-multiline-test.py \
	testsuites/imhttp-large-data.txt \
	testsuites/imhttp-apikeys.txt \
	testsuites/docroot/file.txt \
	testsuites/htpasswd \
	omhttp_server.py \
	omhttp-validate-response.py \
	testsuites/omprog-defaults-bin.sh \
	testsuites/omprog-output-capture-bin.sh \
	testsuites/omprog-output-capture-mt-bin.py \
	testsuites/improg-child-kill-bin.sh \
	holdtcpopen.py \
	testsuites/omprog-feedback-bin.sh \
	testsuites/omprog-feedback-mt-bin.sh \
	testsuites/omprog-feedback-timeout-bin.sh \
	testsuites/omprog-close-unresponsive-bin.sh \
	testsuites/omprog-diskq-restart-save-bin.sh \
	testsuites/omprog-invalid-args-bin.sh \
	testsuites/omprog-restart-terminated-bin.sh \
	testsuites/omprog-single-instance-bin.sh \
	testsuites/omprog-resume-interval-bin.sh \
	testsuites/omprog-transactions-bin.sh \
	omotel_proxy_server.py \
	otel_collector_find_port.py \
	testsuites/ommail-sendmail-bin.sh \
	testsuites/ommail-smtp-server.py \
	testsuites/imfile-old-state-file_imfile-state_.-rsyslog.input \
	imfile-endmsg.regex.crio.rulebase \
	imfile-endmsg.regex.json.rulebase \
	testsuites/msgvar-concurrency-array.rulebase \
	testsuites/msgvar-concurrency-array-event.tags.rulebase \
	testsuites/mmnormalize_processing_tests.rulebase \
	testsuites/pmnormalize_basic.rulebase \
	validate_json_equality.py \
	testsuites/qradar_json \
	testsuites/qradar_json-with-dots \
	snmptrapreceiver.py \
	omamqp1-common.sh

msleep_SOURCES = msleep.c
omrelp_dflt_port_SOURCES = omrelp_dflt_port.c
mangle_qi_SOURCES = mangle_qi.c
chkseq_SOURCES = chkseq.c
check_relpEngineVersion = check_relpEngineVersion.c
have_relpSrvSetOversizeMode = have_relpSrvSetOversizeMode.c
have_relpEngineSetTLSLibByName = have_relpEngineSetTLSLibByName.c
if ENABLE_RELP
have_relpEngineSetTLSLibByName_CPPFLAGS = $(RELP_CFLAGS)
have_relpEngineSetTLSLibByName_LDADD = $(RELP_LIBS)
endif
have_relpSrvSetTlsConfigCmd = have_relpSrvSetTlsConfigCmd.c
test_id_SOURCES = test_id.c

uxsockrcvr_SOURCES = uxsockrcvr.c
uxsockrcvr_LDADD = $(SOL_LIBS)

tcpflood_SOURCES = tcpflood.c
tcpflood_CFLAGS = $(PTHREADS_CFLAGS) $(RELP_CFLAGS)
tcpflood_CPPFLAGS = $(PTHREADS_CFLAGS) $(RELP_CFLAGS)
tcpflood_LDADD = $(SOL_LIBS) $(PTHREADS_LIBS) $(RELP_LIBS)
if ENABLE_GNUTLS
tcpflood_CFLAGS += $(GNUTLS_CFLAGS)
tcpflood_CPPFLAGS += $(GNUTLS_CFLAGS)
tcpflood_LDADD += $(GNUTLS_LIBS)
endif
if ENABLE_OSSL
if ENABLE_WOLFSSL
tcpflood_CFLAGS += $(WOLFSSL_CFLAGS)
tcpflood_CPPFLAGS += $(WOLFSSL_CFLAGS)
tcpflood_LDADD += $(WOLFSSL_LIBS)
else
tcpflood_CFLAGS += $(OPENSSL_CFLAGS)
tcpflood_CPPFLAGS += $(OPENSSL_CFLAGS)
tcpflood_LDADD += $(OPENSSL_LIBS)
endif
endif

minitcpsrv_SOURCES = minitcpsrvr.c minitcp_listener.c minitcp_listener.h
minitcpsrv_LDADD = $(SOL_LIBS)

syslog_caller_SOURCES = syslog_caller.c
syslog_caller_CPPFLAGS = $(LIBLOGGING_STDLOG_CFLAGS)
syslog_caller_LDADD = $(SOL_LIBS) $(LIBLOGGING_STDLOG_LIBS)

journal_print_SOURCES = journal_print.c
journal_print_CPPFLAGS = $(LIBSYSTEMD_JOURNAL_CFLAGS)
journal_print_LDADD = $(LIBSYSTEMD_JOURNAL_LIBS)

diagtalker_SOURCES = diagtalker.c
diagtalker_LDADD = $(SOL_LIBS)

randomgen_SOURCES = randomgen.c
randomgen_LDADD = $(SOL_LIBS)

inputfilegen_SOURCES = inputfilegen.c
inputfilegen_LDADD = $(SOL_LIBS)

EXTRA_DIST += imuxsock-timestamp-rewrite.py
EXTRA_DIST += omusrmsg-wall-non-tty.py

# Keep these custom compile rules unconditional. Automake can otherwise emit
# a generated recipe under a disabled target and attach it to the preceding rule.
# These fixtures must omit global sanitizer flags, which Automake normally
# appends after per-target CFLAGS. The libraries remain conditional above.
liblocal_queue_omfile_cancel_preload_la-local-queue-omfile-cancel-preload.lo: local-queue-omfile-cancel-preload.c $(top_builddir)/config.h
	$(AM_V_CC)$(LIBTOOL) $(AM_V_lt) --tag=CC $(AM_LIBTOOLFLAGS) $(LIBTOOLFLAGS) --mode=compile \
		$(CC) $(DEFS) $(DEFAULT_INCLUDES) $(INCLUDES) $(AM_CPPFLAGS) $(CPPFLAGS) \
		$(filter-out -fsanitize=%,$(CFLAGS)) -c -o $@ $(srcdir)/local-queue-omfile-cancel-preload.c

liboverride_ossl_send_retry_la-override_ossl_send_retry.lo: override_ossl_send_retry.c $(top_builddir)/config.h
	$(AM_V_CC)$(LIBTOOL) $(AM_V_lt) --tag=CC $(AM_LIBTOOLFLAGS) $(LIBTOOLFLAGS) --mode=compile \
		$(CC) $(DEFS) $(DEFAULT_INCLUDES) $(INCLUDES) $(AM_CPPFLAGS) $(CPPFLAGS) $(OPENSSL_CFLAGS) \
		$(filter-out -fsanitize=%,$(CFLAGS)) -c -o $@ $(srcdir)/override_ossl_send_retry.c

if ENABLE_IMPCAP
check_PROGRAMS += runtime_unit_impcap_payload
TESTS += runtime_unit_impcap_payload
runtime_unit_impcap_payload_SOURCES = unit/impcap_payload_test.c \
    ../contrib/impcap/arp_parser.c \
    ../contrib/impcap/dns_parser.c \
    ../contrib/impcap/eth_parser.c \
    ../contrib/impcap/ftp_parser.c \
    ../contrib/impcap/http_parser.c \
    ../contrib/impcap/icmp_parser.c \
    ../contrib/impcap/ipv4_parser.c \
    ../contrib/impcap/ipv6_parser.c \
    ../contrib/impcap/ipx_parser.c \
    ../contrib/impcap/llc_parser.c \
    ../contrib/impcap/smb_parser.c \
    ../contrib/impcap/tcp_parser.c \
    ../contrib/impcap/udp_parser.c
runtime_unit_impcap_payload_CPPFLAGS = $(runtime_unit_linkedlist_CPPFLAGS)
runtime_unit_impcap_payload_LDADD = $(LIBFASTJSON_LIBS) $(PTHREADS_LIBS) $(SOL_LIBS)
endif # ENABLE_IMPCAP
