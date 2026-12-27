# ommysql TSAN notes

The `ommysql` module uses per-worker state (`wrkrInstanceData_t`) so each
worker thread has its own `MYSQL *` handle and SQL buffer. In TSAN runs of
`tests/mysql-asyn.sh` with the default Ubuntu 24.04 `libmysqlclient` package,
ThreadSanitizer reports data races originating inside `libmysqlclient` during
`mysql_query()`. The traces point at `memcmp()` in the client library while
another worker is allocating or resizing its own buffer.

We added diagnostic logging in `actionCheckAndCreateWrkrInstance()` and
`writeMySQL()` to confirm that each worker thread owns distinct
`actWrkrData` and `sqlBuf` pointers. The logs show:

- Each worker thread gets a unique `actWrkrData` pointer.
- Each worker thread allocates a unique `sqlBuf` pointer.

This indicates the per-worker isolation in rsyslog is functioning correctly.
The remaining TSAN reports are likely due to uninstrumented or internally
synchronized `libmysqlclient` code paths, which TSAN cannot observe when
using the stock Ubuntu package. We are not using a TSAN-instrumented MySQL
client library in CI, and we generally do not require custom instrumented
libraries for other dependencies.

As such, we added a suppression for the `libmysqlclient` stack frames in
`tests/tsan-rt.supp`, but keep the default behavior for normal builds
unchanged.

## Option files are read by one worker at a time

One part of `libmysqlclient` is not safe between workers: at the start of
`mysql_real_connect()` it reads the client option files into process-wide state
without a lock. Concurrent first connects can corrupt the heap. The library has
no separate call for this step, so `read_option_files()` triggers it, under a
mutex, with a connect to the broadcast address, which the kernel refuses at once.
It uses the port of the real connect, so SELinux treats both alike. With
`CLIENT_REMEMBER_OPTIONS` the handle keeps the options, and the real connect
does not read the files again.

The real connects run in parallel. A server that does not answer delays only
its own action. The suppression for `libmysqlclient` also hides the race from
TSAN, so `tests/mysql-connect-parallel.sh` checks both properties directly.

Known limit: with `character-sets-dir` in an option file, the library also
switches a process-wide path pointer during the connect, without a lock.
