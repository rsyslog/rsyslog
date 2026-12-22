#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Login records and a pty for omusrmsg-wall-non-tty.sh.

usage: omusrmsg-wall-non-tty.py USER MARKER READY_FILE SEEN_FILE FILE_LINE...

Adds utmp login records for USER: one per FILE_LINE, used as its terminal
name, and one for a pty that this process holds open. READY_FILE is then written
("ready", or "skip: <reason>" if login records cannot be maintained here).
When MARKER has arrived on the pty, SEEN_FILE is written. The records stay
until SIGTERM (or MAX_LIFETIME, should the test never get there) and are
marked as logged out before the process exits.
"""
import ctypes
import os
import select
import signal
import struct
import sys
import time

UTMP_FILE = "/var/run/utmp"  # glibc's _PATH_UTMP, which is what getutent() reads
USER_PROCESS = 7
DEAD_PROCESS = 8
PTY_ID = b"rsWt"
MAX_LIFETIME = 300  # seconds


def put_record(libc, ut_type, line, ut_id, user):
    """Write one record; pututxline() replaces the one with the same ut_id."""
    # glibc's struct utmpx begins, on every architecture, with ut_type (short,
    # padded), ut_pid, ut_line[32], ut_id[4], ut_user[32]. Its total size
    # differs (384 or 400 bytes), so hand over a larger, zero-filled buffer.
    rec = ctypes.create_string_buffer(1024)
    struct.pack_into("=hxxi32s4s32s", rec, 0, ut_type, os.getpid(), line, ut_id, user)
    libc.setutxent()
    ok = libc.pututxline(rec) is not None
    libc.endutxent()
    return ok


def write_file(name, text):
    with open(name + ".tmp", "w") as f:
        f.write(text + "\n")
    os.rename(name + ".tmp", name)


def terminate(_signo, _frame):
    raise SystemExit(0)


def main():
    user, marker, ready_file, seen_file = sys.argv[1:5]
    file_ids = [(line, b"rsW%d" % i) for i, line in enumerate(sys.argv[5:])]
    signal.signal(signal.SIGTERM, terminate)
    libc = ctypes.CDLL(None)
    libc.pututxline.restype = ctypes.c_void_p
    master, slave = os.openpty()
    pty_line = os.ttyname(slave)[len("/dev/"):]

    created_utmp = not os.path.exists(UTMP_FILE)
    try:
        if created_utmp:
            open(UTMP_FILE, "ab").close()
        ok = all(put_record(libc, USER_PROCESS, line.encode(), ut_id, user.encode()) for line, ut_id in file_ids)
        if not (ok and put_record(libc, USER_PROCESS, pty_line.encode(), PTY_ID, user.encode())):
            write_file(ready_file, "skip: this libc does not maintain utmp login records")
            return
        write_file(ready_file, "ready")

        received = b""
        seen = False
        deadline = time.time() + MAX_LIFETIME
        while time.time() < deadline:
            if select.select([master], [], [], 1.0)[0]:
                received += os.read(master, 4096)
                if not seen and marker.encode() in received:
                    write_file(seen_file, repr(received))
                    seen = True
    finally:
        if created_utmp:
            os.unlink(UTMP_FILE)
        else:
            for _line, ut_id in file_ids:
                put_record(libc, DEAD_PROCESS, b"", ut_id, b"")
            put_record(libc, DEAD_PROCESS, b"", PTY_ID, b"")


if __name__ == "__main__":
    main()
