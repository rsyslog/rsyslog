#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Julien Thomas @ ZENETYS
# This file is part of the rsyslog project, released under ASL 2.0
# Run pmrelayed-vars.sh under Valgrind.
export USE_VALGRIND=YES
. "${srcdir:=.}/pmrelayed-vars.sh"
