#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Log a test user in on a pty and record what omusrmsg writes to it.

usage: omusrmsg-tty-session.py USER READY-FILE CAPTURE-FILE END-MARKER TIMEOUT

The user gets a utmp record for a new pty, which makes rsyslogd's utmp scan
deliver messages for USER to that pty. READY-FILE is written once the record
is in place; it holds "ready", or "skip" and the reason if no record could be
made. Everything that arrives on the pty is recorded until END-MARKER was
seen, TIMEOUT seconds passed or SIGTERM arrived. The record is then removed
again and CAPTURE-FILE is written, with every byte outside of printable ASCII
shown as \\xNN and a line break after each LF, so that it can be checked with
grep and shown on a terminal.

Exit status: 0 END-MARKER seen, 1 not seen, 77 no utmp record could be made.
"""
import ctypes
import os
import select
import signal
import struct
import sys
import time
import tty

UTMP_FILE = "/var/run/utmp"  # glibc _PATH_UTMP, which is what getutent() reads
USER_PROCESS = 7
DEAD_PROCESS = 8


def put_utmp_record(libc, ut_type, line, user):
    # The leading members of struct utmp are the same on all glibc platforms:
    # short ut_type, pid_t ut_pid, char ut_line[32], ut_id[4], ut_user[32].
    # The total size differs, so offer an oversized zero-filled buffer.
    record = ctypes.create_string_buffer(1024)
    struct.pack_into("hi32s4s32s", record, 0, ut_type, os.getpid(), line, line[-4:], user)
    libc.setutent()
    stored = libc.pututline(record)
    libc.endutent()
    return stored is not None


def printable(data):
    text = ""
    for byte in bytearray(data):
        text += chr(byte) if 0x20 <= byte < 0x7f and byte != 0x5c else "\\x%02x" % byte
        if byte == 0x0a:
            text += "\n"
    return text


def main():
    user, ready_file, capture_file, end_marker, timeout = sys.argv[1:6]
    master, slave = os.openpty()
    tty.setraw(slave)  # no output processing: the master reads what was written
    line = os.ttyname(slave)[len("/dev/"):].encode()

    # The file is shared with real logins: if we have to create it, it stays.
    try:
        libc = ctypes.CDLL(None)
        libc.pututline.restype = ctypes.c_void_p
        if not os.path.exists(UTMP_FILE):
            open(UTMP_FILE, "ab").close()
        logged_in = put_utmp_record(libc, USER_PROCESS, line, user.encode())
        reason = "pututline() failed"
    except (AttributeError, OSError) as err:
        logged_in = False
        reason = str(err)
    if not logged_in:
        with open(ready_file, "w") as ready:
            ready.write("skip: no utmp record for %s: %s\n" % (UTMP_FILE, reason))
        return 77

    received = b""
    signal.signal(signal.SIGTERM, lambda signum, frame: sys.exit(1))
    try:
        with open(ready_file, "w") as ready:
            ready.write("ready %s\n" % line.decode())
        deadline = time.time() + float(timeout)
        while end_marker.encode() not in received and time.time() < deadline:
            if select.select([master], [], [], 0.5)[0]:
                received += os.read(master, 4096)
    finally:
        put_utmp_record(libc, DEAD_PROCESS, line, b"")
        with open(capture_file, "w") as capture:
            capture.write(printable(received))
    return 0 if end_marker.encode() in received else 1


if __name__ == "__main__":
    sys.exit(main())
