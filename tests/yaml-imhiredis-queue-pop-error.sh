#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imhiredis-queue-pop-error.sh: the imhiredis input is
# configured through the YAML frontend. Scenario and oracle are documented
# there.
export IMHIREDIS_POP_ERROR_YAML=1
. ${srcdir:=.}/imhiredis-queue-pop-error.sh
