#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imhttp-metadata-limits.sh: module and input are configured in a
# pure YAML configuration. Setup, stimulus and oracle are those of the base test.
export USE_YAML=yes
. ${srcdir:=.}/imhttp-metadata-limits.sh
