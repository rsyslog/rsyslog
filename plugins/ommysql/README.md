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

## Connects are serialized

One part of `libmysqlclient` is not safe between workers:
`mysql_real_connect()` reads the client option files into process-wide state
without a lock. Concurrent first connects can corrupt the heap. The module
therefore lets only one worker at a time into `mysql_real_connect()`
(`connect_serialized()`). Workers stay cancellable while they wait, because
queues are shut down one after the other. The suppression
for `libmysqlclient` also hides this race from TSAN, so
`tests/mysql-connect-serialized.sh` checks for overlapping calls directly.

A connect to a server that does not answer delays the connects of all other
ommysql workers and actions. Established connections are not affected.
