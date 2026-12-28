#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omhttp-retry-ratelimit-threads.sh: module and action are
# configured through the YAML frontend. Setup, stimulus and oracle are those
# of the base test.
export USE_YAML=yes
. ${srcdir:=.}/omhttp-retry-ratelimit-threads.sh
