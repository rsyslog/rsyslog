#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run the find-json scan budget scenario (recovery after a few overlapping
# candidates, budget exhaustion on repeated incomplete comments, and a
# normal message afterwards) with the mmjsonparse action, template and
# ruleset defined through the YAML frontend.
export MMJSONPARSE_BUDGET_YAML=1
. "${srcdir:=.}/mmjsonparse-find-json-budget.sh"
