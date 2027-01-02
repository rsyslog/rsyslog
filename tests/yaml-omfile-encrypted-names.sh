#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omfile-encrypted-names.sh: template and action are configured
# through the YAML frontend. Setup, stimulus and oracle are those of the base
# test.
export USE_YAML=yes
. ${srcdir:=.}/omfile-encrypted-names.sh
