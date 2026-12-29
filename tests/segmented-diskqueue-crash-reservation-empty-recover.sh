#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Crash after the durable next-segment reservation, then leave an empty
# .recover file for the reserved ID, as after a power loss that kept the
# file but not its header. Recovery must skip that file, deliver the full
# acknowledged sequence and shut down cleanly; before the fix the reader
# retried the headerless file forever. See the driver for setup and oracle.
export SEGDISK_FAULT_POINT=reservation-published
export SEGDISK_EMPTY_ACTIVE_SUFFIX=recover
. ${srcdir:=.}/testsuites/segmented-diskqueue-crash-driver.sh
