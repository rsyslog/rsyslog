#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# Valgrind variant of senders-gone-away.sh: the old expiry sweep read the
# freed hash table entry and leaked the sender record; valgrind reports
# both as errors, so this variant fails on the unfixed code.
export USE_VALGRIND="YES"
. ${srcdir:-.}/senders-gone-away.sh
