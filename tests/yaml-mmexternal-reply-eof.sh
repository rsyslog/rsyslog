#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of mmexternal-reply-eof.sh: same oracle (two delivered
# messages and two helper completion markers) with the mmexternal/omfile
# actions configured through the YAML frontend.
export MMEXTERNAL_REPLY_EOF_YAML=1
. ${srcdir:=.}/mmexternal-reply-eof.sh
