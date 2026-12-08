#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# libmaxminddb, in packaged versions, has a small cosmetic memory leak
export RS_TESTBENCH_VALGRIND_EXTRA_OPTS="$RS_TESTBENCH_VALGRIND_EXTRA_OPTS --suppressions=${srcdir:=.}/libmaxmindb.supp"
export USE_VALGRIND="YES"
. "$srcdir"/mmdb-key-forms.sh
