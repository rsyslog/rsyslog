#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Valgrind variant of imuxsock-empty-msg.sh: valgrind's leak check is the oracle
# for the message objects that the rate limiter must release.
export USE_VALGRIND="YES"
. ${srcdir:=.}/imuxsock-empty-msg.sh
