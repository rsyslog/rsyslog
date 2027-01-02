#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML twin of reload-gate-grow.sh: same scenario and oracle, but
# config.reloadOnHUP, the main queue, the imtcp input, the template and the
# ruleset come from an included YAML file.
export RR_FRONTEND=yaml
. ${srcdir:=.}/reload-gate-grow.sh
