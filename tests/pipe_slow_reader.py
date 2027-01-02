#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Copy a FIFO to a file, but let the FIFO become full first (twice).

usage: pipe_slow_reader.py FIFO OUTFILE

Used by pipeaction.sh. "Full" means that poll() reports no room for writing
for a while. The writer has more data, so its next write must fail then. Exit
code 1 means that the pipe did not become full in time, so the test would prove
nothing.
"""
import fcntl
import os
import select
import sys
import time

STOPS = 2
STABLE = 0.5
TIMEOUT = 120
PIPE_SIZE = 65536
F_SETPIPE_SZ = 1031  # Linux only


def wait_full(wfd):
    deadline = time.time() + TIMEOUT
    poller = select.poll()
    poller.register(wfd, select.POLLOUT)
    since = time.time()
    while time.time() < deadline:
        if poller.poll(0):
            since = time.time()
        elif time.time() - since >= STABLE:
            return
        time.sleep(0.05)
    sys.exit("pipe_slow_reader: the pipe did not become full")


def drain(rfd, out):
    """Read at most one pipe content, so that enough data is left for the next
    stop, even if the writer adds more data in the meantime."""
    size = 0
    while size < PIPE_SIZE:
        try:
            data = os.read(rfd, PIPE_SIZE - size)
        except BlockingIOError:
            break
        out.write(data)
        size += len(data)
    return size


def main():
    # opened non-blocking, because the writer may come later
    rfd = os.open(sys.argv[1], os.O_RDONLY | os.O_NONBLOCK)
    wfd = os.open(sys.argv[1], os.O_WRONLY | os.O_NONBLOCK)
    try:
        # large pages would give a much larger pipe
        fcntl.fcntl(rfd, F_SETPIPE_SZ, PIPE_SIZE)
    except (IOError, OSError):
        pass
    with open(sys.argv[2], 'wb', 0) as out:
        for _ in range(STOPS):
            wait_full(wfd)
            print("pipe_slow_reader: the pipe was full, read %d bytes" % drain(rfd, out))
            sys.stdout.flush()
        # the writer has the pipe open now, so its close gives the end of file
        os.close(wfd)
        os.set_blocking(rfd, True)
        while True:
            data = os.read(rfd, PIPE_SIZE)
            if not data:
                break
            out.write(data)


main()
