#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0
# Runs rscript_mmlua_errorfile.sh under valgrind.
export USE_VALGRIND="YES"
. "${srcdir:=.}/rscript_mmlua_errorfile.sh"
