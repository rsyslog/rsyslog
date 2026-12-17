#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of lookup-regex-limit.sh: the same regex.maxKeyLength
# oracle with the lookup tables defined through the YAML frontend.
export LOOKUP_REGEX_LIMIT_YAML=1
. "${srcdir:=.}/lookup-regex-limit.sh"
