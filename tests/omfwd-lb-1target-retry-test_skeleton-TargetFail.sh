#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Added 2024-02-19 by rgerhards. Released under ASL 2.0
# Exercise the default connection check and longer pool/action retries.
# Each five-second outage must be followed by actual receiver progress.
# Keep the original 1750-record minimum and 250 missing-ID allowance.
export NUMMESSAGES=2000
export OMFWD_RETRY_MAX_LOSS=250
export IMDIAG_INJECTMSG_DELAY_MS=10
export MINITCPSRV_EXTRA_OPTS="-D900 -B2 -a -S5"
export OMFWD_RETRY_OPTIONS='pool.resumeInterval="2"
		action.reportsuspensioncontinuation="on"
		action.resumeRetryCount="-1" action.resumeInterval="3"'
. "${srcdir:=.}/omfwd-lb-1target-retry-test_skeleton.sh" TargetFail
