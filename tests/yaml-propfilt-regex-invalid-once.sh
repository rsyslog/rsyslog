#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of propfilt-regex-invalid-once.sh: the filter with the regex
# that does not compile is a YAML ruleset filter. The oracle (one error
# message, no match, following filter works) is documented there.
export PROPFILT_INVALID_YAML=1
. ${srcdir:=.}/propfilt-regex-invalid-once.sh
