#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imklog_secondary_pri.sh: the same facility/severity and
# message-retention oracle with imklog and permitnonkernelfacility="on"
# configured through the YAML frontend.
export IMKLOG_KTEXT_YAML=YES
. "${srcdir:=.}/imklog_secondary_pri.sh"
