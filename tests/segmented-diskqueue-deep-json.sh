#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run the deeply nested message-variable disk-queue regression unchanged
# against segmentedDisk. It passes if every message leaves the queue with its
# variables intact, see diskqueue-deep-json.sh.
export QUEUE_TYPE=segmentedDisk
. ${srcdir:=.}/diskqueue-deep-json.sh
