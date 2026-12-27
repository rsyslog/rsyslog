#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of stats-prometheus-help-utf8.sh: impstats with
# format "prometheus" is configured through the YAML frontend. The exact HELP
# lines that serve as the oracle are documented there.
export STATS_PROM_UTF8_YAML=1
. ${srcdir:=.}/stats-prometheus-help-utf8.sh
