#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omfile-gcry-padding.sh: template and actions are configured
# through the YAML frontend. Setup, stimulus and oracle are those of the base
# test.
export USE_YAML=yes
. ${srcdir:=.}/omfile-gcry-padding.sh
