#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of mmexternal-errorfile.sh: same errorFile oracle with the
# mmexternal action configured through the YAML frontend.
export MMEXTERNAL_ERRORFILE_YAML=1
. ${srcdir:=.}/mmexternal-errorfile.sh
