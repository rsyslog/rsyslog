#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0

# Same oracle as omprog-transactions.sh, but with forceSingleInstance="on":
# all workers share one child process, so each transaction must stay with
# the worker that began it until commit. The oracle (shared with the base
# test) requires every BEGIN/COMMIT group in the child's log to be complete
# and ordered, which fails if two workers interleave their transactions.
export OMPROG_TRANSACTIONS_SINGLE=1
. ${srcdir:=.}/omprog-transactions.sh
