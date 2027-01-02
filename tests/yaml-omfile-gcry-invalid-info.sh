#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omfile-gcry-invalid-info.sh: the omfile action is configured
# through the YAML frontend. Setup, stimulus and oracle are those of the base
# test.
export USE_YAML=yes
. ${srcdir:=.}/omfile-gcry-invalid-info.sh
