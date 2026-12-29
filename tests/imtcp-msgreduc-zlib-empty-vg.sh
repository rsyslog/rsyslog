#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Valgrind variant of imtcp-msgreduc-zlib-empty.sh: valgrind's leak check is
# the oracle for the smsg_t leak on early-parse failure in ratelimitMsg().
# added 2026-11-15, released under ASL 2.0
export USE_VALGRIND="YES"
. ${srcdir:=.}/imtcp-msgreduc-zlib-empty.sh
