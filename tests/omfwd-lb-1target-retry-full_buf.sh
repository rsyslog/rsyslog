#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check recovery after two forced TCP outages with the full omfwd buffer.
# The shared test requires delivery after each restart and checks all IDs
# against the bounded loss allowance in one run.
export OMFWD_IOBUF_SIZE=0
. "${srcdir:=.}/omfwd-lb-1target-retry-test_skeleton.sh"
