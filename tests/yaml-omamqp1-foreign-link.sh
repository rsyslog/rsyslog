#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs omamqp1-foreign-link.sh with a YAML configuration. The base test describes the
# setup and the oracle.
export RSYSLOG_CONF_AS_YAML="YES"
. ${srcdir:=.}/omamqp1-foreign-link.sh
