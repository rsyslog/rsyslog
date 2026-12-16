# Developing rsyslog (v8 engine essentials)

This short guide is the **canonical entry point** for humans and AI coding agents.
It captures the v8 worker model and locking rules that module code must follow.

## v8 worker model (normative)
* The framework may run **multiple workers per action**.
* `wrkrInstanceData_t` (WID) is **per-worker, thread-local** → **no locks needed** inside WID.
* `pData` (per-action/shared) may be touched by multiple workers and/or extra threads → **guard mutable/shared members**.
* **Inherently serial resources** (e.g., a FILE/strm shared in pData) **must be serialized** inside the module using a mutex in pData.
* **Direct queues** do **not** remove the need to serialize serial resources.

### Where state goes
| Kind of state                         | Put it in           | Locking                                            |
|--------------------------------------|---------------------|----------------------------------------------------|
| Config, shared counters, streams     | `pData` (per-action)| Guard if mutated or not thread-safe                |
| Live handles, sockets, buffers       | `wrkrInstanceData_t`| No locks (WID is owned by exactly one worker)      |
| Library thread + callbacks (I/O)     | `pData` + rwlock    | Define who reads/writes; document in comments      |

### Locking rules (quick)
1. Never share a WID across workers.
2. Any shared mutable `pData` member → protect with `pthread_mutex_t`
   (or `pthread_rwlock_t` if a background thread is involved).
3. If a module uses an external/library thread, document **who takes read/write**.
4. Transactions follow the same rules as `doAction`.
5. Test with workerThreads > 1.

## Canonical examples (start here)
* `plugins/omfile/*` → inherently serial: uses a pData mutex to guard write/flush.
* `plugins/omfwd/*`  → per-worker sockets in WID, typically no additional locks.
* `plugins/omelasticsearch/*` → per-worker curl & batch in WID.
* `plugins/omazureeventhubs/*` → two-thread model (rsyslog worker + Proton): needs an rwlock across threads (fix in progress).
* `contrib/omhttp/*` → per-worker curl & buffers in WID.
* `contrib/mmkubernetes/*` → WID is per-thread; shared caches live in pData and
  must be guarded (see code).

## Entry points (what modules implement)
* `createWrkrInstance` / `freeWrkrInstance` — allocate/free WID (thread-local).
* `doAction` — may run concurrently across workers of the same action.
* `beginTransaction` / `commitTransaction` / `rollbackTransaction` — same concurrency rules as `doAction`.

> **Rule of thumb:** if multiple workers could touch it, it lives in `pData` and must be protected.

## Notes on current code
* `ommysql`: a global RW-lock was introduced historically; it will be refactored soon.
  Consider it a historical note, not a pattern to copy.
* `omazureeventhubs`: ensure all Proton callbacks take the read lock and worker paths
  that mutate handles take the write lock. A follow-up patch will address this.

## Coding style
* plain ASCII prose (UTF-8 only in names), subject ≤ 72 chars (aim 50-60), see `COMMENTING_STYLE.md` and `CONTRIBUTING.md`.
* Codex users: this repository includes repo-local setup in `.codex/`. If the repo is trusted, Codex loads `.codex/config.toml` and runs the pre-commit formatting hook described in `.codex/README.md`.

## Safe starter tasks for agents
* Add a **“Concurrency & Locking”** comment block at the top of output modules.
* Ensure inherently serial modules guard pData streams with a mutex.
* Verify modules with external threads hold the documented read/write locks on **all** callback paths (TSAN already runs in CI).

## Full CI-equivalent container runs
Pull request CI runs the testbench in several dev containers
(`.github/workflows/run_checks.yml`, job `check`). You can run the same lanes
locally with Docker or Podman. A full run is needed when
[SECURITY.md](SECURITY.md#supplying-a-fix) asks for it, and is useful before
any larger change. It takes several hours.

**Source of truth.** The lanes and their settings are the `matrix.config` list
and the `case "${{ matrix.config }}"` block of the `check` job in
`run_checks.yml`. Each branch of that block exports the container image
(`RSYSLOG_DEV_CONTAINER`), configure options, compiler and sanitizer flags for
one lane. The lanes at the time of writing: `centos_7`, `debian_13`,
`ubuntu_26_imtcp_no_epoll`, `fedora_44`, `ubuntu_20`, `ubuntu_24`,
`ubuntu_26_san`, `ubuntu_26_tsan`, `ubuntu_22_distcheck`, `openeuler`,
`wolfssl`, `elasticsearch`. Always check the workflow for the current list.

**Running one lane with all tests.** Start from a clean tree, export the
common settings of the CI step, then the lane's own settings, and run the
container. A full run must not apply the PR relevance gates, so do not source
`devtools/apply-service-relevance.sh` and set
`RSYSLOG_TESTBENCH_SKIP_SERVICE_RELEVANCE=1`:

```sh
make distclean || true
export RSYSLOG_TESTBENCH_SKIP_SERVICE_RELEVANCE=1
export CFLAGS='-g' CC='gcc' USE_AUTO_DEBUG='off' VERBOSE=1
export CI_MAKE_OPT="-j${RSYSLOG_LOCAL_BUILD_JOBS:-10}"
export CI_MAKE_CHECK_OPT="-j${RSYSLOG_LOCAL_CHECK_JOBS:-10}"
export CI_CHECK_CMD='check'
# lane settings, copied from the lane's branch in run_checks.yml, e.g. debian_13:
export RSYSLOG_DEV_CONTAINER='rsyslog/rsyslog_dev_base_debian:13'
export CI_VALGRIND_SUPPRESSIONS='centos7.supp'
export RSYSLOG_CONFIGURE_OPTIONS_EXTRA='--disable-elasticsearch-tests --disable-kafka-tests --without-valgrind-testbench --enable-imdtls --enable-omdtls'
devtools/devcontainer.sh --rm devtools/run-ci.sh
```

Run each lane in a fresh shell (or `unset` the lane variables), and run
`make distclean` before switching lanes. Lanes that disable a test family in
`run_checks.yml` (for example `--disable-kafka-tests`) keep it disabled
locally too; the full run only removes the automatic relevance filter.
Some lanes need extra options from the workflow, such as
`DOCKER_RUN_EXTRA_OPTS='--security-opt seccomp=unconfined'` for
`ubuntu_26_tsan`; copy them as well. The `elasticsearch` lane needs an
Elasticsearch service container, which `run_checks.yml` starts as a job
service.

**Static analyzer.** Also run the `clang static analyzer` job of
`run_checks.yml`; the exact command is in
`.agent/skills/rsyslog_local_container_testing/SKILL.md` ("Run 1").

**Build-only lanes.** The `compile` and `compile_extended` jobs of
`run_checks.yml` build with other compilers and platforms. Run them for
changes to shared headers, build files or compiler-sensitive code.

For day-to-day changes, the change-gated run that
`devtools/local-validation-plan.sh --run` selects is enough; see
`.agent/skills/rsyslog_local_container_testing/SKILL.md`.

## Pointers
* Developer docs: `doc/` (Sphinx).
* Tests: `tests/`.
* Module sources: `plugins/` and `contrib/`.
* AI module map: `doc/ai/module_map.yaml` (per-module paths & locking hints).

---
_This file is intentionally brief and normative. Longer background belongs in Sphinx._
