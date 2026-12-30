#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs template-jsonr-incomplete-unicode-escape.sh with its configuration translated to YAML, so that the YAML
# loader is checked with the same parameters. The setup, the stimulus and the
# oracle are described there; translate_conf_to_yaml() in diag.sh describes the
# translation.
export RSYSLOG_CONF_AS_YAML="YES"
. ${srcdir:-.}/template-jsonr-incomplete-unicode-escape.sh
