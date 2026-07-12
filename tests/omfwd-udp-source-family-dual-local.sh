#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A named source binds blocking IPv6 and IPv4 sockets, in that order. Exactly
# one IPv4-only target delivery must succeed without cross-family socket retries.
# The observer records successful real UDP binds and checks their flags. Skip
# this case when IPv6 loopback is unavailable.
export OMFWD_FAMILY_DUAL_SOURCE=1
. ${srcdir:=.}/omfwd-udp-source-family.sh
