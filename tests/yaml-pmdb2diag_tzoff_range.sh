#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of pmdb2diag_tzoff_range.sh: the parser object, the template
# and the ruleset with its parser chain are configured through the YAML
# frontend. Setup, stimulus and oracle are those of the base test.
export USE_YAML=yes
. ${srcdir:=.}/pmdb2diag_tzoff_range.sh
