#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imklog_secondary_pri_permit_off.sh: permitnonkernelfacility
# "off" through the YAML frontend; a "<NN>" inside the kernel text must not
# drop the line, only the leading non-kernel PRI line is dropped.
export IMKLOG_KTEXT_YAML=YES
export IMKLOG_PERMIT_NONKERNEL="off"
. "${srcdir:=.}/imklog_secondary_pri.sh"
