#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Exercise the small-buffer path with the historical 10-byte setting.
# The shared test requires delivery after each of two forced TCP outages
# and checks all IDs against the bounded loss allowance in one run.
export OMFWD_IOBUF_SIZE=10
. "${srcdir:=.}/omfwd-lb-1target-retry-test_skeleton.sh"
