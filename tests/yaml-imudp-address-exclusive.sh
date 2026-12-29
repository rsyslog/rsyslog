#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imudp-address-exclusive.sh: address.exclusive set in a YAML
# input must make the bind fail in the same way, and the default must not.
# Setup, stimulus and oracle are those of the base test.
export IMUDP_EXCLUSIVE_YAML=1
. ${srcdir:=.}/imudp-address-exclusive.sh
