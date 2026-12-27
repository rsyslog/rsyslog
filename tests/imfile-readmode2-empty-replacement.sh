#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify readMode 2 joins continuation lines without a separator.
# The shared test checks the exact two output records after shutdown.
export TEST_IMFILE_INDENT=1
. ${srcdir:=.}/imfile-escapelf.replacement-empty.sh
