#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of preservefqdn-hup.sh: same HUP host name sequence and
# byte-exact output oracle with preserveFQDN set through the YAML frontend.
export PRESERVEFQDN_HUP_YAML=1
. ${srcdir:=.}/preservefqdn-hup.sh
