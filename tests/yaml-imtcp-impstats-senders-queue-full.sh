#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imtcp-impstats-senders-queue-full.sh: senders.keepTrack
# and impstats are configured through the YAML frontend. Scenario, oracle and
# the bounded wait are documented there.
export IMTCP_SENDERS_YAML=1
. ${srcdir:=.}/imtcp-impstats-senders-queue-full.sh
