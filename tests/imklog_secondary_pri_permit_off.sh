#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Same as imklog_secondary_pri.sh with permitnonkernelfacility="off":
# a "<NN>" inside the kernel text must not cause the line to be dropped
# as non-kernel message; only the leading non-kernel PRI line is dropped.
export IMKLOG_PERMIT_NONKERNEL="off"
. ${srcdir:=.}/imklog_secondary_pri.sh
