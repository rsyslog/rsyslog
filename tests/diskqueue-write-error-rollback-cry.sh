#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs diskqueue-write-error-rollback.sh with an encrypted queue file. There
# the cipher cannot be set back over the failed record, so the queue has to
# cut the file back and continue in a new one. Scenario and oracle are
# documented in the shared script.
# There is no YAML companion: the testbench cannot translate a configuration
# for which rsyslogd prints a note, as it does for a key in the configuration.
export DISKQUEUE_ROLLBACK_CRY_PARAMS='queue.cry.provider="gcry" queue.cry.key="1234567890123456"'
. ${srcdir:=.}/diskqueue-write-error-rollback.sh
