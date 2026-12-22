#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imdtls-close-notify-trailing.sh: module and input are configured
# through the YAML frontend. Setup, stimulus and oracle are those of the base
# test.
export USE_YAML=yes
. ${srcdir:=.}/imdtls-close-notify-trailing.sh
