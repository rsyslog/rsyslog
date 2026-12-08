#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# Valgrind variant of rscript_div_overflow.sh: same oracle, additionally
# checks that the division/modulo paths are free of memory errors.
export USE_VALGRIND="YES"
. ${srcdir:-.}/rscript_div_overflow.sh
