#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML counterpart of config-load-twice-mm.sh: the same config with the
# common message modification modules, translated to YAML, must load three
# more times, detached, the same way as the first load (see there).
export RSYSLOG_CONF_AS_YAML="YES"
. ${srcdir:=.}/config-load-twice-mm.sh
