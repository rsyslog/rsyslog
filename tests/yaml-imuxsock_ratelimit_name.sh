#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs imuxsock_ratelimit_name.sh with the rate limit policy, the module and
# the input read by the YAML loader. The setup, the stimulus and the oracle are
# described there.
export USE_YAML="YES"
. ${srcdir:-.}/imuxsock_ratelimit_name.sh
