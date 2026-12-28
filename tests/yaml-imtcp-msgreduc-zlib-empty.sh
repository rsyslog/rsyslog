#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imtcp-msgreduc-zlib-empty.sh: module and input are configured
# through the YAML frontend. Setup, stimulus and oracle are those of the base
# test.
export USE_YAML=yes
. ${srcdir:=.}/imtcp-msgreduc-zlib-empty.sh
