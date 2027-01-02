#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0

# Capture child stderr with the omprog output parameter across restarts.
# The shared driver checks both transcripts exactly and compares daemon
# descriptor counts after the diagnostic connections have closed.
. "${srcdir:=.}/omprog-restart-terminated.sh" --outfile
