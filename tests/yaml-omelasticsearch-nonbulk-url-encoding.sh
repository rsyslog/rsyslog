#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs omelasticsearch-nonbulk-url-encoding.sh with module and actions from YAML:
# the same encoded paths, the same dot-segment rejection, and the same
# delivery of the messages injected after the rejected one.
# Stimulus and oracle are described there.
export USE_YAML="yes"
. ${srcdir:-.}/omelasticsearch-nonbulk-url-encoding.sh
