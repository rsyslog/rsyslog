#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run the perctile-simple scenario (maxCardinality=1: a second statistic name
# is rejected, the first keeps its expected percentiles) with the
# percentile_stats bucket defined through the YAML frontend.
export PERCTILE_YAML=1
. "${srcdir:=.}/perctile-simple.sh"
