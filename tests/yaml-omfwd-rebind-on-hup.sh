#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omfwd-rebind-on-hup.sh: the omfwd actions, including
# rebindonhup, are configured through the YAML frontend. Setup, stimulus and
# oracle are those of the RainerScript test: after a HUP, only the TCP action
# with the parameter must use a new connection, and no message may get lost.
# Skipped when rsyslog was built without YAML support.
export OMFWD_REBIND_YAML=1
. ${srcdir:=.}/omfwd-rebind-on-hup.sh
