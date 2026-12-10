#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Test for queue data persisting at shutdown. We use the actual driver
# to carry out multiple tests with different queue modes
# added 2009-05-27 by Rgerhards
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# Recover an unfinished queue across shutdown and restart for both
# disk-assisted memory queue types and for a pure disk queue.
for queue_type in LinkedList FixedArray Disk; do
    printf 'Testing queue mode %s\n' "$queue_type"
    "${srcdir:=.}/daqueue-persist-drvr.sh" "$queue_type" || exit $?
done
