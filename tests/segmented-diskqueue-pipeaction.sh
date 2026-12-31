#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run the FIFO output scenario of pipeaction.sh with a segmentedDisk main queue
# and a YAML configuration. pipeaction.sh itself uses legacy statements, so
# both frontends set the retry parameters of the action.
export QUEUE_TYPE=segmentedDisk
export RSYSLOG_CONF_AS_YAML="YES"
. ${srcdir:=.}/pipeaction.sh
