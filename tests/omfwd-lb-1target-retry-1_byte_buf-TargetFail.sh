#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Exercise target suspension with the historical 1000-byte buffer.
# Require delivery after both listener restarts and check all 2000 IDs
# with at most 250 losses in a single run.
export OMFWD_IOBUF_SIZE=1000
. "${srcdir:=.}/omfwd-lb-1target-retry-test_skeleton-TargetFail.sh"
