#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs omfile-dirgroup-swap-noread.sh with its configuration translated to
# YAML, so that the YAML loader is checked with the same parameters. The setup,
# the stimulus and the oracle are described there.
export RSYSLOG_CONF_AS_YAML="YES"
. ${srcdir:-.}/omfile-dirgroup-swap-noread.sh
