#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omfile-sizelimit-large.sh: rotation.sizeLimit values of
# 2 GiB and more are set through the YAML frontend. The oracle (no rotation,
# all messages in both files) is documented there.
export OMFILE_SIZELIMIT_YAML=1
. ${srcdir:=.}/omfile-sizelimit-large.sh
