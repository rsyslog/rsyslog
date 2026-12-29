#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imuxsock-empty-msg.sh: module, input, template and ruleset are configured
# through the YAML frontend. Setup, stimulus and oracle are those of the base
# test.
export USE_YAML=yes
. ${srcdir:=.}/imuxsock-empty-msg.sh
