#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omfwd-tcp-sendtimeout.sh: net.sendTimeout is set in the
# YAML global section. The oracle (the stalled receiver sees a second
# connection) and the bounded wait are documented there.
export OMFWD_SENDTIMEOUT_YAML=1
. ${srcdir:=.}/omfwd-tcp-sendtimeout.sh
