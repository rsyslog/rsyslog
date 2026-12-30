#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs ompipe-high-fd.sh with a YAML configuration. The base test describes the
# setup and the oracle.
export RSYSLOG_CONF_AS_YAML="YES"
. ${srcdir:=.}/ompipe-high-fd.sh
