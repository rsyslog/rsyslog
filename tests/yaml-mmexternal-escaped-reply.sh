#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of mmexternal-escaped-reply.sh: same oracle (two complete decoded
# messages) with global maxMessageSize and the mmexternal/omfile actions
# configured through the YAML frontend.
export MMEXTERNAL_ESCAPED_REPLY_YAML=1
. ${srcdir:=.}/mmexternal-escaped-reply.sh
