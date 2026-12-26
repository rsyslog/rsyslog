#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML twin of reload-report-objects.sh: same scenario and oracle, but the
# setting, the include list and the changed fragment are YAML, so the
# canonical descriptions of the YAML loader are compared, and must give the
# same report as RainerScript.
export RR_FRONTEND=yaml
. ${srcdir:=.}/reload-report-objects.sh
