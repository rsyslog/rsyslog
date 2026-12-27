#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imjournal-statefile-multi-input.sh: imjournal, its
# StateFile and the input are configured through the YAML frontend. Scenario
# and oracle are documented there.
export IMJOURNAL_MULTI_YAML=1
. ${srcdir:=.}/imjournal-statefile-multi-input.sh
