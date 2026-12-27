#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of mmsnareparse-debugjson.sh: emit.debugjson is set through
# the YAML frontend. The oracle is documented there.
export MMSNAREPARSE_DEBUGJSON_YAML=1
. ${srcdir:=.}/mmsnareparse-debugjson.sh
